#include "DevicePage.h"
#ifdef _WIN32
#include "Bridge/BrowserWindows.h"
#include <iostream>
#endif
#include "Messages.h"
#include "Utf8.h"
#include <algorithm>
#include <string>

using namespace vl;
using namespace i18n;
using namespace vl::collections;
using namespace view;

DevicePage::DevicePage(Ui& _ui, Ptr<gacpass::ICodeBookViewModel> _viewModel)
	: ui(_ui)
	, viewModel(_viewModel)
	, address(_ui, Font::Mono, 15)
{
	address.changed = [this] { sync->SetPeerAddress(address.GetText()); };
	address.enter = [this] { sync->PairWithPeer(); };
}

void DevicePage::Load()
{
	sync = viewModel->CreateSyncViewModel();
#ifdef _WIN32
	BrowserAction(nullptr);
#endif
	sync->Changed.Add([this] { ui.Invalidate(); });
}

void DevicePage::Clear()
{
	sync = nullptr;
#ifdef _WIN32
	connected = false;
	registrationError = false;
#endif
	removingBrowser.clear();
	removing = nullptr;
	shown = false;
	dismissed = false;
	address.SetText(L"");
}

void DevicePage::Show(bool value)
{
	if (shown == value) return;
	shown = value;
	removingBrowser.clear();
	removing = nullptr;
	ui.ReleaseFocus();
	ui.Invalidate();
}

vint DevicePage::GetCount()
{
	return sync ? sync->GetDevices()->GetCount() + 1 : 1;
}

double DevicePage::GetLeft(const Rect& area)
{
	return area.x + area.w * ui.Animate("devices", shown ? 0 : 1.02, motion::DevicePanel);
}

void DevicePage::Build(const Rect& area)
{
	double left = GetLeft(area);
	if (left >= area.Right() || !sync) return;
	ui.PushClip(area);
	Rect page{ left, area.y, area.w, area.h };
	ui.Box(page, 0, ui.palette->panel);
	double padding = ui.window.w < breakpoint::Compact ? 16 : 28;
	double x = page.x + padding, width = page.w - padding * 2;
	double y = ui.BeginScroll("devices", page) + 24;
	double bottom;
	double spare = width - 260 - 380 - 48;
	if (spare >= 0)
	{
		double first = std::min(380.0, 260 + spare / 3);
		bottom = std::max(BuildDevices(x, y, first), BuildPairing(x + first + 48, y, width - first - 48));
	}
	else
	{
		bottom = BuildDevices(x, y, std::min(380.0, width));
		bottom = BuildPairing(x, bottom + 28, width);
	}
	ui.EndScroll(bottom + 24);
	ui.PopClip();
}

