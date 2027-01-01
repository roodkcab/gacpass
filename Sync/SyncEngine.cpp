#include "SyncEngine.h"
#include "Socket.h"
#include <algorithm>
#include <cstring>
#ifndef _WIN32
#include <netdb.h>
#include <unistd.h>
#endif

namespace
{
	constexpr int64_t DefaultPort = 21847;
	constexpr int64_t OpenTimeout = 10;			// 连接、握手到收到问候
	constexpr int64_t RetryInterval = 10;		// 重连和重新监听的间隔
	constexpr int64_t PingInterval = 20;
	constexpr int64_t SilenceTimeout = 60;		// 这么久没收到数据视为断线
	constexpr int64_t PairingTimeout = 120;
	constexpr int MaxPairingFailures = 3;
	constexpr int MaxUnopenedConnections = 16;	// 尚未验证身份的连接数上限

	struct Address
	{
		sockaddr_storage storage{};
		socklen_t length = 0;
	};

	// 只接受数字地址：查询域名会卡住界面
	Address ParseAddress(const std::string& text)
	{
		auto colon = text.rfind(':');
		if (colon != std::string::npos)
		{
			auto host = text.substr(0, colon), service = text.substr(colon + 1);
			bool brackets = host.size() > 2 && host.front() == '[' && host.back() == ']';
			if (brackets) host = host.substr(1, host.size() - 2);
			addrinfo hints{}, *found = nullptr;
			hints.ai_flags = AI_NUMERICHOST | AI_NUMERICSERV;
			hints.ai_family = brackets ? AF_INET6 : AF_INET;
			hints.ai_socktype = SOCK_STREAM;
			if (!host.empty() && !service.empty() && getaddrinfo(host.c_str(), service.c_str(), &hints, &found) == 0)
			{
				Address address;
				memcpy(&address.storage, found->ai_addr, found->ai_addrlen);
				address.length = static_cast<SocketLength>(found->ai_addrlen);
				freeaddrinfo(found);
				return address;
			}
		}
		throw VaultError(VaultError::Code::InvalidInput, "The address should look like 192.0.2.1:21847.");
	}

	std::string DeviceName()
	{
		char name[MaxDeviceNameSize + 1] = {};
		if (gethostname(name, MaxDeviceNameSize) != 0) return "Unknown";
		return name;
	}
}

SyncEngine::SyncEngine(Vault& _vault, Clock _clock)
	: vault(_vault)
	, clock(_clock)
	, port(DefaultPort)
{
	auto settings = vault.GetLocalSettings(Vault::Scope::Sync);
	for (auto& [name, value] : settings)
	{
		if (name == "enabled") enabled = true;
		else if (name == "port") port = std::stoll(value);
		else if (name.starts_with("peer_certificate:")) peers[name.substr(name.find(':') + 1)].certificate = value;
		else if (name.starts_with("peer_name:")) peers[name.substr(name.find(':') + 1)].name = value;
		else if (name.starts_with("peer_address:")) peers[name.substr(name.find(':') + 1)].address = value;
	}
	if (enabled) Start();
}

SyncEngine::~SyncEngine()
{
	Stop();
}

/***********************************************************************
开关与设置
***********************************************************************/

void SyncEngine::SetEnabled(bool value)
{
	if (enabled == value) return;
	vault.SetLocalSettings(Vault::Scope::Sync, { { "enabled", value ? "1" : "" } });
	enabled = value;
	changes.status = true;
	if (enabled) Start();
	else Stop();
}

