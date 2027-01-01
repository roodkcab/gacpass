#include "DevicePage.h"
#include "Messages.h"
#include "Utf8.h"
#ifdef _WIN32
#include "Bridge/BrowserWindows.h"
#include <iostream>
#endif
#include <algorithm>
#include <ctime>
#ifdef __linux__
#include <gio/gio.h>

namespace
{
	bool DesktopReducesMotion()
	{
		if (g_getenv("KDE_FULL_SESSION"))
		{
			auto file = g_key_file_new();
			auto path = g_build_filename(g_get_user_config_dir(), "kdeglobals", nullptr);
			bool off = g_key_file_load_from_file(file, path, G_KEY_FILE_NONE, nullptr)
				&& g_key_file_has_key(file, "KDE", "AnimationDurationFactor", nullptr)
				&& g_key_file_get_double(file, "KDE", "AnimationDurationFactor", nullptr) == 0;
			g_free(path);
			g_key_file_free(file);
			return off;
		}
		auto source = g_settings_schema_source_get_default();
		auto schema = source ? g_settings_schema_source_lookup(source, "org.gnome.desktop.interface", true) : nullptr;
		if (!schema) return false;
		auto settings = g_settings_new_full(schema, nullptr, nullptr);
		bool off = !g_settings_get_boolean(settings, "enable-animations");
		g_object_unref(settings);
		g_settings_schema_unref(schema);
		return off;
	}
}
#endif

using namespace vl;
using namespace i18n;
using namespace vl::collections;
using namespace view;

DevicePage::DevicePage(Ui& ui, Toast& toast, Menu& menu, Ptr<gacpass::ICodeBookViewModel> model)
	: ui(ui), toast(toast), menu(menu), viewModel(model), address(ui, Font::Mono, 15)
{
	address.changed = [this] { attempted = false; };
	address.enter = [this] { BeginDevice(false); };
}

void DevicePage::Load()
{
	sync = viewModel->CreateSyncViewModel();
#ifdef _WIN32
	BrowserAction(nullptr);
#else
	// A previous Chromium-family pairing has already gone through registration.
	connected = std::ranges::any_of(sync->GetBrowserStatus().browsers, [](const auto& item)
	{
		return item.second.name != "Safari";
	});
#endif
	sync->Changed.Add([this] { ui.Invalidate(); });
}

void DevicePage::Clear()
{
	sync = nullptr;
	installCommand = L"";
	shown = connected = registrationError = attempted = false;
	page = Page::List;
	address.SetText(L"");
	addresses.clear();
	removing.clear();
	copied.clear();
	fresh.clear();
	code = L"";
}

void DevicePage::Show(bool value)
{
	if (shown == value) return;
	if (!value) Cancel();
#ifdef __linux__
	else reduced = DesktopReducesMotion();
#else
	else reduced = ReduceMotion();
#endif
	shown = value;
	page = Page::List;
	removing.clear();
	fresh.clear();
	ui.ReleaseFocus();
	ui.Invalidate();
}

vint DevicePage::GetCount()
{
	return sync ? sync->GetDevices()->GetCount() + 1 : 1;
}

void DevicePage::Cancel()
{
	auto& status = sync->GetBrowserStatus();
	if (page >= Page::Wait && page <= Page::Confirmed)
	{
		bool active = sync->GetPairing();
		sync->CancelPairing();
		if (active && shown) toast.Show([] { return T(Id::PairCancel); }, 2000, false);
	}
	if (status.pairing)
	{
		sync->CancelBrowser();
		toast.Show([] { return T(Id::BrowserCancel); }, 1600, false);
	}
	address.SetText(L"");
	addresses.clear();
	attempted = false;
	code = L"";
}

void DevicePage::Go(Page next, const std::string& focus)
{
	removing.clear();
	copied.clear();
	if (page == Page::List || next == Page::List || next >= Page::Pick) ++transition;
	page = next;
	ui.Focus(focus);
	ui.Invalidate();
}

void DevicePage::Back()
{
	Cancel();
	Go(Page::List, page >= Page::Pick ? "browser.add" : "device.add");
}

