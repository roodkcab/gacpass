#pragma once
#include "RegisterViewModel.h"

class SettingsViewModel : public vl::Object, public virtual gacpass::ISettingsViewModel
{
private:
	vl::Ptr<Session> session;
	vl::Ptr<vl::EventHandler> stateChangedHandler;
	PasswordRule rule;
	vl::WString currentPassword;
	vl::WString newPassword;
	vl::WString confirmPassword;
	vl::WString autoLockMinutes;
	vl::WString message;
	bool busy = false;
	std::shared_ptr<bool> alive = std::make_shared<bool>(true);

	gacpass::SettingsResult result = gacpass::SettingsResult::Failed;
	void SetMessage(const vl::WString& value, gacpass::SettingsResult outcome = gacpass::SettingsResult::Failed);

public:
	SettingsViewModel(vl::Ptr<Session> _session);
	~SettingsViewModel();
	vl::WString GetCurrentPassword()override;
	void SetCurrentPassword(const vl::WString& value)override;
	vl::WString GetNewPassword()override;
	void SetNewPassword(const vl::WString& value)override;
	vl::WString GetConfirmPassword()override;
	void SetConfirmPassword(const vl::WString& value)override;
	vl::WString GetAutoLockMinutes()override;
	void SetAutoLockMinutes(const vl::WString& value)override;
	vl::WString GetMessage()override;
	gacpass::SettingsResult GetResult()override { return result; }
	void ChangePassword()override;
	void SaveAutoLock()override;
};
