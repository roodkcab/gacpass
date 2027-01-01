#include "Socket.h"
#ifdef _WIN32
#include <iphlpapi.h>
#include <mstcpip.h>
#else
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <poll.h>
#include <unistd.h>
#endif

namespace net
{
#ifdef _WIN32
	void Initialize()
	{
		struct Winsock
		{
			Winsock()
			{
				WSADATA data;
				int error = WSAStartup(MAKEWORD(2, 2), &data);
				if (error) throw ConnectionError(ErrorText(error));
			}
			~Winsock() { WSACleanup(); }
		};
		static Winsock winsock;
	}

	int LastError() { return WSAGetLastError(); }
	bool AddressInUse(int error, bool exclusive) { return error == WSAEADDRINUSE || (exclusive && error == WSAEACCES); }
	bool AcceptPending(int error) { return error == WSAEWOULDBLOCK || error == WSAEINTR; }
	bool ConnectPending(int error) { return error == WSAEWOULDBLOCK; }
	void Close(SocketHandle fd)
	{
		// Unread input can turn a TLS alert into a TCP reset on Windows.
		// Even sockets from failed setup must never block the UI on close.
		u_long on = 1;
		if (shutdown(fd, SD_SEND) == 0 && ioctlsocket(fd, FIONBIO, &on) == 0)
		{
			char buffer[4096];
			for (int i = 0; i < 16; ++i)
				if (recv(fd, buffer, sizeof(buffer), 0) <= 0) break;
		}
		closesocket(fd);
	}

	std::string ErrorText(int error)
	{
		if (AddressInUse(error)) return "Address already in use";
		if (error == WSAECONNREFUSED) return "Connection refused";
		return "Winsock error " + std::to_string(error);
	}

	bool NonBlocking(SocketHandle fd)
	{
		u_long on = 1;
		if (ioctlsocket(fd, FIONBIO, &on) != 0) return false;
		if (SetHandleInformation(reinterpret_cast<HANDLE>(fd), HANDLE_FLAG_INHERIT, 0)) return true;
		WSASetLastError(GetLastError());
		return false;
	}

	void DisableSynRetransmissions(SocketHandle fd)
	{
		// Windows retries even refused loopback connections. Keep the defaults if unsupported.
		TCP_INITIAL_RTO_PARAMETERS options{ TCP_INITIAL_RTO_UNSPECIFIED_RTT, TCP_INITIAL_RTO_NO_SYN_RETRANSMISSIONS };
		DWORD bytes;
		WSAIoctl(fd, SIO_TCP_INITIAL_RTO, &options, sizeof(options), nullptr, 0, &bytes, nullptr, nullptr);
	}
#else
	void Initialize() { signal(SIGPIPE, SIG_IGN); }
	void DisableSynRetransmissions(SocketHandle) {}
	int LastError() { return errno; }
	bool AddressInUse(int error, bool exclusive) { return error == EADDRINUSE; }
	bool AcceptPending(int error) { return error == EAGAIN || error == EWOULDBLOCK || error == EINTR; }
	bool ConnectPending(int error) { return error == EINPROGRESS; }
	void Close(SocketHandle fd) { close(fd); }
	std::string ErrorText(int error) { return strerror(error); }

	bool NonBlocking(SocketHandle fd)
	{
		return fcntl(fd, F_SETFL, O_NONBLOCK) == 0 && fcntl(fd, F_SETFD, FD_CLOEXEC) == 0;
	}
#endif

	bool PrepareListener(SocketHandle fd, int family, bool exclusive)
	{
		// SO_REUSEADDR on Windows would allow another listener to take the same port.
		int on = 1;
#ifdef _WIN32
		if (exclusive && setsockopt(fd, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&on), sizeof(on)) != 0) return false;
#else
		if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on)) != 0) return false;
#endif
		int off = 0;
		return (family == AF_INET || setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, reinterpret_cast<const char*>(&off), sizeof(off)) == 0)
			&& NonBlocking(fd);
	}

	bool Connected(SocketHandle fd)
	{
#ifdef _WIN32
		// On Winsock a refused connect signals exceptfds, a successful one writefds.
		fd_set writable{}, failed{};
		FD_SET(fd, &writable);
		FD_SET(fd, &failed);
		timeval timeout{};
		int ready = select(0, nullptr, &writable, &failed, &timeout);
#else
		pollfd item{ fd, POLLOUT, 0 };
		int ready = poll(&item, 1, 0);
		if (ready < 0 && errno == EINTR) return false;
#endif
		if (ready < 0) throw ConnectionError(ErrorText(LastError()));
		if (!ready) return false;
		int error = 0;
		socklen_t size = sizeof(error);
		if (getsockopt(fd, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &size) == -1) error = LastError();
		if (error != 0) throw ConnectionError(ErrorText(error));
		return true;
	}

	std::vector<std::string> Addresses(int64_t port)
	{
		std::vector<std::string> v4, v6;
		auto add = [&](const sockaddr* address)
		{
			int family = address->sa_family;
			if (family != AF_INET && family != AF_INET6) return;
			if (family == AF_INET6 && IN6_IS_ADDR_LINKLOCAL(&reinterpret_cast<const sockaddr_in6*>(address)->sin6_addr)) return;
			char host[NI_MAXHOST];
			socklen_t length = family == AF_INET ? sizeof(sockaddr_in) : sizeof(sockaddr_in6);
			if (getnameinfo(address, length, host, sizeof(host), nullptr, 0, NI_NUMERICHOST) != 0) return;
			if (family == AF_INET) v4.push_back(std::string(host) + ":" + std::to_string(port));
			else v6.push_back("[" + std::string(host) + "]:" + std::to_string(port));
		};
#ifdef _WIN32
		ULONG size = 15000;
		std::vector<unsigned char> buffer;
		IP_ADAPTER_ADDRESSES* interfaces;
		ULONG result;
		do
		{
			buffer.resize(size);
			interfaces = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
			result = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
				nullptr, interfaces, &size);
		} while (result == ERROR_BUFFER_OVERFLOW);
		if (result != NO_ERROR) return {};
		for (auto item = interfaces; item; item = item->Next)
		{
			if (item->OperStatus != IfOperStatusUp || item->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
			for (auto ip = item->FirstUnicastAddress; ip; ip = ip->Next) add(ip->Address.lpSockaddr);
		}
#else
		ifaddrs* interfaces = nullptr;
		if (getifaddrs(&interfaces) != 0) return {};
		for (auto item = interfaces; item; item = item->ifa_next)
			if (item->ifa_addr && (item->ifa_flags & IFF_UP) && !(item->ifa_flags & IFF_LOOPBACK)) add(item->ifa_addr);
		freeifaddrs(interfaces);
#endif
		v4.insert(v4.end(), v6.begin(), v6.end());
		return v4;
	}
}
