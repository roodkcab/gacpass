#include "LocalizedText.h"
#include "Test.h"
#include "Utf8.h"
#include "ViewModel/ViewModel.h"
#include "ViewModel/SyncViewModel.h"
#include "Sync/Socket.h"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <random>
#include <set>
#include <thread>

using namespace vl;
using namespace vl::collections;
namespace fs = std::filesystem;
using Stage = SyncEngine::PairingStage;

struct VaultTestAccess
{
	static Database& Db(Vault& vault) { return vault.db; }
};

namespace
{
	const std::string Password = "Test-Master-1";
	int64_t now = 1000;		// 同步引擎的时钟，由测试推进

	int64_t QueryInt(Vault& vault, const char* sql)
	{
		auto query = VaultTestAccess::Db(vault).Prepare(sql);
		if (!query.Step()) throw std::runtime_error("no row");
		return query.Int(0);
	}

	// 全部同步数据，两台设备一致时完全相同
	std::string Dump(Vault& vault)
	{
		std::string result;
		auto query = VaultTestAccess::Db(vault).Prepare(
			"SELECT 'f', record_id, name, value, hlc, device_id FROM fields "
			"UNION ALL SELECT 'h', record_id, name, value, hlc, device_id FROM history "
			"UNION ALL SELECT 't', record_id, '', '', hlc, device_id FROM tombstones ORDER BY 1, 2, 3, 5, 6");
		while (query.Step())
		{
			for (int i = 0; i < 6; i++) result += query.Text(i) + "|";
			result += "\n";
		}
		return result;
	}

	std::string Describe(Vault& vault)
	{
		std::string result;
		for (auto& entry : vault.List())
		{
			result += entry.title + "/" + entry.username + "/" + entry.password;
			for (auto& reference : entry.references) result += "/" + reference.content;
			result += ";";
		}
		return result;
	}

	std::string AddEntry(Vault& vault, const std::string& title, const std::string& website = {})
	{
		Entry entry{ "", title, "user", "password", "", {} };
		if (!website.empty()) entry.references.push_back({ "", 0, website });
		vault.Save(entry);
		return entry.id;
	}

	// 与界面相同：以当前内容为 base 编辑后保存
	void Edit(Vault& vault, const std::string& id, const std::function<void(Entry&)>& change)
	{
		// 保证两台设备先后编辑的时间不同
		std::this_thread::sleep_for(std::chrono::milliseconds(3));
		for (auto& entry : vault.List())
		{
			if (entry.id != id) continue;
			auto base = entry;
			change(entry);
			vault.Save(entry, &base);
			return;
		}
		throw std::runtime_error("no such entry");
	}

	MergeResult Send(Vault& from, Vault& to)
	{
		return to.Merge(from.VersionsSince(to.GetVersionVector()));
	}

	int FreePort()
	{
		auto fd = socket(AF_INET, SOCK_STREAM, 0);
		sockaddr_in address{};
		address.sin_family = AF_INET;
		address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		socklen_t length = sizeof(address);
		if (bind(fd, reinterpret_cast<sockaddr*>(&address), length) != 0 || getsockname(fd, reinterpret_cast<sockaddr*>(&address), &length) != 0)
		{
			throw std::runtime_error("no free port");
		}
		net::Close(fd);
		return ntohs(address.sin_port);
	}

	SocketHandle ConnectTo(int port)
	{
		auto fd = socket(AF_INET, SOCK_STREAM, 0);
		sockaddr_in address{};
		address.sin_family = AF_INET;
		address.sin_port = htons(static_cast<uint16_t>(port));
		address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		if (connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0) return fd;
		net::Close(fd);
		return InvalidSocket;
	}

	bool IsListening(int port)
	{
		auto fd = ConnectTo(port);
		if (fd != InvalidSocket) net::Close(fd);
		return fd != InvalidSocket;
	}

	std::string LocalAddress(int port)
	{
		return "127.0.0.1:" + std::to_string(port);
	}

	// 一台设备：真实的保险库和会话，走程序用的同一个入口
	struct Node
	{
		TempDir dir;
		Ptr<Session> session = Ptr(new Session(dir, [] { return now; }));
		int port = FreePort();

		Node()
		{
			Vault::Create(dir, Password);
			session->Unlock(Password);
		}
		Vault& Data() { return session->GetVault(); }
		SyncEngine& Sync() { return session->GetSync(); }
		void Enable()
		{
			Sync().SetPort(port);
			Sync().SetEnabled(true);
			session->PollSync();
		}
		std::string Status()
		{
			std::string result;
			for (auto& device : Sync().GetDevices()) result += device.Status() + ";";
			return result;
		}
		Identity GetIdentity()
		{
			auto settings = Data().GetLocalSettings(Vault::Scope::Sync);
			return { settings.at("key"), settings.at("certificate") };
		}
	};

	void PumpUntil(std::initializer_list<Node*> nodes, const std::function<bool()>& done, int line)
	{
		auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
		while (true)
		{
			for (auto node : nodes) node->session->PollSync();
			if (done()) return;
			if (std::chrono::steady_clock::now() > deadline)
			{
				std::string status;
				for (auto node : nodes) if (node->session->IsUnlocked()) status += "[" + node->Status() + node->Sync().GetPairingMessage() + "] ";
				throw std::runtime_error("line " + std::to_string(line) + ": timed out, " + status);
			}
			std::this_thread::sleep_for(std::chrono::microseconds(500));
		}
	}
#define PUMP_UNTIL(CONDITION, ...) PumpUntil({ __VA_ARGS__ }, [&] { return CONDITION; }, __LINE__)

