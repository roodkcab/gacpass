#include "Platform.h"
#include <cerrno>
#include <cstdlib>
#include <ctime>
#include <fcntl.h>
#include <pwd.h>
#include <stdexcept>
#include <sys/file.h>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>

namespace fs = std::filesystem;

namespace
{
	[[noreturn]] void ThrowErrno(const std::string& what)
	{
		throw std::system_error(errno, std::generic_category(), what);
	}

	fs::path HomeDir()
	{
		const char* home = getenv("HOME");
		if (home && *home) return home;
		if (auto user = getpwuid(getuid())) return user->pw_dir;
		throw std::runtime_error("Cannot determine the home directory.");
	}

	fs::path DataDir()
	{
		const char* custom = getenv("GACPASS_HOME");
		if (custom && *custom) return custom;
#ifdef __APPLE__
		return HomeDir() / "Library/Application Support/GacPass";
#else
		const char* xdg = getenv("XDG_DATA_HOME");
		// XDG 规范要求忽略相对路径
		if (xdg && *xdg == '/') return fs::path(xdg) / "GacPass";
		return HomeDir() / ".local/share/GacPass";
#endif
	}
}

fs::path PrepareDataDir()
{
	auto dir = DataDir();
	fs::create_directories(dir);
	if (chmod(dir.c_str(), 0700) != 0) ThrowErrno("Cannot restrict access to " + dir.string());
	return dir;
}

InstanceLock::InstanceLock(const fs::path& dataDir)
{
	auto path = dataDir / "lock";
	fd = open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
	if (fd == -1) ThrowErrno("Cannot open " + path.string());
	acquired = flock(fd, LOCK_EX | LOCK_NB) == 0;
	if (!acquired && errno != EWOULDBLOCK)
	{
		int error = errno;
		close(fd);
		errno = error;
		ThrowErrno("Cannot lock " + path.string());
	}
}

InstanceLock::~InstanceLock()
{
	close(fd);
}

int64_t MonotonicSeconds()
{
	timespec now;
#ifdef __APPLE__
	clock_gettime(CLOCK_MONOTONIC, &now);
#else
	clock_gettime(CLOCK_BOOTTIME, &now);
#endif
	return now.tv_sec;
}
