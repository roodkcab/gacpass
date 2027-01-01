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
using namespace vl::collections;
using namespace view;

namespace
{
	constexpr std::wstring_view PairedPrefix = L"Paired with ";
}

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
	registrationError = L"";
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
	ui.Text(L"设备", x, y, 44, { Font::SemiBold, 22, p.ink, -0.02 });

	// 同步开关
	TextStyle body{ Font::Regular, 14, p.ink }, note{ Font::Regular, 14, p.sub };
	double label = ui.canvas.Measure(L"同步", body);
	Rect toggle{ x + width - 46 - 10 - label, y, label + 10 + 46, 44 };
	ui.Hit("sync", toggle, [this] { sync->SetEnabled(!sync->GetEnabled()); });
	ui.Text(L"同步", toggle.x, y, 44, body);
	double on = ui.Animate("sync", enabled, motion::Switch);
	Rect track{ toggle.Right() - 46, y + 8, 46, 28 };
	ui.Box(track, 14, Mix(p.line, p.accent, on));
	ui.canvas.Fill(Path::Circle(track.x + 14 + 18 * on, track.Center().y, 11), Mix(p.ink, p.inverse, on));
	ui.FocusRing("sync", track, 14);
	y += 44 + 14;

	struct Row { WString name, note; bool online; Ptr<gacpass::ISyncDevice> device; };
	std::vector<Row> rows{ { L"这台电脑", L"正在使用", true, nullptr } };
	for (auto device : GetLazyList<Ptr<gacpass::ISyncDevice>>(sync->GetDevices()))
	{
		rows.push_back({ device->GetName(), enabled ? Translate(device->GetStatus()) : WString(L"同步已关闭"), enabled && device->GetStatus() == L"Connected", device });
	}
	ui.Box({ x, y, width, rows.size() * 65.0 + 1 }, radius::Card, p.card, p.line);
	y += 1;
	for (size_t i = 0; i < rows.size(); i++)
	{
		auto& row = rows[i];
		if (i > 0) ui.Box({ x + 1, y - 1, width - 2, 1 }, 0, p.line);
		auto id = "device" + std::to_string(i);
		Rect rect{ x + 1, y, width - 2, 64 };
		double right = rect.Right() - 17;
		if (row.device)
		{
			bool confirming = removing == row.device;
			ui.Hit(id, rect, {}).focusable = false;
			auto remove = id + ".remove", cancel = id + ".cancel";
			if (confirming)
			{
				right -= ui.Button(remove, right + 7, y + 10, L"确认移除", true, [this]
				{
					sync->SetSelectedDevice(removing);
					sync->RemoveDevice();
					removing = nullptr;
				}, true) + 8 - 7;
				right -= ui.Button(cancel, right, y + 10, L"取消", false, [this] { removing = nullptr; }, true) + 8;
			}
			else if (ui.IsMouseIn(rect) || ui.IsFocused(remove) || ui.IsTabbing())
			{
				right -= ui.Button(remove, right + 7, y + 10, L"移除", false, [this, device = row.device] { removing = device; }, true) + 8 - 7;
			}
		}
		Point dot{ x + 1 + 18 + 5, y + 32 };
		if (row.online) ui.canvas.Fill(Path::Circle(dot.x, dot.y, 5), p.accent);
		else ui.canvas.Stroke(Path::Circle(dot.x, dot.y, 4), p.sub, 2);
		double text = dot.x + 5 + 14;
		ui.Text(row.name, text, y + 11, 22.5, { Font::Medium, 15, p.ink }, right - text);
		ui.Text(row.note, text, y + 33.5, 19.5, { Font::Regular, 13, p.sub }, right - text);
		y += 65;
	}
	y += 14;

	// 无法监听、时钟不对等问题
	auto status = viewModel->GetSyncStatus();
	if (wcsncmp(status.Buffer(), L"Sync error", 10) == 0 || wcsncmp(status.Buffer(), L"Sync with", 9) == 0)
	{
		y += ui.TextBlock(Translate(status), x, y, width, 21, { Font::Regular, 14, p.warn }) + 14;
	}
	y += ui.TextBlock(L"两台设备都解锁时才会同步。移除设备不会收回它已有的密码。", x, y, width, 21, note);
	auto addresses = sync->GetAddresses();
	if (addresses != L"")
	{
		y += 14;
		ui.Text(L"这台电脑的地址", x, y, 21, note);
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
		registrationError = L"";
	}
	catch (const std::exception& error)
	{
		std::cerr << "Browser registration: " << error.what() << "\n";
		registrationError = L"无法访问浏览器登记或插件文件，请检查权限后重试。";
	}
	ui.Invalidate();
}
#endif