	// 用来确认某件事没有发生
	void PumpFor(std::initializer_list<Node*> nodes, int rounds = 300)
	{
		for (int i = 0; i < rounds; i++)
		{
			for (auto node : nodes) node->session->PollSync();
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	}

	void ShowCodes(Node& listener, Node& dialer)
	{
		listener.Sync().WaitForPairing();
		dialer.Sync().PairWith(LocalAddress(listener.port));
		PUMP_UNTIL(listener.Sync().GetPairingStage() == Stage::Comparing && dialer.Sync().GetPairingStage() == Stage::Comparing, &listener, &dialer);
	}

	void PairNodes(Node& listener, Node& dialer)
	{
		ShowCodes(listener, dialer);
		CHECK_EQ(listener.Sync().GetPairingCode(), dialer.Sync().GetPairingCode());
		listener.Sync().ConfirmPairing();
		dialer.Sync().ConfirmPairing();
		PUMP_UNTIL(listener.Sync().GetPairingStage() == Stage::Idle && dialer.Sync().GetPairingStage() == Stage::Idle, &listener, &dialer);
		CHECK_EQ(listener.Sync().GetDevices().size(), 1u);
		CHECK_EQ(dialer.Sync().GetDevices().size(), 1u);
	}

	// 测试自己的一端，可以发任意内容
	struct Raw
	{
		TlsContext context;
		std::unique_ptr<Channel> channel;

		explicit Raw(const Identity& identity)
			: context(identity, { [](Purpose) { return true; }, [](const Channel&) { return true; } })
		{
		}
		void Connect(Node& node, Purpose purpose)
		{
			sockaddr_in address{};
			address.sin_family = AF_INET;
			address.sin_port = htons(static_cast<uint16_t>(node.port));
			address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			channel = Channel::Connect(context, reinterpret_cast<sockaddr*>(&address), sizeof(address), purpose, "");
			PUMP_UNTIL(channel->Open(), &node);
		}
		Message Receive(Node& node)
		{
			std::optional<Message> message;
			PUMP_UNTIL((channel->Flush(), message = channel->Receive(), message.has_value()), &node);
			return *message;
		}
		// 对方断开后返回 true
		bool IsClosed()
		{
			try
			{
				channel->Flush();
				while (channel->Receive());
				return false;
			}
			catch (const ConnectionError&)
			{
				return true;
			}
		}
	};
}

/***********************************************************************
合并
***********************************************************************/

TEST(Merge_keeps_edits_to_different_fields)
{
	Node a, b;
	auto id = AddEntry(a.Data(), "标题", "a.example.com");
	Send(a.Data(), b.Data());
	CHECK_EQ(Describe(b.Data()), "标题/user/password/a.example.com;");

	Edit(a.Data(), id, [](Entry& entry) { entry.title = "新标题🔑"; });
	Edit(b.Data(), id, [](Entry& entry) { entry.password = "p2"; entry.references.push_back({ "", 1, "b.example.com" }); });
	Send(a.Data(), b.Data());
	Send(b.Data(), a.Data());
	CHECK_EQ(Describe(a.Data()), "新标题🔑/user/p2/a.example.com/b.example.com;");
	CHECK_EQ(Dump(a.Data()), Dump(b.Data()));
}

TEST(Merge_same_field_takes_latest_and_keeps_history)
{
	Node a, b;
	auto id = AddEntry(a.Data(), "t");
	Send(a.Data(), b.Data());
	Edit(a.Data(), id, [](Entry& entry) { entry.password = "older"; });
	Edit(b.Data(), id, [](Entry& entry) { entry.password = "newer"; });
	// 先收到旧值的一端和先收到新值的一端结果相同
	Send(a.Data(), b.Data());
	Send(b.Data(), a.Data());
	CHECK_EQ(Dump(a.Data()), Dump(b.Data()));
	CHECK_EQ(Describe(a.Data()), "t/user/newer;");
	CHECK_EQ(QueryInt(a.Data(), "SELECT count(*) FROM history"), 2);
	CHECK_EQ(QueryInt(a.Data(), "SELECT count(*) FROM history WHERE name = 'password' AND value IN ('password', 'older')"), 2);

	// 收到较新的改动后，本机再改的一定排在后面，即使本机时钟慢
	auto future = a.Data().VersionsSince({}).back();
	future.name = "password";
	future.value = "from the future";
	future.hlc += int64_t(3600 * 1000) << 16;
	a.Data().Merge({ future });
	Edit(a.Data(), id, [](Entry& entry) { entry.password = "latest"; });
	Send(a.Data(), b.Data());
	CHECK_EQ(Describe(b.Data()), "t/user/latest;");
}

TEST(Merge_delete_wins_over_edit)
{
	// 删除在前或在后都一样
	for (bool deleteFirst : { true, false })
	{
		Node a, b;
		auto id = AddEntry(a.Data(), "t", "a.example.com");
		AddEntry(a.Data(), "keep");
		Send(a.Data(), b.Data());
		if (deleteFirst) a.Data().Remove(id);
		Edit(b.Data(), id, [](Entry& entry) { entry.password = "edited"; });
		std::this_thread::sleep_for(std::chrono::milliseconds(3));
		if (!deleteFirst) a.Data().Remove(id);
		Send(b.Data(), a.Data());
		Send(a.Data(), b.Data());
		CHECK_EQ(Describe(a.Data()), "keep/user/password;");
		CHECK_EQ(Dump(a.Data()), Dump(b.Data()));
		// 改动的内容没有丢，只是不再显示
		CHECK_EQ(QueryInt(a.Data(), "SELECT count(*) FROM fields WHERE value = 'edited'"), 1);
	}

	// 两边都删除
	Node a, b;
	auto id = AddEntry(a.Data(), "t");
	Send(a.Data(), b.Data());
	a.Data().Remove(id);
	std::this_thread::sleep_for(std::chrono::milliseconds(3));
	b.Data().Remove(id);
	Send(a.Data(), b.Data());
	Send(b.Data(), a.Data());
	CHECK_EQ(Describe(a.Data()), "");
	CHECK_EQ(Dump(a.Data()), Dump(b.Data()));
}

TEST(Merge_is_incremental_and_idempotent)
{
	Node a, b;
	auto id = AddEntry(a.Data(), "t", "a.example.com");
	Edit(a.Data(), id, [](Entry& entry) { entry.title = "t2"; });
	auto all = a.Data().VersionsSince({});
	CHECK_EQ(all.size(), 8u);	// 条目 4 个字段、网址 3 个字段、标题的新版本
	CHECK_EQ(b.Data().Merge(all).changed, true);
	auto before = Dump(b.Data());
	CHECK_EQ(before, Dump(a.Data()));
	CHECK_EQ(b.Data().Merge(all).changed, false);
	std::reverse(all.begin(), all.end());
	CHECK_EQ(b.Data().Merge(all).changed, false);
	CHECK_EQ(Dump(b.Data()), before);

	CHECK_EQ(a.Data().VersionsSince(b.Data().GetVersionVector()).size(), 0u);
	Edit(a.Data(), id, [](Entry& entry) { entry.username = "u2"; });
	auto fresh = a.Data().VersionsSince(b.Data().GetVersionVector());
	CHECK_EQ(fresh.size(), 1u);
	CHECK_EQ(fresh[0].value, "u2");
}

TEST(Merge_three_devices_converge)
{
	Node nodes[3];
	auto data = [&](int i) -> Vault& { return nodes[i].Data(); };
	auto first = AddEntry(data(0), "one", "a.example.com");
	auto second = AddEntry(data(0), "two");
	Send(data(0), data(1));
	Send(data(1), data(2));		// 经由另一台转发

	Edit(data(0), first, [](Entry& entry) { entry.title = "A1"; });
	Edit(data(1), first, [](Entry& entry) { entry.password = "pB"; });
	Edit(data(2), first, [](Entry& entry) { entry.username = "uC"; entry.references.clear(); });
	Edit(data(1), first, [](Entry& entry) { entry.title = "B2"; });
	data(2).Remove(second);
	Edit(data(0), second, [](Entry& entry) { entry.title = "two!"; });
	AddEntry(data(1), "三", "c.example.com");

	// 每台都收到全部版本，但顺序打乱、分成多批、有重复
	std::vector<Version> all;
	for (int i = 0; i < 3; i++) for (auto& version : data(i).VersionsSince({})) all.push_back(version);
	std::mt19937 random(20261224);
	for (int i = 0; i < 3; i++)
	{
		std::shuffle(all.begin(), all.end(), random);
		for (size_t start = 0; start < all.size(); start += 7)
		{
			data(i).Merge({ all.begin() + start, all.begin() + std::min(start + 7, all.size()) });
		}
	}
	for (int i = 0; i < 3; i++)
	{
		CHECK_EQ(Describe(data(i)), "B2/uC/pB;三/user/password/c.example.com;");
		CHECK_EQ(Dump(data(i)), Dump(data(0)));
		// one、A1、user、password、two
		CHECK_EQ(QueryInt(data(i), "SELECT count(*) FROM history"), 5);
		CHECK_EQ(QueryInt(data(i), "SELECT count(*) FROM tombstones"), 2);
	}
}

namespace
{
	std::string DescribeTags(Vault& vault)
	{
		std::map<std::string, std::string> names{ { "", "" } };
		std::string result;
		for (auto& group : vault.ListGroups()) result += "[" + (names[group.id] = group.name) + "]";
		auto tags = vault.ListTags();
		for (auto& tag : tags) result += tag.name + "@" + names.at(tag.group) + " ";
		auto entryTags = vault.ListEntryTags();
		for (auto& entry : vault.List())
		{
			result += entry.title + ":";
			// 已删除的标签也不该出现在这里
			auto own = entryTags.at(entry.id);
			for (auto& tag : tags) if (own.erase(tag.id)) result += tag.name + "+";
			result += own.empty() ? ";" : "?;";
		}
		return result;
	}

	void Pause()
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(3));
	}
}

TEST(Merge_tags_added_on_both_devices)
{
	Node a, b;
	auto id = AddEntry(a.Data(), "t");
	auto x = a.Data().AddTag("x", 0, ""), y = a.Data().AddTag("y", 1, "");
	Send(a.Data(), b.Data());
	a.Data().SetTagged({ id }, x, true);
	Pause();
	b.Data().SetTagged({ id }, y, true);
	// 同时在改标题
	Edit(b.Data(), id, [](Entry& entry) { entry.title = "t2"; });
	Send(a.Data(), b.Data());
	Send(b.Data(), a.Data());
	CHECK_EQ(DescribeTags(a.Data()), "x@ y@ t2:x+y+;");
	CHECK_EQ(DescribeTags(b.Data()), "x@ y@ t2:x+y+;");
	CHECK_EQ(Dump(a.Data()), Dump(b.Data()));

	// 各自新建的同名标签都保留，改名合并后只剩一个
	a.Data().AddTag("同名", 0, "");
	b.Data().AddTag("同名", 0, "");
	Send(a.Data(), b.Data());
	Send(b.Data(), a.Data());
	auto tags = a.Data().ListTags();
	CHECK_EQ(tags.size(), 4u);
	CHECK_EQ(tags[2].name + tags[3].name, "同名同名");
	a.Data().MergeTag(tags[2].id, tags[3].id);
	Send(a.Data(), b.Data());
	CHECK_EQ(DescribeTags(b.Data()), "x@ y@ 同名@ t2:x+y+;");
}

