#include "MainWindow.h"
#include "Messages.h"
#include <chrono>

using namespace vl;
using namespace vl::presentation::compositions;
using namespace vl::presentation::controls;
using namespace vl::presentation::templates;
using namespace view;

namespace
{
	constexpr int DevicesItem = 4;

	// 每帧调用一次，直到窗口销毁
	class FrameAnimation : public Object, public IGuiAnimation
	{
	public:
		FrameAnimation(std::function<void(double)> _update) : update(std::move(_update)) {}

		void Start()override {}
		void Pause()override {}
		void Resume()override {}
		void Run()override
		{
			using namespace std::chrono;
			update(duration<double, std::milli>(steady_clock::now().time_since_epoch()).count());
		}
		bool GetStopped()override { return false; }

	private:
		std::function<void(double)> update;
	};
}

void view::RegisterTheme()
{
	auto theme = Ptr(new presentation::theme::ThemeTemplates);
	theme->Name = L"GacPass";
	theme->PreferCustomFrameWindow = false;
	theme->SystemFrameWindow = [](const reflection::description::Value&)
	{
		auto window = new GuiWindowTemplate;
		window->SetCustomFrameEnabled(false);
		return window;
	};
	theme->CustomControl = [](const reflection::description::Value&) { return new GuiControlTemplate; };
	theme->SinglelineTextBox = [](const reflection::description::Value&) { return new GuiDocumentLabelTemplate; };
	presentation::theme::RegisterTheme(theme);
}

MainWindow::MainWindow(Ptr<gacpass::IViewModel> viewModel, const std::filesystem::path& _dataDir)
	: GuiWindow(presentation::theme::ThemeName::Window)
	, registration(viewModel->GetRegisterViewModel())
	, login(viewModel->GetLoginViewModel())
	, codeBook(viewModel->GetCodeBookViewModel())
	, dataDir(_dataDir)
	, dark(LoadDarkTheme(_dataDir))
	, ui(GetContainerComposition(), [this] { Build(); }, [this] { BuildTop(); })
	, toast(ui)
	, lockPage(ui)
	, vault(ui, toast, codeBook)
	, edit(ui, toast, codeBook)
	, devices(ui, codeBook)
	, settings(ui, codeBook)
{
	SetText(L"GacPass");
	GetContainerComposition()->SetPreferredMinSize({ 360, 480 });
	SetClientSize({ 1120, 720 });
	SetSystemAppearance(dark);
	ui.SetPalette(GetPalette(dark));

	lockPage.key = [this]
	{
		silk.Key();
		ui.Invalidate();
	};
	lockPage.submit = [this](const WString& password, const WString& confirm) { Submit(password, confirm); };
	lockPage.Reset(!registration->GetMainPasswordSet());
	registration->ErrorChanged.Add([this]
	{
		if (registration->GetError() != L"") SubmitFailed(Translate(registration->GetError()));
	});
	registration->MainPasswordSetChanged.Add([this]
	{
		// 接着用新的主密码解锁
		phase = Phase::Locked;
		silk.Reset();
		lockPage.Reset(false);
		lockPage.Focus();
	});
	login->ErrorChanged.Add([this]
	{
		if (login->GetError() != L"") SubmitFailed(Translate(login->GetError()));
	});
	login->LoggedInChanged.Add([this]
	{
		// 解锁时条目还没有加载；锁定时各页面的 ViewModel 正在接收通知，不能销毁
		loginChanged = true;
		ui.Invalidate();
	});

	vault.addEntry = [this]
	{
		edit.Open(nullptr);
		vault.ShowDetail(true);
	};
	vault.editEntry = [this] { edit.Open(codeBook->GetSelectedCode()); };
	vault.select = [this] { edit.Close(); };
	auto reload = [this]
	{
		changed = true;
		ui.Invalidate();
	};
	codeBook->GetCodes()->ItemChanged.Add([reload](vint, vint, vint) { reload(); });
	codeBook->SelectedCodeChanged.Add(reload);
	codeBook->SyncStatusChanged.Add(reload);
	codeBook->ErrorChanged.Add([this]
	{
		if (codeBook->GetError() != L"") toast.Show(Translate(codeBook->GetError()), 6000, false);
	});

	// Dock 里的缩略图是最小化那一刻的画面，锁定后不会更新
	minimizeObserver = OnMinimize([this](bool value)
	{
		covered = value;
		ui.Invalidate();
		if (!covered) return;
		ui.Tick(ui.now);
		GetGraphicsHost()->RenderImmediately();
	});

	AddAnimation(Ptr(new FrameAnimation([this](double now) { Update(now); })));
	ForceCalculateSizeImmediately();
	lockPage.Focus();
}

MainWindow::~MainWindow()
{
	FinalizeInstanceRecursively(this);
}

Rect MainWindow::GetPanel() const
{
	double nav = ui.window.w >= breakpoint::IconRail ? 204 : 68;
	return { nav, 8, ui.window.w - nav - 8, ui.window.h - 16 };
}

Point MainWindow::GetCenter() const
{
	return { ui.window.w / 2, ui.window.h / 2 - 92 };
}

