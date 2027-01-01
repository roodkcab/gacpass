#pragma once
#include <cstdint>
#include <filesystem>
#include <string>

#ifdef _WIN32
std::filesystem::path DataDir();
std::string ReadBrowserIdentity(const std::filesystem::path& file);
void WritePrivateFile(const std::filesystem::path& file, const std::string& data);
#endif

// 保险库目录：GACPASS_HOME > 平台默认位置。返回前确保目录存在且仅限本用户（Windows 另允许 SYSTEM 和管理员）
std::filesystem::path PrepareDataDir();

// 单实例锁，进程退出时由系统释放
class InstanceLock
{
public:
	explicit InstanceLock(const std::filesystem::path& dataDir);
	~InstanceLock();
	InstanceLock(const InstanceLock&) = delete;
	InstanceLock& operator=(const InstanceLock&) = delete;
	bool Acquired() const { return acquired; }

private:
#ifdef _WIN32
	void* handle;
#else
	int fd = -1;
#endif
	bool acquired = false;
};

// 单调时钟（秒），包含系统休眠的时间
int64_t MonotonicSeconds();
