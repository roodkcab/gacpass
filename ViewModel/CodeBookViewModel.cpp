#include "CodeBookViewModel.h"
#include "Code.h"
#include "EditCodeViewModel.h"
#include "SettingsViewModel.h"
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
	});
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

Ptr<gacpass::IEditCodeViewModel> CodeBookViewModel::CreateEditCodeViewModel()
{
	return Ptr(new EditCodeViewModel(session));
}

Ptr<gacpass::ISettingsViewModel> CodeBookViewModel::CreateSettingsViewModel()
{
	return Ptr(new SettingsViewModel(session));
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
		auto entry = code.Cast<Code>()->ToEntry();
		session->GetVault().Save(entry);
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
