#include "LocalizedText.h"
#include "TagViewModel.h"
#include "Utf8.h"
#include <algorithm>
#include <iostream>

using namespace vl;
using namespace i18n;

namespace
{
	WString Trim(const WString& text)
	{
		std::wstring value = text.Buffer();
		constexpr const wchar_t* Spaces = L" \t\r\n\x3000";
		auto first = value.find_first_not_of(Spaces);
		if (first == std::wstring::npos) return L"";
		return value.substr(first, value.find_last_not_of(Spaces) - first + 1).c_str();
	}

	bool ContainsText(const WString& name, const WString& text)
	{
		return wcsstr(wlower(name).Buffer(), wlower(text).Buffer()) != nullptr;
	}
}

TagViewModel::TagViewModel(Ptr<Session> _session)
	: session(_session)
{
	session->Locking.Add([this]
	{
		// 界面马上要清空，只能写到标准错误
		if (!Commit()) std::cerr << ToUtf8(error) << "\n";
	});
	session->StateChanged.Add([this]
	{
		// 解锁时加载，锁定时清空
		filter = {};
		Refresh();
	});
	session->DataChanged.Add([this] { Refresh(removing); });
}

/***********************************************************************
读取
***********************************************************************/

void TagViewModel::Load()
{
	std::vector<Tag> allTags;
	std::vector<TagGroup> allGroups;
	std::map<std::string, std::set<std::string>> allEntries;
	std::set<std::string> collapsed;
	if (session->IsUnlocked())
	{
		auto& vault = session->GetVault();
		allTags = vault.ListTags();
		allGroups = vault.ListGroups();
		allEntries = vault.ListEntryTags();
		collapsed = vault.ListCollapsedGroups();
	}

	auto hasTag = [&](const std::string& id) { return std::ranges::contains(allTags, id, &Tag::id); };
	if (pending)
	{
		// 等待期间可能已在另一台设备上删除，这时不再继续，合并的条目才不会两个标签都没有
		bool valid = pending->kind == Pending::Kind::RemoveGroup ? std::ranges::contains(allGroups, pending->id, &TagGroup::id)
			: hasTag(pending->id) && (pending->kind != Pending::Kind::MergeTag || hasTag(pending->target));
		if (!valid) pending.reset();
	}
	if (pending)
	{
		auto& id = pending->id;
		switch (pending->kind)
		{
		case Pending::Kind::MergeTag:
		case Pending::Kind::RemoveTag:
			for (auto& [_, own] : allEntries)
			{
				if (own.erase(id) && pending->kind == Pending::Kind::MergeTag) own.insert(pending->target);
			}
			std::erase_if(allTags, [&](const Tag& tag) { return tag.id == id; });
			break;
		case Pending::Kind::RemoveGroup:
			std::erase_if(allGroups, [&](const TagGroup& group) { return group.id == id; });
			for (auto& tag : allTags) if (tag.group == id) tag.group = "";
			break;
		case Pending::Kind::TagCodes:
			for (auto& entryId : pending->entries)
			{
				if (auto entry = allEntries.find(entryId); entry != allEntries.end()) entry->second.insert(id);
			}
			break;
		}
	}
	allEntries.erase(removing);

	// 标签和分组各有多少条目，同一条目在一个分组里只算一次
	std::map<std::string, std::string> parents;
	for (auto& tag : allTags) parents[tag.id] = tag.group;
	std::map<std::string, vint> counts;
	for (auto& [_, own] : allEntries)
	{
		std::set<std::string> used = own;
		for (auto& id : own) used.insert(parents[id]);
		for (auto& id : used) counts[id]++;
	}

	std::vector<gacpass::Tag> newTags;
	std::map<WString, vint> names;
	for (auto& tag : allTags)
	{
		names[wlower(FromUtf8(tag.name))]++;
		newTags.push_back({ FromUtf8(tag.id), FromUtf8(tag.name), FromUtf8(tag.name), static_cast<vint>(tag.color), FromUtf8(tag.group), counts[tag.id] });
	}
	std::vector<gacpass::TagGroup> newGroups;
	for (auto& group : allGroups)
	{
		newGroups.push_back({ FromUtf8(group.id), FromUtf8(group.name), counts[group.id], collapsed.contains(group.id) });
	}
	for (auto& tag : newTags)
	{
		auto group = std::ranges::find(newGroups, tag.group, &gacpass::TagGroup::id);
		if (group != newGroups.end() && names[wlower(tag.name)] > 1) tag.label = group->name + L" / " + tag.name;
	}

	// 整个换掉，旧的名称随内存释放而清零
	tags = std::move(newTags);
	groups = std::move(newGroups);
	entryTags = std::move(allEntries);
	std::erase_if(filter.tags, [&](const WString& id) { return !Find(id); });
	if (!std::ranges::contains(groups, filter.group, &gacpass::TagGroup::id)) filter.group = L"";
}