Point MainWindow::GetCorner() const
{
	return { (ui.window.w >= breakpoint::IconRail ? 24.0 : 20.0) + 14, 38 };
}

/***********************************************************************
锁定和解锁
***********************************************************************/

void MainWindow::Submit(const WString& password, const WString& confirm)
{
	if (phase != Phase::Locked) return;
	if (lockPage.IsRegistering())
	{
		registration->SetPassword(password);
		registration->SetConfirmPassword(confirm);
		auto error = registration->GetPasswordError();
		if (error == L"") error = registration->GetConfirmPasswordError();
		if (error != L"") return SubmitFailed(Translate(error));
	}
	else if (password == L"")
	{
		return SubmitFailed(L"先输入主密码。");
	}
	phase = Phase::Waiting;
	silk.StartWaiting();
	ui.Invalidate();
	if (lockPage.IsRegistering())
	{
		registration->Register();
	}
	else
	{
		login->SetPassword(password);
		login->Login();
	}
}

void MainWindow::SubmitFailed(const WString& message)
{
	phase = Phase::Locked;
	silk.Fail();
	lockPage.Fail(message);
	lockPage.Focus();
}

void MainWindow::Lock()
{
	phase = Phase::Locked;
	vault.HidePassword();
	edit.Clear();
	devices.Clear();
	settings.Clear();
	toast.Hide();
	lockPage.Reset(false);
	if (ReduceMotion()) silk.Reset(); else silk.Return();
	lockPage.Focus();
	leaving = true;
}

void MainWindow::StartOpening()
{
	lockPage.Clear();
	devices.Load();
	vault.ShowDetail(false);
	phase = Phase::Open;
	changed = true;
	ui.ReleaseFocus();
	if (ReduceMotion()) return silk.Reset();
	// 先不走线布局一次，量出各个控件的位置
	phase = Phase::Opening;
	openingWindow = ui.window;
	silk.Open(GetCenter(), {}, GetCorner());
	ui.Layout();
	auto stops = vault.GetStops();
	bool wide = ui.window.w >= breakpoint::IconRail;
	stops.push_back({ "nav", { 12 + 10, 76.0 + filter * 46 + 44, (wide ? 204.0 : 68.0) - 24 - 20, 0 }, 0, Silk::Kind::Nav });
	silk.Open(GetCenter(), stops, GetCorner());
}

/***********************************************************************
每帧更新
***********************************************************************/

void MainWindow::Update(double now)
{
	if (std::exchange(loginChanged, false))
	{
		login->GetLoggedIn() ? StartOpening() : Lock();
		ui.Invalidate();
	}
	// 窗口看不见时系统不再要求重绘，淡出后要主动提交一帧，否则窗口里一直留着锁定前的内容
	bool wasLeaving = leaving;
	ui.Tick(now);
	if (wasLeaving && !leaving && !GetGraphicsHost()->RenderImmediately())
	{
		leaving = true;
		ui.Invalidate();
	}
}

void MainWindow::Build()
{
	if (!ui.drawing)
	{
		if (phase == Phase::Opening && (silk.IsOpened() || ui.window.w != openingWindow.w || ui.window.h != openingWindow.h))
		{
			phase = Phase::Open;
			silk.Reset();
		}
		if (phase != Phase::Open && !ReduceMotion())
		{
			// 停了很久再动时不跳
			silk.Advance(std::min(ui.now - silkTime, 50.0) / 1000);
			if (silk.IsActive()) ui.WakeAfter(0);
		}
		silkTime = ui.now;
		if (login->GetLoggedIn() && std::exchange(changed, false))
		{
			vault.Reload();
			for (int i = 0; i < DevicesItem; i++)
			{
				counts[i] = codeBook->GetCount(i == 0 ? gacpass::ICodeBookViewModel::Filter() : static_cast<gacpass::HostType>(i - 1));
			}
			auto current = codeBook->GetFilter();
			filter = current ? static_cast<int>(current.Value()) + 1 : 0;
		}
		if (login->GetLoggedIn()) counts[DevicesItem] = devices.GetCount();
	}

	auto& p = *ui.palette;
	auto& canvas = ui.canvas;
	ui.Box(ui.window, 0, p.bg);
	bool shown = phase == Phase::Opening || phase == Phase::Open;
	double alpha = ui.Animate("app", shown, shown ? 0 : motion::LockFade);
	if (alpha > 0)
	{
		ui.interactive = phase == Phase::Open;
		BuildNav(alpha);
		BuildPages(alpha);
		canvas.alpha = 1;
		ui.interactive = true;
	}
	else if (!ui.drawing)
	{
		vault.Clear();
		leaving = false;
	}

	double form = ui.Animate("form", !shown, shown ? motion::LockForm : 0);
	if (form > 0)
	{
		canvas.alpha = form;
		ui.interactive = !shown;
		lockPage.Build(phase != Phase::Locked);
		ui.interactive = true;
		canvas.alpha = 1;
	}

	if (phase == Phase::Opening) silk.DrawOpening(canvas, p, GetCenter(), GetCorner());
	else if (phase == Phase::Open) Silk::DrawMark(canvas, p, GetCorner(), 28);
	else if (ReduceMotion()) Silk::DrawMark(canvas, p, GetCenter(), 120);
	else silk.DrawLocked(canvas, p, GetCenter(), lockPage.GetPill(), GetCorner());
}

