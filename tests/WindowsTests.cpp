#include "Test.h"
#include "Platform.h"
#include "Bridge/BrowserWindows.h"
#include "bridge/BrowserClient.h"
#include <chrono>
#include <fstream>
#include <future>
#include <thread>
#include "Utf8.h"
#include "View/MainWindow.h"
#include "ViewModel/ViewModel.h"
#include "ViewModel/WindowsClipboard.h"
#include "GacUI.Windows.h"
#include "bridge/BrowserProtocol.h"
#include "WindowsTesting.h"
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

// No test registers a host in the user's browser settings.
static auto TestRegistry()
{
	auto subkey = L"Software\\GacPassTest-" + std::wstring(FromUtf8(NewUuid()).Buffer());
	HKEY root;
	CHECK_EQ(RegCreateKeyExW(HKEY_CURRENT_USER, subkey.c_str(), 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &root, nullptr), ERROR_SUCCESS);
	auto cleanup = [subkey](HKEY key)
	{
		if (RegOverridePredefKey(HKEY_CURRENT_USER, nullptr) != ERROR_SUCCESS ||
			RegCloseKey(key) != ERROR_SUCCESS || RegDeleteTreeW(HKEY_CURRENT_USER, subkey.c_str()) != ERROR_SUCCESS)
			std::terminate();
	};
	std::unique_ptr<HKEY__, decltype(cleanup)> sandbox(root, cleanup);
	CHECK_EQ(RegOverridePredefKey(HKEY_CURRENT_USER, root), ERROR_SUCCESS);
	return sandbox;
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

		void PairingCodeChangesDuringClick()
		{
			using Stage = SyncEngine::PairingStage;
			auto freePort = []
			{
				auto fd = socket(AF_INET, SOCK_STREAM, 0);
				auto address = BrowserAddress(0);
				int length = sizeof(address);
				auto addr = reinterpret_cast<sockaddr*>(&address);
				bool bound = bind(fd, addr, length) == 0 && getsockname(fd, addr, &length) == 0;
				CHECK_EQ(closesocket(fd), 0);
				CHECK_EQ(bound, true);
				return ntohs(address.sin_port);
			};
			auto& sync = session->GetSync();
			sync.SetPort(freePort());
			Key(hwnd, VK_RETURN); // Show this device's address.
			session->PollSync();
			Settle();
			CHECK_EQ(sync.GetPairingStage() == Stage::Waiting, true);

			TempDir peerDir;
			auto vault = Vault::Create(peerDir, "Example-1");
			SyncEngine peer(*vault, [] { return now; });
			peer.SetPort(freePort());
			peer.SetEnabled(true);
			auto waitFor = [&](Stage stage)
			{
				auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
				while (sync.GetPairingStage() != stage)
				{
					CHECK_EQ(std::chrono::steady_clock::now() < deadline, true);
					peer.Poll();
					session->PollSync();
					window.Update(time += 16);
					std::this_thread::sleep_for(std::chrono::milliseconds(1));
				}
				Settle();
			};
			auto address = "127.0.0.1:" + std::to_string(sync.GetPort());
			peer.PairWith(address);
			waitFor(Stage::Comparing);
			auto first = sync.GetPairingCode();
			// Hit Match in the 1000 x 680 window, independent of the button ID.
			auto point = window.GetNativeWindow()->Convert(vl::presentation::Point(650, 500));
			auto match = MAKELPARAM(point.x.value, point.y.value);
			SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, match);
			peer.CancelPairing();
			waitFor(Stage::Waiting);
			peer.PairWith(address);
			waitFor(Stage::Comparing);
			CHECK_EQ(sync.GetPairingCode() != first, true);
			SendMessageW(hwnd, WM_LBUTTONUP, 0, match);
			CHECK_EQ(sync.GetPairingStage() == Stage::Comparing, true);

			SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, match);
			SendMessageW(hwnd, WM_LBUTTONUP, 0, match);
			CHECK_EQ(sync.GetPairingStage() == Stage::Confirmed, true);
		}

		void Devices()
		{
			auto& ui = window.ui;
			auto press = [&](UINT key, const char* focus)
			{
				Key(hwnd, key);
				Settle();
				CHECK_EQ(ui.IsFocused(focus), true);
			};
			ui.Focus("side.devices");
			Key(hwnd, VK_RETURN);
			Settle();
			ui.Focus("sync");
			press(VK_TAB, "device.add");
			press(VK_RETURN, "pair.wait");
			CHECK_EQ(session->GetSync().IsEnabled(), false);
			press(VK_TAB, "pair.enter");
			press(VK_RETURN, "pair.address");
			CHECK_EQ(session->GetSync().IsEnabled(), false);
			press(VK_TAB, "pair.connect");
			press(VK_ESCAPE, "device.add");
			press(VK_RETURN, "pair.wait");
			PairingCodeChangesDuringClick();
			press(VK_ESCAPE, "device.add");
			press(VK_TAB, "browser.add");
			press(VK_RETURN, "browser.connect");
			press(VK_RETURN, "browser.loaded");
			CHECK_EQ(session->GetBrowser().GetStatus().pairing, false);
			press(VK_RETURN, "browser.wait");
			CHECK_EQ(session->GetBrowser().GetStatus().pairing, true);
			press(VK_ESCAPE, "browser.add");
			CHECK_EQ(session->GetBrowser().GetStatus().pairing, false);
			press(VK_RETURN, "browser.loaded");
			press(VK_RETURN, "browser.wait");
			now += 120;
			session->PollBrowser();
			Settle();
			CHECK_EQ(ui.IsFocused("browser.retry"), true);
			press(VK_RETURN, "browser.wait");
			CHECK_EQ(session->GetBrowser().GetStatus().pairing, true);
			window.ShowEntries();
			Settle();
			CHECK_EQ(session->GetBrowser().GetStatus().pairing, false);
			browser::DisconnectBrowsers();

			auto identity = GenerateIdentity();
			auto id = Fingerprint(identity.certificate);
			session->GetVault().SetLocalSettings(Vault::Scope::Browser, { { "peer:" + id, identity.certificate } });
			session->Lock();
			Settle();
			session->Unlock("Example-1");
			Settle();
			window.devices.Show(true);
			Settle();
			auto remove = "browser." + id;
			ui.Focus(remove);
			press(VK_RETURN, "remove.cancel");
			press(VK_RETURN, remove.c_str());
			CHECK_EQ(session->GetBrowser().GetStatus().browsers.size(), 1u);
			press(VK_RETURN, "remove.cancel");
			press(VK_TAB, "remove.confirm");
			press(VK_RETURN, "browser.add");
			CHECK_EQ(session->GetBrowser().GetStatus().browsers.size(), 0u);
			window.ShowEntries();
			Settle();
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
			Devices();
			auto book = window.codeBook;
			auto code = book->CreateEditCodeViewModel()->GetCode();
			code->SetTitle(L"🔑 中文 Test");
			code->SetUsername(L"Example");
			code->SetPassword(L"Sample-123");
			code->AddReference();
			GetLazyList<Ptr<gacpass::IReference>>(code->GetReferences()).First()->SetContent(L"attacker.دفع/بنك.example");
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
			ui.Focus("edit.reference0");
			Key(hwnd, 'A', true);
			Key(hwnd, 'C', true);
			CHECK_EQ(ToUtf8(clipboard->text), "attacker.دفع/بنك.example");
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
			ui.ReleaseFocus();
			ShowWindow(hwnd, SW_MINIMIZE);
			CHECK_EQ(IsIconic(hwnd), TRUE);
			CHECK_EQ(browser::Reopen(0), true);
			CHECK_EQ(IsIconic(hwnd), FALSE);
			CHECK_EQ(ui.IsFocused("password"), true);
			CHECK_EQ(browser::Reopen(0), true);
			CHECK_EQ(GetActiveWindow(), hwnd);
			CHECK_EQ(ToUtf8(clipboard->text), "");
		}
	};
}

