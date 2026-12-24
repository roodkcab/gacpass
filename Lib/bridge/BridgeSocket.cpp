#include "BridgeSocket.h"
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <stdexcept>
#include <sys/socket.h>
#include <system_error>
#include <unistd.h>

std::filesystem::path BridgeSocketPath(const std::filesystem::path& dataDir)
{
	return dataDir / "bridge.sock";
}

sockaddr_un BridgeSocketAddress(const std::filesystem::path& path)
{
	sockaddr_un address{};
	address.sun_family = AF_UNIX;
	if (path.native().size() >= sizeof(address.sun_path)) throw std::runtime_error("The socket path is too long: " + path.string());
	memcpy(address.sun_path, path.c_str(), path.native().size() + 1);
	return address;
}

int OpenBridgeSocket()
{
	int fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd == -1 || fcntl(fd, F_SETFD, FD_CLOEXEC) != 0) throw std::system_error(errno, std::generic_category(), "Cannot create a socket");
#ifdef __APPLE__
	// 对端提前关闭时返回 EPIPE，不要用信号结束进程；Linux 由 MSG_NOSIGNAL 处理
	int on = 1;
	if (setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on)) != 0) throw std::system_error(errno, std::generic_category(), "Cannot configure a socket");
#endif
	return fd;
}

bool IsPeerCurrentUser(int fd)
{
#ifdef __APPLE__
	uid_t uid;
	gid_t gid;
	return getpeereid(fd, &uid, &gid) == 0 && uid == geteuid();
#else
	ucred peer;
	socklen_t size = sizeof(peer);
	return getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &size) == 0 && peer.uid == geteuid();
#endif
}
