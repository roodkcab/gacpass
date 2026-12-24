#include "ClipboardGuard.h"

using namespace vl;
using namespace vl::presentation;

WString SystemClipboard::Read()
{
	auto reader = GetCurrentController()->ClipboardService()->ReadClipboard();
	return reader->ContainsText() ? reader->GetText() : WString::Empty;
}

bool SystemClipboard::Write(const WString& text)
{
	auto writer = GetCurrentController()->ClipboardService()->WriteClipboard();
	writer->SetText(text);
	return writer->Submit();
}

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
	if (clipboard->Read() == copied && !clipboard->Write(L"")) return;
	copied = L"";
}