void SyncEngine::Start()
{
	try
	{
		auto settings = vault.GetLocalSettings(Vault::Scope::Sync);
		if (!settings.contains("key"))
		{
			auto identity = GenerateIdentity();
			settings["key"] = identity.key;
			settings["certificate"] = identity.certificate;
			vault.SetLocalSettings(Vault::Scope::Sync, { { "key", identity.key }, { "certificate", identity.certificate } });
		}
		Identity identity{ settings.at("key"), settings.at("certificate") };
		certificate = identity.certificate;

		context = std::make_unique<TlsContext>(identity, TlsContext::Policy{
			[this](Purpose purpose)
			{
				return purpose == Purpose::Sync || (purpose == Purpose::Pair && pairing.stage == PairingStage::Waiting);
			},
			[this](const Channel& channel)
			{
				// 配对时任何证书都先放行，由短码核对决定是否信任
				if (channel.GetPurpose() == Purpose::Pair) return true;
				auto id = Fingerprint(channel.GetPeerCertificate());
				auto peer = peers.find(id);
				return peer != peers.end() && peer->second.certificate == channel.GetPeerCertificate()
					&& (!channel.IsOutgoing() || id == channel.GetExpectedPeer());
			} });
		failedPort = 0;
		error.clear();
		nextListen = 0;
		for (auto& [_, peer] : peers) peer.nextDial = 0;
	}
	catch (const std::exception& e)
	{
		// 同步出错不影响使用保险库
		error = e.what();
	}
}

void SyncEngine::Stop()
{
	// Keep the terminal notice for the wizard after closing a temporary listener.
	if (!temporary || pairing.stage != PairingStage::Idle) EndPairing();
	enabled = temporary = false;
	connections.clear();
	if (listener != InvalidSocket) net::Close(listener);
	listener = InvalidSocket;
	context.reset();
	failedPort = 0;
	error.clear();
	for (auto& [id, peer] : peers)
	{
		peer.clockWarning = false;
		SetStatus(id, false);
	}
}

void SyncEngine::SetPort(int64_t value)
{
	if (value < 1024 || value > 65535) throw VaultError(VaultError::Code::InvalidInput, "The port should be between 1024 and 65535.");
	vault.SetLocalSettings(Vault::Scope::Sync, { { "port", std::to_string(value) } });
	port = value;
	if (listener != InvalidSocket) net::Close(listener);
	listener = InvalidSocket;
	nextListen = 0;
	changes.status = true;
}

std::vector<std::string> SyncEngine::GetAddresses() const
{
	return net::Addresses(port);
}

std::vector<SyncEngine::Device> SyncEngine::GetDevices() const
{
	std::vector<Device> devices;
	for (auto& [id, peer] : peers)
	{
		devices.push_back({ id, peer.name, peer.address, peer.connected, peer.reason, peer.clockWarning });
	}
	return devices;
}

void SyncEngine::RemoveDevice(const std::string& id)
{
	SavePeer(id, nullptr);
	peers.erase(id);
	// 已建立的连接立即断开
	connections.remove_if([&](const Connection& connection)
	{
		return connection.channel && connection.channel->GetPurpose() == Purpose::Sync
			&& (connection.channel->GetExpectedPeer() == id || Fingerprint(connection.channel->GetPeerCertificate()) == id);
	});
	// 不再显示已移除设备的配对结果
	if (pairing.stage == PairingStage::Idle) EndPairing();
	changes.status = true;
}

namespace
{
	constexpr const char* ClockWarning = "Rejected changes dated more than 24 hours ahead. Check the clocks of your devices.";
}

std::string SyncEngine::Device::Status() const
{
	std::string text = connected ? "Connected" : reason.empty() ? "Offline" : "Offline: " + reason;
	return clockWarning ? text + ". " + ClockWarning : text;
}

SyncEngine::Issue SyncEngine::GetIssue() const
{
	if (!enabled) return {};
	if (!error.empty()) return { error, failedPort, {} };
	for (auto& [_, peer] : peers)
	{
		if (peer.clockWarning) return { {}, 0, peer.name };
	}
	return {};
}

std::string SyncEngine::GetSummary() const
{
	if (!enabled) return "Sync is off";
	auto issue = GetIssue();
	if (issue.listenPort) return "Sync error: cannot listen on port " + std::to_string(issue.listenPort) + " (" + issue.reason + ").";
	if (!issue.reason.empty()) return "Sync error: " + issue.reason;
	if (issue.clockPeer) return "Sync with " + *issue.clockPeer + ": " + ClockWarning;
	size_t connected = 0;
	for (auto& [_, peer] : peers)
	{
		if (peer.connected) connected++;
	}
	return "Sync: " + std::to_string(connected) + " of " + std::to_string(peers.size()) + " devices connected";
}

