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
	if (busy || session->IsUnlocked()) return;
	busy = true;
	auto vault = std::make_shared<std::unique_ptr<Vault>>();
	session->Run([vault, dir = session->GetDir(), password = ToUtf8(password)]
	{
		*vault = Vault::Unlock(dir, password);
	},
	[this, vault](std::exception_ptr failure)
	{
		busy = false;
		try
		{
			if (failure) std::rethrow_exception(failure);
			session->Open(std::move(*vault));
			SetError(L"");
		}
		catch (const std::exception& e)
		{
			SetError(FromUtf8(e.what()));
		}
	});
}
