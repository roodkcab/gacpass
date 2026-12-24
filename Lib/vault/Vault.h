#pragma once
#include "Sqlite.h"
#include <functional>
#include <map>
#include <memory>
#include <utility>
#include <vector>

// 可以直接显示给用户的错误，消息里不含任何条目内容
class VaultError : public std::runtime_error
{
public:
	enum class Code { WrongPassword, Corrupted, AlreadyExists, NotFound, Locked, InvalidInput };

	VaultError(Code _code, const std::string& message)
		: std::runtime_error(message), code(_code) {}
	Code GetCode() const { return code; }

private:
	Code code;
};

struct Reference
{
	std::string id;			// 空表示尚未保存
	int64_t type = 0;
	std::string content;
};

struct Entry
{
	std::string id;			// 空表示尚未保存
	std::string title;
	std::string username;
	std::string password;
	std::string googleKey;
	std::vector<Reference> references;
};

enum class RecordKind : int64_t { Entry = 1, Reference = 2 };

// 目录下有两个文件：
//   vault.json   主密码包裹的数据密钥
//   gacpass.db   用数据密钥整文件加密的数据库
class Vault
{
public:
	static bool Exists(const std::filesystem::path& dir);
	// fill 抛出异常时不留下保险库
	static std::unique_ptr<Vault> Create(const std::filesystem::path& dir, const std::string& password, const std::function<void(Vault&)>& fill = {});
	static std::unique_ptr<Vault> Unlock(const std::filesystem::path& dir, const std::string& password);
	// 只重新包裹数据密钥，不改动数据库
	static void ChangePassword(const std::filesystem::path& dir, const std::string& oldPassword, const std::string& newPassword);

	// website 非空时只返回有关联网址包含该内容的条目
	std::vector<Entry> List(const std::string& website = {});
	// 新建或更新；被覆盖的旧值进历史，消失的关联网址记墓碑。会填上新分配的 id
	void Save(Entry& entry);
	void Remove(const std::string& entryId);

	int64_t GetAutoLockMinutes();
	void SetAutoLockMinutes(int64_t minutes);

	// 旧库自增 id 与新记录的对应关系，只供导入和核对使用
	using LegacyMap = std::map<std::pair<RecordKind, int64_t>, std::string>;
	void AddLegacyId(RecordKind kind, int64_t legacyId, const std::string& recordId);
	LegacyMap GetLegacyMap();
	// entryId 为空表示不属于任何条目，旧库里可能存在这样的数据
	void SaveReference(const std::string& entryId, Reference& reference);
	// 全部关联网址及其所属条目的 id，按新增顺序
	std::vector<std::pair<std::string, Reference>> ListReferences();

private:
	friend struct VaultTestAccess;

	struct Stamp
	{
		int64_t hlc;
		std::string deviceId;
	};

	Vault(const std::filesystem::path& databasePath, Database::Mode mode, const Key256& key);
	void CreateSchema();
	void VerifyAllPages();
	Stamp NextStamp();
	std::string GetMeta(const std::string& name);
	void SetMeta(const std::string& name, const std::string& value);
	void SaveFields(std::string& recordId, RecordKind kind, const std::vector<std::pair<const char*, std::string>>& fields);
	void AddTombstone(const std::string& recordId);
	std::vector<std::string> ReferenceIds(const std::string& entryId);

	Database db;
};
