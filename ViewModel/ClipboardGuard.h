#pragma once
#include "GacPass.h"

class IClipboard : public vl::Interface
{
public:
	virtual vl::WString Read() = 0;
	virtual bool Write(const vl::WString& text) = 0;
	virtual bool ClearIfUnchanged(const vl::WString& previous) { return Read() != previous || Write(L""); }
};

struct ClipboardPaste
{
	vl::WString text;
	vl::Ptr<vl::presentation::INativeImage> image;
};

class SystemClipboard : public vl::Object, public IClipboard
{
public:
	static ClipboardPaste ReadForPaste(bool allowImage);
	vl::WString Read()override;
	bool Write(const vl::WString& text)override;
#ifdef _WIN32
	bool ClearIfUnchanged(const vl::WString& previous)override;
private:
	unsigned long sequence = 0;
#endif
};

// 复制出去的内容过一会儿清空。用户后来复制了别的内容时不动
class ClipboardGuard : public vl::Object
{
public:
	static constexpr int64_t KeepSeconds = 30;

	ClipboardGuard(vl::Ptr<IClipboard> _clipboard);
#ifdef _WIN32
	~ClipboardGuard() { Clear(); }
#endif
	// now 是单调时钟的整秒数
	bool Copy(const vl::WString& text, int64_t now);
	void CheckTime(int64_t now);
	void Clear();

private:
	vl::Ptr<IClipboard> clipboard;
	vl::WString copied;		// 空表示剪贴板里没有本程序的内容
	int64_t copiedAt = 0;
};