TEST(Merge_tags_with_same_name)
{
	// 两台设备各建一个“网站”，在同一分组或不同分组，合并后都在，条目上的也不混
	for (bool sameGroup : { true, false })
	{
		Node a, b;
		auto one = AddEntry(a.Data(), "one"), two = AddEntry(a.Data(), "two");
		auto g = a.Data().AddGroup("G"), h = a.Data().AddGroup("H");
		Send(a.Data(), b.Data());
		auto x = a.Data().AddTag("网站", 0, g);
		// 占掉第一个位置，合并后的先后才固定
		auto spare = b.Data().AddTag("占位", 0, "");
		auto y = b.Data().AddTag("网站", 1, sameGroup ? g : h);
		b.Data().RemoveTag(spare);
		a.Data().SetTagged({ one }, x, true);
		b.Data().SetTagged({ two }, y, true);
		Send(a.Data(), b.Data());
		Send(b.Data(), a.Data());
		for (auto node : { &a, &b })
		{
			CHECK_EQ(DescribeTags(node->Data()), sameGroup ? "[G][H]网站@G 网站@G one:网站+;two:网站+;" : "[G][H]网站@G 网站@H one:网站+;two:网站+;");
			auto own = node->Data().ListEntryTags();
			CHECK_EQ(own[one].contains(x), true);
			CHECK_EQ(own[two].contains(y), true);
		}
		CHECK_EQ(Dump(a.Data()), Dump(b.Data()));
	}
}

TEST(Merge_tag_removed_while_used)
{
	// 删除在前或在后都一样
	for (bool removeFirst : { true, false })
	{
		Node a, b;
		auto id = AddEntry(a.Data(), "t");
		auto group = a.Data().AddGroup("G");
		auto x = a.Data().AddTag("x", 0, group), y = a.Data().AddTag("y", 1, "");
		Send(a.Data(), b.Data());
		auto remove = [&] { a.Data().RemoveTag(x); a.Data().RemoveGroup(group); Pause(); };
		if (removeFirst) remove();
		b.Data().SetTagged({ id }, x, true);
		b.Data().MoveTag(y, group, "");
		Pause();
		if (!removeFirst) remove();
		Send(b.Data(), a.Data());
		Send(a.Data(), b.Data());
		CHECK_EQ(DescribeTags(a.Data()), "y@ t:;");
		CHECK_EQ(DescribeTags(b.Data()), "y@ t:;");
		CHECK_EQ(Dump(a.Data()), Dump(b.Data()));
	}
}

TEST(Merge_tags_converge_in_any_order)
{
	Node nodes[3];
	auto data = [&](int i) -> Vault& { return nodes[i].Data(); };
	auto first = AddEntry(data(0), "one"), second = AddEntry(data(0), "two");
	auto g = data(0).AddGroup("G"), h = data(0).AddGroup("H");
	auto x = data(0).AddTag("x", 0, g), y = data(0).AddTag("y", 1, ""), z = data(0).AddTag("z", 2, "");
	Send(data(0), data(1));
	Send(data(0), data(2));

	data(0).SetTagged({ first, second }, x, true);
	Pause();
	data(1).SetTagged({ first }, y, true);
	Pause();
	data(1).RenameTag(y, "y1");
	Pause();
	data(2).RenameTag(y, "y2");
	Pause();
	data(2).MoveTag(x, h, "");
	Pause();
	data(2).SetTagged({ second }, z, true);
	Pause();
	data(0).SetTagged({ second }, x, false);
	Pause();
	data(1).MergeTag(z, x);
	Pause();
	data(0).RemoveGroup(g);

	std::vector<Version> all;
	for (int i = 0; i < 3; i++) for (auto& version : data(i).VersionsSince({})) all.push_back(version);
	std::mt19937 random(20261225);
	for (int i = 0; i < 3; i++)
	{
		std::shuffle(all.begin(), all.end(), random);
		for (size_t start = 0; start < all.size(); start += 7)
		{
			data(i).Merge({ all.begin() + start, all.begin() + std::min(start + 7, all.size()) });
		}
	}
	for (int i = 0; i < 3; i++)
	{
		CHECK_EQ(DescribeTags(data(i)), "[H]y2@ x@H one:y2+x+;two:;");
		CHECK_EQ(Dump(data(i)), Dump(data(0)));
	}
}

TEST(Tag_fields_are_checked)
{
	Node node;
	auto deviceId = node.Data().GetDeviceId();
	auto decode = [&](RecordKind kind, const std::string& name, const std::string& value)
	{
		try
		{
			auto version = DecodeVersions(EncodeVersions({ { kind, NewUuid(), name, value, 1, deviceId } }).at(0)).at(0);
			return version.kind == kind && version.name == name && version.value == value ? std::string("ok") : "changed";
		}
		catch (const ProtocolError& e)
		{
			return std::string(e.what());
		}
	};
	auto uuid = NewUuid();
	auto upper = uuid;
	upper[0] = 'A';
	const std::string bad = "Received an invalid field.", tooLong = "Received a field that is too long.";
	const struct { RecordKind kind; std::string name; std::string value; std::string expected; } cases[] = {
		{ RecordKind::Entry, "tag:" + uuid, "1", "ok" },
		{ RecordKind::Entry, "tag:" + uuid, "", "ok" },
		{ RecordKind::Entry, "tag:" + uuid, "0", bad },
		{ RecordKind::Entry, "tag:" + uuid, "11", bad },
		{ RecordKind::Entry, "tag:" + upper, "1", bad },
		{ RecordKind::Entry, "tag:" + uuid.substr(1), "1", bad },
		{ RecordKind::Entry, "tag:", "1", bad },
		{ RecordKind::Entry, "tag:" + uuid + "x", "1", tooLong },
		{ RecordKind::Reference, "tag:" + uuid, "1", bad },
		{ RecordKind::Tag, "tag:" + uuid, "1", bad },
		{ RecordKind::Tag, "name", "名字", "ok" },
		{ RecordKind::Tag, "color", "0", "ok" },
		{ RecordKind::Tag, "color", "7", "ok" },
		{ RecordKind::Tag, "color", "8", bad },
		{ RecordKind::Tag, "color", "-1", bad },
		{ RecordKind::Tag, "color", "", bad },
		{ RecordKind::Tag, "color", "1x", bad },
		{ RecordKind::Tag, "group", "", "ok" },
		{ RecordKind::Tag, "group", uuid, "ok" },
		{ RecordKind::Tag, "group", "G", bad },
		{ RecordKind::Tag, "position", "-3", "ok" },
		{ RecordKind::Tag, "position", "1.5", bad },
		{ RecordKind::Tag, "position", "", bad },
		{ RecordKind::Tag, "position", "9223372036854775808", bad },
		{ RecordKind::Tag, "title", "x", bad },
		{ RecordKind::Tag, "", "", "ok" },
		{ RecordKind::Tag, "", "x", bad },
		{ RecordKind::Group, "name", "G", "ok" },
		{ RecordKind::Group, "position", "2", "ok" },
		{ RecordKind::Group, "position", "x", bad },
		{ RecordKind::Group, "color", "1", bad },
		{ RecordKind::Group, "group", "", bad },
		{ RecordKind::Group, "", "", "ok" },
	};
	for (auto& item : cases) CHECK_EQ(item.name + "=" + item.value + " " + decode(item.kind, item.name, item.value), item.name + "=" + item.value + " " + item.expected);
}

TEST(Merge_rejects_clock_ahead)
{
	Node a, b;
	AddEntry(a.Data(), "t");
	auto versions = a.Data().VersionsSince({});
	constexpr int64_t Hour = int64_t(3600 * 1000) << 16;
	for (auto& version : versions) version.hlc += version.name == "title" ? 25 * Hour : 23 * Hour;
	auto result = b.Data().Merge(versions);
	CHECK_EQ(result.rejected, 1u);
	CHECK_EQ(QueryInt(b.Data(), "SELECT count(*) FROM fields"), 3);
	CHECK_EQ(QueryInt(b.Data(), "SELECT count(*) FROM fields WHERE name = 'title'"), 0);
}

TEST(Save_keeps_changes_synced_during_edit)
{
	Node a, b;
	auto id = AddEntry(a.Data(), "t", "old.example.com");
	Send(a.Data(), b.Data());
	auto base = a.Data().List()[0];

	// a 的编辑窗口开着时，收到 b 的改动
	Edit(b.Data(), id, [](Entry& entry) { entry.password = "from b"; entry.references.push_back({ "", 0, "b.example.com" }); });
	Send(b.Data(), a.Data());
	auto edited = base;
	edited.title = "from a";
	edited.references[0].content = "a.example.com";
	a.Data().Save(edited, &base);
	CHECK_EQ(Describe(a.Data()), "from a/user/from b/a.example.com/b.example.com;");
	CHECK_EQ(edited.password, "from b");

	b.Data().Remove(id);
	Send(b.Data(), a.Data());
	auto before = Dump(a.Data());
	std::string error;
	try
	{
		a.Data().Save(edited, &base);
	}
	catch (const VaultError& e)
	{
		error = e.what();
	}
	CHECK_EQ(error, "This entry has been deleted on another device.");
	CHECK_EQ(Dump(a.Data()), before);
}