double DevicePage::BuildBrowsers(double x, double y, double width)
{
	auto& p = *ui.palette;
	auto& status = sync->GetBrowserStatus();
	ui.Text(L"浏览器", x, y, 44, { Font::SemiBold, 20, p.ink });
	if (status.pairing)
	{
		ui.Button("browser.cancel", x + width, y, L"取消", false, [this] { sync->CancelBrowser(); }, true);
	}
	else if (status.listening)
	{
		ui.Button("browser.pair", x + width, y, L"配对浏览器", true, [this]
		{
			removingBrowser.clear();
			sync->PairBrowser();
		}, true);
	}
	y += 52;
#ifdef _WIN32
	ui.Button("browser.connect", x, y, connected ? L"取消登记" : L"连接 Edge 和 Chrome", false, [this]
	{
		BrowserAction(connected ? browser::DisconnectBrowsers : browser::ConnectBrowsers);
	});
	if (connected)
	{
		if (width < 270) y += 52;
		ui.Button("browser.folder", x + width, y, L"打开插件文件夹", false, [this] { BrowserAction(browser::OpenFolder); }, true);
	}
	y += 52;
	y += ui.TextBlock(L"连接后，在浏览器扩展管理页开启开发人员模式，加载插件文件夹作为解压缩的扩展。", x, y, width, 21, { Font::Regular, 14, p.sub }) + 8;
	if (registrationError != L"")
		y += ui.TextBlock(registrationError, x, y, width, 21, { Font::Regular, 14, p.warn }) + 8;
#endif
	if (!status.message.empty())
	{
		y += ui.TextBlock(FromUtf8(status.message), x, y, width, 21, { Font::Regular, 14, status.listening ? p.sub : p.warn }) + 8;
	}
	if (!status.code.empty())
	{
		ui.Text(FromUtf8(status.code), x, y, 44, { Font::MonoMedium, 26, p.ink });
		if (status.confirmedByBrowser)
		{
			ui.Button("browser.confirm", x + width, y, L"两边一致", true, [this] { sync->ConfirmBrowser(); }, true);
		}
		y += 52;
	}
	for (auto& id : status.browsers)
	{
		auto key = "browser." + id;
		ui.Box({ x, y, width, 60 }, radius::Card, p.card, p.line);
		double right = x + width - 8;
		if (removingBrowser == id)
		{
			right -= ui.Button(key + ".yes", right, y + 8, L"确认移除", true, [this, id]
			{
				sync->RemoveBrowser(id);
				removingBrowser.clear();
			}, true);
			right -= ui.Button(key + ".no", right, y + 8, L"取消", false, [this] { removingBrowser.clear(); }, true);
		}
		else if (!status.pairing)
		{
			right -= ui.Button(key + ".remove", right, y + 8, L"移除", false, [this, id] { removingBrowser = id; }, true);
		}
		ui.Text(L"已配对浏览器", x + 14, y + 8, 23, { Font::Medium, 15, p.ink }, right - x - 18);
		ui.Text(FromUtf8(id.substr(0, 12)), x + 14, y + 31, 20, { Font::Mono, 13, p.sub }, right - x - 18);
		y += 68;
	}
	return y;
}


double DevicePage::BuildPairing(double x, double y, double width)
{
	auto& p = *ui.palette;
	std::wstring message = sync->GetMessage().Buffer();
	bool paired = !sync->GetPairing() && message.starts_with(PairedPrefix);
	if (!paired) dismissed = false;
	bool joined = paired && !dismissed, comparing = sync->GetCanConfirm(), pairing = sync->GetPairing();
	bool confirmed = pairing && !comparing && sync->GetPairingCode() != L"";
	WString peer = joined ? message.substr(PairedPrefix.size(), message.size() - PairedPrefix.size() - 1).c_str() : L"另一台设备";

	WString title = L"在另一台设备上打开配对，把它显示的地址填进来";
	if (joined) title = L"配对完成，正在同步";
	else if (comparing) title = L"两台电脑上的数字一样吗？";
	else if (!dismissed && message != viewModel->GetSyncStatus().Buffer()) title = Translate(message.c_str());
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
		ui.TextCenter(L"这台电脑", middle.x - gap, top, 19.5 * scale, name);
		ui.TextCenter(peer, middle.x + gap, top, 19.5 * scale, name);
		ui.TextCenter(code, middle.x - gap, top + 19.5 * scale, 39.2 * scale, digits);
		ui.TextCenter(code, middle.x + gap, top + 19.5 * scale, 39.2 * scale, digits);
	}
	y += 210 + (compact ? -40 : medium ? -16 : 0) + 20;

	auto centered = [&](double total) { return center - total / 2; };
	if (joined)
	{
		double button = ui.canvas.Measure(L"再配对一台", { Font::Medium, 14 }) + 34;
		ui.Button("pair.again", centered(button), y, L"再配对一台", false, [this]
		{
			dismissed = true;
			address.SetText(L"");
		});
		return y + 44;
	}
	if (comparing)
	{
		double no = ui.canvas.Measure(L"不一致，中止", { Font::Medium, 14 }) + 34, yes = ui.canvas.Measure(L"两边一致", { Font::SemiBold, 14 }) + 40;
		double left = centered(no + 8 + yes);
		ui.Button("pair.no", left, y, L"不一致，中止", false, [this] { sync->CancelPairing(); });
		ui.Button("pair.yes", left + no + 8, y, L"两边一致", true, [this] { sync->ConfirmPairing(); });
		return y + 44;
	}
	if (pairing)
	{
		double button = ui.canvas.Measure(L"取消", { Font::Medium, 14 }) + 34;
		ui.Button("pair.cancel", centered(button), y, L"取消", false, [this] { sync->CancelPairing(); });
		return y + 44;
	}

	double total = std::min(400.0, width), left = centered(total);
	ui.Text(L"对方显示的地址", left, y, 19.5, { Font::Regular, 13, p.sub });
	y += 25.5;
	double connect = ui.Button("pair.connect", left + total, y, L"连接", true, [this] { sync->PairWithPeer(); }, true, 46);
	InputStyle style;
	style.placeholder = L"192.0.2.10:21847";
	ui.Input("pair.address", address, { left, y, total - connect - 8, 46 }, style);
	y += 46 + 12;
	double wait = ui.canvas.Measure(L"等对方连接这台电脑", { Font::Medium, 14 }) + 34;
	ui.Button("pair.wait", centered(wait), y, L"等对方连接这台电脑", false, [this] { sync->WaitForPairing(); });
	return y + 44;
}
