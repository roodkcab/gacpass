#include "BridgeServer.h"
#include "BrowserProtocol.h"
#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <iostream>
#include <system_error>
#include <unistd.h>

namespace
{
	constexpr int MaxConnections = 16;
	constexpr int ConnectionTimeout = 5;
	constexpr auto Scope = Vault::Scope::Browser;
}

BridgeServer::BridgeServer(Vault& _vault, Clock _clock, Handler _handler)
	: vault(_vault)
	, clock(_clock)
	, handler(std::move(_handler))
{
	try
	{
		auto settings = vault.GetLocalSettings(Scope);
		if (settings.empty())
		{
			auto identity = GenerateIdentity();
			settings = { { "key", identity.key }, { "certificate", identity.certificate } };
			vault.SetLocalSettings(Scope, settings);
		}
		certificate = settings.at("certificate");
		for (auto& [key, value] : settings)
		{
			if (key.starts_with("peer:") && key == "peer:" + Fingerprint(value))
			{
				peers.emplace(key.substr(5), value);
				status.browsers.push_back(key.substr(5));
			}
		}
		context = std::make_unique<TlsContext>(Identity{ settings.at("key"), certificate }, TlsContext::Policy{
			[this](Purpose purpose)
			{
				return purpose == Purpose::Browser || (purpose == Purpose::BrowserPair && status.pairing && !pairing);
			},
			[this](const Channel& channel)
			{
				auto& cert = channel.GetPeerCertificate();
				if (channel.GetPurpose() == Purpose::BrowserPair) return status.pairing && !pairing && cert != certificate;
				auto peer = peers.find(Fingerprint(cert));
				return channel.GetPurpose() == Purpose::Browser && peer != peers.end() && peer->second == cert;
			} });
		Listen();
	}
	catch (const std::exception& error)
	{
		std::cerr << "The browser extension is unavailable: " << error.what() << "\n";
		status.message = i18n::Id::BrowserStart;
	}
}

void BridgeServer::Listen()
{
	for (auto port : BrowserPorts)
	{
		auto address = BrowserAddress(port);
		int fd = socket(AF_INET, SOCK_STREAM, 0);
		int on = 1;
		if (fd >= 0 && fcntl(fd, F_SETFD, FD_CLOEXEC) == 0 && fcntl(fd, F_SETFL, O_NONBLOCK) == 0
			&& setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on)) == 0
			&& bind(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0 && listen(fd, MaxConnections) == 0)
		{
			listener = fd;
			status.listening = true;
			return;
		}
		int error = errno;
		if (fd >= 0) close(fd);
		if (error != EADDRINUSE) throw std::system_error(error, std::generic_category(), "Browser listener");
	}
	status.message = i18n::Id::PortsBusy;
	std::cerr << "The browser extension is unavailable: all browser ports are in use.\n";
}

BridgeServer::~BridgeServer()
{
	if (listener >= 0) close(listener);
}

void BridgeServer::Begin()
{
	if (!status.listening || status.pairing) return;
	deadline = clock() + BrowserPairTimeout;
	status.pairing = true;
	status.message = i18n::Id::BrowserBegin;
	changed = true;
}

void BridgeServer::End(i18n::Id message)
{
	status.pairing = status.confirmedByBrowser = false;
	status.code.clear();
	status.message = message;
	exchange = {};
	pairing = nullptr;
	changed = true;
}

void BridgeServer::Cancel()
{
	if (!status.pairing) return;
	std::erase_if(connections, [](auto& c) { return c.channel->GetPurpose() == Purpose::BrowserPair; });
	End(i18n::Id::BrowserCancel);
}

void BridgeServer::Confirm()
{
	if (!status.confirmedByBrowser) return;
	if (clock() >= deadline)
	{
		Cancel();
		status.message = i18n::Id::BrowserTimeout;
		return;
	}
	// 下一次 Poll 先检查对端是否已经断开，再保存。
	pairing->stage = Stage::Waiting;
}