bool TagViewModel::Update(const std::function<void(Vault&)>& action)
{
	WString message;
	auto attempt = [&](const std::function<void()>& step)
	{
		try
		{
			step();
		}
		catch (const std::exception& e)
		{
			if (message == L"") message = FromUtf8(e.what());
		}
	};
	if (action) attempt([&] { action(session->GetVault()); });
	// 没写成时也要重新读取，恢复成库里的样子
	attempt([&] { Load(); });
	if (error != message)
	{
		error = message;
		ErrorChanged();
	}
	Changed();
	return message == L"";
}

void TagViewModel::Refresh(const std::string& entryId)
{
	removing = entryId;
	Update({});
}

const std::set<std::string>& TagViewModel::TagsOf(const std::string& entryId)
{
	static const std::set<std::string> none;
	auto entry = entryTags.find(entryId);
	return entry == entryTags.end() ? none : entry->second;
}

const gacpass::Tag* TagViewModel::Find(const WString& id)
{
	auto tag = std::ranges::find(tags, id, &gacpass::Tag::id);
	return tag == tags.end() ? nullptr : &*tag;
}

WString TagViewModel::ScopeOf(const WString& group)
{
	return std::ranges::contains(groups, group, &gacpass::TagGroup::id) ? group : WString(L"");
}

const gacpass::Tag* TagViewModel::FindName(const WString& name, const WString& group, const WString& except)
{
	auto tag = std::ranges::find_if(tags, [&](const gacpass::Tag& tag) { return tag.id != except && tag.group == group && wlower(tag.name) == wlower(name); });
	return tag == tags.end() ? nullptr : &*tag;
}

const std::vector<gacpass::Tag>& TagViewModel::GetTags()
{
	return tags;
}

const std::vector<gacpass::TagGroup>& TagViewModel::GetGroups()
{
	return groups;
}

vint TagViewModel::GetTotalCount()
{
	return static_cast<vint>(entryTags.size());
}

vint TagViewModel::GetUntaggedCount()
{
	return std::ranges::count_if(entryTags, [](auto& entry) { return entry.second.empty(); });
}

std::vector<gacpass::Tag> TagViewModel::GetCodeTags(Ptr<gacpass::ICode> code)
{
	auto& own = TagsOf(ToUtf8(code->GetId()));
	std::vector<gacpass::Tag> result;
	for (auto& tag : tags) if (own.contains(ToUtf8(tag.id))) result.push_back(tag);
	return result;
}

/***********************************************************************
筛选
***********************************************************************/

bool TagViewModel::IsVisible(const std::string& entryId)
{
	auto& own = TagsOf(entryId);
	if (filter.untagged) return own.empty();
	if (filter.group != L"")
	{
		return std::ranges::any_of(tags, [&](const gacpass::Tag& tag) { return tag.group == filter.group && own.contains(ToUtf8(tag.id)); });
	}
	return std::ranges::all_of(filter.tags, [&](const WString& id) { return own.contains(ToUtf8(id)); });
}

bool TagViewModel::HasTagNamed(const std::string& entryId, const WString& text)
{
	auto& own = TagsOf(entryId);
	// 后两个是中文输入法下按同一个键打出来的
	std::wstring value = text.Buffer();
	auto split = value.find_first_of(L"/／、");
	return std::ranges::any_of(tags, [&](const gacpass::Tag& tag)
	{
		if (!own.contains(ToUtf8(tag.id))) return false;
		if (ContainsText(tag.name, text)) return true;
		if (split == std::wstring::npos) return false;
		auto group = std::ranges::find(groups, tag.group, &gacpass::TagGroup::id);
		return group != groups.end() && ContainsText(group->name, value.substr(0, split).c_str()) && ContainsText(tag.name, value.substr(split + 1).c_str());
	});
}

