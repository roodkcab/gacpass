#include "Session.h"

Session::Session(const std::filesystem::path& _dir, Clock _clock)
	: dir(_dir)
	, clock(_clock)
{
}

Vault& Session::GetVault()
{
	if (!vault) throw VaultError(VaultError::Code::Locked, "The vault is locked.");
	return *vault;
}

void Session::Unlock(const std::string& password)
{
	auto unlocked = Vault::Unlock(dir, password);
	autoLockSeconds = unlocked->GetAutoLockMinutes() * 60;
	vault = std::move(unlocked);
	NotifyActivity();
	StateChanged();
}

void Session::Lock()
{
	if (!vault) return;
	vault.reset();
	StateChanged();
}

void Session::SetAutoLockMinutes(int64_t minutes)
{
	GetVault().SetAutoLockMinutes(minutes);
	autoLockSeconds = minutes * 60;
}

void Session::NotifyActivity()
{
	lastActivity = clock();
}

void Session::CheckIdle()
{
	if (vault && clock() - lastActivity >= autoLockSeconds) Lock();
}
