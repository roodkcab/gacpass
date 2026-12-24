#include "HostMatch.h"
#include <string>

namespace
{
	std::string Normalize(std::string_view host)
	{
		if (host.ends_with('.')) host.remove_suffix(1);
		std::string result(host);
		for (auto& c : result) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
		return result;
	}

	std::string_view HostOf(std::string_view text)
	{
		constexpr std::string_view spaces = " \t\r\n";
		auto begin = text.find_first_not_of(spaces);
		if (begin == text.npos) return {};
		text = text.substr(begin, text.find_last_not_of(spaces) - begin + 1);
		if (auto scheme = text.find("://"); scheme != text.npos) text.remove_prefix(scheme + 3);
		text = text.substr(0, text.find_first_of("/?#"));
		if (auto user = text.rfind('@'); user != text.npos) text.remove_prefix(user + 1);
		// 浏览器给出的 IPv6 主机名带方括号
		if (text.starts_with('[')) return text.substr(0, text.find(']') + 1);
		return text.substr(0, text.find(':'));
	}

	// 末段是数字的只可能是 IPv4 地址，没有子域
	bool IsIpv4(const std::string& host)
	{
		return host.find_first_not_of("0123456789", host.rfind('.') + 1) == host.npos;
	}
}

bool HostMatches(std::string_view stored, std::string_view host)
{
	auto domain = Normalize(HostOf(stored));
	auto name = Normalize(host);
	if (domain.empty() || name.empty()) return false;
	return name == domain || (!IsIpv4(name) && name.ends_with("." + domain));
}