void SyncEngine::SavePeer(const std::string& id, const Peer* peer)
{
	Vault::Settings settings{
		{ "peer_certificate:" + id, peer ? peer->certificate : "" },
		{ "peer_name:" + id, peer ? peer->name : "" },
		{ "peer_address:" + id, peer ? peer->address : "" },
	};
	if (peer && temporary) settings["enabled"] = "1";
	vault.SetLocalSettings(Vault::Scope::Sync, settings);
	if (peer) temporary = false;
}

void SyncEngine::SetStatus(const std::string& id, bool connected, const std::string& reason)
{
	auto peer = peers.find(id);
	if (peer == peers.end() || (peer->second.connected == connected && peer->second.reason == reason)) return;
	peer->second.connected = connected;
	peer->second.reason = reason;
	changes.status = true;
}

/***********************************************************************
连接
***********************************************************************/

SyncEngine::Changes SyncEngine::Poll()
{
	if (context)
	{
		int64_t now = clock();
		if (pairing.stage != PairingStage::Idle && now >= pairing.deadline) EndPairing(PairNotice::Timeout);
		Listen(now);
		Accept(now);
		Dial(now);
		for (auto& connection : connections)
		{
			if (!connection.channel) continue;
			try
			{
				Step(connection, now);
			}
			catch (const std::exception& e)
			{
				Drop(connection, e.what());
			}
		}
		connections.remove_if([](const Connection& connection) { return !connection.channel; });
	}
	// Stop outside the connection loop: Stop clears the list.
	if (temporary && pairing.stage == PairingStage::Idle) Stop();
	return std::exchange(changes, {});
}

void SyncEngine::Listen(int64_t now)
{
	if (listener != InvalidSocket || now < nextListen) return;
	nextListen = now + RetryInterval;

	// 优先用同时接受 IPv4 的 IPv6 套接字，系统关闭了 IPv6 时退回 IPv4
	for (int family : { AF_INET6, AF_INET })
	{
		auto fd = socket(family, SOCK_STREAM, 0);
		if (fd == InvalidSocket) continue;
		Address address;
		if (family == AF_INET6)
		{
			auto& v6 = reinterpret_cast<sockaddr_in6&>(address.storage);
			v6.sin6_family = AF_INET6;
			v6.sin6_port = htons(static_cast<uint16_t>(port));
			address.length = sizeof(v6);
		}
		else
		{
			auto& v4 = reinterpret_cast<sockaddr_in&>(address.storage);
			v4.sin_family = AF_INET;
			v4.sin_port = htons(static_cast<uint16_t>(port));
			address.length = sizeof(v4);
		}
		if (net::PrepareListener(fd, family)
			&& bind(fd, reinterpret_cast<sockaddr*>(&address.storage), address.length) == 0
			&& listen(fd, MaxUnopenedConnections) == 0)
		{
			listener = fd;
			if (!error.empty()) changes.status = true;
			failedPort = 0;
			error.clear();
			return;
		}
		int failure = net::LastError();
		auto reason = net::ErrorText(failure);
		net::Close(fd);
		if (failedPort != port || error != reason) changes.status = true;
		failedPort = port;
		error = reason;
		// 端口被占用时不能退回 IPv4，否则两个程序会各占一半
		if (net::AddressInUse(failure)) return;
	}
}

void SyncEngine::Accept(int64_t now)
{
	if (listener == InvalidSocket) return;
	auto unopened = std::count_if(connections.begin(), connections.end(), [](const Connection& connection) { return !connection.open; });
	for (; unopened < MaxUnopenedConnections; unopened++)
	{
		auto fd = accept(listener, nullptr, nullptr);
		// 没有新连接，或对方已放弃；真正的资源不足会在下次再试
		if (fd == InvalidSocket) return;
		try
		{
			Connection connection;
			connection.channel = Channel::Accept(*context, fd);
			connection.deadline = now + OpenTimeout;
			connections.push_back(std::move(connection));
		}
		catch (const ConnectionError&)
		{
			// 只影响这一条连接，对方会重试
		}
	}
}