const gacpass::TagFilter& TagViewModel::GetFilter()
{
	return filter;
}

void TagViewModel::ShowAll()
{
	filter = {};
	Changed();
}

void TagViewModel::ShowUntagged()
{
	filter = { {}, L"", !filter.untagged };
	Changed();
}

void TagViewModel::ShowTag(const WString& id, bool combine)
{
	auto selected = filter.tags;
	bool on = std::ranges::contains(selected, id);
	if (!combine)
	{
		// 点唯一选中的标签是取消，否则只看它
		on = on && selected.size() == 1;
		selected.clear();
	}
	if (on) std::erase(selected, id);
	else selected.push_back(id);
	filter = { selected, L"", false };
	Changed();
}

void TagViewModel::ShowGroup(const WString& id)
{
	filter = { {}, filter.group == id ? WString(L"") : id, false };
	Changed();
}

/***********************************************************************
撤销
***********************************************************************/

bool TagViewModel::Commit()
{
	if (!pending) return true;
	auto operation = std::move(*pending);
	pending.reset();
	return Update([&](Vault& vault)
	{
		switch (operation.kind)
		{
		case Pending::Kind::RemoveTag: vault.RemoveTag(operation.id); break;
		case Pending::Kind::MergeTag: vault.MergeTag(operation.id, operation.target); break;
		case Pending::Kind::RemoveGroup: vault.RemoveGroup(operation.id); break;
		case Pending::Kind::TagCodes: vault.SetTagged(operation.entries, operation.id, true); break;
		}
	});
}

void TagViewModel::Write(const std::function<void(Vault&)>& action)
{
	if (Commit()) Update(action);
}

void TagViewModel::Defer(Pending::Kind kind, const WString& id, const WString& target, std::vector<std::string> entries, const WString& label)
{
	Pending next{ kind, ToUtf8(id), ToUtf8(target), std::move(entries), label, session->Now() };
	// 锁定时 Write 报错，不会留下等待的操作
	Write([&](Vault&) { pending = std::move(next); });
}

void TagViewModel::CheckTime()
{
	// 时钟精确到秒，相差超过 6 才保证真正过了 6 秒
	if (pending && session->Now() - pending->since > UndoSeconds) Commit();
}

WString TagViewModel::GetUndoMessage()
{
	if (!pending) return {};
	switch (pending->kind)
	{
	case Pending::Kind::RemoveTag: return T(Id::RemovedTag, pending->label);
	case Pending::Kind::MergeTag: return T(Id::Merged, pending->label);
	case Pending::Kind::RemoveGroup: return T(Id::RemovedGroup);
	case Pending::Kind::TagCodes: return Quantity({ Id::TaggedOne, Id::TaggedMany }, static_cast<vint>(pending->entries.size()), pending->label);
	}
	return {};
}

void TagViewModel::Undo()
{
	if (!pending) return;
	pending.reset();
	Update({});
}

WString TagViewModel::GetError()
{
	return error;
}

/***********************************************************************
标签
***********************************************************************/

std::vector<gacpass::Tag> TagViewModel::Suggest(const WString& text, Ptr<gacpass::ICode> code)
{
	auto name = Trim(text);
	auto own = code ? TagsOf(ToUtf8(code->GetId())) : std::set<std::string>();
	std::vector<gacpass::Tag> result;
	for (auto& tag : tags) if (!own.contains(ToUtf8(tag.id)) && ContainsText(tag.name, name)) result.push_back(tag);
	return result;
}

bool TagViewModel::IsNewName(const WString& text)
{
	auto name = Trim(text);
	return name != L"" && std::ranges::none_of(tags, [&](const gacpass::Tag& tag) { return wlower(tag.name) == wlower(name); });
}

bool TagViewModel::HasTag(const WString& name, const WString& group)
{
	return FindName(Trim(name), ScopeOf(group)) != nullptr;
}

gacpass::Tag TagViewModel::DraftTag(const WString& text, const std::vector<gacpass::Tag>& pending)
{
	auto name = Trim(text);
	vint color = 0;
	while (color < TagColorCount - 1 && (std::ranges::contains(tags, color, &gacpass::Tag::color)
		|| std::ranges::contains(pending, color, &gacpass::Tag::color))) color++;
	return { L"", name, name, color };
}

