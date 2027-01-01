#include "Test.h"
#include "Utf8.h"
#include "View/MainWindow.h"
#include "ViewModel/ViewModel.h"
#include "ViewModel/WindowsClipboard.h"
#include "GacUI.Windows.h"
#include <wrl/client.h>
#include <imm.h>
#include <memory>

using namespace vl;
using namespace vl::presentation;

TEST(System_clipboard_cleanup)
{
	USEROBJECTFLAGS flags{};
	if (!GetUserObjectInformationW(GetProcessWindowStation(), UOI_FLAGS, &flags, sizeof(flags), nullptr)
		|| (flags.dwFlags & WSF_VISIBLE))
	{
		std::cout << "SKIP System_clipboard_cleanup: window station is visible or visibility is unknown\n";
		std::exit(EXIT_SUCCESS); // RunTest would print PASS on return.
	}

	// SystemClipboard writes on behalf of the active window.
	std::unique_ptr<HWND__, decltype(&DestroyWindow)> window(
		CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, nullptr, nullptr), DestroyWindow);
	CHECK_EQ(window != nullptr, true);
	SetActiveWindow(window.get());
	CHECK_EQ(GetActiveWindow(), window.get());
	CHECK_EQ(CountClipboardFormats(), 0);

	ClipboardGuard guard(Ptr(new SystemClipboard));
	CHECK_EQ(guard.Copy(L"Sample-1", 100), true);
	guard.CheckTime(130);
	CHECK_EQ(IsClipboardFormatAvailable(CF_UNICODETEXT), TRUE);
	guard.CheckTime(131);
	CHECK_EQ(CountClipboardFormats(), 0);

	CHECK_EQ(guard.Copy(L"Sample-2", 200), true);
	guard.Clear(); // Lock
	CHECK_EQ(CountClipboardFormats(), 0);
	{
		ClipboardGuard exiting(Ptr(new SystemClipboard));
		CHECK_EQ(exiting.Copy(L"Sample-3", 300), true);
	}
	CHECK_EQ(CountClipboardFormats(), 0);

	CHECK_EQ(guard.Copy(L"Sample-4", 400), true);
	ClipboardGuard other(Ptr(new SystemClipboard));
	CHECK_EQ(other.Copy(L"Other text", 410), true);
	auto sequence = GetClipboardSequenceNumber();
	guard.CheckTime(431);
	CHECK_EQ(GetClipboardSequenceNumber(), sequence);
	CHECK_EQ(IsClipboardFormatAvailable(CF_UNICODETEXT), TRUE);
	other.Clear();

	CHECK_EQ(guard.Copy(L"Sample-5", 500), true);
	CHECK_EQ(guard.Copy(L"Sample-6", 520), true);
	guard.CheckTime(531);
	CHECK_EQ(IsClipboardFormatAvailable(CF_UNICODETEXT), TRUE);
	guard.CheckTime(551);
	CHECK_EQ(CountClipboardFormats(), 0);
}