void GuiMain()
{
	CHECK_EQ(view::Canvas::LoadFonts({}), true);
	auto sandbox = TestRegistry();
	TempDir home;
	CHECK_EQ(_wputenv_s(L"GACPASS_HOME", static_cast<const std::filesystem::path&>(home).c_str()), 0);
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

namespace fs = std::filesystem;

// Keep the test's native host registrations separate from the current user's.
TEST(Browser_registration)
{
	auto sandbox = TestRegistry();
	TempDir temp;
	auto dir = temp / "插件 测试";
	CHECK_EQ(_wputenv_s(L"GACPASS_HOME", dir.c_str()), 0);
	PrepareDataDir();
	auto manifest = dir / "com.unifs.gacpass.json";
	auto folder = dir / "Chrome";
	const wchar_t* keys[]{
		L"Software\\Microsoft\\Edge\\NativeMessagingHosts\\com.unifs.gacpass",
		L"Software\\Google\\Chrome\\NativeMessagingHosts\\com.unifs.gacpass",
	};
	auto absent = [&]
	{
		for (auto key : keys)
		{
			HKEY handle;
			CHECK_EQ(RegOpenKeyExW(HKEY_CURRENT_USER, key, 0, KEY_READ, &handle), ERROR_FILE_NOT_FOUND);
		}
		CHECK_EQ(fs::exists(manifest), false);
		CHECK_EQ(fs::exists(folder), false);
	};
	absent();
	browser::RefreshRegistration();
	absent();
	auto bytes = [](const fs::path& path)
	{
		std::ifstream stream(path, std::ios::binary);
		CHECK_EQ(stream.good(), true);
		return std::string(std::istreambuf_iterator<char>(stream), {});
	};
	auto check = [&]
	{
		for (auto key : keys)
		{
			wchar_t value[32768];
			DWORD size = sizeof(value);
			CHECK_EQ(RegGetValueW(HKEY_CURRENT_USER, key, nullptr, RRF_RT_REG_SZ, nullptr, value, &size), ERROR_SUCCESS);
			CHECK_EQ(fs::path(value), manifest);
		}
		auto path = ToUtf8(browser::Executable().c_str());
		for (size_t i = 0; (i = path.find('\\', i)) != path.npos; i += 2) path.insert(i, "\\");
		CHECK_EQ(bytes(manifest), R"({"name":"com.unifs.gacpass","description":"GacPass","type":"stdio","path":")"
			+ path + R"(","allowed_origins":["chrome-extension://knldjmfmopnpolahpmmgbagdohdnhkik/"]})");
		size_t count = 0;
		for (auto& file : fs::recursive_directory_iterator(CHROME_DIR))
		{
			auto installed = folder / file.path().lexically_relative(CHROME_DIR);
			if (file.is_directory()) CHECK_EQ(fs::is_directory(installed), true);
			else CHECK_EQ(bytes(installed) == bytes(file.path()), true);
			++count;
		}
		CHECK_EQ(std::distance(fs::recursive_directory_iterator(folder), fs::recursive_directory_iterator{}), count);
	};
	browser::ConnectBrowsers();
	try
	{
		check();
		std::ofstream(manifest) << R"({"path":"C:\\old\\GacPass.exe"})";
		std::ofstream(folder / "main.js") << "old";
		std::ofstream(folder / "_locales/en/messages.json") << "old";
		browser::RefreshRegistration();
		check();
	}
	catch (...)
	{
		browser::DisconnectBrowsers();
		throw;
	}
	browser::DisconnectBrowsers();
	absent();
}

