#include "CodeBookViewModel.h"
#include "Code.h"
#include "EditCodeViewModel.h"
#include "SettingsViewModel.h"
#include "SyncViewModel.h"
#include "Totp.h"
#include "Utf8.h"

using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::compositions;
using namespace vl::reflection::description;

CodeBookViewModel::CodeBookViewModel(Ptr<Session> _session)
	: session(_session)
{
	session->StateChanged.Add([this]
	{
		// 解锁时加载，锁定时清空
		SetSelectedCode(nullptr);
		website = L"";
		SearchChanged();
		LoadCodes();
		SyncStatusChanged();
	});
	session->DataChanged.Add([this] { ReloadCodes(); });
	session->SyncChanged.Add([this] { SyncStatusChanged(); });
}

void CodeBookViewModel::LoadCodes()
{
	codes.Clear();
	if (!session->IsUnlocked()) return;
	Run([this]
	{
		for (auto& entry : session->GetVault().List(ToUtf8(website))) codes.Add(Ptr(new Code(entry)));
	});
}

void CodeBookViewModel::ReloadCodes()
{
	Run([this]
	{
		auto entries = session->GetVault().List(ToUtf8(website));
		vint count = static_cast<vint>(entries.size());
		for (vint i = 0; i < count; i++)
		{
			auto id = FromUtf8(entries[i].id);
			vint current = i;
			while (current < codes.Count() && codes[current]->GetId() != id) current++;
			if (current == i)
			{
				if (i == codes.Count())
				{
					codes.Add(Ptr(new Code(entries[i])));
				}
				else
				{
					codes[i]->Update(Ptr(new Code(entries[i])));
					codes.NotifyUpdate(i);
				}
				continue;
			}
			// 新条目，或者因改名而换了位置
			if (current < codes.Count()) codes.RemoveAt(current);
			codes.Insert(i, Ptr(new Code(entries[i])));
		}
		while (codes.Count() > count) codes.RemoveAt(codes.Count() - 1);
	});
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
	return website;
}

void CodeBookViewModel::SetSearch(const WString& value)
{
	if (website == value) return;
	website = value;
	SearchChanged();
	LoadCodes();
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
	Run([&]
	{
		auto entry = code.Cast<Code>()->ToEntry();
		session->GetVault().Save(entry);
		codes.Add(Ptr(new Code(entry)));
	});
}

void CodeBookViewModel::UpdateCode(Ptr<gacpass::ICode> code)
{
	Run([&]
	{
		auto edited = code.Cast<Code>();
		auto entry = edited->ToEntry();
		session->GetVault().Save(entry, &edited->GetBase());
		for (vint i = 0; i < codes.Count(); i++)
		{
			if (codes[i]->GetId() == code->GetId())
			{
				codes[i]->Update(Ptr(new Code(entry)));
				codes.NotifyUpdate(i);
			}
		}
	});
}

void CodeBookViewModel::RemoveCode(Ptr<gacpass::ICode> code)
{
	Run([&]
	{
		session->GetVault().Remove(ToUtf8(code->GetId()));
		codes.Remove(code.Obj());
	});
}

void CodeBookViewModel::OnItemLeftButtonDoubleClick(GuiItemMouseEventArgs* arguments)
{
	auto clipboard = GetCurrentController()->ClipboardService()->WriteClipboard();
	clipboard->SetText(codes[arguments->itemIndex]->GetPassword());
	clipboard->Submit();
}
