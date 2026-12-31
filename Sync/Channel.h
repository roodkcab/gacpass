#pragma once
#include "Message.h"
#include <functional>
#include <memory>
#include <openssl/types.h>
#include <optional>
#include <string>
#ifdef _WIN32
struct sockaddr;
using SocketHandle = uintptr_t;
using SocketLength = int;
#else
#include <sys/socket.h>
using SocketHandle = int;
using SocketLength = socklen_t;
#endif
constexpr SocketHandle InvalidSocket = static_cast<SocketHandle>(-1);

// 连不上、断开、对方拒绝或 TLS 出错
class ConnectionError : public std::runtime_error
{
public:
	using std::runtime_error::runtime_error;
};

// 设备身份：ML-DSA-65 私钥和自签证书，DER 编码
struct Identity
{
	std::string key;
	std::string certificate;
};
Identity GenerateIdentity();

std::string Sha256(std::string_view data);
// 证书的 SHA-256（十六进制），用作设备的标识
std::string Fingerprint(std::string_view certificate);

// 用 ALPN 分开设备和浏览器的配对、业务连接
enum class Purpose
{
	Sync, Pair,
#ifndef _WIN32
	Browser, BrowserPair,
#endif
};

class Channel;

// 双向认证的 TLS 1.3，密钥交换只有 X25519MLKEM768，签名只有 ML-DSA-65，不允许会话恢复
class TlsContext
{
public:
	// 两个回调都在握手中调用，返回 false 则握手失败
	struct Policy
	{
		std::function<bool(Purpose)> acceptPurpose;		// 仅用于对方连进来
		std::function<bool(const Channel&)> acceptPeer;	// 此时对方的证书已知
	};

	TlsContext(const Identity& identity, Policy policy);
	~TlsContext();
	TlsContext(const TlsContext&) = delete;
	TlsContext& operator=(const TlsContext&) = delete;

private:
	friend class Channel;
	static int SelectPurpose(SSL* ssl, const unsigned char** out, unsigned char* outLength, const unsigned char* in, unsigned inLength, void* self);
	static int VerifyPeer(X509_STORE_CTX* store, void* self);

	SSL_CTX* context;
	Policy policy;
};

// 一条非阻塞的 TLS 连接，收发带长度前缀的消息。出错时抛出 ConnectionError 或 ProtocolError
class Channel
{
public:
	// 连出去。expectedPeer 是对方证书指纹，配对时为空
	static std::unique_ptr<Channel> Connect(TlsContext& context, const sockaddr* address, SocketLength length, Purpose purpose, const std::string& expectedPeer);
	// 对方连进来，接管 fd
	static std::unique_ptr<Channel> Accept(TlsContext& context, SocketHandle fd);
	~Channel();
	Channel(const Channel&) = delete;
	Channel& operator=(const Channel&) = delete;

	// 推进连接和握手，双方身份都验证通过后返回 true
	bool Open();
	void Send(MessageType type, std::string_view body);
	// 没有完整的消息时返回空
	std::optional<Message> Receive();
	// 全部写出时返回 true
	bool Flush();

	bool IsOutgoing() const { return outgoing; }
	Purpose GetPurpose() const { return purpose; }
	const std::string& GetExpectedPeer() const { return expectedPeer; }
	const std::string& GetPeerCertificate() const { return peerCertificate; }
	// 双方在本次会话上算出的相同的值，中间人的两段会话各不相同
	std::string SessionBinding();

private:
	friend class TlsContext;
	Channel(TlsContext& context, SocketHandle fd, bool outgoing);
	// 暂时不可读写时返回，其余情况抛出
	void CheckRetry(int result);

	SocketHandle fd;
	SSL* ssl = nullptr;
	bool outgoing;
	bool connecting = false;
	bool open = false;
	Purpose purpose = Purpose::Sync;
	std::string expectedPeer;
	std::string peerCertificate;
	std::string input;
	std::string output;
	size_t outputSent = 0;
};