void SyncEngine::Dial(int64_t now)
{
	for (auto& [id, peer] : peers)
	{
		if (peer.address.empty() || peer.connected || now < peer.nextDial) continue;
		bool dialing = std::any_of(connections.begin(), connections.end(), [&](const Connection& connection)
		{
			return connection.channel && connection.channel->GetExpectedPeer() == id;
		});
		if (dialing) continue;
		peer.nextDial = now + RetryInterval;
		try
		{
			auto address = ParseAddress(peer.address);
			Connection connection;
			connection.channel = Channel::Connect(*context, reinterpret_cast<sockaddr*>(&address.storage), address.length, Purpose::Sync, id);
			connection.deadline = now + OpenTimeout;
			connections.push_back(std::move(connection));
		}
		catch (const std::exception& e)
		{
			SetStatus(id, false, e.what());
		}
	}
}

// 每次最多处理一条消息，不让大量数据卡住界面。出错时抛出，由 Poll 断开这条连接
void SyncEngine::Step(Connection& connection, int64_t now)
{
	auto& channel = *connection.channel;
	bool pair = channel.GetPurpose() == Purpose::Pair;
	bool established = pair ? pairing.connection == &connection && !pairing.code.empty() : connection.greeted;
	if (!established && now >= connection.deadline) throw ConnectionError("The other device did not respond.");
	if (!channel.Open()) return;

	if (!connection.open)
	{
		connection.open = true;
		connection.lastReceived = connection.lastPing = now;
		if (pair) OpenPairing(connection);
		// 版本 1 刚连上时先读后写，读到不兼容的问候就断开，自己的问候没发出来，本机就不知道原因。
		// 所以本机晚发：监听方等下一次，连接方等收到对方的问候
		else return;
	}
	if (!pair && !channel.IsOutgoing()) SendHello(connection);
	if (!connection.finishing)
	{
		if (auto message = channel.Receive())
		{
			connection.lastReceived = now;
			if (channel.GetPurpose() == Purpose::Pair) HandlePair(connection, *message);
			else HandleSync(connection, *message);
		}
	}
	if (channel.GetPurpose() == Purpose::Sync)
	{
		if (now - connection.lastReceived >= SilenceTimeout) throw ConnectionError("The other device did not respond.");
		if (now - connection.lastPing >= PingInterval)
		{
			channel.Send(MessageType::Ping, "");
			connection.lastPing = now;
		}
		if (connection.greeted) SendChanges(connection);
	}
	if (channel.Flush() && connection.finishing) connection.channel.reset();
}

void SyncEngine::Drop(Connection& connection, const std::string& reason)
{
	auto channel = std::move(connection.channel);
	if (pairing.connection == &connection)
	{
		pairing.failures++;
		if (pairing.address.empty() && pairing.failures < MaxPairingFailures)
		{
			// 监听方可以再等下一次尝试，但总时限不变
			auto failures = pairing.failures;
			auto deadline = pairing.deadline;
			StartPairing(PairingStage::Waiting, "");
			pairing.failures = failures;
			pairing.deadline = deadline;
			pairing.notice = PairNotice::Retry;
			pairing.detail = reason;
		}
		else
		{
			EndPairing(PairNotice::Failed, reason);
		}
	}
	else if (channel->GetPurpose() == Purpose::Sync)
	{
		SetOffline(*channel, reason);
	}
}

void SyncEngine::SetOffline(const Channel& channel, const std::string& reason)
{
	auto id = channel.IsOutgoing() ? channel.GetExpectedPeer() : Fingerprint(channel.GetPeerCertificate());
	bool connected = std::any_of(connections.begin(), connections.end(), [&](const Connection& other)
	{
		return other.channel && other.greeted && Fingerprint(other.channel->GetPeerCertificate()) == id;
	});
	if (!connected) SetStatus(id, false, reason);
}

/***********************************************************************
同步
***********************************************************************/

