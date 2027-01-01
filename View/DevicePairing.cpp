#include "DevicePage.h"
#include "Utf8.h"
#include <algorithm>
#include <cmath>

using namespace vl;
using namespace i18n;
using namespace view;

void DevicePage::BeginDevice(bool wait)
{
	if (sync->GetPairing()) return;
	waiting = wait;
	attempted = true;
	sync->SetPeerAddress(address.GetText());
	sync->BeginDevicePairing(wait);
	if (wait)
	{
		addresses = sync->GetAddresses();
		Go(Page::Wait, addresses.empty() ? "pair.cancel" : "copy.0");
	}
	else ui.Focus(sync->GetPairing() ? "pair.cancel" : "pair.address");
}

void DevicePage::Copy(const std::string& key, double x, double y, const WString& value)
{
	auto& p = *ui.palette;
	auto copy = [this, key, value]
	{
		if (!viewModel->Copy(value))
		{
			toast.Show([] { return T(Id::ClipboardFailure); }, 3000, false);
			return;
		}
		copied = key;
		copiedUntil = ui.now + 1400;
	};
	if (copied != key || ui.now >= copiedUntil) ui.IconButton(key, x, y, Icon::Copy, p.card, copy);
	else
	{
		ui.WakeAfter(copiedUntil - ui.now);
		Rect rect{ x, y, 44, 44 };
		ui.Hit(key, rect, copy);
		DrawCheck(ui.canvas, { { x + 16, y + 23 }, { x + 20, y + 27 }, { x + 28, y + 18 } }, 1, p.accent, 1.8);
		ui.FocusRing(key, rect, 10);
	}
}

double DevicePage::Waiting(double x, double y, double width, const WString& text, bool center)
{
	auto& p = *ui.palette;
	TextStyle style{ Font::Regular, 14, p.sub };
	if (center) x += std::max(0., (width - ui.canvas.Measure(text, style) - 22) / 2);
	double age = reduced ? 1e9 : ui.Elapsed("pair.pulse", 0, 1e9);
	if (age < 1e9)
	{
		double t = Ui::Curve(std::fmod(age, motion::PairPulse) / motion::PairPulse, Ease::Out);
		ui.canvas.Fill(Path::Circle(x + 4, y + 11, 4 * (.6 + 1.5 * t)), p.accent.Alpha(.7 * (1 - t)));
	}
	ui.canvas.Fill(Path::Circle(x + 4, y + 11, 4), p.accent);
	return y + ui.TextBlock(text, x + 22, y, width - 22, 22, style);
}

double DevicePage::Confirm(double x, double y, double width, bool browser)
{
	auto& p = *ui.palette;
	auto first = ui.canvas.Measure(T(Id::Mismatch), { Font::Medium, 14 }) + 34;
	auto second = ui.canvas.Measure(T(Id::Match), { Font::SemiBold, 14 }) + 40;
	bool stack = first + 8 + second > width;
	double left = browser ? x : x + (width - first - (stack ? 0 : 8 + second)) / 2;
	ui.Button(browser ? "browser.no" : "pair.no", left, y, T(Id::Mismatch), false, [this, browser]
	{
		if (browser) Back();
		else
		{
			Cancel();
			Go(Page::Choose, "pair.wait");
		}
	});
	if (stack) y += 52;
	left = stack ? (browser ? x : x + (width - second) / 2) : left + first + 8;
	if (browser && !sync->GetBrowserStatus().confirmedByBrowser)
	{
		ui.Box({ left, y, second, 44 }, 10, p.ink.Alpha(.4));
		ui.TextCenter(T(Id::Match), left + second / 2, y, 44, { Font::SemiBold, 14, p.inverse });
	}
	else ui.Button((browser ? "browser.yes." : "pair.yes.") + ToUtf8(code), left, y, T(Id::Match), true, [this, browser, shownCode = code]
	{
		if (browser)
		{
			auto& status = sync->GetBrowserStatus();
			if (page == Page::Pair && status.confirmedByBrowser && FromUtf8(status.code) == shownCode) sync->ConfirmBrowser();
		}
		else if (page == Page::Compare && sync->GetCanConfirm() && sync->GetPairingCode() == shownCode)
			sync->ConfirmPairing();
	});
	return y + 44;
}

