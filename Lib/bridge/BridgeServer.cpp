#include "BridgeServer.h"
#include "BrowserProtocol.h"
#include <algorithm>
#include <iostream>
#include <charconv>
#include <chrono>

namespace
{
	bool KnownBrowser(const std::string& name)
	{
		return name == "Edge" || name == "Chrome" || name == "Chromium" || name == "Safari";
	}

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
				auto id = key.substr(5);
				peers.emplace(id, value);
				auto& browser = status.browsers[id];
				auto name = settings.find("name:" + id);
				if (name != settings.end() && KnownBrowser(name->second)) browser.name = name->second;
				if (auto it = settings.find("paired:" + id); it != settings.end())
				{
					auto& text = it->second;
					auto end = text.data() + text.size();
					int64_t time;
					auto result = std::from_chars(text.data(), end, time);
					if (result.ec == std::errc{} && result.ptr == end && time > 0) browser.paired = time;
				}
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
		auto fd = socket(AF_INET, SOCK_STREAM, 0);
		if (fd != InvalidSocket && net::PrepareListener(fd, AF_INET, true)
			&& bind(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0 && listen(fd, MaxConnections) == 0)
		{
			listener = fd;
			status.listening = true;
			return;
		}
		int error = net::LastError();
		if (fd != InvalidSocket) net::Close(fd);
		if (!net::AddressInUse(error, true)) throw ConnectionError("Browser listener: " + net::ErrorText(error));
	}
	status.message = i18n::Id::PortsBusy;
	std::cerr << "The browser extension is unavailable: all browser ports are in use.\n";
}

BridgeServer::~BridgeServer()
{
	if (listener != InvalidSocket) net::Close(listener);
}

void BridgeServer::Begin()
{
	if (!status.listening || status.pairing) return;
	deadline = clock() + BrowserPairTimeout;
	status.pairing = true;
	status.pairedId.clear();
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
		vault.SetLocalSettings(Scope, { { "peer:" + id, "" }, { "name:" + id, "" }, { "paired:" + id, "" } });
		std::erase_if(connections, [&](auto& c) { return c.channel->GetPeerCertificate() == peer->second; });
		peers.erase(peer);
		status.browsers.erase(id);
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
		auto fd = accept(listener, nullptr, nullptr);
		if (fd == InvalidSocket)
		{
			int error = net::LastError();
			if (!net::AcceptPending(error))
				std::cerr << "Cannot accept browser connection: " << net::ErrorText(error) << "\n";
			return;
		}
		// 半截握手不能占满所有名额。只替换最早的未认证连接。
		if (connections.size() >= MaxConnections)
		{
			auto old = std::ranges::find(connections, Stage::Opening, &Connection::stage);
			if (old == connections.end())
			{
				net::Close(fd);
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
		auto time = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
		vault.SetLocalSettings(Scope, { { "peer:" + id, cert }, { "paired:" + id, std::to_string(time) } });
		peers.emplace(id, cert);
		status.browsers[id].paired = time;
		status.pairedId = id;
		channel.Send(MessageType::PairConfirm, status.code);
		End(i18n::Id::BrowserPaired);
		c.stage = Stage::Sending;
		c.deadline = now + ConnectionTimeout;
	}
	else if (!message) return true;
	else if (c.stage == Stage::Request)
	{
		if (message->type != MessageType::BrowserRequest) return false;
		std::string name;
		auto reply = handler(message->body, name);
		// Only this authenticated channel identifies the profile. A missing field is a legacy client.
		auto id = Fingerprint(channel.GetPeerCertificate());
		auto& browser = status.browsers.at(id);
		if (browser.name.empty() && KnownBrowser(name))
		{
			try
			{
				vault.SetLocalSettings(Scope, { { "name:" + id, name } });
				browser.name = name;
				changed = true;
			}
			catch (const std::exception&)
			{
				std::cerr << "Cannot save browser name.\n";
			}
		}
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
