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

SyncEngine& Session::GetSync()
{
	GetVault();
	return *sync;
}

void Session::Unlock(const std::string& password)
{
	auto unlocked = Vault::Unlock(dir, password);
	autoLockSeconds = unlocked->GetAutoLockMinutes() * 60;
	sync = std::make_unique<SyncEngine>(*unlocked, clock);
	vault = std::move(unlocked);
	NotifyActivity();
	StateChanged();
}

void Session::Lock()
{
	if (!vault) return;
	// 先断开全部连接、停止监听
	sync.reset();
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

void Session::PollSync()
{
	if (!sync) return;
	auto changes = sync->Poll();
	if (changes.data) DataChanged();
	if (changes.status) SyncChanged();
}
