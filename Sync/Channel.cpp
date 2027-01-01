#include "Channel.h"
#include "vault/Crypto.h"
#include "Socket.h"
#include <limits>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>

namespace
{
	constexpr size_t HeaderSize = 5;	// 4 字节内容长度 + 1 字节类型

	// ALPN 的写法：1 字节长度 + 名字
	std::string_view Protocol(Purpose purpose)
	{
		switch (purpose)
		{
		case Purpose::Sync: return "\x0egacpass-sync/1";
		case Purpose::Pair: return "\x0egacpass-pair/1";
		case Purpose::Browser: return "\x11gacpass-browser/1";
		case Purpose::BrowserPair: return "\x16gacpass-browser-pair/1";
		}
		throw ProtocolError("Unknown protocol.");
	}

	const unsigned char* Bytes(std::string_view text)
	{
		return reinterpret_cast<const unsigned char*>(text.data());
	}

	void Check(bool ok, const char* operation)
	{
		if (ok) return;
		char reason[256];
		ERR_error_string_n(ERR_get_error(), reason, sizeof(reason));
		throw ConnectionError(std::string(operation) + " failed: " + reason);
	}

	template<typename T>
	T* Check(T* pointer, const char* operation)
	{
		Check(pointer != nullptr, operation);
		return pointer;
	}

	using KeyPtr = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
	using CertificatePtr = std::unique_ptr<X509, decltype(&X509_free)>;

	// i2d_* 的两段式调用
	template<typename T>
	std::string ToDer(const T* object, int (*encode)(const T*, unsigned char**))
	{
		int size = encode(object, nullptr);
		Check(size > 0, "DER encoding");
		std::string der(size, '\0');
		auto output = reinterpret_cast<unsigned char*>(der.data());
		Check(encode(object, &output) == size, "DER encoding");
		return der;
	}
}

/***********************************************************************
设备身份
***********************************************************************/

Identity GenerateIdentity()
{
	KeyPtr key(EVP_PKEY_Q_keygen(nullptr, nullptr, "ML-DSA-65"), EVP_PKEY_free);
	Check(key != nullptr, "ML-DSA-65 key generation");
	CertificatePtr certificate(Check(X509_new(), "X509_new"), X509_free);
	std::unique_ptr<X509_NAME, decltype(&X509_NAME_free)> name(Check(X509_NAME_new(), "X509_NAME_new"), X509_NAME_free);
	std::unique_ptr<ASN1_INTEGER, decltype(&ASN1_INTEGER_free)> serial(Check(ASN1_INTEGER_new(), "ASN1_INTEGER_new"), ASN1_INTEGER_free);

	// 证书靠指纹固定来信任，名字和有效期都不参与判断
	bool ok = X509_NAME_add_entry_by_txt(name.get(), "CN", MBSTRING_ASC, Bytes("GacPass"), -1, -1, 0) == 1
		&& ASN1_INTEGER_set(serial.get(), 1) == 1
		&& X509_set_version(certificate.get(), X509_VERSION_3) == 1
		&& X509_set_serialNumber(certificate.get(), serial.get()) == 1
		&& X509_set_subject_name(certificate.get(), name.get()) == 1
		&& X509_set_issuer_name(certificate.get(), name.get()) == 1
		&& X509_gmtime_adj(X509_getm_notBefore(certificate.get()), 0) != nullptr
		&& X509_time_adj_ex(X509_getm_notAfter(certificate.get()), 100 * 365, 0, nullptr) != nullptr
		&& X509_set_pubkey(certificate.get(), key.get()) == 1
		&& X509_sign(certificate.get(), key.get(), nullptr) > 0;
	Check(ok, "Certificate generation");
	return { ToDer<EVP_PKEY>(key.get(), i2d_PrivateKey), ToDer<X509>(certificate.get(), i2d_X509) };
}

std::string Sha256(std::string_view data)
{
	std::string digest(32, '\0');
	unsigned size = 0;
	Check(EVP_Digest(data.data(), data.size(), reinterpret_cast<unsigned char*>(digest.data()), &size, EVP_sha256(), nullptr) == 1, "SHA-256");
	return digest;
}

std::string Fingerprint(std::string_view certificate)
{
	auto digest = Sha256(certificate);
	return ToHex({ Bytes(digest), digest.size() });
}

/***********************************************************************
TlsContext
***********************************************************************/

