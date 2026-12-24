#include "LoginViewModel.h"
#include "Utf8.h"

using namespace vl;

LoginViewModel::LoginViewModel(Ptr<Session> _session)
	: session(_session)
{
	session->StateChanged.Add([this]
	{
		SetPassword(L"");
		LoggedInChanged();
	});
}

WString LoginViewModel::GetPassword()
{
	return password;
}

void LoginViewModel::SetPassword(const WString& value)
{
	password = value;
}

bool LoginViewModel::GetLoggedIn()
{
	return session->IsUnlocked();
}

WString LoginViewModel::GetError()
{
	return error;
}

void LoginViewModel::SetError(const WString& value)
{
	error = value;
	ErrorChanged();
}

void LoginViewModel::Login()
{
	if (session->IsUnlocked()) return;
	try
	{
		session->Unlock(ToUtf8(password));
		SetError(L"");
	}
	catch (const std::exception& e)
	{
		SetError(FromUtf8(e.what()));
	}
}
