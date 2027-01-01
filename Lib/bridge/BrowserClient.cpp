#include "BrowserClient.h"
#include "BrowserProtocol.h"
#include "Platform.h"
#include "Sync/PairExchange.h"
#include <cerrno>
#include <chrono>
#include <thread>
#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>
#endif

namespace
{
	struct Client
	{
		Identity identity;
		std::string pin;
	};

#ifndef _WIN32
	[[noreturn]] void Fail(const char* action)
	{
		throw std::system_error(errno, std::generic_category(), action);
	}

#endif

	Client Load(const std::filesystem::path& file)
	{
#ifdef _WIN32
		auto data = ReadBrowserIdentity(file);
		if (data.empty()) return {};
#else
		int fd = open(file.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
		if (fd < 0)
		{
			if (errno == ENOENT) return {};
			Fail("Cannot open browser identity");
		}
		struct stat info{};
		// 两段 DER（各自的长度以十进制写在前一行），最后是固定长度的指纹。
		bool valid = fstat(fd, &info) == 0 && S_ISREG(info.st_mode) && info.st_uid == geteuid()
			&& (info.st_mode & 0777) == 0600 && info.st_size > 64 && info.st_size <= 65536;
		std::string data(valid ? info.st_size : 0, '\0');
		auto count = read(fd, data.data(), data.size());
		close(fd);
		if (!valid || count != info.st_size) throw std::runtime_error("Invalid browser identity file or permissions.");
#endif
		size_t position = 0;
		auto readPart = [&]()
		{
			size_t end;
			auto length = std::stoul(data.substr(position), &end);
			position += end;
			if (data.at(position++) != '\n' || !length || length > data.size() - position) throw std::runtime_error("Invalid browser identity.");
			auto part = data.substr(position, length);
			position += length;
			return part;
		};
		Client client{ { readPart(), readPart() }, data.substr(position) };
		if (client.pin.size() != 64) throw std::runtime_error("Invalid server fingerprint.");
		return client;
	}

	void Save(const std::filesystem::path& file, const Identity& identity, const std::string& pin)
	{
		auto part = [](const std::string& data) { return std::to_string(data.size()) + "\n" + data; };
		auto data = part(identity.key) + part(identity.certificate) + pin;
#ifdef _WIN32
		WritePrivateFile(file, data);
#else
		auto temp = file.string() + ".XXXXXX";
		int fd = mkstemp(temp.data());
		if (fd == -1) Fail("Cannot create browser identity");
		bool written = fchmod(fd, 0600) == 0 && write(fd, data.data(), data.size()) == static_cast<ssize_t>(data.size()) && fsync(fd) == 0;
		if (close(fd) == 0 && written && rename(temp.c_str(), file.c_str()) == 0) return;
		int error = errno;
		unlink(temp.c_str());
		throw std::system_error(error, std::generic_category(), "Cannot save browser identity");
#endif
	}

	// TLS 1.3 客户端握手完成时，服务端可能尚未验证客户端证书。收到 Ready 后才发业务数据。
	std::unique_ptr<Channel> Connect(TlsContext& context, const std::string& pin, bool& rejected)
	{
		for (auto port : BrowserPorts)
		{
			auto address = BrowserAddress(port);
			try
			{
				auto purpose = pin.empty() ? Purpose::BrowserPair : Purpose::Browser;
				auto channel = Channel::Connect(context, reinterpret_cast<sockaddr*>(&address), sizeof(address), purpose, pin);
				auto deadline = MonotonicSeconds() + 2;
				do
				{
					if (channel->Open())
					{
						if (pin.empty()) return channel;
						rejected = true;
						if (auto message = channel->Receive())
						{
							if (message->type == MessageType::BrowserReady && message->body.empty()) return channel;
							break;
						}
					}
					std::this_thread::sleep_for(std::chrono::milliseconds(5));
				} while (MonotonicSeconds() < deadline);
			}
			// 端口可能空闲、被其他程序占用，或属于不同保险库。逐个尝试，耗尽后由调用方提示。
			catch (const ConnectionError&) { continue; }
			catch (const ProtocolError&) { continue; }
		}
		return {};
	}
}

std::string browser::Request(const std::filesystem::path& file, const std::string& json)
{
	auto client = Load(file);
	constexpr auto unpaired = R"({"status":"unpaired"})";
	if (client.pin.empty()) return unpaired;
	TlsContext context(client.identity, { {}, [](const Channel& channel)
	{
		return Fingerprint(channel.GetPeerCertificate()) == channel.GetExpectedPeer();
	} });
	bool rejected = false;
	auto channel = Connect(context, client.pin, rejected);
	if (!channel) return rejected ? unpaired : R"({"status":"not_running"})";
	channel->Send(MessageType::BrowserRequest, json);
	auto deadline = MonotonicSeconds() + 10;
	while (MonotonicSeconds() < deadline)
	{
		if (channel->Flush())
		{
			if (auto message = channel->Receive())
			{
				if (message->type != MessageType::BrowserReply) throw ProtocolError("Expected browser reply.");
				return message->body;
			}
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	throw ConnectionError("Browser request timed out.");
}

bool browser::Pair(const std::filesystem::path& file, const Decide& decide)
{
	auto identity = GenerateIdentity();
	TlsContext context(identity, { {}, [](const Channel&) { return true; } });
	bool rejected = false;
	auto channel = Connect(context, "", rejected);
	if (!channel) return false;
	PairExchange exchange;
	exchange.Start(*channel);
	std::string code;
	bool confirmed = false;
	auto deadline = MonotonicSeconds() + BrowserPairTimeout;
	while (MonotonicSeconds() < deadline)
	{
		if (channel->Flush())
		{
			if (auto message = channel->Receive())
			{
				if (code.empty()) code = exchange.Handle(*channel, identity.certificate, *message);
				else
				{
					if (!confirmed || message->type != MessageType::PairConfirm || message->body != code) return false;
					Save(file, identity, Fingerprint(channel->GetPeerCertificate()));
					return true;
				}
			}
			if (!code.empty() && !confirmed)
			{
				auto decision = decide(code);
				if (decision == Decision::Cancel) return false;
				if (decision == Decision::Confirm)
				{
					channel->Send(MessageType::PairConfirm, code);
					confirmed = true;
				}
			}
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	return false;
}
