#include "PasswordGenerator.h"
#include "vault/Crypto.h"
#include <algorithm>
#include <cmath>
#include <string_view>

namespace
{
	constexpr std::string_view Special = "!@#$%^&*(){}_-:|~<>=";
	constexpr std::string_view Alphanumeric = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";

	char RandomChar(std::string_view charset)
	{
		return charset[RandomBelow(static_cast<uint32_t>(charset.size()))];
	}
}

std::string GeneratePassword(int length, int specialLength)
{
	specialLength = std::min(specialLength, length);
	std::string password;
	for (int i = 0; i < length; i++)
	{
		password += RandomChar(i < specialLength ? Special : Alphanumeric);
	}
	// Fisher-Yates
	for (size_t i = password.size(); i > 1; i--)
	{
		std::swap(password[i - 1], password[RandomBelow(static_cast<uint32_t>(i))]);
	}
	return password;
}

double PasswordBits(int length, int specialLength)
{
	return (length - specialLength) * std::log2(Alphanumeric.size()) + specialLength * std::log2(Special.size());
}
