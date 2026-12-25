#include "CodeBookViewModel.h"
#include "Code.h"
#include "EditCodeViewModel.h"
#include "EntryHistory.h"
#include "SettingsViewModel.h"
#include "SyncViewModel.h"
#include "Totp.h"
#include "Utf8.h"
#include <algorithm>
#include <iostream>

using namespace vl;
using namespace vl::reflection::description;

namespace
{
	std::vector<WString> SplitWords(const WString& text)
	{
		std::vector<WString> words;
		std::wstring word;
		for (auto c : std::wstring(text.Buffer()) + L' ')
		{
			if (!wcschr(L" \t\r\n\x3000", c)) word += c;
			else if (!word.empty()) words.push_back(std::exchange(word, {}).c_str());
		}
		return words;
	}
}

CodeBookViewModel::CodeBookViewModel(Ptr<Session> _session, Ptr<IClipboard> _clipboard, Ptr<TagViewModel> _tags)
	: session(_session)
	, tags(_tags)
	, clipboard(_clipboard)
{
	session->Locking.Add([this]
	{
		if (removal)
		{
			CommitRemoval();
			// 界面马上要清空，只能写到标准错误
			if (error != L"") std::cerr << ToUtf8(error) << "\n";
		}
		clipboard.Clear();
	});
	session->StateChanged.Add([this]
	{
		// 解锁时加载，锁定时清空
		SetSelectedCode(nullptr);
		ClearSearch();
		LoadEntries();
		SyncStatusChanged();
	});
	session->DataChanged.Add([this] { LoadEntries(); });
	session->SyncChanged.Add([this] { SyncStatusChanged(); });
	// 锁定时等 StateChanged 清空，不用旧条目更新列表
	tags->Changed.Add([this] { if (session->IsUnlocked()) UpdateCodes(); });
}

void CodeBookViewModel::LoadEntries()
{
	Run([this]
	{
		entries = session->IsUnlocked() ? session->GetVault().List() : std::vector<Entry>();
	});
	UpdateCodes();
}

bool CodeBookViewModel::IsVisible(const Entry& entry, const std::vector<WString>& words)
{
	if (removal && removal->id == entry.id) return false;
	auto& references = entry.references;
	if (filter && std::ranges::none_of(references, [&](auto& r) { return r.type == static_cast<int64_t>(filter.Value()); })) return false;
	if (!tags->IsVisible(entry.id)) return false;
	auto content = entry.title + '\n' + entry.username;
	for (auto& reference : references) content += '\n' + reference.content;
	auto text = wlower(FromUtf8(content));
	return std::ranges::all_of(words, [&](const WString& word)
	{
		return word[0] == L'#' ? tags->HasTagNamed(entry.id, word.Buffer() + 1) : wcsstr(text.Buffer(), word.Buffer()) != nullptr;
	});
}

void CodeBookViewModel::UpdateCodes()
{
	// 载入和保存后，条目里都可能有同步或旧库带来的未知类型，界面上当作网站。保存时只写改过的部分，库里的原值不变
	for (auto& entry : entries)
	{
		for (auto& reference : entry.references)
		{
			if (reference.type < 0 || reference.type > static_cast<int64_t>(gacpass::HostType::Database)) reference.type = 0;
		}
	}
	auto words = SplitWords(wlower(search));
	vint count = 0;
	for (auto& entry : entries)
	{
		if (!IsVisible(entry, words)) continue;
		auto id = FromUtf8(entry.id);
		vint index = count++;
		vint current = index;
		while (current < codes.Count() && codes[current]->GetId() != id) current++;
		if (current == codes.Count())
		{
			codes.Insert(index, Ptr(new Code(entry)));
			continue;
		}
		auto code = codes[current];
		code->Update(Ptr(new Code(entry)));
		if (current == index)
		{
			codes.NotifyUpdate(index);
		}
		else
		{
			// 因改名或筛选而换了位置
			codes.RemoveAt(current);
			codes.Insert(index, code);
		}
	}
	while (codes.Count() > count) codes.RemoveAt(codes.Count() - 1);
	if (!selectedCode || !codes.Contains(selectedCode.Obj())) SetSelectedCode(codes.Count() ? codes[0] : nullptr);
}

void CodeBookViewModel::SelectId(const WString& id)
{
	for (auto code : codes)
	{
		if (code->GetId() == id) SetSelectedCode(code);
	}
}

void CodeBookViewModel::ClearSearch()
{
	filter = Filter();
	search = L"";
	tags->ShowAll();
	SearchChanged();
}

void CodeBookViewModel::Run(const std::function<void()>& action)
{
	WString message;
	try
	{
		action();
	}
	catch (const std::exception& e)
	{
		message = FromUtf8(e.what());
	}
	if (error != message)
	{
		error = message;
		ErrorChanged();
	}
}

void CodeBookViewModel::RefreshGoogleCodes(int64_t unixTime)
{
	int64_t step = unixTime / TotpPeriod;
	if (totpStep == step) return;
	totpStep = step;
	for (vint i = 0; i < codes.Count(); i++)
	{
		if (codes[i]->GetGoogleKey() != L"") codes.NotifyUpdate(i);
	}
}

