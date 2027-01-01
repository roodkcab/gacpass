#include "SettingsPage.h"
#include "Messages.h"

using namespace vl;
using namespace i18n;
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
			using Result = gacpass::SettingsResult;
			auto result = settings->GetResult();
			failed = result == Result::PasswordFailed || result == Result::AutoLockFailed;
			section = result == Result::PasswordChanged || result == Result::PasswordFailed ? Section::Password : Section::AutoLock;
			if (section == Section::Password) busy = false;
			if (result == Result::PasswordChanged)
			{
				for (auto field : { &current, &next, &confirm }) field->SetText(L"");
			}
			ui.Invalidate();
		});
	}
	ui.ReleaseFocus();
	ui.Invalidate();
}

void SettingsPage::ShowPort()
{
	openingPort = true;
	Show(true);
	// Place the field inside the viewport before asking the native text box for focus.
	ui.Layout();
	openingPort = false;
	ui.Reveal("settings.port");
	ui.Focus("settings.port");
	port.SelectAll();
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
	if (busy) return;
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
	settings->SetAutoLockMinutes(minutes.GetText());
	settings->SaveAutoLock();
}

void SettingsPage::SavePort()
{
	section = Section::Port;
	sync->SetPort(port.GetText());
	sync->SavePort();
	message = sync->ActionError();
	failed = message != L"";
	if (!failed) message = Diagnostic(Id::SavedSetting);
	ui.Invalidate();
}

double SettingsPage::GetLeft(const Rect& area)
{
	double position = ui.Animate("settings", shown ? 0 : 1.02, openingPort ? 0 : motion::DevicePanel);
	if (!ui.drawing && !shown && position >= 1.02 && settings) Clear();
	return area.x + area.w * position;
}

double SettingsPage::BuildMessage(Section owner, double x, double y, double width)
{
	if (section != owner || message == L"") return 0;
	auto& p = *ui.palette;
	return 12 + ui.TextBlock(ErrorText(message), x, y + 12, width, 21, { Font::Regular, 14, failed ? p.warn : p.sub });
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

	ui.Text(T(Id::Settings), x, y, 44, { Font::SemiBold, 22, p.ink, -0.02 });
	ui.Button("settings.close", x + width, y, T(Id::Done), false, [this] { Show(false); }, true);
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

	ui.Text(T(Id::Master), x, y, 22.5, heading);
	y += 22.5 + 12;
	input("settings.current", T(Id::Current), current, width);
	y += 71.5 + 16;
	input("settings.next", T(Id::NextPassword), next, width);
	y += 71.5 + 16;
	input("settings.confirm", T(Id::Repeat), confirm, width);
	y += 71.5;
	y += BuildMessage(Section::Password, x, y, width) + 16;
	ui.Button("settings.password", x, y, busy ? T(Id::Changing) : T(Id::ChangeMaster), true, [this] { ChangePassword(); });
	y += 44;

	double small = std::min(200.0, width - std::max(90.0, ui.canvas.Measure(T(Id::Save), { Font::Medium, 14 }) + 44));
	divider();
	ui.Text(T(Id::AutoLock), x, y, 22.5, heading);
	y += 22.5 + 12;
	input("settings.minutes", T(Id::Minutes), minutes, small);
	ui.Button("settings.minutes.save", x + small + 8, y + 25.5, T(Id::Save), false, [this] { SaveAutoLock(); }, false, 46);
	y += 71.5;
	y += BuildMessage(Section::AutoLock, x, y, width);

	divider();
	ui.Text(T(Id::Port), x, y, 22.5, heading);
	y += 22.5 + 12;
	input("settings.port", T(Id::PortHint), port, small);
	ui.Button("settings.port.save", x + small + 8, y + 25.5, T(Id::Save), false, [this] { SavePort(); }, false, 46);
	y += 71.5;
	y += BuildMessage(Section::Port, x, y, width);

	divider();
	ui.Text(T(Id::Language), x, y, 22.5, heading);
	y += 22.5 + 12;
	double leftEdge = x;
	for (auto& locale : locales)
	{
		auto language = locale.language;
		bool selected = Preference() == language;
		auto text = locale.name ? WString(locale.name) : T(Id::System);
		double size = ui.canvas.Measure(text, { selected ? Font::SemiBold : Font::Medium, 14 }) + (selected ? 40 : 34);
		if (leftEdge + size > x + width)
		{
			leftEdge = x;
			y += 52;
		}
		leftEdge += ui.Button(std::string("language.") + locale.code, leftEdge, y, text, selected, [this, language] { selectLanguage(language); }) + 8;
	}
	ui.EndScroll(y + 44 + 28);
	ui.PopClip();
}