// Between polls and layout, so keyboard focus and hit regions change together.
void DevicePage::Update(double now)
{
	if (page >= Page::Wait && page <= Page::Confirmed && attempted)
	{
		auto digits = sync->GetPairingCode();
		if (sync->HasPaired())
		{
			fresh = sync->PairedId();
			Go(Page::Done, "pair.done");
		}
		else if (digits != L"")
		{
			auto next = sync->GetCanConfirm() ? Page::Compare : Page::Confirmed;
			if (next != page || digits != code)
			{
				code = digits;
				Go(next, next == Page::Compare ? "pair.no" : "pair.cancel");
			}
		}
		else if (page == Page::Compare || page == Page::Confirmed)
		{
			code = L"";
			Go(waiting ? Page::Wait : Page::Address, waiting ? "pair.cancel" : "pair.address");
		}
	}
	if (page == Page::Paired && now >= returnAt) Back();
	if (page != Page::Pair) return;
	auto& status = sync->GetBrowserStatus();
	if (status.message == Id::BrowserPaired)
	{
		fresh = status.pairedId;
		returnAt = now + 1100;
		Go(Page::Paired, "pair.back");
	}
	else if (!status.pairing && attempted)
	{
		code = L"";
		attempted = false;
		ui.Focus("browser.retry");
	}
	else if (code != FromUtf8(status.code))
	{
		code = FromUtf8(status.code);
		ui.Focus("browser.no");
	}
}

double DevicePage::GetLeft(const Rect& area)
{
	return area.x + area.w * ui.Animate("devices", shown ? 0 : 1.02, reduced ? 0 : motion::DevicePanel);
}

void DevicePage::Build(const Rect& area)
{
	double left = GetLeft(area);
	if (left >= area.Right() || !sync) return;
	auto& p = *ui.palette;
	ui.PushClip(area);
	Rect panel{ left, area.y, area.w, area.h };
	ui.Box(panel, 0, p.panel);
	bool list = page == Page::List, browser = page >= Page::Pick;
	double padding = ui.window.w < breakpoint::Compact ? 16 : 28;
	double width = (list ? std::min(panel.w, 980.) : panel.w) - padding * 2;
	double duration = list ? motion::PairBack : motion::PairEnter;
	double progress = reduced || (!list && page >= Page::Register) ? 1 : Ui::Curve(std::min(1., ui.Elapsed("device.slide", transition, duration) / duration), Ease::Out);
	double alpha = ui.canvas.alpha;
	ui.canvas.alpha *= progress;
	double x = panel.Center().x - width / 2 + (list ? -20 : 28) * (1 - progress);
	double y = ui.BeginScroll(list ? "devices" : browser ? "browser.setup" : "device.setup", panel) + 26;
	if (!list)
	{
		ui.OnEscape([this] { Back(); });
		ui.IconButton("pair.back", x - 12, y, Icon::Back, p.panel, [this] { Back(); });
	}
	double indent = list ? 0 : 38;
	auto title = T(list ? Id::Devices : browser ? Id::AddBrowser : Id::AddDevice);
	double h = ui.TextBlock(title, x + indent, y, width - indent, 44, { Font::SemiBold, 22, p.ink, -0.02 });
	y += h;
	if (list)
	{
		y += 22;
		bool two = area.w + 10 >= 760;
		double column = two ? (width - 28) / 2 : width;
		double bottom = List(x, y, column, false);
		y = std::max(bottom, List(two ? x + column + 28 : x, two ? y : bottom + 36, column, true));
	}
	else
	{
		Rect body{ x, y, width, panel.h - 26 - h - 32 };
		y = browser && page != Page::Pick ? BrowserSetup(body) : Pairing(body);
	}
	ui.canvas.alpha = alpha;
	ui.EndScroll(y + 32);
	ui.PopClip();
}

double DevicePage::Height(const WString& text, const TextStyle& style, double width, double line)
{
	return line * ui.canvas.Wrap(text, style, width, Current() != Language::Chinese).size();
}