TEST(Private_clipboard_formats)
{
	std::vector<UINT> formats;
	auto receive = [&](UINT type, HGLOBAL block)
	{
		formats.push_back(type);
		auto data = GlobalLock(block);
		CHECK_EQ(data != nullptr, true);
		if (type == CF_UNICODETEXT) CHECK_EQ(wcscmp(static_cast<wchar_t*>(data), L"Example🔑"), 0);
		else CHECK_EQ(*static_cast<DWORD*>(data), 0u);
		GlobalUnlock(block);
		GlobalFree(block);
		return true;
	};
	CHECK_EQ(WritePrivateText(L"Example🔑", receive), true);
	CHECK_EQ(formats.size(), 4u);
	CHECK_EQ(formats[0], RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing"));
	CHECK_EQ(formats[1], RegisterClipboardFormatW(L"CanIncludeInClipboardHistory"));
	CHECK_EQ(formats[2], RegisterClipboardFormatW(L"CanUploadToCloudClipboard"));
	CHECK_EQ(formats[3], CF_UNICODETEXT);
	int attempts = 0;
	CHECK_EQ(WritePrivateText(L"Example", [&](UINT, HGLOBAL) { ++attempts; return false; }), false);
	CHECK_EQ(attempts, 1);
}

namespace
{
	int64_t now = 1000;

	struct MemoryClipboard : Object, IClipboard
	{
		WString text;
		WString Read()override { return text; }
		bool Write(const WString& value)override { text = value; return true; }
	};

	void Key(HWND hwnd, UINT code, bool ctrl = false)
	{
		BYTE saved[256], keys[256]{};
		CHECK_EQ(GetKeyboardState(saved), TRUE);
		if (ctrl) keys[VK_CONTROL] = 0x80;
		CHECK_EQ(SetKeyboardState(keys), TRUE);
		SendMessageW(hwnd, WM_KEYDOWN, code, 1);
		SendMessageW(hwnd, WM_KEYUP, code, 0xc0000001);
		CHECK_EQ(SetKeyboardState(saved), TRUE);
	}

	template<class T> using Com = Microsoft::WRL::ComPtr<T>;

	// Redirect GacUI's render target (including native text boxes) to a private
	// bitmap. No desktop capture, no compositor or foreground window required.
	std::vector<DWORD> Render(view::MainWindow& window, float scale)
	{
		auto provider = elements_windows_d2d::GetWindowsDirect2DObjectProvider();
		auto target = provider->GetNativeWindowDirect2DRenderTarget(window.GetNativeWindow());
		Com<ID2D1DeviceContext> dc;
		CHECK_EQ(target->QueryInterface(IID_PPV_ARGS(&dc)), S_OK);
		Com<ID2D1Image> saved;
		dc->GetTarget(&saved);
		float x, y;
		dc->GetDpi(&x, &y);
		auto size = D2D1::SizeU(1000 * scale, 680 * scale);
		auto properties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET,
			D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96 * scale, 96 * scale);
		Com<ID2D1Bitmap1> frame, readable;
		CHECK_EQ(dc->CreateBitmap(size, nullptr, 0, &properties, &frame), S_OK);
		dc->SetTarget(frame.Get());
		dc->SetDpi(96 * scale, 96 * scale);
		bool rendered = window.GetGraphicsHost()->RenderImmediately();
		dc->SetTarget(saved.Get());
		dc->SetDpi(x, y);
		CHECK_EQ(rendered, true);
		properties.bitmapOptions = D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
		CHECK_EQ(dc->CreateBitmap(size, nullptr, 0, &properties, &readable), S_OK);
		CHECK_EQ(readable->CopyFromBitmap(nullptr, frame.Get(), nullptr), S_OK);
		D2D1_MAPPED_RECT pixels{};
		CHECK_EQ(readable->Map(D2D1_MAP_OPTIONS_READ, &pixels), S_OK);
		std::vector<DWORD> image(size.width * size.height);
		for (UINT row = 0; row < size.height; ++row)
			memcpy(image.data() + row * size.width, pixels.bits + row * pixels.pitch, size.width * 4);
		CHECK_EQ(readable->Unmap(), S_OK);
		return image;
	}
}

namespace view
{
	struct WindowTest
	{
		TempDir dir;
		Ptr<Session> session = Ptr(new Session(dir, [] { return now; }));
		Ptr<MemoryClipboard> clipboard = Ptr(new MemoryClipboard);
		Ptr<ViewModel> model = Ptr(new ViewModel(session, clipboard));
		MainWindow window{ model, dir };
		HWND hwnd = windows::GetWindowsForm(window.GetNativeWindow())->GetWindowHandle();
		double time = Ui::Time();

		void Settle()
		{
			for (int i = 0; i < 80; ++i) window.Update(time += 50);
		}

