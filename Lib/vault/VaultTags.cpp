#include "Vault.h"
#include "Utf8.h"
#include <algorithm>

namespace
{
	const std::string CollapsedPrefix = "collapsed:";

	template<typename T>
	std::vector<std::string> Ids(const std::vector<T>& items)
	{
		std::vector<std::string> ids;
		for (auto& item : items) ids.push_back(item.id);
		return ids;
	}

	template<typename T>
	bool Contains(const std::vector<T>& items, const std::string& id)
	{
		return std::ranges::any_of(items, [&](const T& item) { return item.id == id; });
	}

	void MoveBefore(std::vector<std::string>& ids, const std::string& id, const std::string& before)
	{
		std::erase(ids, id);
		ids.insert(std::ranges::find(ids, before), id);
	}

	void CheckColor(int64_t color)
	{
		if (color < 0 || color >= TagColorCount) throw VaultError(VaultError::Code::InvalidInput, "Unknown tag color.");
	}

	void CheckGroupName(const std::string& name)
	{
		if (name.empty()) throw VaultError(VaultError::Code::InvalidInput, "The group name should not be empty.");
	}
}

/***********************************************************************
读取
***********************************************************************/

std::vector<Tag> Vault::ListTags()
{
	auto groups = ListGroups();
	std::vector<Tag> tags;
	auto query = db.Prepare(
		"SELECT r.id, name.value, color.value, parent.value FROM records r "
		"JOIN fields name ON name.record_id = r.id AND name.name = 'name' "
		"JOIN fields color ON color.record_id = r.id AND color.name = 'color' "
		"JOIN fields parent ON parent.record_id = r.id AND parent.name = 'group' "
		"JOIN fields position ON position.record_id = r.id AND position.name = 'position' "
		"WHERE r.kind = 3 AND r.id NOT IN (SELECT record_id FROM tombstones) "
		"ORDER BY CAST(position.value AS INTEGER), r.id");
	while (query.Step())
	{
		auto group = query.Text(3);
		tags.push_back({ query.Text(0), query.Text(1), query.Int(2), Contains(groups, group) ? group : "" });
	}
	return tags;
}

std::vector<TagGroup> Vault::ListGroups()
{
	std::vector<TagGroup> groups;
	auto query = db.Prepare(
		"SELECT r.id, name.value FROM records r "
		"JOIN fields name ON name.record_id = r.id AND name.name = 'name' "
		"JOIN fields position ON position.record_id = r.id AND position.name = 'position' "
		"WHERE r.kind = 4 AND r.id NOT IN (SELECT record_id FROM tombstones) "
		"ORDER BY CAST(position.value AS INTEGER), r.id");
	while (query.Step()) groups.push_back({ query.Text(0), query.Text(1) });
	return groups;
}

std::map<std::string, std::set<std::string>> Vault::ListEntryTags()
{
	std::set<std::string> tags;
	for (auto& tag : ListTags()) tags.insert(tag.id);
	std::map<std::string, std::set<std::string>> result;
	auto query = db.Prepare(
		"SELECT e.id, substr(f.name, length(?1) + 1) FROM live_entries e "
		"LEFT JOIN fields f ON f.record_id = e.id AND substr(f.name, 1, length(?1)) = ?1 AND f.value = '1'");
	query.Bind(1, std::string(TagFieldPrefix));
	while (query.Step())
	{
		auto& entry = result[query.Text(0)];
		auto tag = query.Text(1);
		if (tags.contains(tag)) entry.insert(tag);
	}
	return result;
}

void Vault::RequireTag(const std::string& id)
{
	if (!Contains(ListTags(), id)) throw VaultError(VaultError::Code::NotFound, "This tag has been deleted on another device.");
}

void Vault::RequireGroup(const std::string& id)
{
	if (!Contains(ListGroups(), id)) throw VaultError(VaultError::Code::NotFound, "This group has been deleted on another device.");
}

