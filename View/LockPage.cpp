#include "LocalizedText.h"
#include "LockPage.h"

using namespace vl;
using namespace i18n;
using namespace view;

LockPage::LockPage(Ui& _ui)
	: ui(_ui)
	, password(_ui, Font::Regular, 16, true)
	, confirm(_ui, Font::Regular, 16, true)
{
	password.changed = confirm.changed = [this]
	{
		error = L"";
		key();
	};
	password.enter = [this] { registering ? ui.Focus("confirm") : Submit(); };
	confirm.enter = [this] { Submit(); };
}

void LockPage::Reset(bool _registering)
{
	registering = _registering;
	error = L"";
	Clear();
}

void LockPage::Clear()
{
	password.SetText(L"");
	confirm.SetText(L"");
}

void LockPage::Fail(const WString& message)
{
	error = message;
	failures++;
	if (!registering) Clear();
	ui.Invalidate();
}

void LockPage::Focus()
{
	ui.Focus("password");
}

void LockPage::Submit()
{
	submit(password.GetText(), confirm.GetText());
}

void LockPage::Pill(const std::string& id, Field& field, const Rect& rect, const WString& placeholder, bool button, bool busy)
{
	auto& p = *ui.palette;
	InputStyle style;
	style.placeholder = placeholder;
	style.error = error != L"";
	style.left = 21;
	style.right = button ? 58 : 21;
	style.radius = 27;
	style.focusRing = false;
	style.fill = &p.card;
	// 派生密钥时不接受输入
	bool wasInteractive = std::exchange(ui.interactive, ui.interactive && !busy);
	ui.Input(id, field, rect, style);
	if (button)
	{
		Rect target{ rect.Right() - 49, rect.y + 5, 44, 44 };
		double ready = ui.Animate("unlock", !busy && field.GetText() != L"", 200);
		ui.Hit("unlock", target, [this] { Submit(); });
		ui.Box(target, 22, Mix(p.hover, p.ink, ready));
		DrawIcon(ui.canvas, Icon::Arrow, target.x + 12, target.y + 12, Mix(p.sub, p.inverse, ready), p.hover);
	}
	ui.interactive = wasInteractive;
}

void LockPage::Build(bool busy)
{
	auto& p = *ui.palette;
	double width = std::min(320.0, ui.window.w - 48);

	// 左右晃四次，幅度从 9 减到 2 像素
	double shake = 0;
	double t = ui.Elapsed("shake", failures, motion::Shake) / motion::Shake * 5;
	if (failures > 0 && t < 5)
	{
		constexpr double Offsets[] = { 0, -9, 7, -4, 2, 0 };
		int step = static_cast<int>(t);
		shake = Offsets[step] + (Offsets[step + 1] - Offsets[step]) * Ui::Curve(t - step, Ease::Out);
	}

	double y = ui.window.h / 2 + 4;
	if (registering && Current() != Language::Chinese)
	{
		auto hint = error == L"" ? T(Id::Requirement) : error;
		double lines = ui.canvas.Wrap(hint, { Font::Regular, 14 }, width, true).size();
		y = std::min(y, ui.window.h - 144 - lines * 21);
	}
	Rect rect{ (ui.window.w - width) / 2 + shake, y, width, 54 };
	Pill("password", password, rect, registering ? T(Id::SetMaster) : T(Id::Master), !registering, busy);
	if (!ui.drawing) pill = rect;
	if (registering)
	{
		rect.y += 54 + 12;
		Pill("confirm", confirm, rect, T(Id::Repeat), true, busy);
		if (!ui.drawing && ui.IsFocused("confirm")) pill = rect;
	}
	double top = rect.Bottom() + 12;
	if (error != L"")
	{
		ui.TextBlock(error, rect.x, top, width, 21, { Font::Regular, 14, p.warn }, true);
	}
	else if (registering)
	{
		ui.TextBlock(T(Id::Requirement), rect.x, top, width, 21, { Font::Regular, 14, p.sub }, true);
	}
}
