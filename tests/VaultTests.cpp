#include "Test.h"
#include "PasswordGenerator.h"
#include "Platform.h"
#include "Totp.h"
#include "TwoFactor.h"
#include "ClipboardImage.h"
#include "Utf8.h"
#include "vault/LegacyImport.h"
#include <algorithm>
#include <atomic>
#include <cstring>
#include <fstream>
#include <mutex>
#include <set>
#ifdef _WIN32
#include "WindowsTesting.h"
#else
#include <sys/stat.h>
#endif
#include <thread>

namespace fs = std::filesystem;
using ErrorCode = VaultError::Code;

namespace
{
	const std::string Password = "Test-Master-1";

	std::string ReadFile(const fs::path& path)
	{
		std::ifstream file(path, std::ios::binary);
		if (!file) throw std::runtime_error("cannot read " + path.string());
		return { std::istreambuf_iterator<char>(file), {} };
	}

	void WriteFile(const fs::path& path, const std::string& content)
	{
		std::ofstream file(path, std::ios::binary);
		file << content;
		if (!file.flush()) throw std::runtime_error("cannot write " + path.string());
	}

	// 返回错误码的数值，没有出错返回 -1
	int ErrorOf(const std::function<void()>& action)
	{
		try
		{
			action();
			return -1;
		}
		catch (const VaultError& error)
		{
			return static_cast<int>(error.GetCode());
		}
	}
#define CHECK_ERROR_CODE(ACTION, CODE) CHECK_EQ(ErrorOf([&] { ACTION; }), static_cast<int>(CODE))

	Entry SampleEntry()
	{
		return { "", "标题 日本語 🔑", "ユーザー名😀", "пароль-密码-🗝️", "JBSWY3DPEHPK3PXP", { { "", 0, "例え.テスト" }, { "", 2, "db.example.com" } } };
	}

	// 解密后直接查表
	int64_t QueryInt(Vault& vault, const char* sql);
}

// Vault 不对外提供 SQL 接口，测试用这个友元入口查表
struct VaultTestAccess
{
	static Database& Db(Vault& vault) { return vault.db; }
};

namespace
{
	int64_t QueryInt(Vault& vault, const char* sql)
	{
		auto query = VaultTestAccess::Db(vault).Prepare(sql);
		if (!query.Step()) throw std::runtime_error("no row");
		return query.Int(0);
	}

	std::string QueryText(Vault& vault, const char* sql)
	{
		auto query = VaultTestAccess::Db(vault).Prepare(sql);
		if (!query.Step()) throw std::runtime_error("no row");
		return query.Text(0);
	}
}

/***********************************************************************
编码
***********************************************************************/

TEST(Unicode_survives_reopen)
{
	TempDir temp;
	// 路径本身也含非 ASCII 字符
	auto dir = temp / "保険庫 中文-🔐";
	fs::create_directory(dir);
	{
		auto vault = Vault::Create(dir, Password);
		auto entry = SampleEntry();
		entry.title = ToUtf8(L"标题 日本語 🔑\t\n");
		vault->Save(entry);
	}
	auto entries = Vault::Unlock(dir, Password)->List();
	CHECK_EQ(entries.size(), 1u);
	CHECK_EQ(entries[0].title, "标题 日本語 🔑\t\n");
	CHECK_EQ(FromUtf8(entries[0].title) == vl::WString(L"标题 日本語 🔑\t\n"), true);
	CHECK_EQ(entries[0].username, "ユーザー名😀");
	CHECK_EQ(entries[0].password, "пароль-密码-🗝️");
	CHECK_EQ(entries[0].references.size(), 2u);
	CHECK_EQ(entries[0].references[0].content, "例え.テスト");
	CHECK_EQ(entries[0].references[1].content, "db.example.com");
	CHECK_EQ(entries[0].references[1].type, 2);
}

TEST(Utf8_conversion_bytes)
{
	CHECK_EQ(ToUtf8(L"a中é🔑𠮷"), "a\xE4\xB8\xAD\xC3\xA9\xF0\x9F\x94\x91\xF0\xA0\xAE\xB7");
#ifdef _WIN32
	CHECK_EQ(FromUtf8("\xF0\x9F\x94\x91").Length(), 2);
	CHECK_EQ(static_cast<int>(FromUtf8("\xF0\x9F\x94\x91")[0]), 0xD83D);
	CHECK_EQ(static_cast<int>(FromUtf8("\xF0\x9F\x94\x91")[1]), 0xDD11);
#else
	CHECK_EQ(FromUtf8("\xF0\x9F\x94\x91").Length(), 1);
	CHECK_EQ(static_cast<uint32_t>(FromUtf8("\xF0\x9F\x94\x91")[0]), 0x1F511u);
#endif
	// 单独的代理项不能写成非法 UTF-8
	CHECK_EQ(ToUtf8(vl::WString::FromChar(static_cast<wchar_t>(0xD83D))), "\xEF\xBF\xBD");
}

TEST(Utf8_invalid_sequences)
{
	const std::pair<const char*, const wchar_t*> cases[] = {
		{ "\xE4" "AB", L"\xFFFD" L"AB" },								// 后续字节不对，不吞掉后面的字符
		{ "\xE4\xB8" "A", L"\xFFFD\xFFFD" L"A" },						// 截断
		{ "\xF0\x9F\x94", L"\xFFFD\xFFFD\xFFFD" },
		{ "\x80" "a\xBF", L"\xFFFD" L"a\xFFFD" },						// 孤立的后续字节
		{ "\xC0\x80\xC1\xBF", L"\xFFFD\xFFFD\xFFFD\xFFFD" },			// 过长编码
		{ "\xE0\x9F\xBF", L"\xFFFD\xFFFD\xFFFD" },
		{ "\xF0\x8F\xBF\xBF", L"\xFFFD\xFFFD\xFFFD\xFFFD" },
		{ "\xED\xA0\x80\xED\xBF\xBF", L"\xFFFD\xFFFD\xFFFD\xFFFD\xFFFD\xFFFD" },	// 代理区
		{ "\xF4\x90\x80\x80", L"\xFFFD\xFFFD\xFFFD\xFFFD" },			// 超出 U+10FFFF
		{ "\xF8\xFF\xFE", L"\xFFFD\xFFFD\xFFFD" },
		// 各长度的边界值是合法的
		{ "\x7F\xC2\x80\xDF\xBF\xE0\xA0\x80\xED\x9F\xBF\xEE\x80\x80\xEF\xBF\xBF\xF0\x90\x80\x80\xF4\x8F\xBF\xBF",
			L"\x7F\x80\x7FF\x800\xD7FF\xE000\xFFFF\U00010000\U0010FFFF" },
	};
	for (auto& [bytes, expected] : cases)
	{
		CHECK_EQ(FromUtf8(bytes) == vl::WString(expected), true);
	}
}

