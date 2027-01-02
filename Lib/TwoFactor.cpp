#include "TwoFactor.h"
#include "Totp.h"
#include <algorithm>
#include <charconv>

namespace
{
	constexpr std::string_view TotpPrefix = "otpauth://totp/";
	constexpr std::string_view Migration = "otpauth-migration:";

	char Lower(char c)
	{
		return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
	}

	bool Decode(std::string_view input, std::string& output)
	{
		for (size_t i = 0; i < input.size(); ++i)
		{
			char c = input[i];
			if (c == '%')
			{
				if (input.size() - i < 3) return false;
				auto start = input.data() + i + 1;
				unsigned value;
				if (std::from_chars(start, start + 2, value, 16).ptr != start + 2) return false;
				c = static_cast<char>(value);
				i += 2;
			}
			output += c;
		}
		return true;
	}

	bool ReadUri(std::string_view uri, std::string& secret)
	{
		auto query = uri.find('?');
		if (query == uri.npos || query <= TotpPrefix.size() || uri.contains('#')) return false;
		uri.remove_prefix(query + 1);
		while (!uri.empty())
		{
			auto end = uri.find('&');
			auto item = uri.substr(0, end);
			auto split = item.find('=');
			std::string name, value;
			if (!Decode(item.substr(0, split), name)) return false;
			if (split != item.npos && !Decode(item.substr(split + 1), value)) return false;
			std::ranges::transform(name, name.begin(), Lower);
			if (name == "secret")
			{
				if (!secret.empty() || value.empty()) return false;
				secret = std::move(value);
			}
			else if (name == "algorithm")
			{
				std::ranges::transform(value, value.begin(), Lower);
				if (value != "sha1") return false;
			}
			else if ((name == "digits" && value != "6") || (name == "period" && value != "30")) return false;
			if (end == uri.npos) break;
			uri.remove_prefix(end + 1);
		}
		return true;
	}
}

bool IsPreviewKey(std::string_view text)
{
	auto end = text.find('=');
	auto body = text.substr(0, end);
	return body.size() >= 16 && body.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz234567") == text.npos
		&& (end == text.npos || text.find_first_not_of('=', end) == text.npos);
}

KeyResult ParseKey(std::string_view text, bool fromQr, std::string& key)
{
	if (text.size() > MaxKeyInput) return KeyResult::Unsupported;
	constexpr std::string_view space = " \t\r\n\v\f";
	text = text.substr(0, text.find_last_not_of(space) + 1);
	if (text.empty()) return KeyResult::NotFound;
	text.remove_prefix(text.find_first_not_of(space));
	std::string prefix(text.substr(0, Migration.size()));
	std::ranges::transform(prefix, prefix.begin(), Lower);
	std::string secret;
	if (prefix.starts_with(TotpPrefix))
	{
		if (!ReadUri(text, secret)) return KeyResult::Unsupported;
	}
	else if (prefix.starts_with("otpauth:") || prefix.starts_with(Migration)) return KeyResult::Unsupported;
	else if (fromQr) return KeyResult::NotFound;
	else secret = text;

	std::erase_if(secret, [space](char c) { return space.contains(c); });
	if (secret.size() > MaxTotpKeyLength || !IsPreviewKey(secret)) return KeyResult::Unsupported;
	// Base32 final blocks encode 1–4 bytes in 2, 4, 5 or 7 characters.
	auto length = secret.find('=');
	if (length == secret.npos) length = secret.size();
	else if (secret.size() != (length + 7) / 8 * 8) return KeyResult::Unsupported;
	auto tail = length % 8;
	if (tail == 1 || tail == 3 || tail == 6) return KeyResult::Unsupported;
	key = std::move(secret);
	return KeyResult::Ready;
}
