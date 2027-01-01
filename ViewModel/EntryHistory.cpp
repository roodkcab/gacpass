#include "LocalizedText.h"
#include "Utf8.h"
#include "EntryHistory.h"
#include <algorithm>
#include <map>
#include <set>

using namespace i18n;

namespace
{
	// 保存一次会写入条目和多个网址，各有自己的时间，相隔这么近的算同一次
	constexpr int64_t SameSaveMilliseconds = 2000;

	Id Describe(const Version& version, const std::string* previous)
	{
		if (version.kind == RecordKind::Reference)
		{
			if (version.name.empty()) return Id::RemovedSite;
			return previous ? Id::ChangedSite : Id::AddedSite;
		}
		if (!previous) return Id::Created;
		if (version.name == "title") return Id::ChangedName;
		if (version.name == "username") return Id::ChangedUser;
		if (version.name == "password") return Id::ChangedPassword;
		if (previous->empty()) return Id::AddedCode;
		return version.value.empty() ? Id::RemovedCode : Id::ChangedCode;
	}
}

std::vector<gacpass::Change> EntryHistory(const std::vector<Version>& versions, const std::string& entryId, const std::string& deviceId)
{
	std::set<std::string> records{ entryId };
	for (auto& version : versions)
	{
		if (version.kind == RecordKind::Reference && version.name == "entry" && version.value == entryId) records.insert(version.recordId);
	}

	struct Save
	{
		int64_t time;
		std::string deviceId;
		std::vector<Id> changes;
	};
	std::vector<Save> saves;
	std::map<std::pair<std::string, std::string>, std::string> values;
	for (auto& version : versions)
	{
		// 标签增减不算条目的修改
		if (!records.contains(version.recordId) || version.name.starts_with(TagFieldPrefix)) continue;
		auto [value, isNew] = values.try_emplace({ version.recordId, version.name });
		auto change = Describe(version, isNew ? nullptr : &value->second);
		value->second = version.value;

		int64_t time = version.hlc >> 16;
		if (saves.empty() || saves.back().deviceId != version.deviceId || time - saves.back().time > SameSaveMilliseconds)
		{
			saves.push_back({ time, version.deviceId, {} });
		}
		auto& changes = saves.back().changes;
		if (std::find(changes.begin(), changes.end(), change) == changes.end()) changes.push_back(change);
	}

	std::vector<gacpass::Change> result;
	for (auto save = saves.rbegin(); save != saves.rend(); save++)
	{
		std::string text;
		if (save->changes.front() == Id::Created)
		{
			// 新增时填的网址不另外列出
			text = ToUtf8(T(Id::Created));
		}
		else
		{
			for (auto& change : save->changes) text += (text.empty() ? "" : ToUtf8(T(Id::Separator))) + ToUtf8(T(change));
		}
		result.push_back({ save->time, text, save->deviceId == deviceId });
	}
	return result;
}
