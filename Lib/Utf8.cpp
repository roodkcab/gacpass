#include "Utf8.h"

std::string ToUtf8(const vl::WString& text)
{
	std::string result;
	for (vl::vint i = 0; i < text.Length(); i++)
	{
		uint32_t c = static_cast<uint32_t>(text[i]);
		if constexpr (sizeof(wchar_t) == 2)
		{
			if (c >= 0xD800 && c <= 0xDBFF && i + 1 < text.Length())
			{
				uint32_t low = text[i + 1];
				if (low >= 0xDC00 && low <= 0xDFFF)
				{
					c = 0x10000 + ((c - 0xD800) << 10) + low - 0xDC00;
					i++;
				}
			}
		}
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
	// 各长度能表示的最小码位，低于它就是过长编码
	constexpr uint32_t minimum[] = { 0, 0, 0x80, 0x800, 0x10000 };

	std::wstring result;
	for (size_t i = 0; i < text.size();)
	{
		uint8_t lead = static_cast<uint8_t>(text[i]);
		size_t length = lead < 0x80 ? 1 : lead < 0xC0 ? 0 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : lead < 0xF8 ? 4 : 0;
		bool valid = length != 0 && i + length <= text.size();
		uint32_t c = length <= 1 ? lead : lead & (0xFF >> (length + 1));
		for (size_t j = 1; valid && j < length; j++)
		{
			uint8_t next = static_cast<uint8_t>(text[i + j]);
			valid = (next & 0xC0) == 0x80;
			c = c << 6 | (next & 0x3F);
		}
		valid = valid && c >= minimum[length] && c <= 0x10FFFF && !(c >= 0xD800 && c <= 0xDFFF);
		if constexpr (sizeof(wchar_t) == 2)
		{
			if (valid && c >= 0x10000)
			{
				c -= 0x10000;
				result += static_cast<wchar_t>(0xD800 + (c >> 10));
				c = 0xDC00 + (c & 0x3FF);
			}
		}
		// 非法序列只跳过一个字节，不吞掉后面的合法字符
		result += valid ? static_cast<wchar_t>(c) : L'\xFFFD';
		i += valid ? length : 1;
	}
	return vl::WString::CopyFrom(result.data(), static_cast<vl::vint>(result.size()));
}