TEST(Data_dir_from_environment)
{
	TempDir temp;
#ifdef _WIN32
	auto dir = temp / "数据 目录";
	CHECK_EQ(_wputenv_s(L"GACPASS_HOME", dir.c_str()), 0);
	CHECK_EQ(PrepareDataDir(), dir);
	CheckPrivateAcl(dir);
	InstanceLock first(dir);
	CHECK_EQ(first.Acquired(), true);
	CHECK_EQ(InstanceLock(dir).Acquired(), false);
	CheckPrivateAcl(dir / "lock");
	Vault::Create(dir, Password);
	Vault::ChangePassword(dir, Password, "New-Master-3");
	CheckPrivateAcl(dir / "vault.json");
	CheckPrivateAcl(dir / "gacpass.db");
	CHECK_EQ(fs::exists(dir / "vault.json.new"), false);
	CHECK_EQ(_wputenv_s(L"LOCALAPPDATA", (temp / "local").c_str()), 0);
	CHECK_EQ(_wputenv_s(L"GACPASS_HOME", L""), 0);
	CHECK_EQ(PrepareDataDir(), temp / "local/GacPass");
#else
	setenv("GACPASS_HOME", (temp / "数据").c_str(), 1);
	CHECK_EQ(PrepareDataDir().string(), (temp / "数据").string());
	struct stat info;
	CHECK_EQ(stat((temp / "数据").c_str(), &info), 0);
	CHECK_EQ(info.st_mode & 0777, 0700u);

	InstanceLock first(temp / "数据");
	CHECK_EQ(first.Acquired(), true);
	CHECK_EQ(InstanceLock(temp / "数据").Acquired(), false);

	unsetenv("GACPASS_HOME");
	setenv("HOME", (temp / "home").c_str(), 1);
#ifdef __APPLE__
	CHECK_EQ(PrepareDataDir().string(), (temp / "home/Library/Application Support/GacPass").string());
#else
	setenv("XDG_DATA_HOME", (temp / "xdg").c_str(), 1);
	CHECK_EQ(PrepareDataDir().string(), (temp / "xdg/GacPass").string());
	unsetenv("XDG_DATA_HOME");
	CHECK_EQ(PrepareDataDir().string(), (temp / "home/.local/share/GacPass").string());
#endif
#endif
}

#ifdef _WIN32
TEST(Lock_released_after_process_termination)
{
	TempDir temp;
	auto dir = temp / "锁 目录";
	CHECK_EQ(_wputenv_s(L"GACPASS_HOME", dir.c_str()), 0);
	PrepareDataDir();
	auto name = L"GacPassTest-" + std::to_wstring(GetCurrentProcessId());
	std::unique_ptr<void, decltype(&CloseHandle)> ready(CreateEventW(nullptr, TRUE, FALSE, name.c_str()), CloseHandle);
	CHECK_EQ(ready != nullptr, true);
	wchar_t exe[MAX_PATH];
	CHECK_EQ(GetModuleFileNameW(nullptr, exe, MAX_PATH) > 0, true);
	std::wstring command = L"\"" + std::wstring(exe) + L"\" hold-lock " + name;
	STARTUPINFOW startup{ sizeof(startup) };
	PROCESS_INFORMATION child{};
	CHECK_EQ(CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &child), TRUE);
	CloseHandle(child.hThread);
	std::unique_ptr<void, decltype(&CloseHandle)> process(child.hProcess, CloseHandle);
	DWORD result = WaitForSingleObject(ready.get(), 10000);
	bool refused = !InstanceLock(dir).Acquired();
	CHECK_EQ(TerminateProcess(process.get(), 42), TRUE);
	CHECK_EQ(WaitForSingleObject(process.get(), 10000), WAIT_OBJECT_0);
	CHECK_EQ(result, WAIT_OBJECT_0);
	CHECK_EQ(refused, true);
	CHECK_EQ(InstanceLock(dir).Acquired(), true);
}
#endif

/***********************************************************************
保险库
***********************************************************************/

TEST(Wrong_password_rejected)
{
	TempDir dir;
	CHECK_ERROR_CODE(Vault::Unlock(dir, Password), ErrorCode::NotFound);
	Vault::Create(dir, Password);
	CHECK_ERROR_CODE(Vault::Unlock(dir, "Test-Master-2"), ErrorCode::WrongPassword);
	CHECK_ERROR_CODE(Vault::Unlock(dir, ""), ErrorCode::WrongPassword);
	CHECK_ERROR_CODE(Vault::Create(dir, Password), ErrorCode::AlreadyExists);
	CHECK_EQ(Vault::Unlock(dir, Password)->List().size(), 0u);
}

TEST(Change_password)
{
	TempDir dir;
	auto entry = SampleEntry();
	Vault::Create(dir, Password)->Save(entry);
	auto database = ReadFile(dir / "gacpass.db");
	auto keyFile = ReadFile(dir / "vault.json");

	CHECK_ERROR_CODE(Vault::ChangePassword(dir, "Test-Master-2", "New-Master-3"), ErrorCode::WrongPassword);
	CHECK_ERROR_CODE(Vault::ChangePassword(dir, Password, ""), ErrorCode::InvalidInput);
	CHECK_EQ(ReadFile(dir / "vault.json") == keyFile, true);

	Vault::ChangePassword(dir, Password, "New-Master-3");
	CHECK_ERROR_CODE(Vault::Unlock(dir, Password), ErrorCode::WrongPassword);
	auto entries = Vault::Unlock(dir, "New-Master-3")->List();
	CHECK_EQ(entries.size(), 1u);
	CHECK_EQ(entries[0].password, "пароль-密码-🗝️");
	CHECK_EQ(ReadFile(dir / "gacpass.db") == database, true);
}

TEST(Create_never_overwrites_database_without_key_file)
{
	TempDir dir;
	Vault::Create(dir, Password);
	fs::remove(dir / "vault.json");
	auto database = ReadFile(dir / "gacpass.db");
	CHECK_ERROR_CODE(Vault::Create(dir, Password), ErrorCode::AlreadyExists);
	CHECK_EQ(ReadFile(dir / "gacpass.db") == database, true);
}

TEST(Weakened_kdf_parameters_rejected)
{
	TempDir dir;
	Vault::Create(dir, Password);
	auto original = ReadFile(dir / "vault.json");
	for (auto [from, to] : std::initializer_list<std::pair<const char*, const char*>>{
		{ "\"memory_kib\": 262144", "\"memory_kib\": 262143" },
		{ "\"iterations\": 3", "\"iterations\": 2" },
		{ "\"iterations\": 3", "\"iterations\": 99999999" },
		{ "\"memory_kib\": 262144", "\"memory_kib\": 99999999" } })
	{
		auto changed = original;
		changed.replace(changed.find(from), strlen(from), to);
		WriteFile(dir / "vault.json", changed);
		CHECK_ERROR_CODE(Vault::Unlock(dir, Password), ErrorCode::Corrupted);
	}
}

