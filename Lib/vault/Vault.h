#pragma once
#include "Sqlite.h"
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string_view>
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
	bool operator==(const Reference&) const = default;
	std::string id;			// 空表示尚未保存
	int64_t type = 0;
	std::string content;
};

struct Entry
{
	bool operator==(const Entry&) const = default;
	std::string id;			// 空表示尚未保存
	std::string title;
	std::string username;
	std::string password;
	std::string googleKey;
	std::vector<Reference> references;
};

// 图标配色的组数，标签的颜色是其中一组的序号
constexpr int64_t TagColorCount = 8;

struct Tag
{
	std::string id;
	std::string name;
	int64_t color = 0;
	std::string group;		// 空表示不分组
};

// A pending entry and its tag changes share one savepoint.
struct EntryChanges
{
	std::string newId;
	std::vector<Tag> add;
	std::vector<std::string> remove;
};

struct TagGroup
{
	std::string id;
	std::string name;
};

enum class RecordKind : int64_t { Entry = 1, Reference = 2, Tag = 3, Group = 4 };

// 条目的每个标签各占一个字段，名字是这个前缀加标签 id，值为 1 表示有、空表示没有
constexpr std::string_view TagFieldPrefix = "tag:";

// 单个字段值的字节数上限，同步消息的上限据此确定
constexpr size_t MaxValueSize = 1024 * 1024;

// 某个字段的一个版本；name 为空表示删除该记录的墓碑
struct Version
{
	RecordKind kind = RecordKind::Entry;
	std::string recordId;
	std::string name;
	std::string value;
	int64_t hlc = 0;
	std::string deviceId;
};

// 设备 ID -> 已有的该设备所写版本的最大 HLC
using VersionVector = std::map<std::string, int64_t>;

struct MergeResult
{
	bool changed = false;
	size_t rejected = 0;	// 时间超前太多而拒收的条数
};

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
	// 给出 base（开始编辑时的内容）时只写相对它改过的部分，期间同步来的改动不会被盖掉
	void Save(Entry& entry, const Entry* base = nullptr, const EntryChanges& changes = {});
	void Remove(const std::string& entryId);

	// 标签和分组。列表按排序；指向已删除标签或分组的引用当作没有
	std::vector<Tag> ListTags();
	std::vector<TagGroup> ListGroups();
	// 每个条目的标签 id，没有标签的条目也在内
	std::map<std::string, std::set<std::string>> ListEntryTags();
	// 新建的排在最后，返回分配的 id。同一分组里的标签不能同名，不分大小写；不分组的算一组
	std::string AddTag(const std::string& name, int64_t color, const std::string& group);
	void RenameTag(const std::string& id, const std::string& name);
	void SetTagColor(const std::string& id, int64_t color);
	// 放进分组并排在 before 前面，before 为空则排在最后
	void MoveTag(const std::string& id, const std::string& group, const std::string& before);
	// 条目改挂 target，再删除 id
	void MergeTag(const std::string& id, const std::string& target);
	void RemoveTag(const std::string& id);
	void SetTagged(const std::vector<std::string>& entryIds, const std::string& tagId, bool tagged);
	std::string AddGroup(const std::string& name);
	void RenameGroup(const std::string& id, const std::string& name);
	void MoveGroup(const std::string& id, const std::string& before);
	// 组内的标签变成不分组
	void RemoveGroup(const std::string& id);
	// 折叠状态只属于这台设备，不同步
	std::set<std::string> ListCollapsedGroups();
	void SetGroupCollapsed(const std::string& id, bool collapsed);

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

	// 以下供同步使用。全部版本构成只增集合：HLC 最大的是当前值，其余在历史里，因此合并与顺序、次数无关
	std::string GetDeviceId();
	VersionVector GetVersionVector();
	// 对方还没有的版本，按 HLC 从小到大
	std::vector<Version> VersionsSince(const VersionVector& known);
	MergeResult Merge(const std::vector<Version>& versions);
	// 数据每次改动后都会变大
	int64_t GetChangeCount();
	// 只属于本机的设置，和条目一起加密保存。写入空值表示删除该项
	enum class Scope { Sync, Browser };
	using Settings = std::map<std::string, std::string>;
	Settings GetLocalSettings(Scope scope);
	void SetLocalSettings(Scope scope, const Settings& settings);

private:
	friend struct VaultTestAccess;

	struct Stamp
	{
		int64_t hlc;
		std::string deviceId;
	};

	Vault(const std::filesystem::path& databasePath, Database::Mode mode, const Key256& key);
	static int64_t NowMilliseconds();
	void CreateSchema();
	void VerifyAllPages();
	Stamp NextStamp();
	std::string GetMeta(const std::string& name);
	void SetMeta(const std::string& name, const std::string& value);
	void SaveFields(std::string& recordId, RecordKind kind, const std::vector<std::pair<const char*, std::string>>& fields, const std::string& newId = {});
	void AddTombstone(const std::string& recordId);
	std::vector<std::string> ReferenceIds(const std::string& entryId);
	void MigrateHostTypes();
	void RequireTag(const std::string& id);
	void RequireGroup(const std::string& id);
	// 名称为空，或分组里有 id 以外的同名标签时报错
	void CheckTagName(const std::string& id, const std::string& name, const std::string& group);
	void SaveOrder(RecordKind kind, const std::vector<std::string>& ids);

	Database db;
};
