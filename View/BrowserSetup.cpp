#include "DevicePage.h"
#include "Utf8.h"
#include <algorithm>
#ifdef _WIN32
#include "Bridge/BrowserWindows.h"
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#include <limits.h>
#endif

using namespace vl;
using namespace i18n;
using namespace view;

#ifndef _WIN32
namespace
{
	WString InstallCommand()
	{
#ifdef __APPLE__
		char path[PATH_MAX];
		uint32_t size = sizeof(path);
		auto script = std::filesystem::path(_NSGetExecutablePath(path, &size) ? "/Applications/GacPass.app/Contents/MacOS/GacPass" : path)
			.parent_path() / "../Resources/install-native-host.sh";
#else
		std::error_code error;
		auto script = std::filesystem::read_symlink("/proc/self/exe", error).parent_path() / "../share/gacpass/install-native-host.sh";
		if (error || !std::filesystem::exists(script, error)) return L"~/.local/share/gacpass/install-native-host.sh";
#endif
		std::string command = "'";
		for (char c : script.lexically_normal().string())
		{
			if (c == '\'') command += "'\\''";
			else command += c;
		}
		return FromUtf8(command + "'");
	}
}
#endif

void DevicePage::BrowserStep(Page next)
{
	if (sync->GetBrowserStatus().pairing) sync->CancelBrowser();
	code = L"";
#ifndef _WIN32
	if (next == Page::Register) installCommand = InstallCommand();
#endif
	attempted = next == Page::Pair;
	if (attempted) sync->PairBrowser();
	Go(next, next == Page::Register ? "browser.connect" : next == Page::Load ? "browser.loaded" : "browser.wait");
}

