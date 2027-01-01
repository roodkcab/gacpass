#include "RegisterViewModel.h"
#include "Utf8.h"
#include "LocalizedText.h"

using namespace vl;

/***********************************************************************
PasswordRule
***********************************************************************/

PasswordRule::PasswordRule()
	: lowerCase(L"[a-z]")
	, upperCase(L"[A-Z]")
	, number(L"[0-9]")
{
}

WString PasswordRule::Check(const WString& password)
{
	if (password == L"")
	{
		return i18n::Diagnostic(i18n::Id::MissingNew);
	}
	if (!lowerCase.Match(password) || !upperCase.Match(password) || !number.Match(password))
	{
		return i18n::Diagnostic(i18n::Id::Weak);
	}
	return L"";
}

WString PasswordRule::CheckConfirm(const WString& password, const WString& confirmPassword)
{
	if (confirmPassword == L"")
	{
		return i18n::Diagnostic(i18n::Id::RepeatNew);
	}
	if (password != confirmPassword)
	{
		return i18n::Diagnostic(i18n::Id::Different);
	}
	return L"";
}

/***********************************************************************
RegisterViewModel
***********************************************************************/

RegisterViewModel::RegisterViewModel(Ptr<Session> _session)
	: session(_session)
{
}

WString RegisterViewModel::GetPassword()
{
	return password;
}

void RegisterViewModel::SetPassword(const WString& value)
{
	password = value;
	PasswordErrorChanged();
	ConfirmPasswordErrorChanged();
}

WString RegisterViewModel::GetPasswordError()
{
	return rule.Check(password);
}

WString RegisterViewModel::GetConfirmPassword()
{
	return confirmPassword;
}

void RegisterViewModel::SetConfirmPassword(const WString& value)
{
	confirmPassword = value;
	ConfirmPasswordErrorChanged();
}

WString RegisterViewModel::GetConfirmPasswordError()
{
	return rule.CheckConfirm(password, confirmPassword);
}

bool RegisterViewModel::GetMainPasswordSet()
{
	return Vault::Exists(session->GetDir());
}

WString RegisterViewModel::GetError()
{
	return error;
}

void RegisterViewModel::Register()
{
	if (busy || GetPasswordError() != L"" || GetConfirmPasswordError() != L"") return;
	busy = true;
	session->Run([dir = session->GetDir(), password = ToUtf8(password)]
	{
		Vault::Create(dir, password);
	},
	[this](std::exception_ptr failure)
	{
		busy = false;
		try
		{
			if (failure) std::rethrow_exception(failure);
			error = L"";
			SetPassword(L"");
			SetConfirmPassword(L"");
			MainPasswordSetChanged();
		}
		catch (const std::exception& e)
		{
			error = FromUtf8(e.what());
		}
		ErrorChanged();
	});
}
