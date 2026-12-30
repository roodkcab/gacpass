#pragma once
#include "vault/Vault.h"
#include "Message.h"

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
