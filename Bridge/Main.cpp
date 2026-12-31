// 浏览器启动的 native messaging 客户端。每个配置文件有独立的随机标识。
#include "Platform.h"
#ifdef __APPLE__
#include "Summon.h"
#endif
#include "bridge/BrowserClient.h"
#include "Sync/Message.h"
#include <poll.h>
#include <cerrno>
#include <csignal>
#include <iostream>
#include <stdexcept>
#include <string>
#include <sys/resource.h>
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

	std::string ReadMessage()
	{
		uint32_t size;
		ReadAll(STDIN_FILENO, reinterpret_cast<char*>(&size), sizeof(size));
		if (size > MaxBridgeRequest) throw std::runtime_error("The message is too long.");
		std::string message(size, '\0');
		ReadAll(STDIN_FILENO, message.data(), size);
		return message;
	}

	void Reply(const std::string& json)
	{
		uint32_t size = static_cast<uint32_t>(json.size());
		WriteAll(STDOUT_FILENO, std::string(reinterpret_cast<const char*>(&size), sizeof(size)) + json);
	}

	bool Pair(const std::filesystem::path& path)
	{
		bool shown = false;
		return browser::Pair(path, [&](const std::string& code)
		{
			if (!shown)
			{
				Reply(R"({"status":"compare","code":")" + code + "\"}");
				shown = true;
			}
			pollfd item{ STDIN_FILENO, POLLIN, 0 };
			int result = poll(&item, 1, 0);
			if (result == 0) return browser::Decision::Pending;
			if (result < 0) ThrowErrno("Cannot read confirmation");
			return ReadMessage() == "\"confirm\"" ? browser::Decision::Confirm : browser::Decision::Cancel;
		});
	}
}

int main()
{
	rlimit noCore{ 0, 0 };
	setrlimit(RLIMIT_CORE, &noCore);
	signal(SIGPIPE, SIG_IGN);
	try
	{
		auto id = ReadMessage();
#ifdef __APPLE__
		if (id == "\"summon\"")
		{
			Reply(SummonWindow() ? R"({"status":"opened"})" : R"({"status":"error"})");
			return 0;
		}
#endif
		if (id.size() != 34 || id.front() != '"' || id.back() != '"'
			|| id.find_first_not_of("0123456789abcdef", 1) != 33) throw std::runtime_error("Invalid browser id.");
		auto file = PrepareDataDir() / ("browser-" + id.substr(1, 32));
		auto request = ReadMessage();
		try
		{
			if (request == "\"pair\"") Reply(Pair(file) ? R"({"status":"paired"})" : R"({"status":"pair_failed"})");
			else Reply(browser::Request(file, request));
		}
		catch (const std::exception& error)
		{
			std::cerr << error.what() << "\n";
			Reply(R"({"status":"error"})");
		}
		return 0;
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << "\n";
		return 1;
	}
}