// 逐字节翻转 vault.json。多数改动在解析时就被拒绝，其余的要完整派生密钥，所以并行
TEST(Every_key_file_byte_is_protected)
{
	TempDir dir;
	Vault::Create(dir, Password);
	auto original = ReadFile(dir / "vault.json");
	std::atomic<size_t> next = 0, detected = 0;
	std::vector<std::thread> threads;
	for (int worker = 0; worker < 6; worker++)
	{
		threads.emplace_back([&, worker]
		{
			auto copy = dir / ("copy" + std::to_string(worker)).c_str();
			fs::create_directory(copy);
			fs::copy_file(dir / "gacpass.db", copy / "gacpass.db");
			for (size_t i; (i = next++) < original.size();)
			{
				auto changed = original;
				changed[i] ^= 1;
				WriteFile(copy / "vault.json", changed);
				if (ErrorOf([&] { Vault::Unlock(copy, Password); }) != -1) detected++;
			}
		});
	}
	for (auto& thread : threads) thread.join();
	CHECK_EQ(detected.load(), original.size());
	// 没改过的能打开，说明上面不是全都失败
	CHECK_EQ(Vault::Unlock(dir, Password)->List().size(), 0u);
}

// 逐字节翻转数据库，包括删除数据后留下的空闲页
TEST(Every_database_byte_is_protected)
{
	TempDir dir;
	auto path = dir / "test.db";
	Key256 key;
	RandomBytes(key.data(), key.size());
	auto verify = [&]
	{
		Database db(path, Database::Mode::ReadOnly, &key);
		auto pages = db.Prepare("SELECT sum(length(data)) FROM sqlite_dbpage");
		pages.Step();
		return pages.Int(0);
	};
	{
		Database db(path, Database::Mode::Create, &key);
		db.Execute("CREATE TABLE t (v TEXT); INSERT INTO t VALUES (hex(randomblob(6000))); CREATE TABLE u (v TEXT); INSERT INTO u VALUES ('x'); DELETE FROM t;");
		auto free = db.Prepare("PRAGMA freelist_count");
		free.Step();
		CHECK_EQ(free.Int(0), 2);
	}
	auto original = ReadFile(path);
	CHECK_EQ(original.size(), 5u * 4096);
	CHECK_EQ(verify(), 5 * 4096);

	std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
	std::string undetected;
	for (size_t i = 0; i < original.size(); i++)
	{
		file.seekp(i).put(static_cast<char>(original[i] ^ 1)).flush();
		try
		{
			verify();
			undetected += std::to_string(i) + ",";
		}
		catch (const SqliteError&)
		{
		}
		file.seekp(i).put(original[i]).flush();
	}
	CHECK_EQ(undetected, "");
	CHECK_EQ(verify(), 5 * 4096);
}

// 上一条直接用数据库层，这里确认解锁流程真的做了校验
TEST(Unlock_detects_damaged_database)
{
	TempDir dir;
	{
		auto vault = Vault::Create(dir, Password);
		auto entry = SampleEntry();
		entry.password = std::string(20000, 'x');
		vault->Save(entry);
	}
	auto original = ReadFile(dir / "gacpass.db");
	size_t pages = original.size() / 4096;
	for (size_t page = 0; page < pages; page++)
	{
		auto changed = original;
		changed[page * 4096 + 100] ^= 1;
		WriteFile(dir / "gacpass.db", changed);
		CHECK_ERROR_CODE(Vault::Unlock(dir, Password), ErrorCode::Corrupted);
	}
	WriteFile(dir / "gacpass.db", original.substr(0, original.size() - 4096));
	CHECK_ERROR_CODE(Vault::Unlock(dir, Password), ErrorCode::Corrupted);
	fs::remove(dir / "gacpass.db");
	CHECK_ERROR_CODE(Vault::Unlock(dir, Password), ErrorCode::Corrupted);
	CHECK_EQ(fs::exists(dir / "gacpass.db"), false);
	WriteFile(dir / "gacpass.db", original);
	CHECK_EQ(Vault::Unlock(dir, Password)->List().size(), 1u);
}

TEST(No_plaintext_on_disk)
{
	TempDir dir;
#ifdef _WIN32
	CHECK_EQ(_wputenv_s(L"GACPASS_HOME", static_cast<const fs::path&>(dir).c_str()), 0);
	PrepareDataDir();
#endif
	const std::string secret = "PlainTextMarker-7f3a";
	auto vault = Vault::Create(dir, Password + secret);
	auto entry = SampleEntry();
	entry.title = entry.username = entry.password = entry.googleKey = entry.references[0].content = secret;
	vault->Save(entry);

	std::set<std::string> names;
	auto scan = [&]
	{
		names.clear();
		for (auto& file : fs::recursive_directory_iterator(dir))
		{
			names.insert(file.path().filename().string());
			auto content = ReadFile(file.path());
			CHECK_EQ(content.find(secret), std::string::npos);
			CHECK_EQ(content.find("SQLite format 3"), std::string::npos);
			CHECK_EQ(content.find("device_id"), std::string::npos);
#ifdef _WIN32
			CheckPrivateAcl(file.path());
#else
			struct stat info;
			CHECK_EQ(stat(file.path().c_str(), &info), 0);
			CHECK_EQ(info.st_mode & 0777, 0600u);
#endif
		}
	};
	{
		// 修改尚未提交时，回滚日志也在磁盘上
		Transaction transaction(VaultTestAccess::Db(*vault));
		VaultTestAccess::Db(*vault).Execute("PRAGMA cache_size = 1; PRAGMA cache_spill = 1");
		for (int i = 0; i < 50; i++)
		{
			entry.title = secret + std::to_string(i);
			vault->Save(entry);
		}
		scan();
		CHECK_EQ(names.contains("gacpass.db-journal"), true);
		transaction.Commit();
	}
	Vault::ChangePassword(dir, Password + secret, secret);
	vault.reset();
	scan();
	CHECK_EQ(names.size(), 2u);
}

/***********************************************************************
数据结构
***********************************************************************/

TEST(Edit_writes_history)
{
	TempDir dir;
	auto vault = Vault::Create(dir, Password);
	auto entry = SampleEntry();
	vault->Save(entry);
	CHECK_EQ(entry.id.size(), 36u);
	CHECK_EQ(QueryInt(*vault, "SELECT count(*) FROM history"), 0);
	auto firstHlc = QueryInt(*vault, "SELECT hlc FROM fields WHERE name = 'password'");

	// 内容没变就不产生历史，也不更新时间戳
	vault->Save(entry);
	CHECK_EQ(QueryInt(*vault, "SELECT count(*) FROM history"), 0);
	CHECK_EQ(QueryInt(*vault, "SELECT hlc FROM fields WHERE name = 'password'"), firstHlc);

	entry.password = "second";
	entry.references[1].content = "db2.example.com";
	vault->Save(entry);
	CHECK_EQ(QueryInt(*vault, "SELECT count(*) FROM history"), 2);
	CHECK_EQ(QueryText(*vault, "SELECT value FROM history WHERE name = 'password'"), "пароль-密码-🗝️");
	CHECK_EQ(QueryInt(*vault, "SELECT hlc FROM history WHERE name = 'password'"), firstHlc);
	CHECK_EQ(QueryText(*vault, "SELECT value FROM history WHERE name = 'content'"), "db.example.com");
	CHECK_EQ(QueryInt(*vault, "SELECT f.hlc > h.hlc FROM fields f JOIN history h USING (record_id, name) WHERE name = 'password'"), 1);
	// 没有改动的字段保持原时间戳
	CHECK_EQ(QueryInt(*vault, "SELECT hlc FROM fields WHERE name = 'title'"), firstHlc);
	CHECK_EQ(QueryInt(*vault, "SELECT count(*) FROM fields WHERE length(device_id) = 36"), 10);
	CHECK_EQ(vault->List()[0].password, "second");
}

