#include "Ui.h"
#include "GacUI.Windows.h"
#include <commctrl.h>
#include <dwmapi.h>
#include <imm.h>
#include <stdexcept>

using namespace view;
using vl::presentation::INativeWindow;
using vl::presentation::windows::GetWindowsForm;

namespace
{
	struct WindowObserver
	{
		INativeWindow* window;
		HWND handle;
		std::function<void(bool)> cover;
		bool minimized = false, composing = false;

		void Minimize(bool value)
		{
			if (std::exchange(minimized, value) != value) cover(value);
		}

		static LRESULT CALLBACK Message(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
		{
			auto& self = *reinterpret_cast<WindowObserver*>(data);
			switch (msg)
			{
			case WM_IME_STARTCOMPOSITION:
				self.composing = true;
				break;
			case WM_IME_ENDCOMPOSITION:
			case WM_KILLFOCUS:
				self.composing = false;
				break;
			case WM_KEYDOWN:
				if (self.composing && wp == VK_RETURN) return DefWindowProcW(hwnd, msg, wp, lp);
				break;
			case WM_SYSCOMMAND:
				if ((wp & 0xfff0) == SC_MINIMIZE) self.Minimize(true);
				break;
			case WM_SIZE:
				self.Minimize(wp == SIZE_MINIMIZED);
				break;
			case WM_POWERBROADCAST:
				// Run the normal idle/clipboard checks before accepting input on resume.
				if (wp == PBT_APMRESUMEAUTOMATIC || wp == PBT_APMRESUMESUSPEND)
					vl::presentation::GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
				break;
			case WM_DPICHANGED:
				{
					auto provider = vl::presentation::elements_windows_d2d::GetWindowsDirect2DObjectProvider();
					if (auto target = provider->GetNativeWindowDirect2DRenderTarget(self.window))
						target->SetDpi(LOWORD(wp), HIWORD(wp));
				}
				break;
			case WM_DWMSENDICONICTHUMBNAIL:
			case WM_DWMSENDICONICLIVEPREVIEWBITMAP:
				{
					// Never hand DWM a snapshot of the vault, even before minimizing.
					DWORD pixel = 0xff111317;
					if (auto bitmap = CreateBitmap(1, 1, 1, 32, &pixel))
					{
						if (msg == WM_DWMSENDICONICTHUMBNAIL) DwmSetIconicThumbnail(hwnd, bitmap, 0);
						else DwmSetIconicLivePreviewBitmap(hwnd, bitmap, nullptr, 0);
						DeleteObject(bitmap);
					}
					return 0;
				}
			case WM_NCDESTROY:
				RemoveWindowSubclass(hwnd, Message, id);
				self.handle = nullptr;
				break;
			}
			return DefSubclassProc(hwnd, msg, wp, lp);
		}

		~WindowObserver()
		{
			if (handle) RemoveWindowSubclass(handle, Message, 1);
		}
	};
}

std::shared_ptr<void> view::OnMinimize(INativeWindow* window, std::function<void(bool)> handler)
{
	auto observer = std::make_shared<WindowObserver>();
	observer->window = window;
	observer->cover = std::move(handler);
	HWND hwnd = observer->handle = GetWindowsForm(window)->GetWindowHandle();
	if (!SetWindowSubclass(hwnd, WindowObserver::Message, 1, reinterpret_cast<DWORD_PTR>(observer.get())))
		throw std::runtime_error("Cannot observe window state");
	BOOL enabled = TRUE;
	for (auto attribute : { DWMWA_FORCE_ICONIC_REPRESENTATION, DWMWA_HAS_ICONIC_BITMAP, DWMWA_DISALLOW_PEEK })
		DwmSetWindowAttribute(hwnd, attribute, &enabled, sizeof(enabled));
	return observer;
}

bool Ui::IsComposing() const
{
	auto hwnd = GetWindowsForm(container->GetRelatedControlHost()->GetNativeWindow())->GetWindowHandle();
	DWORD_PTR data;
	return GetWindowSubclass(hwnd, WindowObserver::Message, 1, &data) && reinterpret_cast<WindowObserver*>(data)->composing;
}

void view::SetSystemAppearance(INativeWindow* window, bool dark)
{
	BOOL enabled = dark;
	DwmSetWindowAttribute(GetWindowsForm(window)->GetWindowHandle(), DWMWA_USE_IMMERSIVE_DARK_MODE, &enabled, sizeof(enabled));
}

void view::SetFieldFocus(INativeWindow* window, bool password)
{
	HWND hwnd = GetWindowsForm(window)->GetWindowHandle();
	if (auto context = ImmGetContext(hwnd))
	{
		ImmNotifyIME(context, NI_COMPOSITIONSTR, CPS_CANCEL, 0);
		ImmReleaseContext(hwnd, context);
	}
	ImmAssociateContextEx(hwnd, nullptr, password ? 0 : IACE_DEFAULT);
}

bool view::ReduceMotion()
{
	BOOL enabled;
	return SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0) && !enabled;
}

Glide::Source view::GetScrollSource(double delta)
{
	INPUT_MESSAGE_SOURCE source{};
	if (GetCurrentInputMessageSource(&source) && source.deviceType == IMDT_TOUCHPAD) return Glide::Source::Touch;
	// Precision scrolling can also arrive as fractional wheel detents.
	return static_cast<int>(delta) % WHEEL_DELTA ? Glide::Source::Touch : Glide::Source::Wheel;
}

void view::SetFastTimer(bool)
{
	// GacUI already requests a 16 ms timer on Windows.
}

bool view::IsKeyRepeat(bool repeat)
{
	return repeat;
}