void Vault::CheckTagName(const std::string& id, const std::string& name, const std::string& group)
{
	if (name.empty()) throw VaultError(VaultError::Code::InvalidInput, "The tag name should not be empty.");
	auto lower = vl::wlower(FromUtf8(name));
	// 分组已删除时按不分组算，和 ListTags 一致
	auto scope = Contains(ListGroups(), group) ? group : "";
	for (auto& tag : ListTags())
	{
		if (tag.id != id && tag.group == scope && vl::wlower(FromUtf8(tag.name)) == lower) throw VaultError(VaultError::Code::AlreadyExists, "There is already a tag with this name.");
	}
}

/***********************************************************************
标签
***********************************************************************/

// 全部标签共用一个次序，分组内的先后也由它决定。值没变的不会写入
void Vault::SaveOrder(RecordKind kind, const std::vector<std::string>& ids)
{
	for (size_t i = 0; i < ids.size(); i++)
	{
		auto id = ids[i];
		SaveFields(id, kind, { { "position", std::to_string(i) } });
	}
}

std::string Vault::AddTag(const std::string& name, int64_t color, const std::string& group)
{
	CheckColor(color);
	Transaction transaction(db);
	CheckTagName("", name, group);
	auto ids = Ids(ListTags());
	std::string id;
	SaveFields(id, RecordKind::Tag, {
		{ "name", name },
		{ "color", std::to_string(color) },
		{ "group", group },
		{ "position", std::to_string(ids.size()) },
	});
	// 删除过标签时，前面的位置可能比个数大
	ids.push_back(id);
	SaveOrder(RecordKind::Tag, ids);
	transaction.Commit();
	return id;
}

void Vault::RenameTag(const std::string& id, const std::string& name)
{
	Transaction transaction(db);
	RequireTag(id);
	auto tags = ListTags();
	CheckTagName(id, name, std::ranges::find(tags, id, &Tag::id)->group);
	auto recordId = id;
	SaveFields(recordId, RecordKind::Tag, { { "name", name } });
	transaction.Commit();
}

void Vault::SetTagColor(const std::string& id, int64_t color)
{
	CheckColor(color);
	Transaction transaction(db);
	RequireTag(id);
	auto recordId = id;
	SaveFields(recordId, RecordKind::Tag, { { "color", std::to_string(color) } });
	transaction.Commit();
}

void Vault::MoveTag(const std::string& id, const std::string& group, const std::string& before)
{
	Transaction transaction(db);
	RequireTag(id);
	auto recordId = id;
	SaveFields(recordId, RecordKind::Tag, { { "group", group } });
	auto ids = Ids(ListTags());
	MoveBefore(ids, id, before);
	SaveOrder(RecordKind::Tag, ids);
	transaction.Commit();
}

void Vault::MergeTag(const std::string& id, const std::string& target)
{
	Transaction transaction(db);
	RequireTag(id);
	std::vector<std::string> entryIds;
	for (auto& [entryId, tags] : ListEntryTags())
	{
		if (tags.contains(id)) entryIds.push_back(entryId);
	}
	SetTagged(entryIds, target, true);
	AddTombstone(id);
	transaction.Commit();
}

void Vault::RemoveTag(const std::string& id)
{
	Transaction transaction(db);
	RequireTag(id);
	AddTombstone(id);
	transaction.Commit();
}

void Vault::SetTagged(const std::vector<std::string>& entryIds, const std::string& tagId, bool tagged)
{
	Transaction transaction(db);
	RequireTag(tagId);
	auto field = std::string(TagFieldPrefix) + tagId;
	// 每个条目各有自己的时间戳，条目再多也能分批同步
	for (auto entryId : entryIds) SaveFields(entryId, RecordKind::Entry, { { field.c_str(), tagged ? "1" : "" } });
	transaction.Commit();
}

/***********************************************************************
分组
***********************************************************************/

