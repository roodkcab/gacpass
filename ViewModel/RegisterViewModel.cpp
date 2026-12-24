#include "RegisterViewModel.h"
#include "Utf8.h"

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
		return L"Password should not be empty.";
	}
	if (!lowerCase.Match(password) || !upperCase.Match(password) || !number.Match(password))
	{
		return L"Password should contains at least\none lower case letter, one upper\ncase letter and one digit.";
	}
	return L"";
}

WString PasswordRule::CheckConfirm(const WString& password, const WString& confirmPassword)
{
	if (confirmPassword == L"")
	{
		return L"Confirm Password should not be empty.";
	}
	if (password != confirmPassword)
	{
		return L"Confirm Password should be equal\nto Password.";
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
