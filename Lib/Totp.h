#pragma once
#include <cstdint>
#include <string>
#include <string_view>

constexpr int64_t TotpPeriod = 30;
constexpr std::size_t MaxTotpKeyLength = 64;

// RFC 6238（HMAC-SHA1，30 秒，6 位）。密钥是 Base32，忽略空白和换行，只取前 64 个字符。
// 密钥无效时返回空串
std::string Totp(std::string_view base32Key, int64_t unixTime);