TEST(Browser_identity_permissions)
{
	TempDir temp;
	auto dir = temp / "身份 文件";
	CHECK_EQ(_wputenv_s(L"GACPASS_HOME", dir.c_str()), 0);
	auto file = PrepareDataDir() / "browser-0123456789abcdef0123456789abcdef";
	CHECK_EQ(browser::Request(file, "{}"), R"({"status":"unpaired"})");
	std::string data(100, 'x');
	WritePrivateFile(file, data);
	CheckPrivateAcl(file);
	CHECK_EQ(ReadBrowserIdentity(file), data);
	PSECURITY_DESCRIPTOR descriptor;
	CHECK_EQ(ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;FA;;;WD)", SDDL_REVISION_1,
		&descriptor, nullptr), TRUE);
	std::unique_ptr<void, decltype(&LocalFree)> release(descriptor, LocalFree);
	CHECK_EQ(SetFileSecurityW(file.c_str(), DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, descriptor), TRUE);
	PrepareDataDir();
	bool refused = false;
	try { ReadBrowserIdentity(file); }
	catch (const std::runtime_error& error) { refused = std::string(error.what()) == "Invalid browser identity permissions."; }
	CHECK_EQ(refused, true);
}

TEST(Browser_locked_request_returns_quickly)
{
	using namespace std::chrono;
	TempDir dir;
	auto file = dir / "browser-0123456789abcdef0123456789abcdef";
	Vault::Create(dir, "Fixture-1");
	auto session = Ptr(new Session(dir, MonotonicSeconds));
	session->Unlock("Fixture-1");
	auto& server = session->GetBrowser();
	server.Begin();
	auto paired = std::async(std::launch::async, [&]
	{
		return browser::Pair(file, [](const std::string&) { return browser::Decision::Confirm; });
	});
	while (paired.wait_for(milliseconds(5)) != std::future_status::ready)
	{
		server.Poll();
		if (server.GetStatus().confirmedByBrowser) server.Confirm();
	}
	CHECK_EQ(paired.get(), true);
	session->Lock();

	auto start = steady_clock::now();
	auto reply = browser::Request(file, R"({"cmd":"list","host":"example.test"})");
	auto elapsed = duration_cast<milliseconds>(steady_clock::now() - start).count();
	std::cout << "Locked browser request: " << elapsed << " ms\n";
	CHECK_EQ(reply, R"({"status":"not_running"})");
	CHECK_EQ(elapsed < 1000, true);
}

