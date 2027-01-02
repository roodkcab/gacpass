#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace clipboard_image
{
	constexpr std::size_t MaxBytes = 64 * 1024 * 1024;

	// Check before the native decoder expands a compressed screenshot.
	inline bool Fits(std::int64_t w, std::int64_t h)
	{
		return w >= 21 && h >= 21 && w <= 8192 && h <= 8192 && w * h <= 20 * 1024 * 1024;
	}

	inline bool FitsPng(const void* data, std::size_t size)
	{
		if (size < 24 || size > MaxBytes || std::memcmp(data, "\x89PNG\r\n\x1a\n\0\0\0\rIHDR", 16)) return false;
		auto bytes = static_cast<const unsigned char*>(data);
		auto read = [bytes](int i)
		{
			return (std::uint32_t(bytes[i]) << 24) | (bytes[i+1] << 16) | (bytes[i+2] << 8) | bytes[i+3];
		};
		return Fits(read(16), read(20));
	}
}
