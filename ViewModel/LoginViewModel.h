#pragma once
#include "Session.h"

class LoginViewModel : public vl::Object, public virtual gacpass::ILoginViewModel
{
private:
	vl::Ptr<Session> session;
	vl::WString password;
	vl::WString error;
	bool busy = false;

	void SetError(const vl::WString& value);

public:
	LoginViewModel(vl::Ptr<Session> _session);
	vl::WString GetPassword()override;
	void SetPassword(const vl::WString& value)override;
	bool GetLoggedIn()override;
	vl::WString GetError()override;
	void Login()override;
};
