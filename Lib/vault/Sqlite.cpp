#include "Sqlite.h"
#include <openssl/crypto.h>
#include <sqlite3mc_amalgamation.h>

namespace
{
	[[noreturn]] void Fail(sqlite3* db, const char* operation)
	{
		throw SqliteError(std::string(operation) + ": " + sqlite3_errmsg(db));
	}
}

Statement::Statement(sqlite3* _db, const char* sql)
	: db(_db)
{
	if (sqlite3_prepare_v2(db, sql, -1, &statement, nullptr) != SQLITE_OK) Fail(db, "prepare");
}

Statement::~Statement()
{
	sqlite3_finalize(statement);
}

Statement& Statement::Bind(int index, const std::string& value)
{
	if (sqlite3_bind_text(statement, index, value.data(), static_cast<int>(value.size()), SQLITE_TRANSIENT) != SQLITE_OK) Fail(db, "bind");
	return *this;
}

Statement& Statement::Bind(int index, int64_t value)
{
	if (sqlite3_bind_int64(statement, index, value) != SQLITE_OK) Fail(db, "bind");
	return *this;
}

bool Statement::Step()
{
	int result = sqlite3_step(statement);
	if (result == SQLITE_ROW) return true;
	if (result == SQLITE_DONE) return false;
	Fail(db, "step");
}

void Statement::Run()
{
	while (Step());
	if (sqlite3_reset(statement) != SQLITE_OK) Fail(db, "reset");
}

int64_t Statement::Int(int column)
{
	return sqlite3_column_int64(statement, column);
}

std::string Statement::Text(int column)
{
	auto text = reinterpret_cast<const char*>(sqlite3_column_text(statement, column));
	if (!text) return {};
	return std::string(text, sqlite3_column_bytes(statement, column));
}

Database::Database(const std::filesystem::path& path, Mode mode, const Key256* key)
{
	int flags = mode == Mode::ReadOnly ? SQLITE_OPEN_READONLY
		: mode == Mode::ReadWrite ? SQLITE_OPEN_READWRITE
		: SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE;
	try
	{
		if (sqlite3_open_v2(reinterpret_cast<const char*>(path.u8string().c_str()), &db, flags, nullptr) != SQLITE_OK) Fail(db, "open");
		if (key)
		{
			Execute("PRAGMA memory_security = fill");
			Execute("PRAGMA cipher = 'sqlcipher'");
			// 标准的 SQLCipher 4 格式。默认变体的文件头 16~23 字节是明文，也不在 HMAC 范围内
			Execute("PRAGMA legacy = 4");
			// x'..' 形式表示直接使用 256 位密钥，不再做口令派生
			std::string literal = "x'" + ToHex({ key->data(), key->size() }) + "'";
			int result = sqlite3_key_v2(db, "main", literal.data(), static_cast<int>(literal.size()));
			OPENSSL_cleanse(literal.data(), literal.size());
			if (result != SQLITE_OK) Fail(db, "key");
			Execute("PRAGMA temp_store = MEMORY");
		}
	}
	catch (...)
	{
		Close();
		throw;
	}
}

Database::~Database()
{
	Close();
}

void Database::Close()
{
	// 语句都已析构，close 只会在此前打开失败时传入空指针，这是允许的
	sqlite3_close(db);
	db = nullptr;
}

void Database::Execute(const char* sql)
{
	if (sqlite3_exec(db, sql, nullptr, nullptr, nullptr) != SQLITE_OK) Fail(db, "exec");
}

int64_t Database::ChangeCount()
{
	return sqlite3_total_changes64(db);
}

Transaction::Transaction(Database& _db)
	: db(_db)
{
	db.Execute("SAVEPOINT gacpass");
}

Transaction::~Transaction()
{
	if (committed) return;
	try
	{
		db.Execute("ROLLBACK TO gacpass; RELEASE gacpass");
	}
	catch (const SqliteError&)
	{
		// 磁盘错误时 SQLite 已自行回滚整个事务，保存点不复存在；原始异常正在抛出
	}
}

void Transaction::Commit()
{
	db.Execute("RELEASE gacpass");
	committed = true;
}
