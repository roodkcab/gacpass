#include "SettingsViewModel.h"
#include "Utf8.h"

using namespace vl;

SettingsViewModel::SettingsViewModel(Ptr<Session> _session)
	: session(_session)
	, autoLockMinutes(itow(static_cast<vint>(session->GetVault().GetAutoLockMinutes())))
{
	stateChangedHandler = session->StateChanged.Add([this] { Closing(); });
}

SettingsViewModel::~SettingsViewModel()
{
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

void SettingsViewModel::SetMessage(const WString& value)
{
	message = value;
	MessageChanged();
}

bool SettingsViewModel::ChangePassword()
{
	auto error = rule.Check(newPassword);
	if (error == L"") error = rule.CheckConfirm(newPassword, confirmPassword);
	if (error == L"")
	{
		try
		{
			Vault::ChangePassword(session->GetDir(), ToUtf8(currentPassword), ToUtf8(newPassword));
		}
		catch (const std::exception& e)
		{
			error = FromUtf8(e.what());
		}
	}
	SetMessage(error == L"" ? WString(L"Password changed.") : error);
	return error == L"";
}

void SettingsViewModel::SaveAutoLock()
{
	try
	{
		// 不是数字时 wtoi_test 给出 false，按超出范围处理
		bool valid = false;
		vint minutes = wtoi_test(autoLockMinutes, valid);
		session->SetAutoLockMinutes(valid ? minutes : 0);
		SetMessage(L"Auto lock saved.");
	}
	catch (const std::exception& e)
	{
		SetMessage(FromUtf8(e.what()));
	}
}