struct BridgeTestAccess
{
	static SocketHandle Listener(BridgeServer& server) { return server.listener; }
};

TEST(Browser_exclusive_loopback)
{
	net::Initialize();
	struct Listener
	{
		SOCKET fd = socket(AF_INET, SOCK_STREAM, 0);
		bool Bind(uint16_t port)
		{
			auto addr = BrowserAddress(port);
			BOOL reuse = TRUE;
			CHECK_EQ(setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<char*>(&reuse), sizeof(reuse)), 0);
			return bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0 && listen(fd, 1) == 0;
		}
		~Listener() { closesocket(fd); }
	};
	TempDir dir;
	auto session = Ptr(new Session(dir, MonotonicSeconds));
	Vault::Create(dir, "Fixture-1");
	Listener busy;
	CHECK_EQ(busy.Bind(21848), true);
	CHECK_EQ(Listener().Bind(21849), true);
	session->Unlock("Fixture-1");
	sockaddr_in bound{};
	int length = sizeof(bound);
	auto listener = BridgeTestAccess::Listener(session->GetBrowser());
	CHECK_EQ(getsockname(listener, reinterpret_cast<sockaddr*>(&bound), &length), 0);
	BOOL exclusive = FALSE;
	length = sizeof(exclusive);
	CHECK_EQ(getsockopt(listener, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<char*>(&exclusive), &length), 0);
	CHECK_EQ(exclusive != FALSE, true);
	CHECK_EQ(ntohl(bound.sin_addr.s_addr), 0x7f000001u);
	CHECK_EQ(ntohs(bound.sin_port), 21849);
	CHECK_EQ(Listener().Bind(21849), false);
	session->Lock();
	Listener second, third, last;
	CHECK_EQ(second.Bind(21849), true);
	CHECK_EQ(third.Bind(21850), true);
	CHECK_EQ(last.Bind(21851), true);
	session->Unlock("Fixture-1");
	CHECK_EQ(session->GetBrowser().GetStatus().listening, false);
	CHECK_EQ(ToUtf8(i18n::T(session->GetBrowser().GetStatus().message.value())), "本机端口 21848–21851 均被占用。请释放一个端口后重新解锁。");
}