TEST(Value_size_limit)
{
	Node a, b;
	AddEntry(a.Data(), std::string(MaxValueSize, 'x'));
	auto messages = EncodeVersions(a.Data().VersionsSince({}));
	CHECK_EQ(messages.size(), 1u);
	b.Data().Merge(DecodeVersions(messages[0]));
	CHECK_EQ(b.Data().List()[0].title.size(), MaxValueSize);
	std::string error;
	try
	{
		AddEntry(a.Data(), std::string(MaxValueSize + 1, 'x'));
	}
	catch (const VaultError& e)
	{
		error = e.what();
	}
	CHECK_EQ(error, "The title is too long.");
}

/***********************************************************************
设备身份与传输
***********************************************************************/

TEST(Private_key_only_in_encrypted_database)
{
	Node node;
	CHECK_EQ(node.Sync().IsEnabled(), false);
	CHECK_EQ(node.Data().GetLocalSettings(Vault::Scope::Sync).size(), 0u);
	node.Enable();
	auto identity = node.GetIdentity();

	auto bytes = reinterpret_cast<const unsigned char*>(identity.key.data());
	auto key = d2i_AutoPrivateKey(nullptr, &bytes, identity.key.size());
	CHECK_EQ(EVP_PKEY_is_a(key, "ML-DSA-65"), 1);
	EVP_PKEY_free(key);

	// 重新解锁后仍是同一个身份
	node.session->Lock();
	node.session->Unlock(Password);
	CHECK_EQ(node.GetIdentity().certificate == identity.certificate, true);

	// 私钥的任何一段都不出现在数据目录里，原始字节和十六进制都查
	std::string content;
	for (auto& file : fs::directory_iterator(node.dir))
	{
		std::ifstream stream(file.path(), std::ios::binary);
		content += std::string(std::istreambuf_iterator<char>(stream), {});
	}
	CHECK_EQ(content.size() > identity.key.size(), true);
	auto contains = [](const std::string& text, const std::string& key)
	{
		for (size_t i = 0; i + 32 <= key.size(); i += 32)
		{
			auto part = key.substr(i, 32);
			if (text.find(part) != std::string::npos) return true;
			if (text.find(ToHex({ reinterpret_cast<const uint8_t*>(part.data()), part.size() })) != std::string::npos) return true;
		}
		return false;
	};
	CHECK_EQ(contains(content, identity.key), false);
	CHECK_EQ(contains(content + identity.key, identity.key), true);
}

namespace
{
	struct ClientOptions
	{
		const char* groups;
		int version;
		const Identity* identity;
	};

	// 不用产品代码的 TLS 客户端。成功时返回协商结果，被拒绝时返回对方的告警编号
	std::string Handshake(Node& server, const ClientOptions& options)
	{
		std::unique_ptr<SSL_CTX, decltype(&SSL_CTX_free)> context(SSL_CTX_new(TLS_client_method()), SSL_CTX_free);
		SSL_CTX_set_min_proto_version(context.get(), options.version);
		SSL_CTX_set_max_proto_version(context.get(), options.version);
		CHECK_EQ(SSL_CTX_set1_groups_list(context.get(), options.groups), 1);
		if (options.identity)
		{
			auto keyBytes = reinterpret_cast<const unsigned char*>(options.identity->key.data());
			auto certificateBytes = reinterpret_cast<const unsigned char*>(options.identity->certificate.data());
			auto key = d2i_AutoPrivateKey(nullptr, &keyBytes, options.identity->key.size());
			auto certificate = d2i_X509(nullptr, &certificateBytes, options.identity->certificate.size());
			CHECK_EQ(SSL_CTX_use_certificate(context.get(), certificate), 1);
			CHECK_EQ(SSL_CTX_use_PrivateKey(context.get(), key), 1);
			X509_free(certificate);
			EVP_PKEY_free(key);
		}
		auto fd = ConnectTo(server.port);
		CHECK_EQ(net::NonBlocking(fd), true);
		std::unique_ptr<SSL, decltype(&SSL_free)> ssl(SSL_new(context.get()), SSL_free);
		CHECK_EQ(SSL_set_fd(ssl.get(), static_cast<int>(fd)), 1);
		SSL_set_alpn_protos(ssl.get(), reinterpret_cast<const unsigned char*>("\x0egacpass-sync/1"), 15);
		SSL_set_connect_state(ssl.get());

		std::string result;
		auto finished = [&]
		{
			// 读到对方的 Hello 才算通过：TLS 1.3 客户端握手完成时服务端可能还没验证它的证书
			char buffer[16];
			ERR_clear_error();
			int count = SSL_read(ssl.get(), buffer, sizeof(buffer));
			int error = SSL_get_error(ssl.get(), count);
			if (count > 0) result = std::string(SSL_get_version(ssl.get())) + " " + SSL_get0_group_name(ssl.get());
			else if (error == SSL_ERROR_SSL) result = "alert " + std::to_string(ERR_GET_REASON(ERR_peek_error()) - SSL_AD_REASON_OFFSET);
			else if (error != SSL_ERROR_WANT_READ && error != SSL_ERROR_WANT_WRITE) result = "closed";
			return !result.empty();
		};
		PUMP_UNTIL(finished(), &server);
		net::Close(fd);
		return result;
	}
}

TEST(Transport_refuses_weak_or_unpaired_clients)
{
	Node server, paired;
	server.Enable();
	paired.Enable();
	PairNodes(server, paired);
	auto identity = paired.GetIdentity();
	paired.session->Lock();
	auto stranger = GenerateIdentity();

	// 除了要验证的那一项，其余条件都满足
	CHECK_EQ(Handshake(server, { "X25519MLKEM768", TLS1_3_VERSION, &identity }), "TLSv1.3 X25519MLKEM768");
	CHECK_EQ(Handshake(server, { "X25519:X25519MLKEM768", TLS1_3_VERSION, &identity }), "TLSv1.3 X25519MLKEM768");
	CHECK_EQ(Handshake(server, { "X25519", TLS1_3_VERSION, &identity }), "alert " + std::to_string(SSL_AD_HANDSHAKE_FAILURE));
	CHECK_EQ(Handshake(server, { "X25519", TLS1_2_VERSION, &identity }), "alert " + std::to_string(SSL_AD_PROTOCOL_VERSION));
	CHECK_EQ(Handshake(server, { "X25519MLKEM768", TLS1_3_VERSION, &stranger }), "alert " + std::to_string(SSL_AD_BAD_CERTIFICATE));
	CHECK_EQ(Handshake(server, { "X25519MLKEM768", TLS1_3_VERSION, nullptr }), "alert " + std::to_string(SSL_AD_CERTIFICATE_REQUIRED));

	// 移除后立即连不上
	server.Sync().RemoveDevice(server.Sync().GetDevices()[0].id);
	CHECK_EQ(Handshake(server, { "X25519MLKEM768", TLS1_3_VERSION, &identity }), "alert " + std::to_string(SSL_AD_BAD_CERTIFICATE));
}

TEST(Dialer_refuses_impostor)
{
	Node dialer, listener, impostor;
	for (auto node : { &dialer, &listener, &impostor }) node->Enable();
	PairNodes(listener, dialer);
	// 同一个地址换成了别的设备
	listener.session->Lock();
	impostor.Sync().SetPort(listener.port);
	impostor.session->PollSync();
	now += 10;
	PUMP_UNTIL(dialer.Status() == "Offline: The other device is not the paired one.;", &dialer, &impostor);
}

/***********************************************************************
配对
***********************************************************************/

TEST(Pairing_needs_both_confirmations)
{
	Node a, b;
	a.Enable();
	b.Enable();
	ShowCodes(a, b);
	CHECK_EQ(a.Sync().GetPairingCode(), b.Sync().GetPairingCode());
	CHECK_EQ(a.Sync().GetPairingCode().size(), 6u);
	PumpFor({ &a, &b });
	CHECK_EQ(a.Sync().GetDevices().size() + b.Sync().GetDevices().size(), 0u);

	// 只有一边确认
	a.Sync().ConfirmPairing();
	PumpFor({ &a, &b });
	CHECK_EQ(a.Sync().GetDevices().size() + b.Sync().GetDevices().size(), 0u);
	b.Sync().CancelPairing();
	PUMP_UNTIL(a.Sync().GetPairingStage() == Stage::Waiting, &a, &b);
	CHECK_EQ(a.Sync().GetPairingMessage(), "Pairing failed: Disconnected. Waiting for another attempt.");
	CHECK_EQ(a.Sync().GetDevices().size() + b.Sync().GetDevices().size(), 0u);
	CHECK_EQ(a.Data().GetLocalSettings(Vault::Scope::Sync).size(), 4u);	// enabled、port、key、certificate

	a.Sync().CancelPairing();
	PairNodes(a, b);
	CHECK_EQ(b.Sync().GetDevices()[0].address, LocalAddress(a.port));
	CHECK_EQ(b.Sync().GetDevices()[0].id, Fingerprint(a.GetIdentity().certificate));
}

