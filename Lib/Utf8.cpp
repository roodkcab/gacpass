#include "Utf8.h"

static_assert(sizeof(wchar_t) == 4, "macOS 与 Linux 的 wchar_t 是 UTF-32");

std::string ToUtf8(const vl::WString& text)
{
	std::string result;
	for (vl::vint i = 0; i < text.Length(); i++)
	{
		uint32_t c = static_cast<uint32_t>(text[i]);
		// 不是合法字符的值不能写成 UTF-8
		if (c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) c = 0xFFFD;
		if (c < 0x80)
		{
			result += static_cast<char>(c);
		}
		else if (c < 0x800)
		{
			result += static_cast<char>(0xC0 | c >> 6);
			result += static_cast<char>(0x80 | (c & 0x3F));
		}
		else if (c < 0x10000)
		{
			result += static_cast<char>(0xE0 | c >> 12);
			result += static_cast<char>(0x80 | (c >> 6 & 0x3F));
			result += static_cast<char>(0x80 | (c & 0x3F));
		}
		else
		{
			result += static_cast<char>(0xF0 | c >> 18);
			result += static_cast<char>(0x80 | (c >> 12 & 0x3F));
			result += static_cast<char>(0x80 | (c >> 6 & 0x3F));
			result += static_cast<char>(0x80 | (c & 0x3F));
		}
	}
	return result;
}

vl::WString FromUtf8(std::string_view text)
{
	std::wstring result;
	for (size_t i = 0; i < text.size();)
	{
		uint8_t lead = static_cast<uint8_t>(text[i]);
		size_t length = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
		if (i + length > text.size() || (lead >= 0x80 && lead < 0xC0))
		{
			result += L'\xFFFD';
			i++;
			continue;
		}
		uint32_t c = length == 1 ? lead : lead & (0xFF >> (length + 1));
		for (size_t j = 1; j < length; j++)
		{
			c = c << 6 | (static_cast<uint8_t>(text[i + j]) & 0x3F);
		}
		result += static_cast<wchar_t>(c);
		i += length;
	}
	return vl::WString::CopyFrom(result.data(), static_cast<vl::vint>(result.size()));
}