void SyncEngine::HandleSync(Connection& connection, const Message& message)
{
	auto id = Fingerprint(connection.channel->GetPeerCertificate());
	auto& peer = peers.at(id);
	if (message.type == MessageType::Hello && !connection.greeted)
	{
		SendHello(connection);
		try
		{
			auto hello = DecodeHello(message.body);
			if (hello.deviceId == vault.GetDeviceId()) throw ProtocolError("The other device uses a copy of this vault.");
			connection.known = std::move(hello.known);
		}
		catch (const ProtocolError& e)
		{
			// 本机的问候发完再断开，对方才能看到同样的原因
			SetOffline(*connection.channel, e.what());
			connection.finishing = true;
			return;
		}
		connection.greeted = true;
		peer.clockWarning = false;
		SetStatus(id, true);
	}
	else if (message.type == MessageType::Versions && connection.greeted)
	{
		auto versions = DecodeVersions(message.body);
		auto result = vault.Merge(versions);
		for (auto& version : versions)
		{
			auto& hlc = connection.known[version.deviceId];
			hlc = std::max(hlc, version.hlc);
		}
		if (result.changed) changes.data = true;
		if (result.rejected > 0)
		{
			peer.clockWarning = true;
			changes.status = true;
		}
	}
	else if (message.type != MessageType::Ping)
	{
		throw ProtocolError("Received an unexpected message.");
	}
}

void SyncEngine::SendHello(Connection& connection)
{
	if (connection.helloSent) return;
	connection.channel->Send(MessageType::Hello, EncodeHello({ vault.GetDeviceId(), vault.GetVersionVector() }));
	connection.helloSent = true;
}

void SyncEngine::SendChanges(Connection& connection)
{
	auto change = vault.GetChangeCount();
	if (connection.sentChange == change) return;
	auto versions = vault.VersionsSince(connection.known);
	for (auto& body : EncodeVersions(versions)) connection.channel->Send(MessageType::Versions, body);
	for (auto& version : versions)
	{
		auto& hlc = connection.known[version.deviceId];
		hlc = std::max(hlc, version.hlc);
	}
	connection.sentChange = change;
}

/***********************************************************************
配对

连接方 I 和监听方 R 先建立互不验证身份的 TLS，再交换随机数：
	I -> R  承诺 SHA256(nI)
	R -> I  nR
	I -> R  nI（R 核对承诺）
短码由双方证书、nI、nR 和本次 TLS 会话的导出值算出。中间人与两端各有一段会话，
它必须在看到对方随机数之前定下自己的随机数，因此只能碰运气（百万分之一），不能靠穷举凑出相同短码。
两端用户都确认短码一致，才保存对方证书。
***********************************************************************/

void SyncEngine::BeginPairing(const std::optional<std::string>& address)
{
	if (pairing.stage != PairingStage::Idle) return;
	if (!enabled)
	{
		temporary = enabled = true;
		Start();
	}
	try
	{
		if (!context) throw std::runtime_error(error);
		if (address) PairWith(*address);
		else WaitForPairing();
	}
	catch (...)
	{
		if (temporary) Stop();
		throw;
	}
}

void SyncEngine::WaitForPairing()
{
	if (!context) throw VaultError(VaultError::Code::InvalidInput, "Please enable sync first.");
	StartPairing(PairingStage::Waiting, "");
	pairing.notice = PairNotice::Waiting;
}

void SyncEngine::PairWith(const std::string& text)
{
	if (!context) throw VaultError(VaultError::Code::InvalidInput, "Please enable sync first.");
	auto address = ParseAddress(text);
	Connection connection;
	connection.channel = Channel::Connect(*context, reinterpret_cast<sockaddr*>(&address.storage), address.length, Purpose::Pair, "");
	connection.deadline = clock() + OpenTimeout;
	StartPairing(PairingStage::Connecting, text);
	connections.push_back(std::move(connection));
	pairing.connection = &connections.back();
	pairing.notice = PairNotice::Connecting;
}

void SyncEngine::StartPairing(PairingStage stage, const std::string& address)
{
	EndPairing();
	pairing.stage = stage;
	pairing.address = address;
	pairing.deadline = clock() + PairingTimeout;
}