TEST(Pairing_codes_differ_with_man_in_the_middle)
{
	Node a, b;
	a.Enable();
	b.Enable();
	b.Sync().WaitForPairing();

	// 中间人两边各建一段 TLS，原样转发所有配对消息
	Raw middle(GenerateIdentity());
	int port = FreePort();
	auto listener = socket(AF_INET, SOCK_STREAM, 0);
	sockaddr_in address{};
	address.sin_family = AF_INET;
	address.sin_port = htons(static_cast<uint16_t>(port));
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	CHECK_EQ(bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)), 0);
	CHECK_EQ(listen(listener, 1), 0);
	a.Sync().PairWith(LocalAddress(port));
	auto toA = Channel::Accept(middle.context, accept(listener, nullptr, nullptr));
	net::Close(listener);
	PUMP_UNTIL(toA->Open(), &a);
	middle.Connect(b, Purpose::Pair);
	auto relay = [&]
	{
		if (auto message = toA->Receive()) middle.channel->Send(message->type, message->body);
		if (auto message = middle.channel->Receive()) toA->Send(message->type, message->body);
		toA->Flush();
		middle.channel->Flush();
	};
	PUMP_UNTIL((relay(), a.Sync().GetPairingStage() == Stage::Comparing && b.Sync().GetPairingStage() == Stage::Comparing), &a, &b);
	CHECK_EQ(a.Sync().GetPairingCode().size(), 6u);
	CHECK_EQ(b.Sync().GetPairingCode().size(), 6u);
	CHECK_EQ(a.Sync().GetPairingCode() == b.Sync().GetPairingCode(), false);

	// 用户发现不一致，取消
	a.Sync().CancelPairing();
	b.Sync().CancelPairing();
	PumpFor({ &a, &b }, 50);
	CHECK_EQ(a.Sync().GetDevices().size() + b.Sync().GetDevices().size(), 0u);
}

TEST(Pairing_stops_after_three_failures)
{
	Node node;
	node.Enable();
	node.Sync().WaitForPairing();
	Raw attacker(GenerateIdentity());
	for (int i = 1; i <= 3; i++)
	{
		// 揭示的随机数与先前的承诺不符
		attacker.Connect(node, Purpose::Pair);
		attacker.channel->Send(MessageType::PairCommit, Sha256("gacpass-pair-commit" + std::string(32, 'a')));
		CHECK_EQ(static_cast<int>(attacker.Receive(node).type), static_cast<int>(MessageType::PairNonce));
		attacker.channel->Send(MessageType::PairReveal, std::string(32, 'b'));
		PUMP_UNTIL(attacker.IsClosed(), &node);
		CHECK_EQ(node.Sync().GetPairingCode(), "");
		CHECK_EQ(static_cast<int>(node.Sync().GetPairingStage()), static_cast<int>(i < 3 ? Stage::Waiting : Stage::Idle));
	}
	CHECK_EQ(node.Sync().GetPairingMessage(), "Pairing failed: The other device changed its random number.");
	std::string error;
	try
	{
		attacker.Connect(node, Purpose::Pair);
	}
	catch (const ConnectionError& e)
	{
		error = e.what();
	}
	CHECK_EQ(error, "The other device refused the connection.");
}

TEST(Pairing_time_limit)
{
	Node a, b;
	a.Enable();
	b.Enable();
	// 没有进入配对模式时拒绝
	b.Sync().PairWith(LocalAddress(a.port));
	PUMP_UNTIL(b.Sync().GetPairingStage() == Stage::Idle, &a, &b);
	CHECK_EQ(b.Sync().GetPairingMessage(), "Pairing failed: The other device refused the connection.");

	a.Sync().WaitForPairing();
	now += 60;
	// 失败一次不重新计时
	b.Sync().PairWith(LocalAddress(a.port));
	PUMP_UNTIL(a.Sync().GetPairingStage() == Stage::Comparing, &a, &b);
	b.Sync().CancelPairing();
	PUMP_UNTIL(a.Sync().GetPairingStage() == Stage::Waiting, &a, &b);
	b.Sync().PairWith(LocalAddress(a.port));
	PUMP_UNTIL(a.Sync().GetPairingStage() == Stage::Comparing && b.Sync().GetPairingStage() == Stage::Comparing, &a, &b);
	now += 59;
	PumpFor({ &a, &b }, 50);
	CHECK_EQ(static_cast<int>(a.Sync().GetPairingStage()), static_cast<int>(Stage::Comparing));
	now += 1;
	a.session->PollSync();
	CHECK_EQ(static_cast<int>(a.Sync().GetPairingStage()), static_cast<int>(Stage::Idle));
	CHECK_EQ(a.Sync().GetPairingMessage(), "Pairing timed out.");
	PUMP_UNTIL(b.Sync().GetPairingStage() == Stage::Idle, &a, &b);
	CHECK_EQ(a.Sync().GetDevices().size() + b.Sync().GetDevices().size(), 0u);
}

TEST(Pairing_refuses_copied_vault)
{
	Node a;
	a.session->Lock();
	Node b;
	b.session->Lock();
	for (auto name : { "vault.json", "gacpass.db" }) fs::copy_file(a.dir / name, b.dir / name, fs::copy_options::overwrite_existing);
	a.session->Unlock(Password);
	b.session->Unlock(Password);
	a.Enable();
	b.Enable();
	ShowCodes(a, b);
	a.Sync().ConfirmPairing();
	b.Sync().ConfirmPairing();
	PUMP_UNTIL(b.Sync().GetPairingStage() == Stage::Idle, &a, &b);
	CHECK_EQ(b.Sync().GetPairingMessage(), "Pairing failed: The other device uses a copy of this vault.");
	CHECK_EQ(a.Sync().GetDevices().size() + b.Sync().GetDevices().size(), 0u);
}

/***********************************************************************
同步
***********************************************************************/

TEST(Devices_sync_and_reconnect)
{
	Node a, b, c;
	for (auto node : { &a, &b, &c }) node->Enable();
	auto id = AddEntry(a.Data(), "标题🔑", "a.example.com");
	// a 只认识 b，c 也只认识 b
	PairNodes(b, a);
	PUMP_UNTIL(Describe(b.Data()) == "标题🔑/user/password/a.example.com;", &a, &b);
	b.Sync().WaitForPairing();
	c.Sync().PairWith(LocalAddress(b.port));
	PUMP_UNTIL(b.Sync().GetPairingStage() == Stage::Comparing && c.Sync().GetPairingStage() == Stage::Comparing, &a, &b, &c);
	b.Sync().ConfirmPairing();
	c.Sync().ConfirmPairing();
	PUMP_UNTIL(Dump(c.Data()) == Dump(a.Data()), &a, &b, &c);

	// 在线时双向实时同步，经 b 转发
	Edit(c.Data(), id, [](Entry& entry) { entry.username = "from c"; });
	Edit(a.Data(), id, [](Entry& entry) { entry.password = "from a"; });
	PUMP_UNTIL(Describe(a.Data()) == "标题🔑/from c/from a/a.example.com;" && Dump(a.Data()) == Dump(c.Data()), &a, &b, &c);

	// b 锁定期间 a 和 c 各自修改，b 解锁后自动重连并补齐
	b.session->Lock();
	PUMP_UNTIL(a.Status() == "Offline: Disconnected.;" && c.Status() == "Offline: Disconnected.;", &a, &c);
	Edit(a.Data(), id, [](Entry& entry) { entry.title = "离线改"; });
	AddEntry(c.Data(), "离线加");
	now += 10;
	PUMP_UNTIL(a.Status() == "Offline: Connection refused;", &a, &c);
	b.session->Unlock(Password);
	b.session->PollSync();
	now += 10;
	PUMP_UNTIL(Describe(a.Data()) == "离线加/user/password;离线改/from c/from a/a.example.com;" && Dump(a.Data()) == Dump(c.Data()) && Dump(a.Data()) == Dump(b.Data()), &a, &b, &c);
	CHECK_EQ(a.Status(), "Connected;");
	CHECK_EQ(b.Status(), "Connected;Connected;");

	// 空闲时靠心跳保持连接
	for (int i = 0; i < 10; i++)
	{
		now += 20;
		PumpFor({ &a, &b, &c }, 20);
	}
	CHECK_EQ(a.Status(), "Connected;");
}