double DevicePage::BrowserSetup(Rect area)
{
	auto& p = *ui.palette;
	auto& status = sync->GetBrowserStatus();
	double w = std::min(560., area.w), left = area.Center().x - w / 2;
	double x = left + 50, width = w - 50, y = area.y + 28;
	TextStyle sub{ Font::Regular, 14, p.sub }, mono{ Font::Mono, 13, p.ink };
#ifdef _WIN32
	Id start = Id::ConnectBrowsers, registered = Id::BrowsersConnected;
#else
	Id start = Id::RunInstall, registered = Id::Installed;
#endif
	if (registrationError) y = Warning(left, y, w, T(Id::RegistrationError));
	if (!status.listening && status.message) y = Warning(left, y, w, T(*status.message));
	int n = 0;
	for (auto step : { Page::Register, Page::Load, Page::Pair })
	{
		if (safari && step == Page::Register) continue;
		bool ok = page > step, current = page == step;
		auto title = step == Page::Register ? (ok ? registered : start)
			: step == Page::Load ? (safari ? (ok ? Id::ExtensionEnabled : Id::EnableExtension) : (ok ? Id::Loaded : Id::LoadExtension))
			: ok ? Id::PairDone : Id::Pair;
		double top = y;
		Point center{ left + 16, y + 16 };
		auto key = "browser.step." + std::to_string(++n);
		auto ink = current ? p.ink : p.sub;
		double checked = ui.Animate(key, ok, reduced ? 0 : motion::Fade);
		ui.canvas.Fill(Path::Circle(center.x, center.y, 16), p.accent.Alpha(checked));
		ui.canvas.Stroke(Path::Circle(center.x, center.y, 15.25), Mix(current ? p.ink : p.line, p.accent, checked), 1.5);
		if (ok) DrawCheck(ui.canvas, { { left + 11, y + 16 }, { left + 15, y + 20 }, { left + 21, y + 13 } }, checked, p.inverse, 1.6);
		else ui.TextCenter(itow(n), center.x, y, 32, { Font::SemiBold, 14, ink });
		y += 8 + ui.TextBlock(T(title), x, y + 4, width, 24, { Font::SemiBold, 16, ink });
		if (ok && page != Page::Paired)
		{
			Rect row{ left, top, w, y - top };
			ui.Hit(key, row, [this, step] { BrowserStep(step); });
			ui.FocusRing(key, row, 8);
		}
		if (current)
		{
			double alpha = ui.canvas.alpha;
			if (!reduced) ui.canvas.alpha *= std::min(1., ui.Elapsed("browser.expand", transition, motion::Fade) / motion::Fade);
			y += 2;
			if (step == Page::Register)
			{
#ifdef _WIN32
				y += ui.TextBlock(T(Id::ConnectHint), x, y, width, 22.4, sub) + 16;
				ui.Button("browser.connect", x, y, T(connected ? Id::Done : Id::Connect), true, [this]
				{
					if (!connected || registrationError) BrowserAction(browser::ConnectBrowsers);
					if (connected && !registrationError) BrowserStep(Page::Load);
				});
#else
				y += ui.TextBlock(T(Id::RunHint), x, y, width, 22.4, sub) + 14;
				auto command = installCommand;
				double h = std::max(48., Height(command, mono, width - 64, 20) + 20);
				ui.Box({ x, y, width, h }, 12, p.card, p.line);
				ui.TextBlock(command, x + 12, y + 10, width - 64, 20, mono);
				Copy("browser.command", x + width - 48, y + (h - 44) / 2, command);
				y += h + 16;
				ui.Button("browser.connect", x, y, T(Id::Ready), true, [this] { connected = true; BrowserStep(Page::Load); });
#endif
				y += 44;
			}
			else if (step == Page::Load)
			{
				y += ui.TextBlock(T(safari ? Id::SafariHint : Id::InstallExtension), x, y, width, 22.4, sub) + 14;
				double button = x;
				if (!safari)
				{
#ifdef __linux__
					const wchar_t* names[]{ L"Chrome", L"Chromium" };
					const wchar_t* urls[]{ L"chrome://extensions", L"chrome://extensions" };
#else
					const wchar_t* names[]{ L"Edge", L"Chrome" };
					const wchar_t* urls[]{ L"edge://extensions", L"chrome://extensions" };
#endif
					double label = std::max(68., ui.canvas.Measure(names[1], sub) + 12);
					bool wrap = width < label + 68 + ui.canvas.Measure(urls[1], mono);
					double h = wrap ? 68 : 48;
					ui.Box({ x, y, width, h * 2 + 2 }, 12, p.card, p.line);
					++y;
					for (int i : { 0, 1 })
					{
						if (i) ui.Box({ x + 1, y, width - 2, 1 }, 0, p.line);
						ui.Text(names[i], x + 14, y, wrap ? 32 : h, sub);
						auto urlStyle = mono;
						double required = ui.canvas.Measure(urls[i], mono);
						if (wrap && required > width - 64) urlStyle.size *= (width - 64) / required;
						ui.Text(urls[i], x + 14 + (wrap ? 0 : label), y + (wrap ? 28 : 0), wrap ? 32 : h, urlStyle);
						Copy("browser.url." + std::to_string(i), x + width - 48, y + (h - 44) / 2, urls[i]);
						y += h;
					}
					y += 17;
#ifdef _WIN32
					double folder = ui.Button("browser.folder", x, y, T(Id::OpenFolder), false, [this] { BrowserAction(browser::OpenFolder); });
					if (folder + ui.canvas.Measure(T(Id::LoadedAction), { Font::SemiBold, 14 }) + 48 > width) y += 52;
					else button += folder + 8;
#endif
				}
				ui.Button("browser.loaded", button, y, T(safari ? Id::Ready : Id::LoadedAction), true, [this] { BrowserStep(Page::Pair); });
				y += 44;
			}
			else if (!status.pairing)
			{
				if (status.listening && status.message) y = Warning(x, y, width, T(*status.message));
				ui.Button("browser.retry", x, y, T(Id::RetryPair), true, [this] { BrowserStep(Page::Pair); });
				y += 44;
			}
			else if (code == L"")
			{
#ifdef __APPLE__
				auto shortcut = L"⌘Y";
#else
				auto shortcut = L"Ctrl+Y";
#endif
				y += ui.TextBlock(T(Id::PairHelp, shortcut), x, y, width, 22.4, sub) + 18;
				y = Waiting(x, y, width, T(Id::BrowserWaiting), false);
				Rect wait{ x, top + 32, width, y - top - 32 };
				ui.Hit("browser.wait", wait, {}).focusable = true;
				ui.FocusRing("browser.wait", wait, 8);
			}
			else
			{
				y += ui.TextBlock(T(status.confirmedByBrowser ? Id::BrowserConfirmed : Id::BrowserCompare), x, y, width, 22.4, sub) + 14;
				ui.Box({ x, y, width, 86 }, 14, p.card, p.line);
				ui.TextCenter(code.Sub(0, 3) + L" " + code.Sub(3, 3), x + width / 2, y, 86, { Font::MonoMedium, 40, p.ink, -.01 });
				y = Confirm(x, y + 102, width, true);
			}
			ui.canvas.alpha = alpha;
		}
		if (step != Page::Pair)
		{
			y += current ? 30 : 22;
			ui.Box({ left + 15, top + 38, 2, y - top - 44 }, 1, Mix(p.line, p.accent, checked));
		}
	}
	return y;
}
