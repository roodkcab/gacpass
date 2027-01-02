#include "Qr.h"
#include "ClipboardImage.h"
#include "ThirdParty/quirc/quirc.h"
#include <algorithm>
#include <memory>
#include <vector>
#include <openssl/crypto.h>
#ifdef __APPLE__
#include "NativeWindow/OSX/ServicesImpl/CocoaImageService.h"
#elif defined(_WIN32)
#include "GacUI.Windows.h"
#include <wrl/client.h>
#else
#include "WGacImageService.h"
#endif

using namespace vl::presentation;

namespace
{
	bool Grayscale(INativeImageFrame* frame, int step, int w, int h, unsigned char* gray)
	{
#ifdef __APPLE__
		auto space = CGColorSpaceCreateDeviceGray();
		auto context = CGBitmapContextCreate(gray, w, h, 8, w, space, kCGImageAlphaNone);
		CGColorSpaceRelease(space);
		if (!context) return false;
		CGContextDrawImage(context, CGRectMake(0, 0, w, h), static_cast<osx::CocoaImageFrame*>(frame)->GetCGImage());
		CGContextRelease(context);
#else
#ifdef _WIN32
		auto bitmap = windows::GetWICBitmap(frame);
		Microsoft::WRL::ComPtr<IWICBitmapLock> lock;
		if (FAILED(bitmap->Lock(nullptr, WICBitmapLockRead | WICBitmapLockWrite, &lock))) return false;
		UINT stride, size;
		BYTE* pixels;
		if (FAILED(lock->GetStride(&stride)) || FAILED(lock->GetDataPointer(&size, &pixels))) return false;
#else
		auto surface = static_cast<wayland::WGacImageFrame*>(frame)->GetSurface();
		cairo_surface_flush(surface);
		auto pixels = cairo_image_surface_get_data(surface);
		int stride = cairo_image_surface_get_stride(surface);
		int size = stride * cairo_image_surface_get_height(surface);
#endif
		// WIC PBGRA and little-endian Cairo ARGB32 both store B, G, R, A.
		for (int y = 0; y < h; ++y)
		{
			auto row = pixels + y * step * stride;
			for (int x = 0; x < w; ++x)
			{
				auto p = row + x * step * 4;
				*gray++ = (p[0] + 2 * p[1] + p[2]) / 4;
			}
		}
		OPENSSL_cleanse(pixels, size);
#endif
		return true;
	}
}

KeyResult ReadQr(INativeImage* image, std::string& key)
{
	auto frame = image && image->GetFrameCount() ? image->GetFrame(0) : nullptr;
	if (!frame) return KeyResult::NotFound;
#ifdef _WIN32
	if (!windows::GetWICBitmap(frame)) return KeyResult::NotFound;
#endif
	auto size = frame->GetSize();
	if (!clipboard_image::Fits(size.x, size.y)) return KeyResult::NotFound;
	// Bound both passes even for full desktop screenshots.
	int step = 1;
	while ((size.x / step) * (size.y / step) > 4 * 1024 * 1024) ++step;
	int w = int(size.x / step), h = int(size.y / step);
	std::unique_ptr<quirc, decltype(&quirc_destroy)> decoder(quirc_new(), quirc_destroy);
	auto q = decoder.get();
	if (!q || quirc_resize(q, w, h)) return KeyResult::NotFound;
	std::vector<unsigned char> gray(w * h);
	if (!Grayscale(frame, step, w, h, gray.data())) return KeyResult::NotFound;
	KeyResult result = KeyResult::NotFound;
	for (bool invert : { false, true })
	{
		auto pixels = quirc_begin(q, nullptr, nullptr);
		std::transform(gray.begin(), gray.end(), pixels, [invert](unsigned char c) { return invert ? 255 - c : c; });
		quirc_end(q);
		for (int i = 0; i < quirc_count(q); ++i)
		{
			quirc_code code;
			quirc_data data;
			quirc_extract(q, i, &code);
			if (quirc_decode(&code, &data) == QUIRC_SUCCESS)
			{
				std::string_view payload(reinterpret_cast<char*>(data.payload), static_cast<size_t>(data.payload_len));
				auto found = ParseKey(payload, true, key);
				if (found != KeyResult::NotFound) result = found;
			}
			OPENSSL_cleanse(&data, sizeof(data));
			OPENSSL_cleanse(&code, sizeof(code));
			if (result == KeyResult::Ready) break;
		}
		// With quirc's default settings the region map aliases the image.
		OPENSSL_cleanse(pixels, gray.size());
		if (result == KeyResult::Ready) break;
	}
	OPENSSL_cleanse(gray.data(), gray.size());
	return result;
}
