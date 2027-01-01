// 浏览器启动的 native messaging 客户端。每个配置文件有独立的随机标识。
#include "Platform.h"
#ifdef __APPLE__
#include "Summon.h"
#endif
#include "bridge/BrowserClient.h"
#include "Sync/Message.h"
#ifdef _WIN32
#include "BrowserWindows.h"
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#else
#include <poll.h>
#include <csignal>
#include <sys/resource.h>
#include <unistd.h>
#endif
#include <cerrno>
#include <iostream>
#include <stdexcept>
#include <string>
#include <system_error>

namespace
{
#ifdef _WIN32
	constexpr int STDIN_FILENO = 0, STDOUT_FILENO = 1;

	DWORD BrowserProcess()
	{
		ULONG reader, writer;
		if (__argc != 3 || std::wstring_view(__wargv[1]) != browser::ExtensionOrigin
			|| std::wstring_view(__wargv[2]) != L"--parent-window=0"
			|| !GetNamedPipeServerProcessId(GetStdHandle(STD_INPUT_HANDLE), &reader)
			|| !GetNamedPipeServerProcessId(GetStdHandle(STD_OUTPUT_HANDLE), &writer)
			|| reader != writer || !browser::Registered()) return 0;
		HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, reader);
		if (!process) return 0;
		wchar_t path[32768];
		DWORD length = std::size(path);
		bool queried = QueryFullProcessImageNameW(process, 0, path, &length);
		CloseHandle(process);
		if (!queried) return 0;
		auto name = std::filesystem::path(path).filename();
		return name == L"msedge.exe" || name == L"chrome.exe" ? reader : 0;
	}
#endif

	[[noreturn]] void ThrowErrno(const char* what)
	{
		throw std::system_error(errno, std::generic_category(), what);
	}

	void ReadAll(int fd, char* data, size_t size)
	{
		while (size > 0)
		{
			auto count = read(fd, data, static_cast<unsigned>(size));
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
			auto count = write(fd, data.data() + written, static_cast<unsigned>(data.size() - written));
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

	bool PairBrowser(const std::filesystem::path& path)
	{
		bool shown = false;
		return browser::Pair(path, [&](const std::string& code)
		{
			if (!shown)
			{
				Reply(R"({"status":"compare","code":")" + code + "\"}");
				shown = true;
			}
#ifdef _WIN32
			DWORD available;
			if (!PeekNamedPipe(GetStdHandle(STD_INPUT_HANDLE), nullptr, 0, nullptr, &available, nullptr))
				return browser::Decision::Cancel;
			if (!available) return browser::Decision::Pending;
#else
			pollfd item{ STDIN_FILENO, POLLIN, 0 };
			int result = poll(&item, 1, 0);
			if (result == 0) return browser::Decision::Pending;
			if (result < 0) ThrowErrno("Cannot read confirmation");
#endif
			return ReadMessage() == "\"confirm\"" ? browser::Decision::Confirm : browser::Decision::Cancel;
		});
	}
}

#ifdef _WIN32
int browser::RunHost()
#else
int main()
#endif
{
#ifndef _WIN32
	rlimit noCore{ 0, 0 };
	setrlimit(RLIMIT_CORE, &noCore);
	signal(SIGPIPE, SIG_IGN);
#endif
	try
	{
#ifdef _WIN32
		auto pid = BrowserProcess();
		if (!pid || _setmode(0, _O_BINARY) == -1 || _setmode(1, _O_BINARY) == -1) return 1;
#endif
		auto id = ReadMessage();
#if defined(__APPLE__) || defined(_WIN32)
		if (id == "\"summon\"")
		{
#ifdef _WIN32
			bool opened = Reopen(pid);
#else
			bool opened = SummonWindow();
#endif
			Reply(opened ? R"({"status":"opened"})" : R"({"status":"error"})");
			return 0;
		}
#endif
		if (id.size() != 34 || id.front() != '"' || id.back() != '"'
			|| id.find_first_not_of("0123456789abcdef", 1) != 33) throw std::runtime_error("Invalid browser id.");
#ifdef _WIN32
		auto dir = DataDir();
#else
		auto dir = PrepareDataDir();
#endif
		auto file = dir / ("browser-" + id.substr(1, 32));
		auto request = ReadMessage();
		try
		{
			if (request == "\"pair\"") Reply(PairBrowser(file) ? R"({"status":"paired"})" : R"({"status":"pair_failed"})");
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
