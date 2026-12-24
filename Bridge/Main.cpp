// 浏览器通过 native messaging 启动的桥接程序：把标准输入的一条请求转给正在运行的
// GacPass，再把回复写到标准输出。只转发，不解析也不保存内容
#include "Platform.h"
#include "bridge/BridgeSocket.h"
#include <cerrno>
#include <csignal>
#include <iostream>
#include <stdexcept>
#include <string>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <system_error>
#include <unistd.h>

namespace
{
	[[noreturn]] void ThrowErrno(const char* what)
	{
		throw std::system_error(errno, std::generic_category(), what);
	}

	void ReadAll(int fd, char* data, size_t size)
	{
		while (size > 0)
		{
			ssize_t count = read(fd, data, size);
			if (count < 0 && errno == EINTR) continue;
			if (count < 0) ThrowErrno("Cannot read the message");
			if (count == 0) throw std::runtime_error("The message is incomplete.");
			data += count;
			size -= count;
		}
	}

	void WriteAll(int fd, const std::string& data)
	{
		for (size_t written = 0; written < data.size();)
		{
			ssize_t count = write(fd, data.data() + written, data.size() - written);
			if (count < 0 && errno == EINTR) continue;
			if (count < 0) ThrowErrno("Cannot write the message");
			written += count;
		}
	}

	// 返回值包含长度前缀，可以原样转发
	std::string ReadMessage(int fd, uint32_t limit)
	{
		uint32_t size;
		std::string message(sizeof(size), 0);
		ReadAll(fd, message.data(), sizeof(size));
		message.copy(reinterpret_cast<char*>(&size), sizeof(size));
		if (size > limit) throw std::runtime_error("The message is too long.");
		message.resize(sizeof(size) + size);
		ReadAll(fd, message.data() + sizeof(size), size);
		return message;
	}

	std::string StatusMessage(const std::string& status)
	{
		std::string json = "{\"status\":\"" + status + "\"}";
		uint32_t size = static_cast<uint32_t>(json.size());
		return std::string(reinterpret_cast<const char*>(&size), sizeof(size)) + json;
	}

	std::string Forward(const std::string& request)
	{
		auto address = BridgeSocketAddress(BridgeSocketPath(PrepareDataDir()));
		int fd = OpenBridgeSocket();
		// 主程序验证主密码时界面会停顿一两秒，等待时间要长于它
		timeval timeout{ 10, 0 };
		if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) != 0
			|| setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) != 0) ThrowErrno("Cannot configure the socket");
		if (connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0)
		{
			if (errno == ENOENT || errno == ECONNREFUSED) return StatusMessage("not_running");
			ThrowErrno("Cannot connect to GacPass");
		}
		if (!IsPeerCurrentUser(fd)) throw std::runtime_error("The socket belongs to another user.");
		WriteAll(fd, request);
		return ReadMessage(fd, MaxBridgeReply);
	}
}

int main()
{
	// 与主程序相同：崩溃时不留下含明文的转储文件
	rlimit noCore{ 0, 0 };
	setrlimit(RLIMIT_CORE, &noCore);
	signal(SIGPIPE, SIG_IGN);
	try
	{
		auto request = ReadMessage(STDIN_FILENO, MaxBridgeRequest);
		std::string reply;
		try
		{
			reply = Forward(request);
		}
		catch (const std::exception& error)
		{
			std::cerr << error.what() << "\n";
			reply = StatusMessage("error");
		}
		WriteAll(STDOUT_FILENO, reply);
		return 0;
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << "\n";
		return 1;
	}
}
