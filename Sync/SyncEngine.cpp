#include "SyncEngine.h"
#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <unistd.h>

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
	constexpr size_t NonceSize = 32;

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
				address.length = found->ai_addrlen;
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

	std::string RandomNonce()
	{
		std::string nonce(NonceSize, '\0');
		RandomBytes(nonce.data(), nonce.size());
		return nonce;
	}

	std::string Commitment(const std::string& nonce)
	{
		return Sha256("gacpass-pair-commit" + nonce);
	}
}

SyncEngine::SyncEngine(Vault& _vault, Clock _clock)
	: vault(_vault)
	, clock(_clock)
	, port(DefaultPort)
{
	// 向已断开的连接写数据只应返回错误，不应终止程序
	signal(SIGPIPE, SIG_IGN);

	auto settings = vault.GetSyncSettings();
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
	vault.SetSyncSettings({ { "enabled", value ? "1" : "" } });
	enabled = value;
	changes.status = true;
	if (enabled) Start();
	else Stop();
}

void SyncEngine::Start()
{
	try
	{
		auto settings = vault.GetSyncSettings();
		if (!settings.contains("key"))
		{
			auto identity = GenerateIdentity();
			settings["key"] = identity.key;
			settings["certificate"] = identity.certificate;
			vault.SetSyncSettings({ { "key", identity.key }, { "certificate", identity.certificate } });
		}
		Identity identity{ settings.at("key"), settings.at("certificate") };
		certificate = identity.certificate;

		context = std::make_unique<TlsContext>(identity, TlsContext::Policy{
			[this](Purpose purpose)
			{
				return purpose == Purpose::Sync || pairing.stage == PairingStage::Waiting;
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
	EndPairing("");
	connections.clear();
	if (listener != -1) close(listener);
	listener = -1;
	context.reset();
	error.clear();
	for (auto& [id, peer] : peers)
	{
		peer.warning.clear();
		SetStatus(id, false, "Offline");
	}
}

void SyncEngine::SetPort(int64_t value)
{
	if (value < 1024 || value > 65535) throw VaultError(VaultError::Code::InvalidInput, "The port should be between 1024 and 65535.");
	vault.SetSyncSettings({ { "port", std::to_string(value) } });
	port = value;
	if (listener != -1) close(listener);
	listener = -1;
	nextListen = 0;
	changes.status = true;
}

std::vector<std::string> SyncEngine::GetAddresses() const
{
	std::vector<std::string> v4, v6;
	ifaddrs* interfaces = nullptr;
	if (getifaddrs(&interfaces) != 0) return {};
	for (auto item = interfaces; item; item = item->ifa_next)
	{
		if (!item->ifa_addr || !(item->ifa_flags & IFF_UP) || (item->ifa_flags & IFF_LOOPBACK)) continue;
		int family = item->ifa_addr->sa_family;
		if (family != AF_INET && family != AF_INET6) continue;
		if (family == AF_INET6 && IN6_IS_ADDR_LINKLOCAL(&reinterpret_cast<sockaddr_in6*>(item->ifa_addr)->sin6_addr)) continue;
		char host[NI_MAXHOST];
		socklen_t length = family == AF_INET ? sizeof(sockaddr_in) : sizeof(sockaddr_in6);
		if (getnameinfo(item->ifa_addr, length, host, sizeof(host), nullptr, 0, NI_NUMERICHOST) != 0) continue;
		if (family == AF_INET) v4.push_back(std::string(host) + ":" + std::to_string(port));
		else v6.push_back("[" + std::string(host) + "]:" + std::to_string(port));
	}
	freeifaddrs(interfaces);
	return v4.empty() ? v6 : v4;
}

std::vector<SyncEngine::Device> SyncEngine::GetDevices() const
{
	std::vector<Device> devices;
	for (auto& [id, peer] : peers)
	{
		devices.push_back({ id, peer.name, peer.address, peer.warning.empty() ? peer.status : peer.status + ". " + peer.warning });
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
	if (pairing.stage == PairingStage::Idle) pairing.message.clear();
	changes.status = true;
}

std::string SyncEngine::GetSummary() const
{
	if (!enabled) return "Sync is off";
	if (!error.empty()) return "Sync error: " + error;
	size_t connected = 0;
	for (auto& [_, peer] : peers)
	{
		if (!peer.warning.empty()) return "Sync with " + peer.name + ": " + peer.warning;
		if (peer.connected) connected++;
	}
	return "Sync: " + std::to_string(connected) + " of " + std::to_string(peers.size()) + " devices connected";
}

void SyncEngine::SavePeer(const std::string& id, const Peer* peer)
{
	vault.SetSyncSettings({
		{ "peer_certificate:" + id, peer ? peer->certificate : "" },
		{ "peer_name:" + id, peer ? peer->name : "" },
		{ "peer_address:" + id, peer ? peer->address : "" },
	});
}

void SyncEngine::SetStatus(const std::string& id, bool connected, const std::string& status)
{
	auto peer = peers.find(id);
	if (peer == peers.end() || (peer->second.connected == connected && peer->second.status == status)) return;
	peer->second.connected = connected;
	peer->second.status = status;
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
		if (pairing.stage != PairingStage::Idle && now >= pairing.deadline) EndPairing("Pairing timed out.");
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
	return std::exchange(changes, {});
}

void SyncEngine::Listen(int64_t now)
{
	if (listener != -1 || now < nextListen) return;
	nextListen = now + RetryInterval;

	// 优先用同时接受 IPv4 的 IPv6 套接字，系统关闭了 IPv6 时退回 IPv4
	for (int family : { AF_INET6, AF_INET })
	{
		int fd = socket(family, SOCK_STREAM, 0);
		if (fd == -1) continue;
		int on = 1, off = 0;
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
		if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on)) == 0
			&& (family == AF_INET || setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &off, sizeof(off)) == 0)
			&& fcntl(fd, F_SETFL, O_NONBLOCK) == 0
			&& fcntl(fd, F_SETFD, FD_CLOEXEC) == 0
			&& bind(fd, reinterpret_cast<sockaddr*>(&address.storage), address.length) == 0
			&& listen(fd, MaxUnopenedConnections) == 0)
		{
			listener = fd;
			if (!error.empty()) changes.status = true;
			error.clear();
			return;
		}
		int failure = errno;
		auto reason = "cannot listen on port " + std::to_string(port) + " (" + strerror(failure) + ").";
		close(fd);
		if (error != reason) changes.status = true;
		error = reason;
		// 端口被占用时不能退回 IPv4，否则两个程序会各占一半
		if (failure == EADDRINUSE) return;
	}
}

void SyncEngine::Accept(int64_t now)
{
	if (listener == -1) return;
	auto unopened = std::count_if(connections.begin(), connections.end(), [](const Connection& connection) { return !connection.open; });
	for (; unopened < MaxUnopenedConnections; unopened++)
	{
		int fd = accept(listener, nullptr, nullptr);
		// 没有新连接，或对方已放弃；真正的资源不足会在下次再试
		if (fd == -1) return;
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
			SetStatus(id, false, std::string("Offline: ") + e.what());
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
			pairing.message = "Pairing failed: " + reason + " Waiting for another attempt.";
		}
		else
		{
			EndPairing("Pairing failed: " + reason);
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
	if (!connected) SetStatus(id, false, "Offline: " + reason);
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
		peer.warning.clear();
		SetStatus(id, true, "Connected");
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
			peer.warning = "Rejected changes dated more than 24 hours ahead. Check the clocks of your devices.";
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

void SyncEngine::WaitForPairing()
{
	if (!context) throw VaultError(VaultError::Code::InvalidInput, "Please enable sync first.");
	StartPairing(PairingStage::Waiting, "");
	pairing.message = "Waiting for the other device.";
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
	pairing.message = "Connecting.";
}

void SyncEngine::StartPairing(PairingStage stage, const std::string& address)
{
	EndPairing("");
	pairing.stage = stage;
	pairing.address = address;
	pairing.deadline = clock() + PairingTimeout;
}

void SyncEngine::EndPairing(const std::string& message)
{
	if (pairing.connection) pairing.connection->channel.reset();
	pairing = {};
	pairing.message = message;
	changes.status = true;
}

void SyncEngine::CancelPairing()
{
	if (pairing.stage != PairingStage::Idle) EndPairing("Pairing cancelled.");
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

	pairing.nonce = RandomNonce();
	if (connection.channel->IsOutgoing())
	{
		connection.channel->Send(MessageType::PairCommit, Commitment(pairing.nonce));
		pairing.expected = MessageType::PairNonce;
	}
	else
	{
		pairing.expected = MessageType::PairCommit;
	}
}

void SyncEngine::HandlePair(Connection& connection, const Message& message)
{
	if (message.type != pairing.expected) throw ProtocolError("Received an unexpected message.");
	if (message.type != MessageType::PairConfirm && message.body.size() != NonceSize) throw ProtocolError("Received an invalid message.");
	switch (message.type)
	{
	case MessageType::PairCommit:
		pairing.commit = message.body;
		connection.channel->Send(MessageType::PairNonce, pairing.nonce);
		pairing.expected = MessageType::PairReveal;
		break;
	case MessageType::PairNonce:
		connection.channel->Send(MessageType::PairReveal, pairing.nonce);
		ShowCode(pairing.nonce, message.body);
		break;
	case MessageType::PairReveal:
		if (Commitment(message.body) != pairing.commit) throw ProtocolError("The other device changed its random number.");
		ShowCode(message.body, pairing.nonce);
		break;
	default:
		pairing.remote = DecodePairConfirm(message.body);
		if (pairing.remote->deviceId == vault.GetDeviceId()) throw ProtocolError("The other device uses a copy of this vault.");
		pairing.expected = MessageType::Hello;	// 之后不应再有任何配对消息
		if (pairing.stage == PairingStage::Confirmed) CompletePairing();
	}
}

void SyncEngine::ShowCode(const std::string& initiatorNonce, const std::string& responderNonce)
{
	auto& channel = *pairing.connection->channel;
	auto own = Sha256(certificate), other = Sha256(channel.GetPeerCertificate());
	auto digest = Sha256("gacpass-pair-code"
		+ (channel.IsOutgoing() ? own + other : other + own)
		+ initiatorNonce + responderNonce + channel.SessionBinding());
	uint64_t value = 0;
	for (int i = 0; i < 8; i++) value = value << 8 | static_cast<uint8_t>(digest[i]);
	auto digits = std::to_string(value % 1000000);
	pairing.code = std::string(6 - digits.size(), '0') + digits;
	pairing.stage = PairingStage::Comparing;
	pairing.expected = MessageType::PairConfirm;
	pairing.message = "Confirm only if both devices show the same code.";
	changes.status = true;
}

void SyncEngine::ConfirmPairing()
{
	if (pairing.stage != PairingStage::Comparing) return;
	pairing.connection->channel->Send(MessageType::PairConfirm, EncodePairConfirm({ vault.GetDeviceId(), DeviceName() }));
	pairing.stage = PairingStage::Confirmed;
	pairing.message = "Waiting for the other device to confirm.";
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
	auto message = "Paired with " + peer.name + ".";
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
	EndPairing(message);
}
