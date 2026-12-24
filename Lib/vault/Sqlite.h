#pragma once
#include "Crypto.h"
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>

struct sqlite3;
struct sqlite3_stmt;

class SqliteError : public std::runtime_error
{
public:
	using std::runtime_error::runtime_error;
};

class Statement
{
public:
	Statement(sqlite3* db, const char* sql);
	~Statement();
	Statement(const Statement&) = delete;
	Statement& operator=(const Statement&) = delete;

	// 文本一律是 UTF-8
	Statement& Bind(int index, const std::string& value);
	Statement& Bind(int index, int64_t value);
	bool Step();
	// 执行不返回行的语句，之后可重新绑定
	void Run();

	int64_t Int(int column);
	// 按字节数读取，不会在 NUL 处截断；NULL 返回空串
	std::string Text(int column);

private:
	sqlite3* db;
	sqlite3_stmt* statement = nullptr;
};

class Database
{
public:
	enum class Mode { ReadOnly, ReadWrite, Create };

	Database(const std::filesystem::path& path, Mode mode, const Key256* key = nullptr);
	~Database();
	Database(const Database&) = delete;
	Database& operator=(const Database&) = delete;

	void Execute(const char* sql);
	Statement Prepare(const char* sql) { return Statement(db, sql); }
	// 打开以来增删改的总行数
	int64_t ChangeCount();

private:
	void Close();
	sqlite3* db = nullptr;
};

// 用 SAVEPOINT 实现，可以嵌套；未 Commit 就析构则回滚
class Transaction
{
public:
	explicit Transaction(Database& db);
	~Transaction();
	Transaction(const Transaction&) = delete;
	Transaction& operator=(const Transaction&) = delete;
	void Commit();

private:
	Database& db;
	bool committed = false;
};