		void Run()
		{
			window.ShowDeactivated();
			window.SetClientSize({ 1000, 680 });
			window.ForceCalculateSizeImmediately();
			auto& ui = window.ui;
			ui.paste = [this] { return clipboard->Read(); };
			Settle();
			CHECK_EQ(ui.window.w, 1000);
			CHECK_EQ(ui.window.h, 680);
			CHECK_EQ(ui.IsFocused("password"), true);
			CHECK_EQ(ImmGetContext(hwnd) == nullptr, true);
			clipboard->text = L"Example-1";
			Key(hwnd, 'V', true);
			Key(hwnd, VK_TAB);
			CHECK_EQ(ui.IsFocused("confirm"), true);
			Key(hwnd, 'V', true);
			Key(hwnd, VK_RETURN);
			CHECK_EQ(model->GetRegisterViewModel()->GetMainPasswordSet(), true);
			Settle();
			Key(hwnd, 'V', true);
			Key(hwnd, VK_RETURN);
			Settle();
			CHECK_EQ(session->IsUnlocked(), true);
			auto book = window.codeBook;
			auto code = book->CreateEditCodeViewModel()->GetCode();
			code->SetTitle(L"🔑 中文 Test");
			code->SetUsername(L"Example");
			code->SetPassword(L"Sample-123");
			book->AddCode(code);
			Settle();
			ui.Focus("search");
			for (auto ch : std::wstring(L"中Ab")) SendMessageW(hwnd, WM_CHAR, ch, 1);
			Key(hwnd, VK_LEFT);
			Key(hwnd, VK_BACK);
			CHECK_EQ(ToUtf8(book->GetSearch()), "中b");
			Key(hwnd, 'A', true);
			Key(hwnd, 'C', true);
			CHECK_EQ(ToUtf8(clipboard->text), "中b");
			CHECK_EQ(ToUtf8(book->GetSearch()), "中b");
			Key(hwnd, 'X', true);
			CHECK_EQ(ToUtf8(clipboard->text), "中b");
			CHECK_EQ(ToUtf8(book->GetSearch()), "");
			CHECK_EQ(ToUtf8(GetInitial(L"🔑 Test")), "🔑");
			auto lines = ui.canvas.Wrap(L"A🔑B", { Font::Regular, 16 }, 1);
			CHECK_EQ(lines.size(), 3u);
			CHECK_EQ(ToUtf8(lines[1]), "🔑");

			window.edit.Open(book->GetSelectedCode());
			Settle();
			ui.Focus("edit.password");
			CHECK_EQ(ImmGetContext(hwnd) == nullptr, true);
			auto visible = Render(window, 1);
			// Only the central mark/form may differ from the dark background.
			auto privateFrame = [](const std::vector<DWORD>& pixels, bool locked = false)
			{
				for (int y = 0; y < 680; ++y)
					for (int x = 0; x < 1000; ++x)
					{
						if (x >= 440 && x < 560 && y >= 188 && y < 308) continue;
						if (locked && x >= 320 && x < 680 && y >= 324 && y < 418) continue;
						if ((pixels[y * 1000 + x] & 0xffffff) != 0x090a0c) return false;
					}
				return true;
			};
			CHECK_EQ(privateFrame(visible), false);
			SendMessageW(hwnd, WM_SIZE, SIZE_MINIMIZED, 0);
			CHECK_EQ(privateFrame(Render(window, 1)), true);
			SendMessageW(hwnd, WM_SIZE, SIZE_RESTORED, MAKELPARAM(1000, 680));
			Settle();
			CHECK_EQ(privateFrame(Render(window, 1)), false);
			now += 600;
			session->NotifyActivity(); // first input after sleep
			CHECK_EQ(session->IsUnlocked(), false);
			Settle();
			CHECK_EQ(privateFrame(Render(window, 1), true), true);
			CHECK_EQ(ToUtf8(clipboard->text), "");
		}
	};
}

void GuiMain()
{
	CHECK_EQ(view::Canvas::LoadFonts({}), true);
	view::WindowTest().Run();
}

TEST(Window_input_and_privacy)
{
	CHECK_EQ(SetupWindowsDirect2DRenderer(), 0);
}

int main(int argc, char** argv)
{
	return RunTest(argc, argv);
}