TEST(Tags_sync_between_devices)
{
	Node a, b;
	a.Enable();
	b.Enable();
	PairNodes(b, a);
	// 一批超过一条消息能装的条数
	std::vector<std::string> ids;
	{
		Transaction transaction(VaultTestAccess::Db(a.Data()));
		for (int i = 0; i < 1100; i++) ids.push_back(AddEntry(a.Data(), "e" + std::to_string(i)));
		transaction.Commit();
	}
	auto tag = a.Data().AddTag("x", 0, a.Data().AddGroup("G"));
	a.Data().SetTagged(ids, tag, true);
	PUMP_UNTIL(Dump(a.Data()) == Dump(b.Data()), &a, &b);
	size_t tagged = 0;
	for (auto& [_, tags] : b.Data().ListEntryTags()) tagged += tags.contains(tag);
	CHECK_EQ(tagged, 1100u);
	b.Data().MergeTag(tag, b.Data().AddTag("y", 1, ""));
	PUMP_UNTIL(Dump(a.Data()) == Dump(b.Data()), &a, &b);
	CHECK_EQ(a.Data().ListTags().size(), 1u);
	CHECK_EQ(a.Data().ListTags()[0].name, "y");
	CHECK_EQ(a.Status() + b.Status(), "Connected;Connected;");
}

namespace
{
	// 版本 1 的一端，步骤与旧程序相同：连上后先准备问候，再读，最后才写；读到不兼容的问候立即断开
	struct VersionOnePeer
	{
		std::unique_ptr<Channel> channel;
		std::string hello;
		bool open = false;
		std::string status;

		void Step()
		{
			if (!channel || !channel->Open()) return;
			if (!open) channel->Send(MessageType::Hello, hello);
			open = true;
			try
			{
				if (auto message = channel->Receive())
				{
					status = message->type == MessageType::Hello && message->body.substr(0, 4) != hello.substr(0, 4) ? "incompatible" : "unexpected";
					channel.reset();
					return;
				}
				channel->Flush();
			}
			catch (const ConnectionError& e)
			{
				status = e.what();
				channel.reset();
			}
		}
	};
}

TEST(Version_one_is_incompatible_on_both_sides)
{
	const std::string Incompatible = "Offline: The other device runs an incompatible version of GacPass.;";
	// 旧版连过来，和连到旧版
	for (bool incoming : { true, false })
	{
		Node node, old;
		node.Enable();
		old.Enable();
		if (incoming) PairNodes(node, old);
		else PairNodes(old, node);
		auto id = AddEntry(node.Data(), "t");
		node.Data().SetTagged({ id }, node.Data().AddTag("x", 0, ""), true);
		PUMP_UNTIL(Dump(node.Data()) == Dump(old.Data()), &node, &old);
		Raw raw(old.GetIdentity());
		auto hello = EncodeHello({ old.Data().GetDeviceId(), {} });
		hello[3] = 1;
		old.session->Lock();
		PUMP_UNTIL(node.Status().starts_with("Offline"), &node);
		AddEntry(node.Data(), "not sent");
		auto before = Dump(node.Data());

		SocketHandle listener = InvalidSocket;
		if (!incoming)
		{
			listener = socket(AF_INET, SOCK_STREAM, 0);
			int on = 1;
			CHECK_EQ(setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&on), sizeof(on)), 0);
			sockaddr_in address{};
			address.sin_family = AF_INET;
			address.sin_port = htons(static_cast<uint16_t>(old.port));
			address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			CHECK_EQ(bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)), 0);
			CHECK_EQ(listen(listener, 1), 0);
		}
		int notified = 0;
		for (int i = 0; i < 10; i++)
		{
			VersionOnePeer peer{ nullptr, hello };
			now += 10;
			if (incoming)
			{
				sockaddr_in address{};
				address.sin_family = AF_INET;
				address.sin_port = htons(static_cast<uint16_t>(node.port));
				address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
				peer.channel = Channel::Connect(raw.context, reinterpret_cast<sockaddr*>(&address), sizeof(address), Purpose::Sync, "");
			}
			else
			{
				node.session->PollSync();
				peer.channel = Channel::Accept(raw.context, accept(listener, nullptr, nullptr));
			}
			PUMP_UNTIL((peer.Step(), !peer.status.empty()), &node);
			PumpFor({ &node }, 5);
			CHECK_EQ(peer.status, "incompatible");
			CHECK_EQ(node.Status(), Incompatible);
			// 之后反复连接时状态不再变化，界面不会闪
			if (i == 0) node.session->SyncChanged.Add([&] { notified++; });
		}
		CHECK_EQ(notified, 0);
		CHECK_EQ(Dump(node.Data()) == before, true);
		if (listener != InvalidSocket) net::Close(listener);
	}
}

TEST(Silent_connection_is_dropped)
{
	Node server, peer;
	server.Enable();
	peer.Enable();
	PairNodes(server, peer);
	Raw client(peer.GetIdentity());
	auto deviceId = peer.Data().GetDeviceId();
	peer.session->Lock();
	PUMP_UNTIL(server.Status() == "Offline: Disconnected.;" || server.Status() == "Offline;", &server);

	client.Connect(server, Purpose::Sync);
	client.channel->Send(MessageType::Hello, EncodeHello({ deviceId, {} }));
	client.channel->Flush();
	PUMP_UNTIL(server.Status() == "Connected;", &server);
	now += 59;
	PumpFor({ &server }, 20);
	CHECK_EQ(server.Status(), "Connected;");
	now += 1;
	PumpFor({ &server }, 20);
	CHECK_EQ(server.Status(), "Offline: The other device did not respond.;");
}

TEST(Clock_ahead_is_reported)
{
	Node a, b;
	a.Enable();
	b.Enable();
	PairNodes(a, b);
	PUMP_UNTIL(a.Status() == "Connected;" && b.Status() == "Connected;", &a, &b);
	// 模拟 b 的时钟快了 25 小时
	auto hlc = (std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count() + 25 * 3600 * 1000) << 16;
	VaultTestAccess::Db(b.Data()).Execute(("UPDATE meta SET value = '" + std::to_string(hlc) + "' WHERE name = 'hlc'").c_str());
	AddEntry(b.Data(), "future");
	PUMP_UNTIL(a.Status() == "Connected. Rejected changes dated more than 24 hours ahead. Check the clocks of your devices.;", &a, &b);
	CHECK_EQ(Describe(a.Data()), "");
	CHECK_EQ(a.Sync().GetSummary().ends_with(": Rejected changes dated more than 24 hours ahead. Check the clocks of your devices."), true);
	// 反方向不受影响
	AddEntry(a.Data(), "normal");
	PUMP_UNTIL(Describe(b.Data()) == "future/user/password;normal/user/password;", &a, &b);
}

TEST(Malformed_messages_only_disconnect)
{
	Node server, peer;
	server.Enable();
	peer.Enable();
	auto entryId = AddEntry(server.Data(), "t");
	PairNodes(server, peer);
	PUMP_UNTIL(Dump(peer.Data()) == Dump(server.Data()), &server, &peer);
	Raw client(peer.GetIdentity());
	auto deviceId = peer.Data().GetDeviceId();
	peer.session->Lock();
	auto before = Dump(server.Data());

	Version good{ RecordKind::Entry, NewUuid(), "title", "x", int64_t(1) << 40, deviceId };
	auto encode = [&](const std::function<void(Version&)>& change)
	{
		auto bad = good;
		change(bad);
		// 前面带一条合法的，确认整条消息都不生效
		return EncodeVersions({ good, bad }).at(0);
	};
	auto number = [](uint32_t value) { return std::string{ char(value >> 24), char(value >> 16), char(value >> 8), char(value) }; };
	auto hello = EncodeHello({ deviceId, {} });
	auto valid = EncodeVersions({ good }).at(0);
	std::string manyDevices = hello.substr(0, hello.size() - 4) + number(MaxKnownDevices + 1);

	struct Case
	{
		bool greet;
		MessageType type;
		std::string body;
		std::string reason;
	};
	const Case cases[] = {
		{ false, MessageType::Versions, valid, "Received an unexpected message." },
		{ false, MessageType::Hello, number(1) + hello.substr(4), "The other device runs an incompatible version of GacPass." },
		{ false, MessageType::Hello, manyDevices, "Received too many items." },
		{ true, MessageType::Hello, hello, "Received an unexpected message." },
		{ true, MessageType::PairCommit, std::string(32, 'x'), "Received an unexpected message." },
		{ true, static_cast<MessageType>(200), "", "Received an unexpected message." },
		{ true, MessageType::Versions, "", "Received an incomplete message." },
		{ true, MessageType::Versions, valid.substr(0, valid.size() - 1), "Received an incomplete message." },
		{ true, MessageType::Versions, valid + "x", "Received unexpected data." },
		{ true, MessageType::Versions, number(MaxVersionsPerMessage + 1) + valid.substr(4), "Received too many items." },
		{ true, MessageType::Versions, number(0xFFFFFFFF) + valid.substr(4), "Received too many items." },
		{ true, MessageType::Versions, encode([](Version& v) { v.kind = static_cast<RecordKind>(5); }), "Received an unknown kind of record." },
		{ true, MessageType::Versions, encode([](Version& v) { v.recordId = "../../etc"; }), "Received an invalid id." },
		{ true, MessageType::Versions, encode([](Version& v) { v.deviceId[0] = 'X'; }), "Received an invalid id." },
		{ true, MessageType::Versions, encode([](Version& v) { v.name = "unknown"; }), "Received an invalid field." },
		{ true, MessageType::Versions, encode([](Version& v) { v.kind = RecordKind::Reference; v.name = "type"; v.value = "1x"; }), "Received an invalid field." },
		{ true, MessageType::Versions, encode([](Version& v) { v.hlc = -1; }), "Received an invalid time." },
		{ true, MessageType::Versions, encode([](Version& v) { v.value = std::string(MaxValueSize + 1, 'x'); }), "Received a field that is too long." },
		{ true, MessageType::Versions, encode([&](Version& v) { v.kind = RecordKind::Reference; v.recordId = entryId; v.name = "content"; }), "A received record conflicts with a local one." },
		{ true, MessageType::Versions, std::string(MaxSyncMessageSize + 1, 'x'), "Received a message that is too long." },
	};
	for (auto& item : cases)
	{
		client.Connect(server, Purpose::Sync);
		if (item.greet) client.channel->Send(MessageType::Hello, hello);
		client.channel->Send(item.type, item.body);
		PUMP_UNTIL(client.IsClosed(), &server);
		CHECK_EQ(server.Status(), "Offline: " + item.reason + ";");
		CHECK_EQ(Dump(server.Data()) == before, true);
	}

	// 不是 TLS 的数据
	auto fd = ConnectTo(server.port);
	CHECK_EQ(send(fd, "GET / HTTP/1.1\r\n\r\n", 18, 0), 18);
	PumpFor({ &server }, 50);
	net::Close(fd);

	// 正常设备仍能同步
	AddEntry(server.Data(), "after");
	peer.session->Unlock(Password);
	now += 10;
	PUMP_UNTIL(Describe(peer.Data()) == "after/user/password;t/user/password;", &server, &peer);
}

