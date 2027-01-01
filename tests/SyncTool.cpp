// 联调用的命令行设备：保险库在 GACPASS_HOME，从标准输入逐行读命令，每条命令回一行。
// 与主程序用同一套 Session 和 SyncEngine，只是没有界面
#include "Platform.h"
#include "ViewModel/Session.h"
#include <iostream>
#include <sstream>
#ifdef _WIN32
#include <windows.h>
#else
#include <poll.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace
{
	const std::string Usage =
		"unlock <password> | lock | enable <port> | disable | status | wait | pair <address> | pairing | confirm | cancel | "
		"add <title> <username> <password> | set <title> <title|username|password> <value> | remove <title> | list | hash";

	Entry Find(Vault& vault, const std::string& title)
	{
		for (auto& entry : vault.List()) if (entry.title == title) return entry;
		throw std::runtime_error("no such entry");
	}

	std::string Execute(Session& session, const std::string& line)
	{
		std::istringstream input(line);
		std::string command, first, second, third;
		input >> command >> first >> second >> third;

		if (command == "unlock")
		{
			if (!Vault::Exists(session.GetDir())) Vault::Create(session.GetDir(), first);
			session.Unlock(first);
			return "ok";
		}
		if (command == "lock")
		{
			session.Lock();
			return "ok";
		}

		auto& vault = session.GetVault();
		auto& sync = session.GetSync();
		if (command == "enable")
		{
			sync.SetPort(std::stoi(first));
			sync.SetEnabled(true);
		}
		else if (command == "disable") sync.SetEnabled(false);
		else if (command == "status")
		{
			std::string text = sync.GetSummary();
			for (auto& device : sync.GetDevices()) text += " | " + device.name + ": " + device.Status();
			return text;
		}
		else if (command == "wait") sync.WaitForPairing();
		else if (command == "pair") sync.PairWith(first);
		else if (command == "pairing") return "code=" + sync.GetPairingCode() + " " + sync.GetPairingMessage();
		else if (command == "confirm") sync.ConfirmPairing();
		else if (command == "cancel") sync.CancelPairing();
		else if (command == "add")
		{
			Entry entry{ "", first, second, third, "", {} };
			vault.Save(entry);
		}
		else if (command == "set")
		{
			auto entry = Find(vault, first), base = entry;
			(second == "title" ? entry.title : second == "username" ? entry.username : entry.password) = third;
			vault.Save(entry, &base);
		}
		else if (command == "remove") vault.Remove(Find(vault, first).id);
		else if (command == "list")
		{
			std::string text;
			for (auto& entry : vault.List()) text += entry.title + "/" + entry.username + "/" + entry.password + ";";
			return text;
		}
		else if (command == "hash")
		{
			// 覆盖全部版本，含历史和墓碑
			std::string text;
			for (auto& version : vault.VersionsSince({}))
			{
				for (auto& part : { version.recordId, version.name, version.value, std::to_string(version.hlc), version.deviceId })
				{
					text += std::to_string(part.size()) + ":" + part;
				}
			}
			return Fingerprint(text);
		}
		else throw std::runtime_error(Usage);
		return "ok";
	}
}

int main()
{
#ifdef _WIN32
	auto input = GetStdHandle(STD_INPUT_HANDLE);
	auto type = GetFileType(input);
#else
	umask(077);
#endif
	auto dir = PrepareDataDir();
	InstanceLock lock(dir);
	if (!lock.Acquired())
	{
		std::cerr << "GACPASS_HOME is in use.\n";
		return 1;
	}
	Session session(dir, MonotonicSeconds);
	std::string buffer;
	while (true)
	{
		session.PollSync();
		char data[4096];
#ifdef _WIN32
		DWORD count;
		if (type == FILE_TYPE_PIPE)
		{
			if (!PeekNamedPipe(input, nullptr, 0, nullptr, &count, nullptr)) return GetLastError() == ERROR_BROKEN_PIPE ? 0 : 1;
			if (count == 0)
			{
				Sleep(10);
				continue;
			}
		}
		else if (type == FILE_TYPE_CHAR && WaitForSingleObject(input, 10) == WAIT_TIMEOUT) continue;
		if (!ReadFile(input, data, sizeof(data), &count, nullptr)) return GetLastError() == ERROR_BROKEN_PIPE ? 0 : 1;
#else
		pollfd input{ STDIN_FILENO, POLLIN, 0 };
		if (poll(&input, 1, 10) <= 0) continue;
		auto count = read(STDIN_FILENO, data, sizeof(data));
#endif
		if (count <= 0) return 0;
		buffer.append(data, count);
		for (auto end = buffer.find('\n'); end != std::string::npos; end = buffer.find('\n'))
		{
			std::string reply;
			try
			{
				reply = Execute(session, buffer.substr(0, end));
			}
			catch (const std::exception& e)
			{
				reply = std::string("error: ") + e.what();
			}
			std::cout << reply << std::endl;
			buffer.erase(0, end + 1);
		}
	}
}

// GacUI 要求程序提供这个入口
void GuiMain()
{
}
