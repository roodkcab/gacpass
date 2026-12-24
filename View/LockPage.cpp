#include "LockPage.h"

using namespace vl;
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

	Rect rect{ (ui.window.w - width) / 2 + shake, ui.window.h / 2 + 4, width, 54 };
	Pill("password", password, rect, registering ? L"设置主密码" : L"主密码", !registering, busy);
	if (!ui.drawing) pill = rect;
	if (registering)
	{
		rect.y += 54 + 12;
		Pill("confirm", confirm, rect, L"再输一次", true, busy);
		if (!ui.drawing && ui.IsFocused("confirm")) pill = rect;
	}
	double top = rect.Bottom() + 12;
	if (error != L"")
	{
		ui.TextBlock(error, rect.x, top, width, 21, { Font::Regular, 14, p.warn }, true);
	}
	else if (registering)
	{
		ui.TextBlock(L"至少要有一个小写字母、一个大写字母和一个数字。主密码忘了就找不回数据。", rect.x, top, width, 21, { Font::Regular, 14, p.sub }, true);
	}
}
