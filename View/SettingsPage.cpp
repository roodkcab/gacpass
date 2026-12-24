#include "SettingsPage.h"
#include "Messages.h"

using namespace vl;
using namespace view;

SettingsPage::SettingsPage(Ui& _ui, Ptr<gacpass::ICodeBookViewModel> _viewModel)
	: ui(_ui)
	, viewModel(_viewModel)
	, current(_ui, Font::Regular, 16, true)
	, next(_ui, Font::Regular, 16, true)
	, confirm(_ui, Font::Regular, 16, true)
	, minutes(_ui, Font::Mono, 15)
	, port(_ui, Font::Mono, 15)
{
	current.enter = next.enter = confirm.enter = [this] { ChangePassword(); };
	minutes.enter = [this] { SaveAutoLock(); };
	port.enter = [this] { SavePort(); };
}

void SettingsPage::Show(bool value)
{
	if (shown == value) return;
	shown = value;
	if (shown)
	{
		settings = viewModel->CreateSettingsViewModel();
		sync = viewModel->CreateSyncViewModel();
		minutes.SetText(settings->GetAutoLockMinutes());
		port.SetText(sync->GetPort());
		section = Section::None;
		settings->MessageChanged.Add([this]
		{
			message = settings->GetMessage();
			failed = message != L"Password changed." && message != L"Auto lock saved.";
			busy = false;
			if (message == L"Password changed.")
			{
				for (auto field : { &current, &next, &confirm }) field->SetText(L"");
			}
			ui.Invalidate();
		});
	}
	ui.ReleaseFocus();
	ui.Invalidate();
}

void SettingsPage::Clear()
{
	shown = busy = false;
	settings = nullptr;
	sync = nullptr;
	for (auto field : { &current, &next, &confirm }) field->SetText(L"");
}

void SettingsPage::ChangePassword()
{
	section = Section::Password;
	message = L"";
	busy = true;
	settings->SetCurrentPassword(current.GetText());
	settings->SetNewPassword(next.GetText());
	settings->SetConfirmPassword(confirm.GetText());
	settings->ChangePassword();
}

void SettingsPage::SaveAutoLock()
{
	section = Section::AutoLock;
	settings->SetAutoLockMinutes(minutes.GetText());
	settings->SaveAutoLock();
}

void SettingsPage::SavePort()
{
	section = Section::Port;
	sync->SetPort(port.GetText());
	sync->SavePort();
	// 没有出错时给出的是总体状态
	message = sync->GetMessage();
	failed = message != viewModel->GetSyncStatus();
	if (!failed) message = L"已保存。";
	ui.Invalidate();
}

double SettingsPage::GetLeft(const Rect& area)
{
	double position = ui.Animate("settings", shown ? 0 : 1.02, motion::DevicePanel);
	if (!ui.drawing && !shown && position >= 1.02 && settings) Clear();
	return area.x + area.w * position;
}

double SettingsPage::BuildMessage(Section owner, double x, double y, double width)
{
	if (section != owner || message == L"") return 0;
	auto& p = *ui.palette;
	return 12 + ui.TextBlock(Translate(message), x, y + 12, width, 21, { Font::Regular, 14, failed ? p.warn : p.sub });
}

void SettingsPage::Build(const Rect& area)
{
	double left = GetLeft(area);
	if (left >= area.Right() || !settings) return;
	auto& p = *ui.palette;
	ui.PushClip(area);
	Rect page{ left, area.y, area.w, area.h };
	ui.Box(page, 0, p.panel);
	double padding = ui.window.w < breakpoint::Compact ? 16 : 28;
	double width = std::min(600.0, page.w - padding * 2);
	double x = page.Center().x - width / 2;
	double y = ui.BeginScroll("settings", page) + 12;
	TextStyle heading{ Font::Medium, 15, p.ink }, label{ Font::Regular, 13, p.sub };

	ui.Text(L"设置", x, y, 44, { Font::SemiBold, 22, p.ink, -0.02 });
	ui.Button("settings.close", x + width, y, L"完成", false, [this] { Show(false); }, true);
	y += 44 + 24;

	auto input = [&](const std::string& id, const WString& name, Field& field, double fieldWidth)
	{
		ui.Text(name, x, y, 19.5, label);
		ui.Input(id, field, { x, y + 25.5, fieldWidth, 46 });
	};
	auto divider = [&]
	{
		y += 24;
		ui.Box({ x, y, width, 1 }, 0, p.line);
		y += 1 + 24;
	};

	ui.Text(L"主密码", x, y, 22.5, heading);
	y += 22.5 + 12;
	input("settings.current", L"现在的主密码", current, width);
	y += 71.5 + 16;
	input("settings.next", L"新的主密码", next, width);
	y += 71.5 + 16;
	input("settings.confirm", L"再输一次", confirm, width);
	y += 71.5;
	y += BuildMessage(Section::Password, x, y, width) + 16;
	ui.Button("settings.password", x, y, busy ? L"正在修改…" : L"修改主密码", true, [this] { if (!busy) ChangePassword(); });
	y += 44;

	double small = std::min(200.0, width - 90);
	divider();
	ui.Text(L"空闲锁定", x, y, 22.5, heading);
	y += 22.5 + 12;
	input("settings.minutes", L"没有操作多少分钟后锁定", minutes, small);
	ui.Button("settings.minutes.save", x + small + 8, y + 25.5, L"保存", false, [this] { SaveAutoLock(); }, false, 46);
	y += 71.5;
	y += BuildMessage(Section::AutoLock, x, y, width);

	divider();
	ui.Text(L"同步端口", x, y, 22.5, heading);
	y += 22.5 + 12;
	input("settings.port", L"其他设备连接这台电脑时用的 TCP 端口", port, small);
	ui.Button("settings.port.save", x + small + 8, y + 25.5, L"保存", false, [this] { SavePort(); }, false, 46);
	y += 71.5;
	y += BuildMessage(Section::Port, x, y, width);
	ui.EndScroll(y + 28);
	ui.PopClip();
}
