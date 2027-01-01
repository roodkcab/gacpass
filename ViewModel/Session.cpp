#include "Session.h"
#ifndef _WIN32
#include "BrowserRequest.h"
#endif
#include <ctime>

Session::Session(const std::filesystem::path& _dir, Clock _clock, Background _background)
	: dir(_dir)
	, clock(_clock)
	, background(std::move(_background))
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

void Session::Run(std::function<void()> work, std::function<void(std::exception_ptr)> done)
{
	auto error = std::make_shared<std::exception_ptr>();
	auto guarded = [work = std::move(work), error]
	{
		try
		{
			work();
		}
		catch (...)
		{
			*error = std::current_exception();
		}
	};
	auto finish = [done = std::move(done), error] { done(*error); };
	if (background)
	{
		background(guarded, finish);
	}
	else
	{
		guarded();
		finish();
	}
}

void Session::Unlock(const std::string& password)
{
	Open(Vault::Unlock(dir, password));
}

void Session::Open(std::unique_ptr<Vault> unlocked)
{
	autoLockSeconds = unlocked->GetAutoLockMinutes() * 60;
	sync = std::make_unique<SyncEngine>(*unlocked, clock);
	vault = std::move(unlocked);
#ifndef _WIN32
	browser = std::make_unique<BridgeServer>(*vault, clock, [this](const std::string& request)
	{
		return HandleBrowserRequest(*this, request, time(nullptr));
	});
#endif
	lastActivity = clock();
	StateChanged();
}

void Session::Lock()
{
	if (!vault) return;
	Locking();
	// 先断开全部连接、停止监听
#ifndef _WIN32
	browser.reset();
#endif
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
#ifdef _WIN32
	// The first input after resume can arrive before the next timer tick.
	CheckIdle();
#endif
	lastActivity = clock();
}

bool Session::IsIdle() const
{
	return vault && clock() - lastActivity >= autoLockSeconds;
}

void Session::CheckIdle()
{
	if (IsIdle()) Lock();
}

#ifndef _WIN32
BridgeServer& Session::GetBrowser()
{
	GetVault();
	return *browser;
}

void Session::PollBrowser()
{
	// 在进入 Poll 之前锁定，避免在请求处理过程中销毁服务器。
	CheckIdle();
	if (browser && browser->Poll()) BrowserChanged();
}
#endif

void Session::PollSync()
{
	if (!sync) return;
	auto changes = sync->Poll();
	if (changes.data) DataChanged();
	if (changes.status) SyncChanged();
}