TEST(Delete_writes_tombstone)
{
	TempDir dir;
	auto vault = Vault::Create(dir, Password);
	auto first = SampleEntry(), second = SampleEntry();
	vault->Save(first);
	vault->Save(second);

	// 从条目里去掉一个关联网址
	auto removedReference = first.references[0].id;
	first.references.erase(first.references.begin());
	vault->Save(first);
	CHECK_EQ(QueryInt(*vault, "SELECT count(*) FROM tombstones"), 1);
	CHECK_EQ(QueryText(*vault, "SELECT record_id FROM tombstones"), removedReference);

	vault->Remove(first.id);
	CHECK_EQ(QueryInt(*vault, "SELECT count(*) FROM tombstones"), 3);
	CHECK_EQ(QueryInt(*vault, "SELECT count(*) FROM tombstones WHERE hlc > 0 AND length(device_id) = 36"), 3);
	CHECK_EQ(QueryInt(*vault, "SELECT count(*) FROM records"), 6);
	auto entries = vault->List();
	CHECK_EQ(entries.size(), 1u);
	CHECK_EQ(entries[0].id, second.id);
	CHECK_EQ(entries[0].references.size(), 2u);
}

TEST(Hlc_survives_clock_rollback)
{
	TempDir dir;
	auto vault = Vault::Create(dir, Password);
	// 之前发出过更大的时间戳（系统时间随后被调早）
	VaultTestAccess::Db(*vault).Execute("UPDATE meta SET value = '200000000000000000' WHERE name = 'hlc'");
	auto entry = SampleEntry();
	entry.references.clear();
	vault->Save(entry);
	CHECK_EQ(QueryInt(*vault, "SELECT hlc FROM fields WHERE name = 'title'"), 200000000000000001);
}

TEST(Search_by_website)
{
	TempDir dir;
	auto vault = Vault::Create(dir, Password);
	Entry b{ "", "b", "", "", "", { { "", 0, "Mail.Example.com" }, { "", 0, "example.org" } } };
	Entry a{ "", "a", "", "", "", { { "", 0, "例え.テスト" } } };
	Entry c{ "", "example", "", "", "", {} };
	for (auto entry : { &b, &a, &c }) vault->Save(*entry);
	auto titles = [&](const char* website)
	{
		std::string result;
		for (auto& entry : vault->List(website)) result += entry.title + ",";
		return result;
	};
	CHECK_EQ(titles(""), "a,b,example,");
	CHECK_EQ(titles("example"), "b,");
	CHECK_EQ(titles("テスト"), "a,");
	CHECK_EQ(titles("nothing"), "");
}

/***********************************************************************
标签和分组
***********************************************************************/

namespace
{
	// 例：[组]a5 b0@组 | e1:a+b; e2:
	std::string Outline(Vault& vault)
	{
		std::map<std::string, std::string> names{ { "", "" } };
		std::string result;
		for (auto& group : vault.ListGroups()) result += "[" + (names[group.id] = group.name) + "]";
		auto tags = vault.ListTags();
		for (auto& tag : tags) result += tag.name + std::to_string(tag.color) + (tag.group.empty() ? "" : "@" + names.at(tag.group)) + " ";
		result += "|";
		auto entryTags = vault.ListEntryTags();
		for (auto& entry : vault.List())
		{
			result += " " + entry.title + ":";
			std::string separator;
			// 已删除的标签也不该出现在这里
			auto own = entryTags.at(entry.id);
			for (auto& tag : tags)
			{
				if (!own.erase(tag.id)) continue;
				result += separator + tag.name;
				separator = "+";
			}
			if (!own.empty()) result += "?";
			result += ";";
		}
		return result;
	}

	struct TagFixture
	{
		TempDir dir;
		std::unique_ptr<Vault> vault = Vault::Create(dir, Password);
		std::string g = vault->AddGroup("G"), h = vault->AddGroup("H");
		std::string a = vault->AddTag("a", 0, ""), b = vault->AddTag("b", 1, g), c = vault->AddTag("c", 7, g);
		std::string e1 = Add("e1"), e2 = Add("e2"), e3 = Add("e3");

		TagFixture()
		{
			vault->SetTagged({ e1, e2 }, a, true);
			vault->SetTagged({ e2, e3 }, b, true);
		}
		std::string Add(const std::string& title)
		{
			Entry entry{ "", title, "u", "p", "", {} };
			vault->Save(entry);
			return entry.id;
		}
		std::string Show() { return Outline(*vault); }
	};
	const std::string Initial = "[G][H]a0 b1@G c7@G | e1:a; e2:a+b; e3:b;";
}

TEST(Tag_add)
{
	TagFixture f;
	CHECK_EQ(f.Show(), Initial);
	f.vault->AddTag("新", 3, f.h);
	CHECK_EQ(f.Show(), "[G][H]a0 b1@G c7@G 新3@H | e1:a; e2:a+b; e3:b;");
	// 删掉前面的以后，新建的仍排在最后
	f.vault->RemoveTag(f.a);
	f.vault->RemoveTag(f.b);
	f.vault->AddTag("z", 0, "");
	CHECK_EQ(f.Show(), "[G][H]c7@G 新3@H z0 | e1:; e2:; e3:;");
	f.vault->RemoveGroup(f.g);
	f.vault->AddGroup("G");
	CHECK_EQ(f.Show(), "[H][G]c7 新3@H z0 | e1:; e2:; e3:;");
}

TEST(Tag_names_are_unique)
{
	TagFixture f;
	CHECK_ERROR_CODE(f.vault->AddTag("A", 0, ""), ErrorCode::AlreadyExists);
	CHECK_ERROR_CODE(f.vault->RenameTag(f.c, "B"), ErrorCode::AlreadyExists);
	CHECK_ERROR_CODE(f.vault->AddTag("", 0, ""), ErrorCode::InvalidInput);
	CHECK_ERROR_CODE(f.vault->AddTag("x", 8, ""), ErrorCode::InvalidInput);
	CHECK_ERROR_CODE(f.vault->SetTagColor(f.a, -1), ErrorCode::InvalidInput);
	CHECK_ERROR_CODE(f.vault->RenameGroup(f.g, ""), ErrorCode::InvalidInput);
	CHECK_EQ(f.Show(), Initial);
}