TEST(Lock_disconnects_and_stops_listening)
{
	Node a, b;
	// 默认关闭，不监听
	CHECK_EQ(a.Sync().IsEnabled(), false);
	a.Sync().SetPort(a.port);
	a.session->PollSync();
	CHECK_EQ(IsListening(a.port), false);

	a.Enable();
	b.Enable();
	CHECK_EQ(IsListening(a.port), true);
	PairNodes(a, b);
	PUMP_UNTIL(a.Status() == "Connected;" && b.Status() == "Connected;", &a, &b);
	a.session->Lock();
	CHECK_EQ(IsListening(a.port), false);
	PUMP_UNTIL(b.Status() == "Offline: Disconnected.;", &b);

	// 重新解锁后恢复监听，关闭同步后停止
	a.session->Unlock(Password);
	a.session->PollSync();
	CHECK_EQ(IsListening(a.port), true);
	a.Sync().SetEnabled(false);
	CHECK_EQ(IsListening(a.port), false);
}

TEST(Port_in_use_is_reported)
{
	Node a, b;
	a.Enable();
	b.port = a.port;
	b.Enable();
	CHECK_EQ(b.Sync().GetSummary(), "Sync error: cannot listen on port " + std::to_string(a.port) + " (Address already in use).");
	// 端口空出来后自动恢复
	a.Sync().SetEnabled(false);
	now += 10;
	b.session->PollSync();
	CHECK_EQ(b.Sync().GetSummary(), "Sync: 0 of 0 devices connected");
	CHECK_EQ(IsListening(b.port), true);
}

/***********************************************************************
界面
***********************************************************************/

TEST(Device_clock_warnings)
{
	TempDir dir;
	SyncDevice first({ "a", "A", "", true, "", true });
	SyncDevice second({ "b", "B", "", false, "", true });
	CHECK_EQ(first.IsConnected(), true);
	CHECK_EQ(second.IsConnected(), false);
	CHECK_EQ(first.HasClockWarning(), true);
	CHECK_EQ(second.HasClockWarning(), true);
	auto check = [&](i18n::Language language, const char* online, const char* offline, const char* warning)
	{
		CHECK_EQ(i18n::SaveLanguage(dir, language), true);
		CHECK_EQ(ToUtf8(first.StatusText()), std::string(online) + " · " + warning);
		CHECK_EQ(ToUtf8(second.StatusText()), std::string(offline) + " · " + warning);
	};
	check(i18n::Language::Chinese, "在线", "离线", "有些改动的时间超前 24 小时以上，没有接收。检查两台设备的时钟。");
	check(i18n::Language::English, "Connected", "Offline", "Changes dated more than 24 hours ahead were rejected. Check both devices’ clocks.");
	check(i18n::Language::Japanese, "オンライン", "オフライン", "24 時間以上先の変更は受信しませんでした。両方の端末の時計を確認してください。");
	check(i18n::Language::French, "En ligne", "Hors ligne", "Les modifications datées de plus de 24 h dans le futur ont été refusées. Vérifiez l’heure des deux appareils.");
	check(i18n::Language::German, "Online", "Offline", "Änderungen mit mehr als 24 Stunden Zeitvorlauf wurden abgelehnt. Prüfen Sie die Uhrzeit beider Geräte.");
	check(i18n::Language::Spanish, "En línea", "Sin conexión", "Se rechazaron cambios con más de 24 horas de adelanto. Compruebe el reloj de ambos dispositivos.");
	check(i18n::Language::Arabic, "متصل", "غير متصل", "لم تُقبل بعض التعديلات لأن توقيتها متقدّم بأكثر من 24 ساعة. تحقّق من ساعة كلا الجهازين.");
	second.Update({ "b", "B", "", true, "", false });
	CHECK_EQ(second.HasClockWarning(), false);
	CHECK_EQ(ToUtf8(second.StatusText()), "متصل");
}