TlsContext::TlsContext(const Identity& identity, Policy _policy)
	: context(Check(SSL_CTX_new(TLS_method()), "SSL_CTX_new"))
	, policy(std::move(_policy))
{
	try
	{
		// Covers both sync and the browser transport before they open sockets.
		net::Initialize();
		auto keyData = Bytes(identity.key), certificateData = Bytes(identity.certificate);
		KeyPtr key(d2i_AutoPrivateKey(nullptr, &keyData, identity.key.size()), EVP_PKEY_free);
		CertificatePtr certificate(d2i_X509(nullptr, &certificateData, identity.certificate.size()), X509_free);
		Check(key && certificate, "Loading the device identity");

		bool ok = SSL_CTX_set_min_proto_version(context, TLS1_3_VERSION) == 1
			&& SSL_CTX_set_max_proto_version(context, TLS1_3_VERSION) == 1
			&& SSL_CTX_set1_groups_list(context, "X25519MLKEM768") == 1
			&& SSL_CTX_set1_sigalgs_list(context, "mldsa65") == 1
			&& SSL_CTX_set1_client_sigalgs_list(context, "mldsa65") == 1
			&& SSL_CTX_use_certificate(context, certificate.get()) == 1
			&& SSL_CTX_use_PrivateKey(context, key.get()) == 1
			// 会话恢复会跳过证书验证，移除设备后仍能连上，所以不发票据也不缓存
			&& SSL_CTX_set_num_tickets(context, 0) == 1;
		Check(ok, "TLS setup");
		SSL_CTX_set_session_cache_mode(context, SSL_SESS_CACHE_OFF);
		SSL_CTX_set_options(context, SSL_OP_NO_TICKET);
		SSL_CTX_set_mode(context, SSL_MODE_ENABLE_PARTIAL_WRITE | SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER);
		SSL_CTX_set_verify(context, SSL_VERIFY_PEER | SSL_VERIFY_FAIL_IF_NO_PEER_CERT, nullptr);
		SSL_CTX_set_cert_verify_callback(context, VerifyPeer, this);
		SSL_CTX_set_alpn_select_cb(context, SelectPurpose, this);
	}
	catch (...)
	{
		SSL_CTX_free(context);
		throw;
	}
}

TlsContext::~TlsContext()
{
	SSL_CTX_free(context);
}

int TlsContext::SelectPurpose(SSL* ssl, const unsigned char** out, unsigned char* outLength, const unsigned char* in, unsigned inLength, void* self)
{
	auto channel = static_cast<Channel*>(SSL_get_app_data(ssl));
	std::string_view offered(reinterpret_cast<const char*>(in), inLength);
	constexpr Purpose purposes[] = {
		Purpose::Sync, Purpose::Pair,
		Purpose::Browser, Purpose::BrowserPair,
	};
	for (auto purpose : purposes)
	{
		auto protocol = Protocol(purpose);
		if (offered != protocol || !static_cast<TlsContext*>(self)->policy.acceptPurpose(purpose)) continue;
		channel->purpose = purpose;
		*out = Bytes(protocol) + 1;
		*outLength = static_cast<unsigned char>(protocol.size() - 1);
		return SSL_TLSEXT_ERR_OK;
	}
	return SSL_TLSEXT_ERR_ALERT_FATAL;
}

// 代替默认的证书链验证。对方持有私钥由 TLS 的 CertificateVerify 保证，这里只决定信不信任这张证书
int TlsContext::VerifyPeer(X509_STORE_CTX* store, void* self)
{
	auto ssl = static_cast<SSL*>(X509_STORE_CTX_get_ex_data(store, SSL_get_ex_data_X509_STORE_CTX_idx()));
	auto channel = static_cast<Channel*>(SSL_get_app_data(ssl));
	channel->peerCertificate = ToDer<X509>(X509_STORE_CTX_get0_cert(store), i2d_X509);
	if (static_cast<TlsContext*>(self)->policy.acceptPeer(*channel)) return 1;
	X509_STORE_CTX_set_error(store, X509_V_ERR_CERT_REJECTED);
	return 0;
}

/***********************************************************************
Channel
***********************************************************************/

Channel::Channel(TlsContext& context, SocketHandle _fd, bool _outgoing)
	: fd(_fd)
	, outgoing(_outgoing)
{
	try
	{
		if (!net::NonBlocking(fd)) throw ConnectionError(net::ErrorText(net::LastError()));
		ssl = Check(SSL_new(context.context), "SSL_new");
		SSL_set_app_data(ssl, this);
		// OpenSSL's socket BIO accepts an int, even on Win64.
		if (fd > std::numeric_limits<int>::max()) throw ConnectionError("Socket handle out of range.");
		Check(SSL_set_fd(ssl, static_cast<int>(fd)) == 1, "SSL_set_fd");
		if (outgoing) SSL_set_connect_state(ssl);
		else SSL_set_accept_state(ssl);
	}
	catch (...)
	{
		SSL_free(ssl);
		net::Close(fd);
		throw;
	}
}

Channel::~Channel()
{
	if (open) SSL_shutdown(ssl);
	ERR_clear_error();
	SSL_free(ssl);
	net::Close(fd);
}