double DevicePage::Choices(double x, double y, double width, bool pick)
{
	auto& p = *ui.palette;
	double w = std::min(640., width);
	bool stack = w < 496;
	double card = stack ? std::min(312., w) : (w - 16) / 2;
	double left = x + (width - (stack ? card : w)) / 2;
	TextStyle title{ Font::SemiBold, 16, p.ink }, sub{ Font::Regular, 14, p.sub };
	WString titles[]{ pick ? WString(L"Safari") : T(Id::ShowHere), pick ? T(Id::ChromeEdge) : T(Id::EnterThere) };
	WString notes[]{ T(pick ? Id::EnableExtension : Id::OtherConnects), T(pick ? Id::LoadExtension : Id::ThisConnects) };
	double h = 0;
	for (int i : { 0, 1 })
		h = std::max(h, 98 + Height(titles[i], title, card - 48, 24) + Height(notes[i], sub, card - 48, 21));
	for (int i : { 0, 1 })
	{
		auto id = pick ? (i ? "browser.chrome" : "browser.safari") : (i ? "pair.enter" : "pair.wait");
		Rect rect{ left + (stack ? 0 : i * (card + 16)), y + (stack ? i * (h + 16) : 0), card, h };
		ui.Hit(id, rect, [this, i, pick]
		{
			if (pick)
			{
				safari = i == 0;
				BrowserStep(safari || connected ? Page::Load : Page::Register);
			}
			else if (i) Go(Page::Address, "pair.address");
			else BeginDevice(true);
		});
		ui.Box(rect, 16, p.card, Mix(p.line, p.accent, ui.Animate(id, ui.IsHovered(id), reduced ? 0 : motion::Hover)));
		ui.FocusRing(id, rect, 16);
		ui.canvas.Save();
		ui.canvas.Translate(rect.x + 24, rect.y + 24);
		ui.canvas.Scale(1.4);
		DrawIcon(ui.canvas, pick ? Icon::Browser : i ? Icon::Connect : Icon::Broadcast, 0, 0, p.accent, p.card);
		ui.canvas.Restore();
		double top = rect.y + 70;
		top += ui.TextBlock(titles[i], rect.x + 24, top, card - 48, 24, title);
		ui.TextBlock(notes[i], rect.x + 24, top + 4, card - 48, 21, sub);
	}
	return y + (stack ? h * 2 + 16 : h);
}

