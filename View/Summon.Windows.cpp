#include "Summon.h"
#include "Bridge/BrowserWindows.h"
#include "GacUI.Windows.h"
#include <commctrl.h>
#include <iostream>

namespace
{
	constexpr wchar_t Property[] = L"GacPass.Reopen";
	const UINT ReopenMessage = RegisterWindowMessageW(Property);

	DWORD Owner(HWND window)
	{
		DWORD pid = 0;
		if (window) GetWindowThreadProcessId(window, &pid);
		return pid;
	}

	struct Observer
	{
		HWND window;
		view::BrowserReturn& browser;
		std::function<bool()> focusPassword;

		static LRESULT CALLBACK Message(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
		{
			auto& self = *reinterpret_cast<Observer*>(data);
			if (msg == ReopenMessage)
			{
				self.browser.Cancel();
				auto source = reinterpret_cast<HWND>(wp);
				auto pid = Owner(source);
				if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
				else if (!IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_SHOW);
				BringWindowToTop(hwnd);
				SetForegroundWindow(hwnd);
				SetFocus(hwnd);
				if (self.focusPassword() && pid && pid == lp)
				{
					self.browser.Arm([hwnd, source, pid]
					{
						if (GetForegroundWindow() == hwnd && Owner(source) == pid && !SetForegroundWindow(source))
							std::cerr << "Could not reactivate the browser.\n";
					});
				}
				return TRUE;
			}
			if (msg == WM_ACTIVATE && LOWORD(wp) == WA_INACTIVE) self.browser.Cancel();
			if (msg == WM_NCDESTROY)
			{
				RemovePropW(hwnd, Property);
				RemoveWindowSubclass(hwnd, Message, id);
				self.window = nullptr;
			}
			return DefSubclassProc(hwnd, msg, wp, lp);
		}

		~Observer()
		{
			if (!window) return;
			RemovePropW(window, Property);
			RemoveWindowSubclass(window, Message, 1);
		}
	};

	HWND FindInstance()
	{
		HWND found = nullptr;
		EnumWindows([](HWND hwnd, LPARAM data) -> BOOL
		{
			if (!GetPropW(hwnd, Property)) return TRUE;
			auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Owner(hwnd));
			if (!process) return TRUE;
			wchar_t path[32768];
			DWORD length = std::size(path);
			bool queried = QueryFullProcessImageNameW(process, 0, path, &length);
			CloseHandle(process);
			if (!queried || _wcsicmp(path, browser::Executable().c_str())) return TRUE;
			*reinterpret_cast<HWND*>(data) = hwnd;
			return FALSE;
		}, reinterpret_cast<LPARAM>(&found));
		return found;
	}
}

std::shared_ptr<void> view::OnReopen(vl::presentation::INativeWindow* window, BrowserReturn& browser,
	std::function<bool()> focusPassword)
{
	auto hwnd = vl::presentation::windows::GetWindowsForm(window)->GetWindowHandle();
	auto observer = std::shared_ptr<Observer>(new Observer{ hwnd, browser, std::move(focusPassword) });
	if (!ReopenMessage || !SetWindowSubclass(hwnd, Observer::Message, 1, reinterpret_cast<DWORD_PTR>(observer.get()))
		|| !SetPropW(hwnd, Property, reinterpret_cast<HANDLE>(1)))
		throw std::runtime_error("Cannot register the GacPass window.");
	return observer;
}

bool browser::Reopen(DWORD browserPid)
{
	auto source = GetForegroundWindow();
	if (Owner(source) != browserPid) source = nullptr;
	auto hwnd = FindInstance();
	if (!hwnd && browserPid)
	{
		// Use the executable selected by native messaging, never a path from the request or PATH.
		auto exe = Executable();
		auto command = L"\"" + exe.wstring() + L"\"";
		STARTUPINFOW startup{ sizeof(startup) };
		PROCESS_INFORMATION child{};
		if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &child)) return false;
		CloseHandle(child.hThread);
		CloseHandle(child.hProcess);
	}
	auto deadline = GetTickCount64() + 5000;
	while (!hwnd && GetTickCount64() < deadline)
	{
		Sleep(50);
		hwnd = FindInstance();
	}
	if (!hwnd) return false;
	AllowSetForegroundWindow(Owner(hwnd));
	DWORD_PTR result;
	return SendMessageTimeoutW(hwnd, ReopenMessage, reinterpret_cast<WPARAM>(source), browserPid,
		SMTO_ABORTIFHUNG | SMTO_BLOCK, 2000, &result) && result == TRUE;
}
