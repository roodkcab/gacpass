#include "Test.h"
#include "PasswordGenerator.h"
#include "Platform.h"
#include "Totp.h"
#include "Utf8.h"
#include "vault/LegacyImport.h"
#include <algorithm>
#include <atomic>
#include <cstring>
#include <fstream>
#include <mutex>
#include <set>
#include <sys/stat.h>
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
	auto dir = temp / "保険庫-🔐";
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
	CHECK_EQ(FromUtf8("\xF0\x9F\x94\x91").Length(), 1);
	CHECK_EQ(static_cast<uint32_t>(FromUtf8("\xF0\x9F\x94\x91")[0]), 0x1F511u);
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
			L"\x7F\x80\x7FF\x800\xD7FF\xE000\xFFFF\x10000\x10FFFF" },
	};
	for (auto& [bytes, expected] : cases)
	{
		CHECK_EQ(FromUtf8(bytes) == vl::WString(expected), true);
	}
}

TEST(Data_dir_from_environment)
{
	TempDir temp;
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
}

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
			struct stat info;
			CHECK_EQ(stat(file.path().c_str(), &info), 0);
			CHECK_EQ(info.st_mode & 0777, 0600u);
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
	return RunTest(argc, argv);
}