double DevicePage::Pairing(Rect area)
{
	auto& p = *ui.palette;
	double x = area.x, y = area.y, w = area.w, center = area.Center().x;
	bool done = page == Page::Done, compare = page == Page::Compare, pick = page == Page::Pick;
	auto title = T(pick ? Id::ChooseBrowser : page == Page::Choose ? Id::ChooseDevice : page == Page::Wait ? Id::ShowTitle :
		page == Page::Address ? Id::EnterTitle : done ? Id::PairDone : compare ? Id::Compare : Id::ConfirmThere);
	WString sub;
	if (page == Page::Choose) sub = T(Id::SameNetwork);
	else if (page == Page::Address) sub = T(Id::ShowHint);
	else if (compare) sub = T(Id::CompareHint);
	else if (page == Page::Confirmed) sub = T(Id::OtherMatch);
	else if (done) sub = T(Id::SyncComing);
	TextStyle heading{ Font::SemiBold, 24, p.ink, -.02 }, note{ Font::Regular, 15, p.sub };
	double scale = std::min(ui.window.w < 560 ? .66 : 1., w / 390);
	double rings = 248 * scale;
	double total = Height(title, heading, w, 33) + (sub == L"" ? 0 : 8 + Height(sub, note, w, 23));
	if (page == Page::Choose || pick) total += 32 + (w < 496 ? 310 : 145) + (pick ? 0 : 42);
	else if (page == Page::Wait) total += 180 + 78 * addresses.size();
	else if (page == Page::Address) total += 163;
	else total += rings + 44;
	y += 12 + std::max(0., (area.h - 56 - total) / 2);
	y += ui.TextBlock(title, x, y, w, 33, heading, true);
	if (sub != L"") y += 8 + ui.TextBlock(sub, x, y + 8, w, 23, note, true);
	if (page == Page::Choose || pick)
	{
		y = Choices(x, y + 32, w, pick);
		if (!pick) y += 22 + ui.TextBlock(T(Id::EitherSide), x, y + 22, w, 20, { Font::Regular, 13, p.sub }, true);
		return y;
	}
	auto cancel = [this]
	{
		Cancel();
		Go(Page::Choose, "pair.wait");
	};
	if (page == Page::Wait || page == Page::Address)
	{
		y = Warning(x, y + 30, w, sync->IssueText(), sync->PortFailed());
		bool active = sync->GetPairing();
		if (page == Page::Wait)
		{
			if (active)
			{
				for (size_t i = 0; i < addresses.size(); ++i)
				{
					auto value = FromUtf8(addresses[i]);
					TextStyle style{ Font::MonoMedium, ui.window.w < 560 ? 20. : 32., p.ink, -.02 };
					while (style.size > 15 && ui.canvas.Measure(value, style) + 90 > w) --style.size;
					double required = ui.canvas.Measure(value, style) + 90;
					double box = std::min(w, required);
					double h = required <= w ? 70 : std::max(70., 24 + Height(value, style, box - 84, style.size * 1.4));
					Rect rect{ center - box / 2, y, box, h };
					ui.Box(rect, 16, p.card, p.line);
					if (required <= w) ui.Text(value, rect.x + 24, y, h, style);
					else ui.TextBlock(value, rect.x + 24, y + 12, box - 84, style.size * 1.4, style);
					Copy("copy." + std::to_string(i), rect.Right() - 56, rect.Center().y - 22, value);
					y += h + 8;
				}
				if (addresses.empty()) y = Warning(x, y, w, T(Id::NoAddress));
				y = Waiting(x, y + 18, w, sync->PairingText(), true);
#ifdef _WIN32
				y += 26 + ui.TextBlock(T(Id::Firewall), x, y + 26, w, 20, { Font::Regular, 13, p.sub }, true);
#endif
			}
			else y = Warning(x, y, w, sync->PairingText());
			y += 26;
		}
		else
		{
			double width = std::min(w, 440.);
			double connect = ui.canvas.Measure(T(Id::Connect), { Font::SemiBold, 14 }) + 40;
			bool stack = width < 202 + connect;
			InputStyle field;
			field.leftToRight = true;
			field.placeholder = T(Id::AddressExample);
			field.error = attempted && !active;
			double left = center - width / 2;
			if (!active)
			{
				ui.Input("pair.address", address, { left, y, stack ? width : width - connect - 8, 46 }, field);
				if (stack) y += 54;
				ui.Button("pair.connect", stack ? center - connect / 2 : left + width - connect, y, T(Id::Connect), true,
					[this] { BeginDevice(false); }, false, 46);
				y += 56;
			}
			if (attempted) y += ui.TextBlock(sync->PairingText(), left, y, width, 21, { Font::Regular, 13, active ? p.sub : p.warn }, true);
			else y += 21;
			y += 12;
		}
	}
	else
	{
		double gap = ui.Animate("pair.gap", done ? 46 : 98, reduced ? 0 : motion::PairJoin, Ease::Join) * scale;
		Point middle{ center, y + rings / 2 };
		ui.canvas.Stroke(Path::Circle(center - gap, middle.y, 86 * scale), p.gradient1, 10 * scale);
		ui.canvas.Stroke(Path::Circle(center + gap, middle.y, 86 * scale), p.gradient2, 10 * scale);
		if (done)
		{
			double t = reduced ? 1. : std::clamp((ui.Elapsed("pair.check", 0, motion::PairCheckDelay + motion::PairCheck) - motion::PairCheckDelay) / motion::PairCheck, 0., 1.);
			auto at = [&](double dx, double dy) { return Point{ center + dx * scale, middle.y + dy * scale }; };
			DrawCheck(ui.canvas, { at(-12, 1), at(-3.5, 9.5), at(12.5, -8) }, Ui::Curve(t, Ease::Out), p.ink, 4.5 * scale);
		}
		else for (int side : { -1, 1 })
		{
			double cx = center + side * gap;
			ui.TextCenter(T(side < 0 ? Id::ThisComputer : Id::Peer), cx, middle.y - 29 * scale, 20 * scale, { Font::Regular, 13 * scale, p.sub });
			ui.TextCenter(code.Sub(0, 3) + L" " + code.Sub(3, 3), cx, middle.y - 9 * scale, 39 * scale, { Font::MonoMedium, 28 * scale, p.ink, -.02 });
		}
		y += rings;
		if (sync->ActionError() != L"") y = Warning(x, y, w, ErrorText(sync->ActionError()));
		if (compare) return Confirm(x, y, w, false);
	}
	auto label = T(done ? Id::Done : Id::Cancel);
	double button = ui.canvas.Measure(label, { done ? Font::SemiBold : Font::Medium, 14 }) + (done ? 40 : 34);
	ui.Button(done ? "pair.done" : "pair.cancel", center - button / 2, y, label, done, [this, done, cancel]
	{
		if (done) Back(); else cancel();
	});
	return y + 44;
}
