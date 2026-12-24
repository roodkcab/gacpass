#include "PasswordGenerator.h"
#include "vault/Crypto.h"
#include <algorithm>
#include <string_view>

namespace
{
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
		password += i < specialLength
			? RandomChar("!@#$%^&*(){}_-:|~<>=")
			: RandomChar("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz");
	}
	// Fisher-Yates
	for (size_t i = password.size(); i > 1; i--)
	{
		std::swap(password[i - 1], password[RandomBelow(static_cast<uint32_t>(i))]);
	}
	return password;
}
