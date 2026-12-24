#include "Totp.h"
#include <cstdio>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <stdexcept>
#include <vector>

namespace
{
	constexpr size_t MaxKeyLength = 64;

	int DecodeChar(char c)
	{
		if (c >= 'A' && c <= 'Z') return c - 'A';
		if (c >= 'a' && c <= 'z') return c - 'a';
		if (c >= '2' && c <= '7') return c - '2' + 26;
		// 旧程序把易混淆的数字当作形近字母
		if (c == '0') return 'O' - 'A';
		if (c == '1') return 'L' - 'A';
		if (c == '8') return 'B' - 'A';
		return -1;
	}

	bool IsSpace(char c)
	{
		return c == ' ' || (c >= '\t' && c <= '\r');
	}

	// 含有无法识别的字符时返回空
	std::vector<uint8_t> DecodeKey(std::string_view text)
	{
		std::vector<uint8_t> key;
		uint32_t bits = 0;
		int bitCount = 0;
		size_t length = 0;
		for (char c : text)
		{
			if (IsSpace(c)) continue;
			if (c == '=' || length++ == MaxKeyLength) break;
			int value = DecodeChar(c);
			if (value < 0) return {};
			bits = bits << 5 | static_cast<uint32_t>(value);
			bitCount += 5;
			if (bitCount >= 8)
			{
				bitCount -= 8;
				key.push_back(static_cast<uint8_t>(bits >> bitCount));
			}
		}
		return key;
	}
}

std::string Totp(std::string_view base32Key, int64_t unixTime)
{
	auto key = DecodeKey(base32Key);
	if (key.empty()) return {};

	uint64_t counter = static_cast<uint64_t>(unixTime / TotpPeriod);
	uint8_t message[8];
	for (int i = 7; i >= 0; i--)
	{
		message[i] = static_cast<uint8_t>(counter);
		counter >>= 8;
	}

	uint8_t hash[EVP_MAX_MD_SIZE];
	if (!HMAC(EVP_sha1(), key.data(), static_cast<int>(key.size()), message, sizeof(message), hash, nullptr))
	{
		throw std::runtime_error("HMAC-SHA1 failed");
	}
	int offset = hash[19] & 0x0F;
	uint32_t value = (hash[offset] & 0x7Fu) << 24 | hash[offset + 1] << 16 | hash[offset + 2] << 8 | hash[offset + 3];
	char code[7];
	snprintf(code, sizeof(code), "%06u", value % 1000000);
	return code;
}
