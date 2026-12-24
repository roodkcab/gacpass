#pragma once
#include "GacPass.h"
#include "vault/Vault.h"

// 保险库的锁定状态，由各个 ViewModel 共用。只在界面线程使用
class Session : public vl::Object
{
public:
	using Clock = int64_t(*)();

	Session(const std::filesystem::path& dir, Clock clock);

	const std::filesystem::path& GetDir() const { return dir; }
	bool IsUnlocked() const { return vault != nullptr; }
	// 未解锁时抛出 VaultError
	Vault& GetVault();

	void Unlock(const std::string& password);
	// 关闭数据库（SQLite 会清掉密钥和页缓存），再通知界面清掉条目
	void Lock();

	void SetAutoLockMinutes(int64_t minutes);
	// 有键盘或鼠标输入时调用
	void NotifyActivity();
	// 由定时器调用，空闲超时则锁定
	void CheckIdle();

	vl::Event<void()> StateChanged;

private:
	std::filesystem::path dir;
	Clock clock;
	std::unique_ptr<Vault> vault;
	int64_t autoLockSeconds = 0;
	int64_t lastActivity = 0;
};