void MainWindow::BuildTop()
{
	if (covered)
	{
		ui.SetTopBounds(ui.window);
		ui.Box(ui.window, 0, ui.palette->bg);
		Silk::DrawMark(ui.canvas, *ui.palette, GetCenter(), 120);
		return;
	}
	if (phase != Phase::Open) return;
	toast.Build(GetPanel());
	edit.BuildTop();
}

void MainWindow::BuildNav(double alpha)
{
	auto& p = *ui.palette;
	bool wide = ui.window.w >= breakpoint::IconRail;
	double width = (wide ? 204 : 68) - 24;
	ui.canvas.alpha = alpha * silk.GetOpacity("nav");
	if (wide) ui.Text(L"GacPass", 62, 16, 44, { Font::SemiBold, 16, p.ink, -0.02 });

	constexpr std::pair<view::Icon, const wchar_t*> Items[] =
	{
		{ Icon::All, L"全部" }, { Icon::Web, L"网站" }, { Icon::Server, L"服务器" }, { Icon::Database, L"数据库" }, { Icon::Device, L"设备" },
	};
	int current = devices.IsShown() ? DevicesItem : filter;
	ui.Box({ 12, 76 + ui.Animate("nav", current * 46, motion::Selection), width, 44 }, radius::Button, p.hover);
	for (int i = 0; i < 5; i++)
	{
		auto id = "nav" + std::to_string(i);
		Rect rect{ 12, 76.0 + i * 46, width, 44 };
		ui.Hit(id, rect, [this, i] { Pick(i); });
		auto color = Mix(p.sub, p.ink, ui.Animate(id, i == current, 160));
		DrawIcon(ui.canvas, Items[i].first, 24, rect.y + 12, color, i == current ? p.hover : p.bg);
		if (wide)
		{
			ui.Text(Items[i].second, 56, rect.y, 44, { Font::Medium, 14, color });
			ui.TextRight(itow(counts[i]), rect.Right() - 12, rect.y, 44, { Font::Medium, 13, p.sub });
		}
		ui.FocusRing(id, rect, radius::Button);
	}

	// 宽的时候排成一行，窄的时候排成一列
	auto place = [&](int i) { return wide ? Point{ 12.0 + i * 46, ui.window.h - 60 } : Point{ 12, ui.window.h - 60 - (2 - i) * 46 }; };
	ui.IconButton("theme", place(0).x, place(0).y, Icon::Theme, p.bg, [this] { ToggleTheme(); });
	ui.IconButton("lock", place(1).x, place(1).y, Icon::Lock, p.bg, [this] { codeBook->Lock(); });
	ui.IconButton("gear", place(2).x, place(2).y, Icon::Gear, p.bg, [this]
	{
		edit.Close();
		devices.Show(false);
		settings.Show(!settings.IsShown());
	});
}

void MainWindow::BuildPages(double alpha)
{
	auto& p = *ui.palette;
	auto panel = GetPanel(), inner = panel.Inset(1);
	bool narrow = ui.window.w < breakpoint::TwoScreens;
	Rect right = narrow ? inner : Rect{ inner.x + 316, inner.y, inner.w - 316, inner.h };
	double cover = std::min(devices.GetLeft(inner), settings.GetLeft(inner)), coverDetail = std::min(cover, edit.GetLeft(right));

	ui.canvas.alpha = alpha * silk.GetOpacity("panel");
	ui.Box(panel, radius::Panel, p.panel, p.line);
	ui.PushClip(inner, radius::Panel - 1);
	vault.Build(panel, silk, alpha, narrow ? coverDetail : cover, coverDetail);

	ui.canvas.alpha = alpha;
	bool interactive = ui.interactive;
	auto page = [&](auto& target, const Rect& area, bool shown)
	{
		// 正在滑走的页面不再响应
		ui.interactive = interactive && shown;
		target.Build(area);
	};
	// 被设备页、设置页盖住的部分不露出输入框
	page(edit, right, edit.IsOpen() && cover >= right.Right());
	page(devices, inner, devices.IsShown());
	page(settings, inner, settings.IsShown());
	ui.interactive = interactive;
	ui.PopClip();
}

void MainWindow::Pick(int item)
{
	edit.Close();
	settings.Show(false);
	devices.Show(item == DevicesItem);
	if (item == DevicesItem) return;
	vault.ShowDetail(false);
	codeBook->SetFilter(item == 0 ? gacpass::ICodeBookViewModel::Filter() : static_cast<gacpass::HostType>(item - 1));
	filter = item;
	changed = true;
}

void MainWindow::ToggleTheme()
{
	dark = !dark;
	SetSystemAppearance(dark);
	ui.SetPalette(GetPalette(dark));
	try
	{
		SaveDarkTheme(dataDir, dark);
	}
	catch (const std::exception&)
	{
		toast.Show(L"没能保存深浅色的选择", 6000, false);
	}
}
