#pragma once
#include "Sync/Socket.h"
#include <cstdint>

constexpr uint16_t BrowserPorts[] = { 21848, 21849, 21850, 21851 };
constexpr int BrowserPairTimeout = 120;

inline sockaddr_in BrowserAddress(uint16_t port)
{
	sockaddr_in address{};
	address.sin_family = AF_INET;
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	address.sin_port = htons(port);
	return address;
}
