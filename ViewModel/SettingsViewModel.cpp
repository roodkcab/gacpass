#include "SettingsViewModel.h"
#include "Utf8.h"
#include "LocalizedText.h"

using namespace vl;

SettingsViewModel::SettingsViewModel(Ptr<Session> _session)
	: session(_session)
	, autoLockMinutes(itow(static_cast<vint>(session->GetVault().GetAutoLockMinutes())))
{
	stateChangedHandler = session->StateChanged.Add([this] { Closing(); });
}

SettingsViewModel::~SettingsViewModel()
{
	*alive = false;
	session->StateChanged.Remove(stateChangedHandler);
}

WString SettingsViewModel::GetCurrentPassword()
{
	return currentPassword;
}

void SettingsViewModel::SetCurrentPassword(const WString& value)
{
	currentPassword = value;
}

WString SettingsViewModel::GetNewPassword()
{
	return newPassword;
}

void SettingsViewModel::SetNewPassword(const WString& value)
{
	newPassword = value;
}

WString SettingsViewModel::GetConfirmPassword()
{
	return confirmPassword;
}

void SettingsViewModel::SetConfirmPassword(const WString& value)
{
	confirmPassword = value;
}

WString SettingsViewModel::GetAutoLockMinutes()
{
	return autoLockMinutes;
}

void SettingsViewModel::SetAutoLockMinutes(const WString& value)
{
	autoLockMinutes = value;
}

WString SettingsViewModel::GetMessage()
{
	return message;
}

void SettingsViewModel::SetMessage(const WString& value, gacpass::SettingsResult outcome)
{
	result = outcome;
	message = value;
	MessageChanged();
}

void SettingsViewModel::ChangePassword()
{
	if (busy) return;
	auto error = rule.Check(newPassword);
	if (error == L"") error = rule.CheckConfirm(newPassword, confirmPassword);
	if (error != L"")
	{
		SetMessage(error, gacpass::SettingsResult::PasswordFailed);
		return;
	}
	busy = true;
	session->Run([dir = session->GetDir(), current = ToUtf8(currentPassword), next = ToUtf8(newPassword)]
	{
		Vault::ChangePassword(dir, current, next);
	},
	[this, alive = alive](std::exception_ptr failure)
	{
		// 派生期间页面可能已经关掉
		if (!*alive) return;
		busy = false;
		try
		{
			if (failure) std::rethrow_exception(failure);
			SetMessage(i18n::Diagnostic(i18n::Id::MasterChanged), gacpass::SettingsResult::PasswordChanged);
		}
		catch (const std::exception& e)
		{
			SetMessage(FromUtf8(e.what()), gacpass::SettingsResult::PasswordFailed);
		}
	});
}

void SettingsViewModel::SaveAutoLock()
{
	try
	{
		// 不是数字时 wtoi_test 给出 false，按超出范围处理
		bool valid = false;
		vint minutes = wtoi_test(autoLockMinutes, valid);
		session->SetAutoLockMinutes(valid ? minutes : 0);
		SetMessage(i18n::Diagnostic(i18n::Id::SavedSetting), gacpass::SettingsResult::AutoLockSaved);
	}
	catch (const std::exception& e)
	{
		SetMessage(FromUtf8(e.what()), gacpass::SettingsResult::AutoLockFailed);
	}
}
