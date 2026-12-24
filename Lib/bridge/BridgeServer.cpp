#include "BridgeServer.h"
#include "BridgeSocket.h"
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>

namespace
{
	constexpr size_t MaxConnections = 16;
	constexpr auto ConnectionTimeout = std::chrono::seconds(5);

#ifdef __APPLE__
	constexpr int SendFlags = MSG_DONTWAIT;
#else
	constexpr int SendFlags = MSG_DONTWAIT | MSG_NOSIGNAL;
#endif

	bool WouldBlock()
	{
		return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
	}
}

BridgeServer::BridgeServer(const std::filesystem::path& dataDir, Handler _handler)
	: path(BridgeSocketPath(dataDir))
	, handler(std::move(_handler))
{
	auto address = BridgeSocketAddress(path);
	std::filesystem::remove(path);
	listener = OpenBridgeSocket();
	// 目录权限是 700，bind 与 chmod 之间其他用户也连不上
	if (bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0
		|| chmod(path.c_str(), 0600) != 0
		|| fcntl(listener, F_SETFL, O_NONBLOCK) != 0
		|| listen(listener, MaxConnections) != 0)
	{
		int error = errno;
		close(listener);
		throw std::system_error(error, std::generic_category(), "Cannot listen on " + path.string());
	}
}

BridgeServer::~BridgeServer()
{
	for (auto& connection : connections) close(connection.fd);
	close(listener);
	unlink(path.c_str());
}

void BridgeServer::Poll()
{
	Accept();
	std::erase_if(connections, [this](Connection& connection)
	{
		if (Advance(connection)) return false;
		close(connection.fd);
		return true;
	});
}

void BridgeServer::Accept()
{
	while (connections.size() < MaxConnections)
	{
		int fd = accept(listener, nullptr, nullptr);
		if (fd == -1) return;
		if (!IsPeerCurrentUser(fd))
		{
			close(fd);
			continue;
		}
		fcntl(fd, F_SETFD, FD_CLOEXEC);
		connections.push_back({ fd, std::chrono::steady_clock::now() + ConnectionTimeout, {}, {} });
	}
}

bool BridgeServer::Advance(Connection& connection)
{
	if (std::chrono::steady_clock::now() >= connection.deadline) return false;
	if (connection.output.empty())
	{
		char buffer[sizeof(uint32_t) + MaxBridgeRequest];
		ssize_t count = recv(connection.fd, buffer, sizeof(buffer), MSG_DONTWAIT);
		if (count <= 0) return count < 0 && WouldBlock();
		connection.input.append(buffer, count);

		uint32_t size;
		if (connection.input.size() < sizeof(size)) return true;
		memcpy(&size, connection.input.data(), sizeof(size));
		if (size > MaxBridgeRequest || connection.input.size() > sizeof(size) + size) return false;
		if (connection.input.size() < sizeof(size) + size) return true;

		auto reply = handler(connection.input.substr(sizeof(size)));
		size = static_cast<uint32_t>(reply.size());
		connection.output.assign(reinterpret_cast<const char*>(&size), sizeof(size));
		connection.output += reply;
	}
	ssize_t count = send(connection.fd, connection.output.data(), connection.output.size(), SendFlags);
	if (count < 0) return WouldBlock();
	connection.output.erase(0, count);
	return !connection.output.empty();
}
