#pragma once
#include "vault/Vault.h"
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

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
};

struct Message
{
	MessageType type;
	std::string body;
};

constexpr size_t MaxSyncMessageSize = 8 * 1024 * 1024;
constexpr size_t MaxPairMessageSize = 1024;
constexpr uint32_t MaxVersionsPerMessage = 1000;
constexpr uint32_t MaxKnownDevices = 1024;
constexpr size_t MaxDeviceNameSize = 255;

struct Hello
{
	std::string deviceId;
	VersionVector known;
};

struct PairConfirm
{
	std::string deviceId;
	std::string name;
};

std::string EncodeHello(const Hello& hello);
Hello DecodeHello(std::string_view body);

// 按大小和条数拆成多条消息；同一时间戳的版本不会拆开，对方中断后不会漏收半条
std::vector<std::string> EncodeVersions(const std::vector<Version>& versions);
std::vector<Version> DecodeVersions(std::string_view body);

std::string EncodePairConfirm(const PairConfirm& confirm);
PairConfirm DecodePairConfirm(std::string_view body);
