#pragma once
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

// 对端发来的数据不符合协议。只断开该连接
class ProtocolError : public std::runtime_error
{
public:
	using std::runtime_error::runtime_error;
};

enum class MessageType : uint8_t
{
	// 同步
	Hello = 1,
	Versions = 2,
	Ping = 3,
	// 配对
	PairCommit = 16,
	PairNonce = 17,
	PairReveal = 18,
	PairConfirm = 19,
	// 浏览器
	BrowserReady = 32,
	BrowserRequest = 33,
	BrowserReply = 34,
};

struct Message
{
	MessageType type;
	std::string body;
};

constexpr size_t MaxSyncMessageSize = 8 * 1024 * 1024;
constexpr size_t MaxPairMessageSize = 1024;
constexpr uint32_t MaxBridgeRequest = 4096;
constexpr uint32_t MaxBridgeReply = 1024 * 1024;
