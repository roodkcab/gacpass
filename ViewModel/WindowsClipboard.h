#pragma once
#include "Vlpp.h"
#include <windows.h>
#include <cstring>

// Publish all opt-outs before the text. A failure must never leave unmarked
// text on the clipboard. The receiver takes ownership only on success.
template<class Publish>
bool WritePrivateText(const vl::WString& text, Publish publish)
{
	auto put = [&](UINT format, const void* bytes, size_t size)
	{
		if (!format) return false;
		HGLOBAL block = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, size);
		if (!block) return false;
		if (auto data = GlobalLock(block))
		{
			std::memcpy(data, bytes, size);
			GlobalUnlock(block);
			if (publish(format, block)) return true;
			if (auto remaining = GlobalLock(block))
			{
				SecureZeroMemory(remaining, size);
				GlobalUnlock(block);
			}
		}
		GlobalFree(block);
		return false;
	};
	DWORD off = 0;
	for (auto name : { L"ExcludeClipboardContentFromMonitorProcessing", L"CanIncludeInClipboardHistory", L"CanUploadToCloudClipboard" })
	{
		if (!put(RegisterClipboardFormatW(name), &off, sizeof(off))) return false;
	}
	return put(CF_UNICODETEXT, text.Buffer(), (text.Length() + 1) * sizeof(wchar_t));
}