TEST(Tag_names_repeat_across_groups)
{
	TagFixture f;
	f.vault->AddTag("A", 2, f.g);
	f.vault->RenameTag(f.b, "a1");
	f.vault->AddTag("B", 3, f.h);
	f.vault->RenameTag(f.b, "b");
	CHECK_EQ(f.Show(), "[G][H]a0 b1@G c7@G A2@G B3@H | e1:a; e2:a+b; e3:b;");
	CHECK_ERROR_CODE(f.vault->RenameTag(f.c, "a"), ErrorCode::AlreadyExists);
	// 解散后同名的都留着；已删除的分组按不分组算
	f.vault->RemoveGroup(f.g);
	CHECK_EQ(f.Show(), "[H]a0 b1 c7 A2 B3@H | e1:a; e2:a+b; e3:b;");
	CHECK_ERROR_CODE(f.vault->AddTag("C", 0, f.g), ErrorCode::AlreadyExists);
	CHECK_ERROR_CODE(f.vault->RenameTag(f.c, "B"), ErrorCode::AlreadyExists);
}

TEST(Tag_rename)
{
	TagFixture f;
	f.vault->RenameTag(f.a, "A");
	f.vault->RenameTag(f.b, "二");
	CHECK_EQ(f.Show(), "[G][H]A0 二1@G c7@G | e1:A; e2:A+二; e3:二;");
}

TEST(Tag_color)
{
	TagFixture f;
	f.vault->SetTagColor(f.b, 5);
	CHECK_EQ(f.Show(), "[G][H]a0 b5@G c7@G | e1:a; e2:a+b; e3:b;");
}

TEST(Tag_move_and_order)
{
	TagFixture f;
	f.vault->MoveTag(f.c, f.g, f.b);
	CHECK_EQ(f.Show(), "[G][H]a0 c7@G b1@G | e1:a; e2:a+b; e3:b;");
	f.vault->MoveTag(f.a, f.h, "");
	CHECK_EQ(f.Show(), "[G][H]c7@G b1@G a0@H | e1:a; e2:b+a; e3:b;");
	f.vault->MoveTag(f.b, "", f.c);
	CHECK_EQ(f.Show(), "[G][H]b1 c7@G a0@H | e1:a; e2:b+a; e3:b;");
}

TEST(Tag_merge)
{
	TagFixture f;
	f.vault->MergeTag(f.a, f.b);
	CHECK_EQ(f.Show(), "[G][H]b1@G c7@G | e1:b; e2:b; e3:b;");
	CHECK_EQ(QueryInt(*f.vault, ("SELECT count(*) FROM fields WHERE value = '1' AND name = 'tag:" + f.b + "'").c_str()), 3);
}

TEST(Tag_remove)
{
	TagFixture f;
	f.vault->RemoveTag(f.b);
	CHECK_EQ(f.Show(), "[G][H]a0 c7@G | e1:a; e2:a; e3:;");
	CHECK_ERROR_CODE(f.vault->RemoveTag(f.b), ErrorCode::NotFound);
	CHECK_ERROR_CODE(f.vault->SetTagged({ f.e1 }, f.b, true), ErrorCode::NotFound);
}

TEST(Tag_batch)
{
	TagFixture f;
	f.vault->SetTagged({ f.e1, f.e2, f.e3 }, f.c, true);
	CHECK_EQ(f.Show(), "[G][H]a0 b1@G c7@G | e1:a+c; e2:a+b+c; e3:b+c;");
	f.vault->SetTagged({ f.e1, f.e2 }, f.a, false);
	CHECK_EQ(f.Show(), "[G][H]a0 b1@G c7@G | e1:c; e2:b+c; e3:b+c;");
}

TEST(Group_rename_move_remove)
{
	TagFixture f;
	f.vault->RenameGroup(f.g, "组");
	CHECK_EQ(f.Show(), "[组][H]a0 b1@组 c7@组 | e1:a; e2:a+b; e3:b;");
	f.vault->MoveGroup(f.h, f.g);
	CHECK_EQ(f.Show(), "[H][组]a0 b1@组 c7@组 | e1:a; e2:a+b; e3:b;");
	f.vault->SetGroupCollapsed(f.h, true);
	f.vault->SetGroupCollapsed(f.g, true);
	f.vault->SetGroupCollapsed(f.g, false);
	auto collapsed = f.vault->ListCollapsedGroups();
	CHECK_EQ(collapsed.size(), 1u);
	CHECK_EQ(*collapsed.begin(), f.h);
	// 解散后标签还在
	f.vault->RemoveGroup(f.g);
	CHECK_EQ(f.Show(), "[H]a0 b1 c7 | e1:a; e2:a+b; e3:b;");
}

// 写到一半出错，整个操作都不留下
TEST(Tag_operations_are_atomic)
{
	TagFixture f;
	const std::pair<const char*, std::function<void()>> cases[] = {
		{ "INSERT ON tombstones", [&] { f.vault->MergeTag(f.a, f.c); } },
		{ "INSERT ON fields WHEN NEW.record_id = (SELECT max(record_id) FROM fields WHERE name = 'title')", [&] { f.vault->SetTagged({ std::min({ f.e1, f.e2, f.e3 }), std::max({ f.e1, f.e2, f.e3 }) }, f.c, true); } },
		{ "UPDATE ON fields WHEN NEW.name = 'position' AND NEW.value = '2'", [&] { f.vault->MoveTag(f.a, f.h, ""); } },
		{ "UPDATE ON fields WHEN NEW.name = 'position'", [&] { f.vault->RemoveTag(f.a); f.vault->AddTag("x", 0, ""); } },
	};
	for (auto& [event, action] : cases)
	{
		auto before = f.Show();
		auto& db = VaultTestAccess::Db(*f.vault);
		db.Execute(("CREATE TRIGGER fail BEFORE " + std::string(event) + " BEGIN SELECT RAISE(ABORT, 'injected'); END").c_str());
		std::string error;
		try
		{
			action();
		}
		catch (const SqliteError& e)
		{
			error = e.what();
		}
		db.Execute("DROP TRIGGER fail");
		CHECK_EQ(error, "step: injected");
		// 最后一例先成功删除了 a
		if (&action == &cases[3].second) before = "[G][H]b1@G c7@G | e1:; e2:b; e3:b;";
		CHECK_EQ(f.Show(), before);
	}
}

TEST(Save_keeps_tags)
{
	TagFixture f;
	auto entry = f.vault->List()[1];
	auto base = entry;
	entry.title = "e2x";
	entry.references.push_back({ "", 1, "x.example.com" });
	f.vault->Save(entry, &base);
	entry.username = "u2";
	f.vault->Save(entry);
	CHECK_EQ(f.Show(), "[G][H]a0 b1@G c7@G | e1:a; e2x:a+b; e3:b;");
}