double DevicePage::Warning(double x, double y, double width, const WString& text, bool port)
{
	if (text == L"") return y;
	auto& p = *ui.palette;
	TextStyle style{ Font::Regular, 14, p.warn };
	double button = port ? ui.canvas.Measure(T(Id::FixPort), { Font::Medium, 14 }) + 24 : 0;
	bool wrap = port && width - button < 160;
	double available = width - 32 - (wrap ? 0 : button);
	double h = std::max(36., Height(text, style, available, 21));
	ui.Box({ x, y, width, h + (wrap ? 52 : 16) }, 12, p.warn.Alpha(.12));
	ui.TextBlock(text, x + 16, y + 8 + (h == 36 ? 7 : 0), available, 21, style);
	if (port)
	{
		Rect rect{ x + width - 8 - button, y + 8 + (wrap ? h : (h - 36) / 2), button, 36 };
		ui.Hit("port.fix", rect, changePort);
		if (ui.IsHovered("port.fix")) ui.Box(rect, 9, p.warn.Alpha(.14));
		ui.TextCenter(T(Id::FixPort), rect.Center().x, rect.y, 36, { Font::Medium, 14, p.warn });
		ui.FocusRing("port.fix", rect, 9);
	}
	return y + h + (wrap ? 62 : 26);
}
#ifdef _WIN32
void DevicePage::BrowserAction(void (*action)())
{
	try
	{
		if (action) action();
		connected = browser::Registered();
		registrationError = false;
	}
	catch (const std::exception& error)
	{
		std::cerr << "Browser registration: " << error.what() << "\n";
		registrationError = true;
	}
	ui.Invalidate();
}
#endif

