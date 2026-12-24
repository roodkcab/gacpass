#pragma once
#include "Session.h"
#include "VlppRegex.h"

class PasswordRule
{
private:
	vl::regex::Regex lowerCase;
	vl::regex::Regex upperCase;
	vl::regex::Regex number;

public:
	PasswordRule();
	// 符合要求时返回空串
	vl::WString Check(const vl::WString& password);
	vl::WString CheckConfirm(const vl::WString& password, const vl::WString& confirmPassword);
};

class RegisterViewModel : public vl::Object, public virtual gacpass::IRegisterViewModel
{
private:
	vl::Ptr<Session> session;
	PasswordRule rule;
	vl::WString password;
	vl::WString confirmPassword;
	vl::WString error;
	bool busy = false;

public:
	RegisterViewModel(vl::Ptr<Session> _session);
	vl::WString GetPassword()override;
	void SetPassword(const vl::WString& value)override;
	vl::WString GetPasswordError()override;
	vl::WString GetConfirmPassword()override;
	void SetConfirmPassword(const vl::WString& value)override;
	vl::WString GetConfirmPasswordError()override;
	bool GetMainPasswordSet()override;
	vl::WString GetError()override;
	void Register()override;
};