/***********************************************************************
旧分类迁移
***********************************************************************/

namespace
{
	// 旧版的库没有迁移标记
	void MakeOld(Vault& vault)
	{
		VaultTestAccess::Db(vault).Execute("DELETE FROM meta WHERE name = 'host_types_migrated'");
	}

	std::unique_ptr<Vault> CreateOld(const fs::path& dir, const std::vector<std::pair<const char*, std::vector<int64_t>>>& entries)
	{
		auto vault = Vault::Create(dir, Password);
		for (auto& [title, types] : entries)
		{
			Entry entry{ "", title, "u", "p", "", {} };
			for (auto type : types) entry.references.push_back({ "", type, "h" + std::to_string(type) });
			vault->Save(entry);
		}
		MakeOld(*vault);
		return vault;
	}

	std::string Types(Vault& vault)
	{
		return QueryText(vault, "SELECT group_concat(value, ',') FROM (SELECT value FROM fields WHERE name = 'type' ORDER BY CAST(value AS INTEGER))");
	}

	void Exchange(Vault& a, Vault& b)
	{
		b.Merge(a.VersionsSince(b.GetVersionVector()));
		a.Merge(b.VersionsSince(a.GetVersionVector()));
	}
}

TEST(Migrate_types_to_tags)
{
	struct { std::vector<std::pair<const char*, std::vector<int64_t>>> entries; std::string expected; std::string types; } cases[] = {
		{ { { "both", { 2, 0, 1 } }, { "db", { 2, 2 } }, { "none", {} }, { "odd", { 3, -1, 1000000 } }, { "srv", { 1 } }, { "web", { 0 } } },
			"服务器0 数据库1 | both:服务器+数据库; db:数据库; none:; odd:; srv:服务器; web:;", "-1,0,0,1,1,2,2,2,3,1000000" },
		{ { { "db", { 2 } }, { "web", { 0 } } }, "数据库1 | db:数据库; web:;", "0,2" },
		{ { { "odd", { 3 } }, { "web", { 0 } } }, "| odd:; web:;", "0,3" },
	};
	for (auto& item : cases)
	{
		TempDir dir;
		CreateOld(dir, item.entries);
		auto vault = Vault::Unlock(dir, Password);
		CHECK_EQ(Outline(*vault), item.expected);
		CHECK_EQ(Types(*vault), item.types);
	}

	// 新版导入旧库时也转
	TempDir temp;
	auto dir = temp / "vault";
	fs::create_directory(dir);
	{
		Database db(temp / "old.db", Database::Mode::Create);
		db.Execute(R"(
			CREATE TABLE account (key TEXT); INSERT INTO account VALUES ('Test-Master-1');
			CREATE TABLE codes (id INTEGER, title TEXT, username TEXT, password TEXT, google_key TEXT); INSERT INTO codes VALUES (1, 'srv', '', '', '');
			CREATE TABLE "references" (id INTEGER, code_id INTEGER, type INTEGER, content TEXT); INSERT INTO "references" VALUES (1, 1, 1, 'x');
		)");
	}
	ImportLegacy(dir, temp / "old.db", {});
	CHECK_EQ(Outline(*Vault::Unlock(dir, Password)), "服务器0 | srv:服务器;");
}

TEST(Migrate_only_once)
{
	TempDir dir;
	CreateOld(dir, { { "db", { 2 } }, { "srv", { 1 } } });
	{
		auto vault = Vault::Unlock(dir, Password);
		auto tags = vault->ListTags();
		CHECK_EQ(Outline(*vault), "服务器0 数据库1 | db:数据库; srv:服务器;");
		vault->RemoveTag(tags[1].id);
		vault->RenameTag(tags[0].id, "主机");
		// 之后新填的类型也不再转
		Entry entry{ "", "new", "", "", "", { { "", 1, "x" } } };
		vault->Save(entry);
	}
	for (int i = 0; i < 2; i++) CHECK_EQ(Outline(*Vault::Unlock(dir, Password)), "主机0 | db:; new:; srv:主机;");
}

TEST(Migrate_on_two_devices)
{
	// 各自迁移后再同步
	{
		TempDir first, second;
		CreateOld(first, { { "a1", { 1 } }, { "a2", { 2 } } });
		CreateOld(second, { { "b1", { 1 } }, { "b2", { 2 } } });
		auto a = Vault::Unlock(first, Password), b = Vault::Unlock(second, Password);
		Exchange(*a, *b);
		for (auto vault : { a.get(), b.get() })
		{
			CHECK_EQ(Outline(*vault), "服务器0 数据库1 | a1:服务器; a2:数据库; b1:服务器; b2:数据库;");
		}
	}
	// 早就同步过的两台先后升级：后升级的不能盖掉先升级那台上的整理，也不能漏发自己的
	TempDir first, second;
	{
		auto a = CreateOld(first, { { "db", { 2 } }, { "s1", { 1 } }, { "s2", { 1 } } });
		auto b = CreateOld(second, { { "only b", { 1 } } });
		Exchange(*a, *b);
		Entry late{ "", "z", "", "", "", { { "", 1, "x" }, { "", 2, "x" } } };
		b->Save(late);
	}
	auto a = Vault::Unlock(first, Password);
	CHECK_EQ(Outline(*a), "服务器0 数据库1 | db:数据库; only b:服务器; s1:服务器; s2:服务器;");
	auto tags = a->ListTags();
	a->RenameTag(tags[0].id, "主机");
	a->RemoveTag(tags[1].id);
	for (auto& entry : a->List()) if (entry.title == "s1") a->SetTagged({ entry.id }, tags[0].id, false);
	auto b = Vault::Unlock(second, Password);
	CHECK_EQ(Outline(*b), "服务器0 数据库1 | db:数据库; only b:服务器; s1:服务器; s2:服务器; z:服务器+数据库;");
	auto mark = b->AddTag("记号", 2, "");
	for (auto& entry : b->List()) if (entry.title == "z") b->SetTagged({ entry.id }, mark, true);
	Exchange(*a, *b);
	for (auto vault : { a.get(), b.get() })
	{
		CHECK_EQ(Outline(*vault), "主机0 记号2 | db:; only b:主机; s1:; s2:主机; z:主机+记号;");
	}
}

/***********************************************************************
旧库导入
***********************************************************************/

namespace
{
	const std::string LongKey = "JBSWY3DPEHPK3PXPJBSWY3DPEHPK3PXPJBSWY3DPEHPK3PXPJBSWY3DPEHPK3PXP\nJBSWY3DPEHPK3PXP";