std::string SyncEngine::GetPairingMessage() const
{
	switch (pairing.notice)
	{
	case PairNotice::Waiting: return "Waiting for the other device.";
	case PairNotice::Connecting: return "Connecting.";
	case PairNotice::Compare: return "Confirm only if both devices show the same code.";
	case PairNotice::Confirmed: return "Waiting for the other device to confirm.";
	case PairNotice::Timeout: return "Pairing timed out.";
	case PairNotice::Cancelled: return "Pairing cancelled.";
	case PairNotice::Failed: return "Pairing failed: " + pairing.detail;
	case PairNotice::Retry: return "Pairing failed: " + pairing.detail + " Waiting for another attempt.";
	case PairNotice::Paired: return "Paired with " + pairing.detail + ".";
	case PairNotice::None: return {};
	}
	return {};
}

void SyncEngine::EndPairing(PairNotice notice, const std::string& detail)
{
	if (pairing.connection) pairing.connection->channel.reset();
	pairing = {};
	pairing.notice = notice;
	pairing.detail = detail;
	changes.status = true;
}

void SyncEngine::CancelPairing()
{
	if (pairing.stage != PairingStage::Idle) EndPairing(PairNotice::Cancelled);
	if (temporary) Stop();
}

void SyncEngine::OpenPairing(Connection& connection)
{
	if (!connection.channel->IsOutgoing())
	{
		// 握手期间可能已有另一条连接先开始配对
		if (pairing.stage != PairingStage::Waiting) throw ProtocolError("Another device is pairing.");
		pairing.connection = &connection;
		pairing.stage = PairingStage::Connecting;
		changes.status = true;
	}
	if (connection.channel->GetPeerCertificate() == certificate) throw ProtocolError("This is the same device.");

	pairing.exchange.Start(*connection.channel);
}

void SyncEngine::HandlePair(Connection& connection, const Message& message)
{
	if (pairing.code.empty())
	{
		pairing.code = pairing.exchange.Handle(*connection.channel, certificate, message);
		if (pairing.code.empty()) return;
		pairing.stage = PairingStage::Comparing;
		pairing.notice = PairNotice::Compare;
		changes.status = true;
		return;
	}
	if (message.type != MessageType::PairConfirm || pairing.remote) throw ProtocolError("Received an unexpected message.");
	pairing.remote = DecodePairConfirm(message.body);
	if (pairing.remote->deviceId == vault.GetDeviceId()) throw ProtocolError("The other device uses a copy of this vault.");
	if (pairing.stage == PairingStage::Confirmed) CompletePairing();
}

void SyncEngine::ConfirmPairing()
{
	if (pairing.stage != PairingStage::Comparing) return;
	pairing.connection->channel->Send(MessageType::PairConfirm, EncodePairConfirm({ vault.GetDeviceId(), DeviceName() }));
	pairing.stage = PairingStage::Confirmed;
	pairing.notice = PairNotice::Confirmed;
	changes.status = true;
	if (pairing.remote) CompletePairing();
}

void SyncEngine::CompletePairing()
{
	auto& connection = *pairing.connection;
	Peer peer;
	peer.certificate = connection.channel->GetPeerCertificate();
	peer.name = pairing.remote->name;
	auto id = Fingerprint(peer.certificate);
	auto existing = peers.find(id);
	// 监听方不知道对方的监听地址，重新配对时保留原来的
	peer.address = !pairing.address.empty() || existing == peers.end() ? pairing.address : existing->second.address;
	SavePeer(id, &peer);
	if (existing == peers.end())
	{
		peers[id] = std::move(peer);
	}
	else
	{
		existing->second.name = peer.name;
		existing->second.address = peer.address;
		existing->second.nextDial = 0;
	}
	// 本机的确认消息可能还没发出，发完再断开
	connection.finishing = true;
	connection.deadline = clock() + OpenTimeout;
	pairing.connection = nullptr;
	EndPairing(PairNotice::Paired, peers.at(id).name);
	pairing.pairedId = id;
}