Ptr<IValueObservableList> CodeBookViewModel::GetCodes()
{
	return GetValueCollectionFromCollection<IValueObservableList, IValueObservableList, ValueObservableListWrapper>(&codes);
}

Ptr<gacpass::ICode> CodeBookViewModel::GetSelectedCode()
{
	return selectedCode;
}

void CodeBookViewModel::SetSelectedCode(Ptr<gacpass::ICode> value)
{
	if (selectedCode != value)
	{
		selectedCode = value;
		SelectedCodeChanged();
	}
}

WString CodeBookViewModel::GetSearch()
{
	return search;
}

void CodeBookViewModel::SetSearch(const WString& value)
{
	if (search == value) return;
	search = value;
	SearchChanged();
	UpdateCodes();
}

gacpass::ICodeBookViewModel::Filter CodeBookViewModel::GetFilter()
{
	return filter;
}

void CodeBookViewModel::SetFilter(Filter value)
{
	filter = value;
	UpdateCodes();
}

vint CodeBookViewModel::GetCount(Filter type)
{
	return std::ranges::count_if(entries, [&](const Entry& entry)
	{
		if (removal && removal->id == entry.id) return false;
		return !type || std::ranges::any_of(entry.references, [&](auto& r) { return r.type == static_cast<int64_t>(type.Value()); });
	});
}

std::vector<gacpass::Change> CodeBookViewModel::GetHistory(Ptr<gacpass::ICode> code)
{
	std::vector<gacpass::Change> history;
	Run([&]
	{
		auto& vault = session->GetVault();
		history = EntryHistory(vault.VersionsSince({}), ToUtf8(code->GetId()), vault.GetDeviceId());
	});
	return history;
}

WString CodeBookViewModel::GetError()
{
	return error;
}

WString CodeBookViewModel::GetSyncStatus()
{
	return session->IsUnlocked() ? FromUtf8(session->GetSync().GetSummary()) : WString(L"");
}

Ptr<gacpass::IEditCodeViewModel> CodeBookViewModel::CreateEditCodeViewModel()
{
	return Ptr(new EditCodeViewModel(session));
}

Ptr<gacpass::ISettingsViewModel> CodeBookViewModel::CreateSettingsViewModel()
{
	return Ptr(new SettingsViewModel(session));
}

Ptr<gacpass::ISyncViewModel> CodeBookViewModel::CreateSyncViewModel()
{
	return Ptr(new SyncViewModel(session));
}

void CodeBookViewModel::Lock()
{
	session->Lock();
}

void CodeBookViewModel::AddCode(Ptr<gacpass::ICode> code)
{
	auto entry = code.Cast<Code>()->ToEntry();
	Run([&] { session->GetVault().Save(entry); });
	if (error != L"") return;
	entries.push_back(entry);
	ClearSearch();
	tags->Refresh();
	SelectId(FromUtf8(entry.id));
}

void CodeBookViewModel::UpdateCode(Ptr<gacpass::ICode> code)
{
	auto edited = code.Cast<Code>();
	auto entry = edited->ToEntry();
	Run([&] { session->GetVault().Save(entry, &edited->GetBase()); });
	if (error != L"") return;
	auto existing = std::ranges::find(entries, entry.id, &Entry::id);
	if (existing != entries.end()) *existing = entry;
	UpdateCodes();
}

void CodeBookViewModel::RemoveCode(Ptr<gacpass::ICode> code)
{
	CommitRemoval();
	if (selectedCode == code)
	{
		// 改选下一项，没有就选上一项
		vint index = codes.IndexOf(code.Obj());
		vint next = index + 1 < codes.Count() ? index + 1 : index - 1;
		SetSelectedCode(next >= 0 ? codes[next] : nullptr);
	}
	removal = { ToUtf8(code->GetId()), session->Now() };
	tags->Refresh(removal->id);
}

void CodeBookViewModel::UndoRemove()
{
	if (!removal) return;
	auto id = FromUtf8(removal->id);
	removal.reset();
	tags->Refresh();
	SelectId(id);
}

void CodeBookViewModel::CommitRemoval()
{
	if (!removal) return;
	auto id = removal->id;
	removal.reset();
	// 可能已经被另一台设备删掉
	auto entry = std::ranges::find(entries, id, &Entry::id);
	if (entry == entries.end()) return;
	Run([&]
	{
		session->GetVault().Remove(id);
		entries.erase(entry);
	});
	// 没删成时重新显示
	tags->Refresh();
}

void CodeBookViewModel::CheckTime()
{
	// 时钟精确到秒，相差超过 6 才保证真正过了 6 秒
	if (removal && session->Now() - removal->since > UndoSeconds) CommitRemoval();
	clipboard.CheckTime(session->Now());
}

bool CodeBookViewModel::Copy(const WString& text)
{
	return clipboard.Copy(text, session->Now());
}