	fs::path CreateLegacy(const fs::path& dir)
	{
		auto path = dir / "旧库.db";
		Database db(path, Database::Mode::Create);
		db.Execute(R"(
			CREATE TABLE "account" ("id" INTEGER PRIMARY KEY AUTOINCREMENT NOT NULL, "key" TEXT NOT NULL);
			CREATE TABLE "codes" ("id" INTEGER PRIMARY KEY AUTOINCREMENT NOT NULL, "title" TEXT NOT NULL, "username" TEXT NOT NULL, "password" TEXT NOT NULL, "google_key" TEXT DEFAULT '');
			CREATE TABLE "references" ("id" INTEGER PRIMARY KEY AUTOINCREMENT NOT NULL, "code_id" INTEGER NOT NULL, "type" INTEGER NOT NULL, "content" TEXT NOT NULL);
			INSERT INTO account (key) VALUES ('Test-Master-1');
			INSERT INTO codes VALUES (3, char(9) || 'tabbed title' || char(9), 'user', 'pa''ss"\word', '');
			INSERT INTO codes VALUES (5, 'broken', CAST(x'2D87C3' AS TEXT), CAST(x'70E9' AS TEXT), NULL);
			INSERT INTO codes VALUES (9, '', '', '', '');
			INSERT INTO codes VALUES (12, 'nul', CAST(x'610062' AS TEXT), '中文', '');
			INSERT INTO "references" VALUES (1, 3, 0, 'example.com');
			INSERT INTO "references" VALUES (2, 3, 2, CAST(x'FF' AS TEXT));
			INSERT INTO "references" VALUES (4, 5, 1, 'line' || char(10) || 'break');
			INSERT INTO "references" VALUES (7, 999, 1, 'orphan.example.com');
		)");
		db.Prepare("INSERT INTO codes VALUES (20, 'long key', 'u', 'p', ?)").Bind(1, LongKey).Run();
		return path;
	}

	std::string Describe(const std::vector<FieldRef>& fields)
	{
		std::string result;
		for (auto& field : fields)
		{
			result += (field.kind == RecordKind::Entry ? "c" : "r") + std::to_string(field.legacyId) + "." + field.field + ",";
		}
		return result;
	}
}

TEST(Import_keeps_everything)
{
	TempDir temp;
	auto legacy = CreateLegacy(temp);
	auto before = ReadFile(legacy);
	auto dir = temp / "vault";
	fs::create_directory(dir);

	auto report = ImportLegacy(dir, legacy, { { 5, "修复后" } });
	CHECK_EQ(report.entries, 5u);
	CHECK_EQ(report.references, 4u);
	CHECK_EQ(Describe(report.invalidUtf8), "c5.username,c5.password,r2.content,");
	CHECK_EQ(ReadFile(legacy) == before, true);
	CHECK_EQ(std::distance(fs::directory_iterator(temp), {}), 2);

	auto vault = Vault::Unlock(dir, "Test-Master-1");
	std::map<std::string, Entry> entries;
	for (auto& entry : vault->List()) entries[entry.title] = entry;
	CHECK_EQ(entries.size(), 5u);
	auto& tabbed = entries["\ttabbed title\t"];
	CHECK_EQ(tabbed.username, "user");
	CHECK_EQ(tabbed.password, "pa'ss\"\\word");
	CHECK_EQ(tabbed.references.size(), 2u);
	CHECK_EQ(tabbed.references[0].content, "example.com");
	CHECK_EQ(tabbed.references[1].content, "\xC3\xBF");	// 字节 FF 即 U+00FF
	CHECK_EQ(entries["broken"].username, "修复后");
	CHECK_EQ(entries["broken"].password, "p\xC3\xA9");
	CHECK_EQ(entries["broken"].references[0].content, "line\nbreak");
	CHECK_EQ(entries["nul"].username, std::string("a\0b", 3));
	CHECK_EQ(entries["nul"].password, "中文");
	CHECK_EQ(entries["long key"].googleKey, LongKey);
	CHECK_EQ(entries.contains(""), true);
	// 损坏的用户名原值（字节 2D 87 C3）进历史
	CHECK_EQ(QueryInt(*vault, "SELECT count(*) FROM history"), 1);
	CHECK_EQ(QueryText(*vault, "SELECT value FROM history WHERE name = 'username'"), "-\xC2\x87\xC3\x83");

	auto databaseBefore = ReadFile(dir / "gacpass.db");
	CHECK_ERROR_CODE(ImportLegacy(dir, legacy, {}), ErrorCode::AlreadyExists);
	CHECK_EQ(ReadFile(dir / "gacpass.db") == databaseBefore, true);
}

TEST(Verify_import_reports_differences)
{
	TempDir temp;
	auto legacy = CreateLegacy(temp);
	auto dir = temp / "vault";
	fs::create_directory(dir);
	ImportLegacy(dir, legacy, {});
	auto report = VerifyLegacy(dir, legacy);
	CHECK_EQ(Describe(report.differences), "");
	CHECK_EQ(report.legacyEntries, 5u);
	CHECK_EQ(report.legacyReferences, 4u);
	CHECK_EQ(report.vaultEntries, 5u);
	CHECK_EQ(report.vaultReferences, 4u);

	{
		Database db(legacy, Database::Mode::ReadWrite);
		db.Execute(R"(
			UPDATE codes SET title = 'tabbed title' WHERE id = 3;
			UPDATE codes SET password = 'x', google_key = 'y' WHERE id = 9;
			UPDATE codes SET username = CAST(x'2D87C4' AS TEXT) WHERE id = 5;
			UPDATE "references" SET type = 0 WHERE id = 2;
			UPDATE "references" SET content = 'linebreak' WHERE id = 4;
			UPDATE "references" SET code_id = 3 WHERE id = 7;
			INSERT INTO codes VALUES (21, 'new', '', '', '');
			INSERT INTO "references" VALUES (8, 3, 0, 'new');
		)");
	}
	report = VerifyLegacy(dir, legacy);
	CHECK_EQ(Describe(report.differences),
		"c3.title,c5.username,c9.password,c9.google_key,c21.(missing),r2.type,r4.content,r7.code_id,r8.(missing),");
	CHECK_EQ(report.legacyEntries, 6u);
	CHECK_EQ(report.vaultEntries, 5u);

	auto vault = Vault::Unlock(dir, "Test-Master-1");
	for (auto& entry : vault->List()) if (entry.title == "long key") vault->Remove(entry.id);
	vault.reset();
	report = VerifyLegacy(dir, legacy);
	CHECK_EQ(Describe(report.differences).find("c20.(missing),") != std::string::npos, true);
	CHECK_EQ(report.vaultEntries, 4u);
}

TEST(Failed_import_leaves_nothing)
{
	TempDir temp;
	auto legacy = CreateLegacy(temp);
	auto dir = temp / "vault";
	fs::create_directory(dir);
	CHECK_ERROR_CODE(ImportLegacy(dir, legacy, { { 4, "no such id" } }), ErrorCode::InvalidInput);
	CHECK_ERROR_CODE(ImportLegacy(dir, temp / "missing.db", {}), ErrorCode::InvalidInput);
	CHECK_EQ(fs::exists(temp / "missing.db"), false);
	try
	{
		Vault::Create(dir, Password, [](Vault& vault)
		{
			auto entry = SampleEntry();
			vault.Save(entry);
			throw std::runtime_error("interrupted");
		});
	}
	catch (const std::runtime_error&)
	{
	}
	CHECK_EQ(fs::is_empty(dir), true);
}