void BridgeServer::Remove(const std::string& id)
{
	auto peer = peers.find(id);
	if (peer == peers.end()) return;
	try
	{
		vault.SetLocalSettings(Scope, { { "peer:" + id, "" } });
		std::erase_if(connections, [&](auto& c) { return c.channel->GetPeerCertificate() == peer->second; });
		peers.erase(peer);
		std::erase(status.browsers, id);
		if (status.pairing) Cancel();
		status.message = i18n::Id::BrowserRemoved;
	}
	catch (const std::exception& e)
	{
		std::cerr << "Cannot remove browser: " << e.what() << "\n";
		status.message = i18n::Id::BrowserRemoveFailed;
	}
	changed = true;
}

void BridgeServer::Accept(int64_t now)
{
	for (int i = 0; i < MaxConnections; i++)
	{
		int fd = accept(listener, nullptr, nullptr);
		if (fd == -1)
		{
			if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
				std::cerr << "Cannot accept browser connection: " << std::generic_category().message(errno) << "\n";
			return;
		}
		// 半截握手不能占满所有名额。只替换最早的未认证连接。
		if (connections.size() >= MaxConnections)
		{
			auto old = std::ranges::find(connections, Stage::Opening, &Connection::stage);
			if (old == connections.end())
			{
				close(fd);
				return;
			}
			connections.erase(old);
		}
		connections.push_back({ Channel::Accept(*context, fd), now + ConnectionTimeout });
	}
}

bool BridgeServer::Poll()
{
	if (!status.listening) return false;
	auto now = clock();
	if (status.pairing && now >= deadline)
	{
		Cancel();
		status.message = i18n::Id::BrowserTimeout;
	}
	try
	{
		Accept(now);
	}
	catch (const ConnectionError& e)
	{
		std::cerr << "Cannot accept browser connection: " << e.what() << "\n";
	}
	std::erase_if(connections, [&](Connection& connection)
	{
		try
		{
			if (now < connection.deadline && Advance(connection, now)) return false;
		}
		catch (const std::exception& e)
		{
			if (&connection == pairing) std::cerr << "Browser pairing failed: " << e.what() << "\n";
		}
		if (&connection == pairing) End(i18n::Id::BrowserInterrupted);
		return true;
	});
	return std::exchange(changed, false);
}

bool BridgeServer::Advance(Connection& c, int64_t now)
{
	auto& channel = *c.channel;
	if (c.stage == Stage::Opening)
	{
		if (!channel.Open()) return true;
		if (channel.GetPurpose() == Purpose::BrowserPair)
		{
			if (!status.pairing || pairing) return false;
			pairing = &c;
			exchange.Start(channel);
			c.stage = Stage::Exchange;
		}
		else
		{
			channel.Send(MessageType::BrowserReady, "");
			c.stage = Stage::Request;
		}
	}
	if (!channel.Flush()) return true;
	if (c.stage == Stage::Sending) return false;
	auto message = channel.Receive();
	if (c.stage == Stage::Waiting)
	{
		if (message) return false;
		auto& cert = channel.GetPeerCertificate();
		auto id = Fingerprint(cert);
		vault.SetLocalSettings(Scope, { { "peer:" + id, cert } });
		if (peers.emplace(id, cert).second) status.browsers.push_back(id);
		channel.Send(MessageType::PairConfirm, status.code);
		End(i18n::Id::BrowserPaired);
		c.stage = Stage::Sending;
		c.deadline = now + ConnectionTimeout;
	}
	else if (!message) return true;
	else if (c.stage == Stage::Request)
	{
		if (message->type != MessageType::BrowserRequest) return false;
		auto reply = handler(message->body);
		if (reply.size() > MaxBridgeReply) return false;
		channel.Send(MessageType::BrowserReply, reply);
		c.stage = Stage::Sending;
	}
	else if (c.stage == Stage::Exchange)
	{
		status.code = exchange.Handle(channel, certificate, *message);
		if (!status.code.empty())
		{
			c.stage = Stage::Confirm;
			c.deadline = deadline;
			status.message = i18n::Id::BrowserCompare;
			changed = true;
		}
	}
	else
	{
		if (status.confirmedByBrowser || message->type != MessageType::PairConfirm || message->body != status.code) return false;
		status.confirmedByBrowser = true;
		status.message = i18n::Id::BrowserConfirmed;
		changed = true;
	}
	return !channel.Flush() || c.stage != Stage::Sending;
}