WString TagViewModel::AddTag(const WString& value, const WString& group)
{
	auto name = Trim(value);
	if (name == L"") return L"";
	if (auto existing = FindName(name, ScopeOf(group))) return existing->id;
	// 第一种还没用过的颜色，都用过就用最后一种
	auto color = DraftTag(name, {}).color;
	std::string id;
	Write([&, group = ToUtf8(group)](Vault& vault) { id = vault.AddTag(ToUtf8(name), color, group); });
	return FromUtf8(id);
}

void TagViewModel::Merge(const WString& id, const gacpass::Tag& target)
{
	Defer(Pending::Kind::MergeTag, id, target.id, {}, target.label);
}

void TagViewModel::RenameTag(const WString& id, const WString& value)
{
	auto name = Trim(value);
	auto tag = Find(id);
	// 没改字时，即使分组里因同步或解散留有同名的也不合并
	if (name == L"" || !tag || tag->name == name) return;
	if (auto same = FindName(name, tag->group, id)) return Merge(id, *same);
	Write([&, id = ToUtf8(id)](Vault& vault) { vault.RenameTag(id, ToUtf8(name)); });
}

void TagViewModel::SetTagColor(const WString& id, vint color)
{
	Write([id = ToUtf8(id), color](Vault& vault) { vault.SetTagColor(id, color); });
}

void TagViewModel::MoveTag(const WString& id, const WString& group, const WString& before)
{
	auto tag = Find(id);
	auto scope = ScopeOf(group);
	if (tag && tag->group != scope)
	{
		if (auto same = FindName(tag->name, scope, id)) return Merge(id, *same);
	}
	Write([id = ToUtf8(id), group = ToUtf8(group), before = ToUtf8(before)](Vault& vault) { vault.MoveTag(id, group, before); });
}

void TagViewModel::RemoveTag(const WString& id)
{
	if (auto tag = Find(id)) Defer(Pending::Kind::RemoveTag, id, L"", {}, tag->label);
}

void TagViewModel::SetTagged(Ptr<gacpass::ICode> code, const WString& id, bool tagged)
{
	Write([&, id = ToUtf8(id)](Vault& vault) { vault.SetTagged({ ToUtf8(code->GetId()) }, id, tagged); });
}

void TagViewModel::TagCodes(const std::vector<Ptr<gacpass::ICode>>& codes, const WString& id)
{
	auto tag = Find(id);
	if (!tag) return;
	std::vector<std::string> entries;
	for (auto& code : codes) entries.push_back(ToUtf8(code->GetId()));
	Defer(Pending::Kind::TagCodes, id, L"", std::move(entries), tag->label);
}

/***********************************************************************
分组
***********************************************************************/

WString TagViewModel::AddGroup(const WString& value)
{
	auto name = Trim(value);
	if (name == L"") return L"";
	std::string id;
	Write([&](Vault& vault) { id = vault.AddGroup(ToUtf8(name)); });
	return FromUtf8(id);
}

void TagViewModel::RenameGroup(const WString& id, const WString& value)
{
	auto name = Trim(value);
	auto group = std::ranges::find(groups, id, &gacpass::TagGroup::id);
	if (name == L"" || group == groups.end() || group->name == name) return;
	Write([&, id = ToUtf8(id)](Vault& vault) { vault.RenameGroup(id, ToUtf8(name)); });
}

void TagViewModel::MoveGroup(const WString& id, bool up)
{
	auto index = std::ranges::find(groups, id, &gacpass::TagGroup::id) - groups.begin();
	auto count = std::ssize(groups);
	if (index == count || index == (up ? 0 : count - 1)) return;
	auto next = up ? index - 1 : index + 2;
	auto before = next < count ? groups[next].id : WString(L"");
	Write([&, id = ToUtf8(id)](Vault& vault) { vault.MoveGroup(id, ToUtf8(before)); });
}

void TagViewModel::SetCollapsed(const WString& id, bool collapsed)
{
	// 只影响显示，不必让等待撤销的操作提前生效
	Update([&](Vault& vault) { vault.SetGroupCollapsed(ToUtf8(id), collapsed); });
}

void TagViewModel::RemoveGroup(const WString& id)
{
	Defer(Pending::Kind::RemoveGroup, id, L"", {}, L"");
}