std::unique_ptr<Channel> Channel::Connect(TlsContext& context, const sockaddr* address, SocketLength length, Purpose purpose, const std::string& expectedPeer)
{
	SocketHandle fd = socket(address->sa_family, SOCK_STREAM, 0);
	if (fd == InvalidSocket) throw ConnectionError(net::ErrorText(net::LastError()));
	std::unique_ptr<Channel> channel(new Channel(context, fd, true));
	channel->purpose = purpose;
	channel->expectedPeer = expectedPeer;
	auto protocol = Protocol(purpose);
	// 这个函数成功时返回 0
	Check(SSL_set_alpn_protos(channel->ssl, Bytes(protocol), static_cast<unsigned>(protocol.size())) == 0, "ALPN");
	if (purpose == Purpose::Browser || purpose == Purpose::BrowserPair) net::DisableSynRetransmissions(fd);
	if (connect(fd, address, length) == -1)
	{
		int error = net::LastError();
		if (!net::ConnectPending(error)) throw ConnectionError(net::ErrorText(error));
		channel->connecting = true;
	}
	return channel;
}

std::unique_ptr<Channel> Channel::Accept(TlsContext& context, SocketHandle fd)
{
	return std::unique_ptr<Channel>(new Channel(context, fd, false));
}

void Channel::CheckRetry(int result)
{
	switch (SSL_get_error(ssl, result))
	{
	case SSL_ERROR_WANT_READ:
	case SSL_ERROR_WANT_WRITE:
		return;
	case SSL_ERROR_SSL:
		{
			auto error = ERR_peek_error();
			int reason = ERR_GET_REASON(error);
			if (reason == SSL_R_UNEXPECTED_EOF_WHILE_READING) break;
			// 对方发来的告警，编号从 SSL_AD_REASON_OFFSET 开始
			if (reason >= SSL_AD_REASON_OFFSET) throw ConnectionError("The other device refused the connection.");
			if (reason == SSL_R_CERTIFICATE_VERIFY_FAILED) throw ConnectionError("The other device is not the paired one.");
			auto text = ERR_reason_error_string(error);
			throw ConnectionError(std::string("TLS error: ") + (text ? text : "unknown"));
		}
	}
	throw ConnectionError("Disconnected.");
}

bool Channel::Open()
{
	if (open) return true;
	if (connecting)
	{
		if (!net::Connected(fd)) return false;
		connecting = false;
	}
	ERR_clear_error();
	int result = SSL_do_handshake(ssl);
	if (result != 1)
	{
		CheckRetry(result);
		return false;
	}
	const unsigned char* protocol = nullptr;
	unsigned length = 0;
	SSL_get0_alpn_selected(ssl, &protocol, &length);
	if (length == 0) throw ProtocolError("The other side is not GacPass.");
	open = true;
	return true;
}

void Channel::Send(MessageType type, std::string_view body)
{
	for (int shift = 24; shift >= 0; shift -= 8) output += static_cast<char>(body.size() >> shift);
	output += static_cast<char>(type);
	output += body;
}

std::optional<Message> Channel::Receive()
{
	size_t limit = purpose == Purpose::Sync ? MaxSyncMessageSize : MaxPairMessageSize;
	if (purpose == Purpose::Browser) limit = outgoing ? MaxBridgeReply : MaxBridgeRequest;
	while (true)
	{
		if (input.size() >= HeaderSize)
		{
			size_t length = 0;
			for (int i = 0; i < 4; i++) length = length << 8 | static_cast<uint8_t>(input[i]);
			if (length > limit) throw ProtocolError("Received a message that is too long.");
			if (input.size() >= HeaderSize + length)
			{
				Message message{ static_cast<MessageType>(input[4]), input.substr(HeaderSize, length) };
				input.erase(0, HeaderSize + length);
				return message;
			}
		}
		// 收到多少才占多少内存，不按对方声称的长度预留
		char buffer[16384];
		size_t count = 0;
		ERR_clear_error();
		int result = SSL_read_ex(ssl, buffer, sizeof(buffer), &count);
		if (result != 1)
		{
			CheckRetry(result);
			return {};
		}
		input.append(buffer, count);
	}
}

bool Channel::Flush()
{
	while (outputSent < output.size())
	{
		size_t count = 0;
		ERR_clear_error();
		int result = SSL_write_ex(ssl, output.data() + outputSent, output.size() - outputSent, &count);
		if (result != 1)
		{
			CheckRetry(result);
			return false;
		}
		outputSent += count;
	}
	output.clear();
	outputSent = 0;
	return true;
}

std::string Channel::SessionBinding()
{
	std::string binding(32, '\0');
	constexpr std::string_view label = "EXPORTER-gacpass-pair";
	Check(SSL_export_keying_material(ssl, reinterpret_cast<unsigned char*>(binding.data()), binding.size(),
		label.data(), label.size(), nullptr, 0, 0) == 1, "TLS exporter");
	return binding;
}