double DevicePage::BuildDevices(double x, double y, double width)
{
	auto& p = *ui.palette;
	bool enabled = sync->GetEnabled();
	TextStyle heading{ Font::SemiBold, 22, p.ink, -0.02 };
	ui.Text(T(Id::Devices), x, y, 44, heading);

	// 同步开关
	TextStyle body{ Font::Regular, 14, p.ink }, note{ Font::Regular, 14, p.sub };
	double label = ui.canvas.Measure(T(Id::Sync), body);
	if (ui.canvas.Measure(T(Id::Devices), heading) + 8 + label + 56 > width) y += 44;
	Rect toggle{ x + width - 46 - 10 - label, y, label + 10 + 46, 44 };
	ui.Hit("sync", toggle, [this] { sync->SetEnabled(!sync->GetEnabled()); });
	ui.Text(T(Id::Sync), toggle.x, y, 44, body);
	double on = ui.Animate("sync", enabled, motion::Switch);
	Rect track{ toggle.Right() - 46, y + 8, 46, 28 };
	ui.Box(track, 14, Mix(p.line, p.accent, on));
	ui.canvas.Fill(Path::Circle(track.x + 14 + 18 * on, track.Center().y, 11), Mix(p.ink, p.inverse, on));
	ui.FocusRing("sync", track, 14);
	y += 44 + 14;

	struct Row
	{
		WString name, note;
		bool online;
		Ptr<gacpass::ISyncDevice> device;
		double height = 65;
	};
	std::vector<Row> rows{ { T(Id::ThisComputer), T(Id::InUse), true, nullptr } };
	for (auto device : GetLazyList<Ptr<gacpass::ISyncDevice>>(sync->GetDevices()))
	{
		rows.push_back({ device->GetName(), enabled ? device->StatusText() : T(Id::SyncOff), enabled && device->IsConnected(), device });
	}
	TextStyle statusStyle{ Font::Regular, 13, p.sub };
	double cardHeight = 1;
	for (auto& row : rows)
	{
		if (row.device && (Current() != Language::Chinese || removing == row.device || row.device->HasClockWarning()))
		{
			double buttons = 82 + ui.canvas.Measure(T(Id::ConfirmRemove), { Font::SemiBold, 14 })
				+ ui.canvas.Measure(T(Id::Cancel), { Font::Medium, 14 });
			if (std::max(ui.canvas.Measure(row.note, statusStyle), ui.canvas.Measure(row.name, { Font::Medium, 15 })) + buttons > width - 61)
				row.height += 48 + (ui.canvas.Wrap(row.note, statusStyle, width - 61, Current() != Language::Chinese).size() - 1) * 19.5;
		}
		cardHeight += row.height;
	}
	ui.Box({ x, y, width, cardHeight }, radius::Card, p.card, p.line);
	y += 1;
	for (size_t i = 0; i < rows.size(); i++)
	{
		auto& row = rows[i];
		if (i > 0) ui.Box({ x + 1, y - 1, width - 2, 1 }, 0, p.line);
		auto id = "device" + std::to_string(i);
		Rect rect{ x + 1, y, width - 2, row.height - 1 };
		double actions = row.height > 65 ? rect.Bottom() - 50 : y + 10;
		double right = rect.Right() - 17;
		if (row.device)
		{
			bool confirming = removing == row.device;
			ui.Hit(id, rect, {}).focusable = false;
			auto remove = id + ".remove", cancel = id + ".cancel";
			if (confirming)
			{
				right -= ui.Button(remove, right + 7, actions, T(Id::ConfirmRemove), true, [this]
				{
					sync->SetSelectedDevice(removing);
					sync->RemoveDevice();
					removing = nullptr;
				}, true) + 8 - 7;
				right -= ui.Button(cancel, right, actions, T(Id::Cancel), false, [this] { removing = nullptr; }, true) + 8;
			}
			else if (ui.IsMouseIn(rect) || ui.IsFocused(remove) || ui.IsTabbing())
			{
				right -= ui.Button(remove, right + 7, actions, T(Id::Remove), false, [this, device = row.device] { removing = device; }, true) + 8 - 7;
			}
		}
		Point dot{ x + 1 + 18 + 5, y + 32 };
		if (row.online) ui.canvas.Fill(Path::Circle(dot.x, dot.y, 5), p.accent);
		else ui.canvas.Stroke(Path::Circle(dot.x, dot.y, 4), p.sub, 2);
		double text = dot.x + 5 + 14;
		if (row.height > 65) right = rect.Right() - 17;
		ui.Text(row.name, text, y + 11, 22.5, { Font::Medium, 15, p.ink }, right - text);
		if (row.height > 65) ui.TextBlock(row.note, text, y + 33.5, right - text, 19.5, statusStyle);
		else ui.Text(row.note, text, y + 33.5, 19.5, statusStyle, right - text);
		y += row.height;
	}
	y += 14;

	// 无法监听、时钟不对等问题
	auto status = sync->IssueText();
	if (status != L"")
	{
		y += ui.TextBlock(status, x, y, width, 21, { Font::Regular, 14, p.warn }) + 14;
	}
	y += ui.TextBlock(T(Id::SyncHint), x, y, width, 21, note);
	auto addresses = sync->GetAddresses();
	if (addresses != L"")
	{
		y += 14;
		ui.Text(T(Id::LocalAddress), x, y, 21, note);
		y += 21;
		y += ui.TextBlock(addresses, x, y, width, 21, { Font::Mono, 13, p.ink });
	}
	return BuildBrowsers(x, y + 22, width);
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

double DevicePage::BuildBrowsers(double x, double y, double width)
{
	auto& p = *ui.palette;
	auto& status = sync->GetBrowserStatus();
	ui.Text(T(Id::Browser), x, y, 44, { Font::SemiBold, 20, p.ink });
	if (status.pairing)
	{
		ui.Button("browser.cancel", x + width, y, T(Id::Cancel), false, [this] { sync->CancelBrowser(); }, true);
	}
	else if (status.listening)
	{
		ui.Button("browser.pair", x + width, y, T(Id::PairBrowser), true, [this]
		{
			removingBrowser.clear();
			sync->PairBrowser();
		}, true);
	}
	y += 52;
#ifdef _WIN32
	double connectWidth = ui.Button("browser.connect", x, y, T(connected ? Id::Unregister : Id::ConnectBrowsers), false, [this]
	{
		BrowserAction(connected ? browser::DisconnectBrowsers : browser::ConnectBrowsers);
	});
	if (connected)
	{
		if (width < 270 || connectWidth + 42 + ui.canvas.Measure(T(Id::OpenFolder), { Font::Medium, 14 }) > width) y += 52;
		ui.Button("browser.folder", x + width, y, T(Id::OpenFolder), false, [this] { BrowserAction(browser::OpenFolder); }, true);
	}
	y += 52;
	y += ui.TextBlock(T(Id::InstallExtension), x, y, width, 21, { Font::Regular, 14, p.sub }) + 8;
	if (registrationError)
		y += ui.TextBlock(T(Id::RegistrationError), x, y, width, 21, { Font::Regular, 14, p.warn }) + 8;
#endif
	if (status.message)
	{
		y += ui.TextBlock(T(*status.message), x, y, width, 21, { Font::Regular, 14, status.listening ? p.sub : p.warn }) + 8;
	}
	if (!status.code.empty())
	{
		ui.Text(FromUtf8(status.code), x, y, 44, { Font::MonoMedium, 26, p.ink });
		if (status.confirmedByBrowser)
		{
			ui.Button("browser.confirm", x + width, y, T(Id::Match), true, [this] { sync->ConfirmBrowser(); }, true);
		}
		y += 52;
	}
	for (auto& id : status.browsers)
	{
		auto key = "browser." + id;
		auto identifier = FromUtf8(id.substr(0, 12));
		double label = std::max(ui.canvas.Measure(T(Id::PairedBrowser), { Font::Medium, 15 }),
			ui.canvas.Measure(identifier, { Font::Mono, 13 }));
		bool wrap = removingBrowser == id
			? label + ui.canvas.Measure(T(Id::ConfirmRemove), { Font::SemiBold, 14 })
				+ ui.canvas.Measure(T(Id::Cancel), { Font::Medium, 14 }) + 108 > width
			: !status.pairing && label + ui.canvas.Measure(T(Id::Remove), { Font::Medium, 14 }) + 60 > width;
		double actions = wrap ? y + 54 : y + 8;
		ui.Box({ x, y, width, wrap ? 106.0 : 60.0 }, radius::Card, p.card, p.line);
		double right = x + width - 8;
		if (removingBrowser == id)
		{
			right -= ui.Button(key + ".yes", right, actions, T(Id::ConfirmRemove), true, [this, id]
			{
				sync->RemoveBrowser(id);
				removingBrowser.clear();
			}, true);
			right -= ui.Button(key + ".no", right, actions, T(Id::Cancel), false, [this] { removingBrowser.clear(); }, true);
		}
		else if (!status.pairing)
		{
			right -= ui.Button(key + ".remove", right, actions, T(Id::Remove), false, [this, id] { removingBrowser = id; }, true);
		}
		if (wrap) right = x + width - 8;
		ui.Text(T(Id::PairedBrowser), x + 14, y + 8, 23, { Font::Medium, 15, p.ink }, right - x - 18);
		ui.Text(identifier, x + 14, y + 31, 20, { Font::Mono, 13, p.sub }, right - x - 18);
		y += wrap ? 114 : 68;
	}
	return y;
}


double DevicePage::BuildPairing(double x, double y, double width)
{
	auto& p = *ui.palette;
	bool paired = sync->HasPaired();
	if (!paired) dismissed = false;
	bool joined = paired && !dismissed, comparing = sync->GetCanConfirm(), pairing = sync->GetPairing();
	bool confirmed = pairing && !comparing && sync->GetPairingCode() != L"";
	auto title = dismissed ? T(Id::PairHint) : sync->PairingText();
	double center = x + width / 2;
	y += 9;
	y += ui.TextBlock(title, x, y, width, 25.2, { Font::SemiBold, 18, p.ink, -0.02 }, true) + 9 + 20;

	// 每台设备是一个圆环，双方确认后靠拢相扣
	bool compact = ui.window.w < breakpoint::Compact, medium = ui.window.w < 900;
	double scale = compact ? 0.62 : medium ? 0.85 : 1;
	y += compact ? -40 : medium ? -16 : 0;
	double gap = joined ? 46 : comparing || confirmed ? 98 : ui.window.w < breakpoint::IconRail ? 104 : 124;
	gap = ui.Animate("pair.gap", gap, motion::PairJoin, Ease::Join) * scale;
	double found = ui.Animate("pair.peer", joined || comparing || confirmed, 400);
	Point middle{ center, y + 105 };
	ui.canvas.Stroke(Path::Circle(middle.x - gap, middle.y, 86 * scale), p.gradient1, 10 * scale);
	ui.canvas.Stroke(Path::Circle(middle.x + gap, middle.y, 86 * scale), Mix(p.line, p.gradient2, found), 10 * scale);
	if (joined)
	{
		double t = std::clamp((ui.Elapsed("pair.check", 0, motion::PairCheckDelay + motion::PairCheck) - motion::PairCheckDelay) / motion::PairCheck, 0.0, 1.0);
		auto at = [&](double px, double py) { return Point{ middle.x + (px - 24) * scale, middle.y + (py - 24) * scale }; };
		DrawCheck(ui.canvas, { at(12, 25), at(20.5, 33.5), at(36.5, 16) }, Ui::Curve(t, Ease::Out), p.ink, 4.5 * scale);
	}
	else
	{
		auto code = sync->GetPairingCode();
		code = code == L"" ? WString(L"··· ···") : code.Sub(0, 3) + L" " + code.Sub(3, 3);
		TextStyle name{ Font::Regular, 13 * scale, p.sub }, digits{ Font::MonoMedium, 28 * scale, p.ink, -0.02 };
		double top = middle.y - (19.5 + 39.2) / 2 * scale;
		ui.TextCenter(T(Id::ThisComputer), middle.x - gap, top, 19.5 * scale, name);
		ui.TextCenter(T(Id::Peer), middle.x + gap, top, 19.5 * scale, name);
		ui.TextCenter(code, middle.x - gap, top + 19.5 * scale, 39.2 * scale, digits);
		ui.TextCenter(code, middle.x + gap, top + 19.5 * scale, 39.2 * scale, digits);
	}
	y += 210 + (compact ? -40 : medium ? -16 : 0) + 20;

	auto centered = [&](double total) { return center - total / 2; };
	if (joined)
	{
		double button = ui.canvas.Measure(T(Id::PairAgain), { Font::Medium, 14 }) + 34;
		ui.Button("pair.again", centered(button), y, T(Id::PairAgain), false, [this]
		{
			dismissed = true;
			address.SetText(L"");
		});
		return y + 44;
	}
	if (comparing)
	{
		double no = ui.canvas.Measure(T(Id::Mismatch), { Font::Medium, 14 }) + 34, yes = ui.canvas.Measure(T(Id::Match), { Font::SemiBold, 14 }) + 40;
		double left = centered(no + 8 + yes);
		ui.Button("pair.no", left, y, T(Id::Mismatch), false, [this] { sync->CancelPairing(); });
		ui.Button("pair.yes", left + no + 8, y, T(Id::Match), true, [this] { sync->ConfirmPairing(); });
		return y + 44;
	}
	if (pairing)
	{
		double button = ui.canvas.Measure(T(Id::Cancel), { Font::Medium, 14 }) + 34;
		ui.Button("pair.cancel", centered(button), y, T(Id::Cancel), false, [this] { sync->CancelPairing(); });
		return y + 44;
	}

	double total = std::min(400.0, width), left = centered(total);
	ui.Text(T(Id::Address), left, y, 19.5, { Font::Regular, 13, p.sub });
	y += 25.5;
	double connect = ui.Button("pair.connect", left + total, y, T(Id::Connect), true, [this] { sync->PairWithPeer(); }, true, 46);
	InputStyle style;
	style.placeholder = T(Id::AddressExample);
	ui.Input("pair.address", address, { left, y, total - connect - 8, 46 }, style);
	y += 46 + 12;
	double wait = ui.canvas.Measure(T(Id::Wait), { Font::Medium, 14 }) + 34;
	ui.Button("pair.wait", centered(wait), y, T(Id::Wait), false, [this] { sync->WaitForPairing(); });
	return y + 44;
}