double DevicePage::List(double x, double y, double width, bool browser)
{
	auto& p = *ui.palette;
	auto& status = sync->GetBrowserStatus();
	bool enabled = sync->GetEnabled();
	struct Row
	{
		std::string key;
		WString title, note;
		Ptr<gacpass::ISyncDevice> device;
		bool online = false;
		double height = 68, extra = 0;
	};
	// Measure variable-height rows before drawing the shared card.
	std::vector<Row> rows;
	WString subtitle;
	if (browser)
	{
		auto now = static_cast<int64_t>(std::time(nullptr)) * 1000;
		for (auto& [id, info] : status.browsers)
		{
			auto date = info.paired ? CalendarDate(info.paired, now) : WString();
			rows.push_back({ id, info.name.empty() ? T(Id::Browser) : FromUtf8(info.name),
				date == L"" ? T(Id::PairedBrowser) : T(Id::PairedOn, date), nullptr });
		}
#ifdef __APPLE__
		auto shortcut = L"⌘Y";
#else
		auto shortcut = L"Ctrl+Y";
#endif
		subtitle = !status.listening ? T(Id::Paused) : rows.empty() ? T(Id::FillWeb) : T(Id::FillKey, shortcut);
#ifdef _WIN32
		if (connected)
		{
			double right = x + width;
			ui.IconButton("browser.options", right - 44, y, Icon::More, p.panel, [this, right, y]
			{
				menu.Open({ right - 216, y + 46 }, "browser.options", {
					{ MenuItem::Kind::Action, T(Id::OpenFolder), [this] { BrowserAction(browser::OpenFolder); } },
					{ MenuItem::Kind::Action, T(Id::Unregister), [this]
					{
						BrowserAction(browser::DisconnectBrowsers);
						if (!registrationError) toast.Show([] { return T(Id::DisconnectedBrowsers); }, 1600, false);
					} }
				});
			});
		}
#endif
	}
	else
	{
		rows.push_back({ "", T(Id::ThisComputer), T(Id::InUse), nullptr });
		vint online = 0;
		for (auto device : GetLazyList<Ptr<gacpass::ISyncDevice>>(sync->GetDevices()))
		{
			bool live = enabled && device->IsConnected();
			if (live) ++online;
			rows.push_back({ device->GetDeviceId(), device->GetName(), enabled ? device->StatusText() : T(Id::SyncOff), device, live });
		}
		subtitle = !enabled ? T(Id::Off) : sync->PortFailed() ? T(Id::Paused) : rows.size() == 1 ? T(Id::NoDevices)
			: online ? T(Id::SyncOnline, itow(online)) : T(Id::WhenUnlocked);
		Rect toggle{ x + width - 50, y, 46, 44 };
		ui.Hit("sync", toggle, [this] { removing.clear(); sync->SetEnabled(!sync->GetEnabled()); });
		double on = ui.Animate("sync", enabled, reduced ? 0 : motion::Switch);
		Rect track{ toggle.x, y + 8, 46, 28 };
		ui.Box(track, 14, Mix(p.line, p.accent, on));
		ui.canvas.Fill(Path::Circle(track.x + 14 + 18 * on, track.Center().y, 11), Mix(p.ink, p.inverse, on));
		ui.FocusRing("sync", track, 14);
	}

	TextStyle note{ Font::Regular, 13, p.sub };
	double space = width - (browser ? 8 : 62);
#ifdef _WIN32
	if (browser && connected) space -= 54;
#endif
	y += ui.TextBlock(T(browser ? Id::BrowserFill : Id::Sync), x + 4, y, space, 22, { Font::SemiBold, 16, p.ink, -.02 }) + 2;
	y += ui.TextBlock(subtitle, x + 4, y, space, 20, note) + 12;
	if (browser)
	{
		if (registrationError) y = Warning(x, y, width, T(Id::RegistrationError));
		if (status.message && (!status.listening || status.message == Id::BrowserRemoveFailed))
			y = Warning(x, y, width, T(*status.message));
	}
	else
	{
		y = Warning(x, y, width, sync->IssueText(), sync->PortFailed());
		if (sync->ActionError() != L"") y = Warning(x, y, width, ErrorText(sync->ActionError()));
	}

	auto explanation = T(browser ? Id::RemoveBrowser : Id::RemoveDevice);
	double remove = ui.canvas.Measure(T(Id::Remove), { Font::Medium, 14 }) + 24;
	double yes = ui.canvas.Measure(T(Id::Remove), { Font::SemiBold, 14 }) + 32;
	double no = ui.canvas.Measure(T(Id::Cancel), { Font::Medium, 14 }) + 24;
	double inset = width < 320 ? 16 : 66, available = width - inset - 12;
	bool wrap = available < yes + no + 176;
	double messageWidth = available - (wrap ? 0 : yes + no + 16);
	double height = 62;
	for (auto& row : rows)
	{
		double labels = width - 80 - (row.key.empty() || width < 320 ? 0 : remove);
		row.height = std::max(68., 20 + Height(row.title, { Font::Medium, 15 }, labels, 23) + Height(row.note, note, labels, 20));
		if (!row.key.empty() && width < 320 && row.key != removing) row.height += 36;
		if (!removing.empty() && row.key == removing)
		{
			double text = Height(explanation, note, messageWidth, 20);
			row.extra = (wrap ? text + 44 : std::max(36., text)) + 12;
		}
		height += row.height + row.extra + 1;
	}
	double alpha = ui.canvas.alpha;
	ui.canvas.alpha *= ui.Animate("device.dim." + std::to_string(browser), browser || enabled || rows.size() == 1 ? 1 : .62, reduced ? 0 : motion::Switch);
	ui.Box({ x, y, width, height }, radius::Card, p.card, p.line);
	y++;
	for (auto& row : rows)
	{
		Rect rect{ x + 1, y, width - 2, row.height };
		std::string id = (browser ? "browser." : "device.") + row.key;
		bool small = !row.key.empty() && width < 320 && !row.extra;
		double cy = rect.Center().y - (small ? 18 : 0);
		if (!reduced && !fresh.empty() && row.key == fresh)
		{
			double age = ui.Elapsed("device.new", transition, motion::PairFresh + 300);
			ui.Box(rect, 12, p.accent.Alpha(.22 * std::clamp((motion::PairFresh + 300 - age) / motion::PairFresh, 0., 1.)));
		}
		ui.Box({ x + 17, cy - 18, 36, 36 }, 10, p.hover);
		DrawIcon(ui.canvas, browser ? Icon::Browser : Icon::Computer, x + 25, cy - 10, p.ink, p.hover);
		if (row.online)
		{
			ui.canvas.Fill(Path::Circle(x + 51, cy + 16, 7), p.card);
			ui.canvas.Fill(Path::Circle(x + 51, cy + 16, 5), p.accent);
		}
		double labels = width - 80 - (row.key.empty() || width < 320 ? 0 : remove);
		double top = y + (row.height == 68 ? 12.5 : 10);
		TextStyle title{ Font::Medium, 15, p.ink };
		top += ui.TextBlock(row.title, x + 67, top, labels, 23, title);
		ui.TextBlock(row.note, x + 67, top, labels, 20, note);
		y += row.height;
		if (!row.key.empty() && !row.extra)
		{
			Rect button{ x + width - remove - 12, small ? y - 40 : cy - 18, remove, 36 };
			ui.Hit(id, button, [this, key = row.key]
			{
				removing = key;
				ui.Focus("remove.cancel");
			});
			double opacity = ui.Animate(id, ui.IsMouseIn(rect) || ui.IsFocused(id), reduced ? 0 : motion::Hover);
			if (ui.IsHovered(id)) ui.Box(button, 9, p.hover);
			ui.TextCenter(T(Id::Remove), button.Center().x, button.y, 36, { Font::Medium, 14, p.ink.Alpha(opacity) });
			ui.FocusRing(id, button, 9);
		}
		if (row.extra)
		{
			double oldAlpha = ui.canvas.alpha;
			if (!reduced) ui.canvas.alpha *= std::min(1., ui.Elapsed("remove.show", 0, motion::PairExpand) / motion::PairExpand);
			ui.TextBlock(explanation, x + inset, y, messageWidth, 20, note);
			double actions = y + row.extra - 48;
			Rect confirm{ x + width - 12 - yes, actions, yes, 36 }, cancel{ confirm.x - 8 - no, actions, no, 36 };
			auto dismiss = [this, id] { removing.clear(); ui.Focus(id); };
			ui.OnEscape(dismiss);
			ui.Hit("remove.cancel", cancel, dismiss);
			if (ui.IsHovered("remove.cancel")) ui.Box(cancel, 9, p.hover);
			ui.TextCenter(T(Id::Cancel), cancel.Center().x, actions, 36, { Font::Medium, 14, p.ink });
			ui.FocusRing("remove.cancel", cancel, 9);
			ui.Hit("remove.confirm", confirm, [this, row]
			{
				if (removing != row.key) return;
				removing.clear();
				if (row.device)
				{
					sync->SetSelectedDevice(row.device);
					sync->RemoveDevice();
					sync->SetSelectedDevice(nullptr);
					if (sync->ActionError() != L"") return;
				}
				else
				{
					sync->RemoveBrowser(row.key);
					if (sync->GetBrowserStatus().browsers.contains(row.key)) return;
				}
				toast.Show([name = row.title] { return T(Id::RemovedPeer, name); }, 1600, false);
				ui.Focus(row.device ? "device.add" : "browser.add");
			});
			ui.Box(confirm, 9, p.warn);
			ui.TextCenter(T(Id::Remove), confirm.Center().x, actions, 36, { Font::SemiBold, 14, p.inverse });
			ui.FocusRing("remove.confirm", confirm, 9);
			ui.canvas.alpha = oldAlpha;
			y += row.extra;
		}
		ui.Box({ x + 1, y, width - 2, 1 }, 0, p.line);
		++y;
	}

	Rect add{ x + 1, y, width - 2, 60 };
	auto id = browser ? "browser.add" : "device.add";
	ui.Hit(id, add, [this, browser]
	{
		fresh.clear();
		if (!browser) Go(Page::Choose, "pair.wait");
#ifdef __APPLE__
		else Go(Page::Pick, "browser.safari");
#else
		else BrowserStep(connected ? Page::Load : Page::Register);
#endif
	});
	ui.Box(add, 13, p.hover.Alpha(ui.Animate(id, ui.IsHovered(id), reduced ? 0 : motion::Hover)));
	DrawIcon(ui.canvas, Icon::Plus, x + 25, y + 20, p.accent, p.card);
	auto label = T(browser ? Id::AddBrowser : Id::AddDevice);
	TextStyle action{ Font::Medium, 15, p.accent };
	double required = ui.canvas.Measure(label, action);
	if (required > width - 76) action.size *= (width - 76) / required;
	ui.Text(label, x + 67, y, 60, action);
	ui.FocusRing(id, add.Inset(4), 9);
	ui.canvas.alpha = alpha;
	return y + 61;
}