std::string Vault::AddGroup(const std::string& name)
{
	CheckGroupName(name);
	Transaction transaction(db);
	auto ids = Ids(ListGroups());
	std::string id;
	SaveFields(id, RecordKind::Group, {
		{ "name", name },
		{ "position", std::to_string(ids.size()) },
	});
	ids.push_back(id);
	SaveOrder(RecordKind::Group, ids);
	transaction.Commit();
	return id;
}

void Vault::RenameGroup(const std::string& id, const std::string& name)
{
	CheckGroupName(name);
	Transaction transaction(db);
	RequireGroup(id);
	auto recordId = id;
	SaveFields(recordId, RecordKind::Group, { { "name", name } });
	transaction.Commit();
}

void Vault::MoveGroup(const std::string& id, const std::string& before)
{
	Transaction transaction(db);
	RequireGroup(id);
	auto ids = Ids(ListGroups());
	MoveBefore(ids, id, before);
	SaveOrder(RecordKind::Group, ids);
	transaction.Commit();
}

void Vault::RemoveGroup(const std::string& id)
{
	Transaction transaction(db);
	RequireGroup(id);
	AddTombstone(id);
	transaction.Commit();
}

std::set<std::string> Vault::ListCollapsedGroups()
{
	std::set<std::string> result;
	auto query = db.Prepare("SELECT substr(name, length(?1) + 1) FROM meta WHERE substr(name, 1, length(?1)) = ?1");
	query.Bind(1, CollapsedPrefix);
	while (query.Step()) result.insert(query.Text(0));
	return result;
}

void Vault::SetGroupCollapsed(const std::string& id, bool collapsed)
{
	if (collapsed) SetMeta(CollapsedPrefix + id, "1");
	else db.Prepare("DELETE FROM meta WHERE name = ?").Bind(1, CollapsedPrefix + id).Run();
}

/***********************************************************************
旧分类迁移
***********************************************************************/

// 有“服务器”“数据库”类型网址的条目加上同名标签，每个库只做一次。网址的类型不动
void Vault::MigrateHostTypes()
{
	const std::string Done = "host_types_migrated";
	{
		auto query = db.Prepare("SELECT 1 FROM meta WHERE name = ?");
		if (query.Bind(1, Done).Step()) return;
	}

	// id 是固定的，各台设备迁移后同步时才会合成一个
	const struct { int64_t type; const char* id; const char* name; } tags[] = {
		{ 1, "f559e1e1-bb50-4a42-b650-36b4713cbeeb", "服务器" },
		{ 2, "f6d5e14c-c17c-40dd-aa58-23e61d4283ab", "数据库" },
	};
	// 用最早的时间写入：另一台设备可能先升级，用户在那边改名、去掉过标签，晚做的迁移不能盖掉。
	// 设备 ID 是新的：以本机 ID 写这么早的版本，对方会以为早已收到
	auto deviceId = NewUuid();
	int64_t hlc = 1;
	std::vector<Version> versions;
	auto entries = List();
	for (int64_t i = 0; i < std::ssize(tags); i++)
	{
		auto& tag = tags[i];
		auto before = versions.size();
		for (auto& entry : entries)
		{
			if (std::ranges::none_of(entry.references, [&](const Reference& reference) { return reference.type == tag.type; })) continue;
			versions.push_back({ RecordKind::Entry, entry.id, std::string(TagFieldPrefix) + tag.id, "1", hlc++, deviceId });
		}
		if (versions.size() == before) continue;
		for (auto& [name, value] : std::initializer_list<std::pair<const char*, std::string>>{
			{ "name", tag.name }, { "color", std::to_string(i) }, { "group", "" }, { "position", std::to_string(i) } })
		{
			versions.push_back({ RecordKind::Tag, tag.id, name, value, hlc, deviceId });
		}
		hlc++;
	}
	Transaction transaction(db);
	Merge(versions);
	SetMeta(Done, "1");
	transaction.Commit();
}
