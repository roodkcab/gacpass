#pragma once
#include "Channel.h"
#include <string>
#include <vector>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#undef GetMessage
#else
#include <netinet/in.h>
#endif

namespace net
{
	void Initialize();
	int LastError();
	std::string ErrorText(int error);
	bool AddressInUse(int error);
	bool NonBlocking(SocketHandle fd);
	bool PrepareListener(SocketHandle fd, int family);
	bool ConnectPending(int error);
	bool Connected(SocketHandle fd);
	void Close(SocketHandle fd);
	std::vector<std::string> Addresses(int64_t port);
}
