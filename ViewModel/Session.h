#pragma once
#include "GacPass.h"
#include "Sync/SyncEngine.h"
#ifndef _WIN32
#include "bridge/BridgeServer.h"
#endif
#include <exception>
#include <functional>

// 保险库的锁定状态，由各个 ViewModel 共用。只在界面线程使用
class Session : public vl::Object
{
public:
	using Clock = int64_t(*)();
	// 在后台线程执行 work，完成后在界面线程执行 done
	using Background = std::function<void(std::function<void()> work, std::function<void()> done)>;

	// 不给出 background 时立即执行，供测试使用
	Session(const std::filesystem::path& dir, Clock clock, Background background = {});

	const std::filesystem::path& GetDir() const { return dir; }
	bool IsUnlocked() const { return vault != nullptr; }
	// 未解锁时抛出 VaultError
	Vault& GetVault();
	SyncEngine& GetSync();
#ifndef _WIN32
	BridgeServer& GetBrowser();
	void PollBrowser();
#endif
	bool IsIdle() const;

	// 密钥派生要几百毫秒，放在后台做。work 抛出的异常交给 done，没有异常时是空的
	void Run(std::function<void()> work, std::function<void(std::exception_ptr)> done);

	void Unlock(const std::string& password);
	void Open(std::unique_ptr<Vault> unlocked);
	// 关闭数据库（SQLite 会清掉密钥和页缓存），再通知界面清掉条目
	void Lock();

	void SetAutoLockMinutes(int64_t minutes);
	// 有键盘或鼠标输入时调用
	void NotifyActivity();
	// 由定时器调用，空闲超时则锁定
	void CheckIdle();
	// 由定时器调用，收发同步数据
	void PollSync();

	int64_t Now() const { return clock(); }

	// 即将锁定，数据库还能用
	vl::Event<void()> Locking;
	vl::Event<void()> StateChanged;
	// 同步改动了条目
	vl::Event<void()> DataChanged;
	vl::Event<void()> SyncChanged;
#ifndef _WIN32
	vl::Event<void()> BrowserChanged;
#endif

private:
	std::filesystem::path dir;
	Clock clock;
	Background background;
	std::unique_ptr<Vault> vault;
	std::unique_ptr<SyncEngine> sync;	// 与 vault 同时存在
#ifndef _WIN32
	std::unique_ptr<BridgeServer> browser;
#endif
	int64_t autoLockSeconds = 0;
	int64_t lastActivity = 0;
};