/***********************************************************************
验证码与密码生成
***********************************************************************/

TEST(Totp_paste)
{
	std::string key;
	for (auto text : { "otpauth://totp/demo?secret=RZUDQ4GXYYC74J6A",
		" OTPAUTH://ToTP/demo%20account?Period=30&ALGORITHM=sHa1&%73ecret=%52ZUDQ4GXYYC74J6A&digits=%36 " })
	{
		for (bool qr : { false, true })
		{
			key.clear();
			CHECK_EQ(ParseKey(text, qr, key) == KeyResult::Ready, true);
			CHECK_EQ(key == "RZUDQ4GXYYC74J6A", true);
		}
	}
	CHECK_EQ(ParseKey("rzud q4gx yyc7 4j6a", false, key) == KeyResult::Ready, true);
	CHECK_EQ(key == "rzudq4gxyyc74j6a", true);
	CHECK_EQ(ParseKey("otpauth://totp/demo?secret=RZUDQ4GXYYC74J6ABA%3D%3D%3D%3D%3D%3D", true, key) == KeyResult::Ready, true);
	CHECK_EQ(key == "RZUDQ4GXYYC74J6ABA======", true);
}

namespace
{
	void RejectKey(std::string_view text)
	{
		for (bool qr : { false, true })
		{
			std::string key = "unchanged";
			CHECK_EQ(ParseKey(text, qr, key) == KeyResult::Unsupported, true);
			CHECK_EQ(key == "unchanged", true);
		}
	}
}

TEST(Totp_hotp)
{
	RejectKey("otpauth://hotp/demo?secret=RZUDQ4GXYYC74J6A");
}

TEST(Totp_migration)
{
	RejectKey("otpauth-migration://offline?data=sample");
}

TEST(Totp_algorithm)
{
	RejectKey("otpauth://totp/demo?secret=RZUDQ4GXYYC74J6A&algorithm=SHA256");
}

TEST(Totp_digits)
{
	RejectKey("otpauth://totp/demo?digits=8&secret=RZUDQ4GXYYC74J6A");
}

TEST(Totp_period)
{
	RejectKey("otpauth://totp/demo?secret=RZUDQ4GXYYC74J6A&Per%69od=60");
}

TEST(Totp_overlong)
{
	RejectKey("otpauth://totp/demo?secret=" + std::string(65, 'A'));
	RejectKey("otpauth://totp/demo?secret=RZUDQ4GXYYC74J6A&period=" + std::string(9000, '3'));
}

TEST(Totp_invalid)
{
	for (auto value : { "", "A", "RZUDQ4GXYYC74J6!", "RZUDQ4GXYYC74J6A=", "RZUDQ4GXYYC74J6A%00", "%FG",
		"RZUDQ4GXYYC74J6A&secret=RZUDQ4GXYYC74J6A" })
		RejectKey(std::string("otpauth://totp/demo?secret=") + value);
}

TEST(Totp_no_qr)
{
	std::string key = "unchanged";
	for (auto value : { "", "https://example.org/", "RZUDQ4GXYYC74J6A" })
	{
		CHECK_EQ(ParseKey(value, true, key) == KeyResult::NotFound, true);
		CHECK_EQ(key == "unchanged", true);
	}
	CHECK_EQ(clipboard_image::Fits(1, 1), false);
	CHECK_EQ(clipboard_image::Fits(8192, 8192), false);
	CHECK_EQ(clipboard_image::Fits(INT64_MAX, INT64_MAX), false);
	CHECK_EQ(clipboard_image::Fits(5120, 2880), true);
}

TEST(Totp_rfc6238_vectors)
{
	// 附录 B 的 SHA1 用例，密钥是 ASCII "12345678901234567890"；标准给出 8 位，6 位取其末尾
	const char* key = "GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ";
	CHECK_EQ(Totp(key, 59), "287082");
	CHECK_EQ(Totp(key, 1111111109), "081804");
	CHECK_EQ(Totp(key, 1111111111), "050471");
	CHECK_EQ(Totp(key, 1234567890), "005924");
	CHECK_EQ(Totp(key, 2000000000), "279037");
	CHECK_EQ(Totp(key, 20000000000), "353130");
}

TEST(Totp_key_forms)
{
	// 小写、空格分组、填充
	CHECK_EQ(Totp("gezd gnbv gy3t qojq\r\ngezd gnbv\tgy3t qojq", 59), "287082");
	CHECK_EQ(Totp("GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ======", 59), "287082");
	// 长度不是 8 的倍数时末尾的字节也参与计算，以下期望值由独立实现（Python hmac）算出
	CHECK_EQ(Totp("JBSWY3DPEHPK3PXPJBSW", 59), "674960");
	// 带换行且超过 64 个字符：只取去掉换行后的前 64 个，整段使用会得到 016845
	CHECK_EQ(Totp(LongKey, 59), "092609");
	CHECK_EQ(Totp("JBSWY3DPEHPK3PXPJBSWY3DPEHPK3PXP\r\nJBSWY3DPEHPK3PXPJBSWY3DPEHPK3PXP\r\nJBSWY3DPEHPK3PXP", 59), "092609");
	CHECK_EQ(Totp("", 59), "");
	CHECK_EQ(Totp("not-base32!", 59), "");
}

TEST(Generated_password_shape)
{
	const std::string special = "!@#$%^&*(){}_-:|~<>=";
	std::set<char> seen;
	bool specialFirst = false, specialLast = false;
	for (int i = 0; i < 2000; i++)
	{
		auto password = GeneratePassword(10, 3);
		CHECK_EQ(password.size(), 10u);
		auto isSpecial = [&](char c) { return special.find(c) != std::string::npos; };
		CHECK_EQ(std::ranges::count_if(password, isSpecial), 3);
		specialFirst |= isSpecial(password.front());
		specialLast |= isSpecial(password.back());
		seen.insert(password.begin(), password.end());
	}
	// 每个字符都有机会出现，特殊字符的位置不固定
	CHECK_EQ(seen.size(), 82u);
	CHECK_EQ(specialFirst && specialLast, true);
	CHECK_EQ(GeneratePassword(0, 0), "");
	CHECK_EQ(GeneratePassword(2, 5).size(), 2u);
}

int main(int argc, char** argv)
{
#ifdef _WIN32
	if (argc == 3 && std::string_view(argv[1]) == "hold-lock")
	{
		InstanceLock lock(PrepareDataDir());
		auto ready = OpenEventA(EVENT_MODIFY_STATE, FALSE, argv[2]);
		if (!lock.Acquired() || !ready || !SetEvent(ready)) return 1;
		CloseHandle(ready);
		Sleep(15000);
		return 2;
	}
#endif
	return RunTest(argc, argv);
}