TEST(Sync_view_model)
{
	TempDir languageDir;
	auto localized = [&](auto get, const char* zh, const char* en, const char* ja, const char* fr, const char* de, const char* es, const char* ar)
	{
		const char* expected[] = { "", zh, en, ja, fr, de, es, ar };
		for (auto& locale : i18n::locales)
		{
			if (locale.language == i18n::Language::System) continue;
			CHECK_EQ(i18n::SaveLanguage(languageDir, locale.language), true);
			CHECK_EQ(ToUtf8(get()), expected[static_cast<size_t>(locale.language)]);
		}
	};
	Node a, b;
	auto main = Ptr(new ViewModel(a.session));
	auto codeBook = main->GetCodeBookViewModel();
	a.session->Lock();
	a.session->Unlock(Password);
	CHECK_EQ(ToUtf8(codeBook->GetSyncStatus()), "Sync is off");
	auto sync = codeBook->CreateSyncViewModel();
	CHECK_EQ(ToUtf8(sync->GetPort()), "21847");
	CHECK_EQ(sync->GetEnabled(), false);
	sync->WaitForPairing();
	CHECK_EQ(ToUtf8(sync->GetMessage()), "Please enable sync first.");
	auto pairing = [&] { return sync->PairingText(); };
	localized(pairing, "先打开同步。", "Turn on sync first.", "先に同期をオンにしてください。",
		"Activez d’abord la synchronisation.", "Aktivieren Sie zuerst die Synchronisierung.", "Active primero la sincronización.",
		"فعّل المزامنة أولًا.");
	sync->SetPort(L"80");
	sync->SavePort();
	CHECK_EQ(ToUtf8(sync->GetMessage()), "The port should be between 1024 and 65535.");
	CHECK_EQ(ToUtf8(sync->ActionError()), "The port should be between 1024 and 65535.");
	sync->SetPort(itow(a.port));
	sync->SavePort();
	CHECK_EQ(ToUtf8(sync->ActionError()), "");
	sync->SetEnabled(true);
	CHECK_EQ(a.Sync().IsEnabled(), true);
	sync->SetPeerAddress(L"example.com:1");
	sync->PairWithPeer();
	CHECK_EQ(ToUtf8(sync->GetMessage()), "The address should look like 192.0.2.1:21847.");

	b.Enable();
	b.Sync().WaitForPairing();
	sync->SetPeerAddress(FromUtf8(LocalAddress(b.port)));
	sync->PairWithPeer();
	CHECK_EQ(sync->GetPairing(), true);
	CHECK_EQ(sync->GetCanConfirm(), false);
	PUMP_UNTIL(sync->GetCanConfirm() && b.Sync().GetPairingStage() == Stage::Comparing, &a, &b);
	CHECK_EQ(ToUtf8(sync->GetPairingCode()), b.Sync().GetPairingCode());
	localized(pairing, "两台电脑上的数字一样吗？", "Do the codes on both computers match?",
		"両方のパソコンの数字は一致していますか？", "Les codes des deux ordinateurs sont-ils identiques ?",
		"Stimmen die Codes auf beiden Computern überein?", "¿Coinciden los códigos de ambos equipos?",
		"هل الأرقام متطابقة على الحاسوبين؟");
	CHECK_EQ(ToUtf8(sync->GetPairingCode()), b.Sync().GetPairingCode());
	CHECK_EQ(sync->GetPairingCode().Length(), 6);
	CHECK_EQ(sync->HasPaired(), false);
	sync->ConfirmPairing();
	localized(pairing, "等另一台设备确认。", "Waiting for confirmation on the other device.",
		"相手の端末での確認を待っています。", "En attente de confirmation sur l’autre appareil.",
		"Warten auf Bestätigung am anderen Gerät.", "Esperando confirmación en el otro dispositivo.",
		"في انتظار التأكيد على الجهاز الآخر.");
	b.Sync().ConfirmPairing();
	PUMP_UNTIL(sync->GetDevices()->GetCount() == 1 && ToUtf8(codeBook->GetSyncStatus()) == "Sync: 1 of 1 devices connected", &a, &b);
	CHECK_EQ(sync->GetPairing(), false);
	auto device = GetLazyList<Ptr<gacpass::ISyncDevice>>(sync->GetDevices()).First();
	CHECK_EQ(ToUtf8(device->GetAddress()), LocalAddress(b.port));
	CHECK_EQ(ToUtf8(device->GetStatus()), "Connected");
	CHECK_EQ(sync->HasPaired(), true);
	localized(pairing, "配对完成，正在同步", "Paired. Syncing…", "ペア設定が完了しました。同期中です",
		"Association réussie. Synchronisation…", "Gekoppelt. Synchronisierung läuft…", "Vinculación completa. Sincronizando…",
		"تم الإقران. جارٍ إجراء المزامنة…");
	CHECK_EQ(device->IsConnected(), true);
	localized([&] { return device->StatusText(); }, "在线", "Connected", "オンライン", "En ligne", "Online", "En línea", "متصل");

	// 收到的改动直接出现在列表里
	auto titles = [&]
	{
		std::string result;
		for (auto code : GetLazyList<Ptr<gacpass::ICode>>(codeBook->GetCodes())) result += ToUtf8(code->GetTitle()) + ",";
		return result;
	};
	auto id = AddEntry(b.Data(), "b");
	auto other = AddEntry(b.Data(), "c");
	PUMP_UNTIL(titles() == "b,c,", &a, &b);
	auto selected = GetLazyList<Ptr<gacpass::ICode>>(codeBook->GetCodes()).First();
	auto edit = codeBook->CreateEditCodeViewModel();
	edit->GetCode()->Update(selected);
	Edit(b.Data(), id, [](Entry& entry) { entry.password = "changed"; });
	PUMP_UNTIL(selected->GetPassword() == L"changed", &a, &b);

	// 编辑窗口里的旧密码不会盖掉收到的新密码
	edit->GetCode()->SetTitle(L"b2");
	codeBook->UpdateCode(edit->GetCode());
	PUMP_UNTIL(Describe(b.Data()) == "b2/user/changed;c/user/password;", &a, &b);
	// 改名后换位置、新增、删除
	Edit(b.Data(), id, [](Entry& entry) { entry.title = "z"; });
	AddEntry(b.Data(), "a");
	b.Data().Remove(other);
	PUMP_UNTIL(titles() == "a,z,", &a, &b);

	sync->SetSelectedDevice(device);
	sync->RemoveDevice();
	CHECK_EQ(sync->HasPaired(), false);
	CHECK_EQ(sync->GetDevices()->GetCount(), 0);
	CHECK_EQ(ToUtf8(sync->GetMessage()), "Sync: 0 of 0 devices connected");
	PUMP_UNTIL(b.Status() == "Offline: Disconnected.;", &a, &b);

	bool closing = false;
	sync->Closing.Add([&] { closing = true; });
	codeBook->Lock();
	CHECK_EQ(closing, true);
	CHECK_EQ(ToUtf8(codeBook->GetSyncStatus()), "");
}

TEST(Remove_undone_while_syncing)
{
	Node a, b;
	auto main = Ptr(new ViewModel(a.session));
	auto codeBook = main->GetCodeBookViewModel();
	a.Enable();
	b.Enable();
	PairNodes(b, a);
	auto id = AddEntry(a.Data(), "a", "a.example.com");
	Edit(a.Data(), id, [](Entry& entry) { entry.password = "second"; });
	PUMP_UNTIL(Describe(b.Data()) == "a/user/second/a.example.com;" && Dump(a.Data()) == Dump(b.Data()), &a, &b);
	a.session->DataChanged();
	auto find = [&] { return GetLazyList<Ptr<gacpass::ICode>>(codeBook->GetCodes()).First(); };

	// 撤销前对方看不到删除，期间收到的改动也不丢
	auto before = Dump(a.Data());
	codeBook->RemoveCode(find());
	CHECK_EQ(codeBook->GetCodes()->GetCount(), 0);
	PumpFor({ &a, &b }, 300);
	CHECK_EQ(Dump(b.Data()) == before, true);
	Edit(b.Data(), id, [](Entry& entry) { entry.username = "from b"; });
	PUMP_UNTIL(Describe(a.Data()) == "a/from b/second/a.example.com;", &a, &b);
	CHECK_EQ(codeBook->GetCodes()->GetCount(), 0);
	codeBook->UndoRemove();
	CHECK_EQ(ToUtf8(find()->GetUsername()), "from b");
	now += 100;
	main->CheckTime();
	PumpFor({ &a, &b }, 300);
	CHECK_EQ(Describe(b.Data()), "a/from b/second/a.example.com;");
	CHECK_EQ(Dump(a.Data()) == Dump(b.Data()), true);

	// 不撤销，过了 6 秒两边都删除
	codeBook->RemoveCode(find());
	now += 7;
	main->CheckTime();
	PUMP_UNTIL(Describe(b.Data()) == "" && Dump(a.Data()) == Dump(b.Data()), &a, &b);
}

// GacUI 要求程序提供这个入口，测试不启动界面
void GuiMain()
{
}

int main(int argc, char** argv)
{
	net::Initialize();
	return RunTest(argc, argv);
}

TEST(Device_pairing_switch_lifetime)
{
	Node a, b;
	a.Sync().SetPort(a.port);
	auto model = Ptr(new SyncViewModel(a.session));
	model->BeginDevicePairing(true);
	a.session->PollSync();
	CHECK_EQ(IsListening(a.port), true);
	CHECK_EQ(a.Data().GetLocalSettings(Vault::Scope::Sync).contains("enabled"), false);
	model->CancelPairing();
	CHECK_EQ(IsListening(a.port), false);
	CHECK_EQ(model->GetEnabled(), false);

	model->SetPeerAddress(L"bad");
	model->BeginDevicePairing(false);
	CHECK_EQ(ToUtf8(model->ActionError()), "The address should look like 192.0.2.1:21847.");
	CHECK_EQ(model->GetEnabled(), false);
	model->SetPeerAddress(FromUtf8(LocalAddress(b.port)));
	model->BeginDevicePairing(false);
	PUMP_UNTIL(!model->GetPairing(), &a);
	CHECK_EQ(IsListening(a.port), false);
	CHECK_EQ(model->GetEnabled(), false);
	model->BeginDevicePairing(true);
	a.session->PollSync();
	now += 120;
	a.session->PollSync();
	CHECK_EQ(IsListening(a.port), false);
	CHECK_EQ(ToUtf8(model->GetMessage()), "Pairing timed out.");

	model->BeginDevicePairing(true);
	a.session->PollSync();
	a.session->Lock();
	CHECK_EQ(IsListening(a.port), false);
	a.session->Unlock(Password);
	CHECK_EQ(model->GetEnabled(), false);

	b.Enable();
	b.Sync().WaitForPairing();
	model->BeginDevicePairing(false);
	PUMP_UNTIL(model->GetCanConfirm() && b.Sync().GetPairingStage() == Stage::Comparing, &a, &b);
	CHECK_EQ(ToUtf8(model->GetPairingCode()), b.Sync().GetPairingCode());
	model->ConfirmPairing();
	b.Sync().ConfirmPairing();
	PUMP_UNTIL(model->HasPaired() && b.Sync().GetDevices().size() == 1, &a, &b);
	CHECK_EQ(IsListening(a.port), true);
	CHECK_EQ(a.Data().GetLocalSettings(Vault::Scope::Sync).at("enabled"), "1");
	model->BeginDevicePairing(true);
	model->CancelPairing();
	CHECK_EQ(IsListening(a.port), true);
}
