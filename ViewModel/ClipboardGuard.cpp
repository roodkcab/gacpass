#include "ClipboardGuard.h"
#ifdef _WIN32
#include "WindowsClipboard.h"
#endif

using namespace vl;
using namespace vl::presentation;

ClipboardPaste SystemClipboard::ReadForPaste(bool allowImage)
{
	auto reader = GetCurrentController()->ClipboardService()->ReadClipboard();
	if (reader->ContainsText()) return { reader->GetText(), nullptr };
	if (allowImage && reader->ContainsImage()) return { {}, reader->GetImage() };
	return {};
}

WString SystemClipboard::Read()
{
	return ReadForPaste(false).text;
}

#ifdef _WIN32
bool SystemClipboard::Write(const WString& text)
{
	auto owner = GetActiveWindow();
	if (!owner || !OpenClipboard(owner)) return false;
	bool success = EmptyClipboard() && WritePrivateText(text, SetClipboardData);
	CloseClipboard();
	if (success) sequence = GetClipboardSequenceNumber();
	return success;
}

bool SystemClipboard::ClearIfUnchanged(const WString&)
{
	// Check and clear under the same OS lock. A later copy, even of identical
	// text, belongs to the user. If busy, ClipboardGuard will retry.
	if (!OpenClipboard(nullptr)) return false;
	bool success = GetClipboardSequenceNumber() != sequence || EmptyClipboard();
	CloseClipboard();
	return success;
}
#else
bool SystemClipboard::Write(const WString& text)
{
	auto writer = GetCurrentController()->ClipboardService()->WriteClipboard();
	writer->SetText(text);
	return writer->Submit();
}
#endif

ClipboardGuard::ClipboardGuard(Ptr<IClipboard> _clipboard)
	: clipboard(_clipboard)
{
}

bool ClipboardGuard::Copy(const WString& text, int64_t now)
{
	if (!clipboard->Write(text)) return false;
	copied = text;
	copiedAt = now;
	return true;
}

void ClipboardGuard::CheckTime(int64_t now)
{
	// 时钟精确到秒，相差超过 30 才保证真正过了 30 秒
	if (now - copiedAt > KeepSeconds) Clear();
}

void ClipboardGuard::Clear()
{
	if (copied == L"") return;
	// 写入失败时留着，下次再清
	if (!clipboard->ClearIfUnchanged(copied)) return;
	copied = L"";
}
