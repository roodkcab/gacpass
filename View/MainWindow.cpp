#include "MainWindow.h"
#include "Messages.h"
#ifdef _WIN32
#include "ViewModel/ClipboardGuard.h"
#endif
#if defined(__APPLE__) || defined(_WIN32)
#include "Platform.h"
#endif

using namespace vl;
using namespace i18n;
using namespace vl::presentation::compositions;
using namespace vl::presentation::controls;
using namespace vl::presentation::templates;
using namespace view;

class ThemePlugin : public Object, public vl::presentation::IGuiPlugin
{
public:
	GUI_PLUGIN_NAME(GacPass_Theme)
	{
	}

	void Load(bool, bool controllerRelatedPlugins)override
	{
		if (controllerRelatedPlugins) view::RegisterTheme();
	}

	void Unload(bool, bool)override
	{
	}
};
GUI_REGISTER_PLUGIN(ThemePlugin)

namespace
{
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
			update(Ui::Time());
		}
		bool GetStopped()override { return false; }

	private:
		std::function<void(double)> update;
	};
}

void view::RegisterTheme()
{
	auto theme = Ptr(new presentation::theme::ThemeTemplates);
	theme->Name = T(Id::App);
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
	, tags(viewModel->GetTagViewModel())
	, dataDir(_dataDir)
	, dark(LoadDarkTheme(_dataDir))
	, ui(GetContainerComposition(), [this] { Build(); }, [this] { BuildTop(); })
	, toast(ui)
	, menu(ui)
	, tagUndo(toast, tags)
	, entryTags(ui, tagUndo, codeBook, tags)
	, sidebar(ui, toast, menu, tagUndo, entryTags, tags)
	, lockPage(ui)
	, vault(ui, toast, entryTags, codeBook, tags)
	, edit(ui, toast, codeBook, entryTags, tags)
	, devices(ui, toast, menu, codeBook)
	, settings(ui, codeBook)
#if defined(__APPLE__) || defined(_WIN32)
	, browserReturn(*login.Obj(), MonotonicSeconds)
#endif
{
#ifdef _WIN32
	ui.copy = [this](const WString& text) { return codeBook->Copy(text); };
	ui.paste = [] { return SystemClipboard().Read(); };
#endif
	LoadLanguage(dataDir);
	settings.selectLanguage = [this](Language language)
	{
		if (SaveLanguage(dataDir, language)) changed = true;
		else toast.Show([] { return T(Id::LanguageFailure); }, 6000, false);
		ui.Invalidate();
	};
	SetText(T(Id::App));
	GetContainerComposition()->SetPreferredMinSize({ 360, 480 });
	SetClientSize({ 1120, 720 });
	SetSystemAppearance(GetNativeWindow(), dark);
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
		if (registration->GetError() != L"") SubmitFailed(ErrorText(registration->GetError()));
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
		if (login->GetError() != L"") SubmitFailed(ErrorText(login->GetError()));
	});
	login->LoggedInChanged.Add([this]
	{
		// 解锁时条目还没有加载；锁定时各页面的 ViewModel 正在接收通知，不能销毁
		loginChanged = true;
		ui.Invalidate();
	});

	vault.addEntry = [this]
	{
		edit.Leave([this]
		{
			vault.ShowDetail(true);
			edit.Open(nullptr);
		});
	};
	vault.editEntry = [this] { edit.Open(codeBook->GetSelectedCode()); };
	vault.select = entryTags.filter = [this](auto next) { edit.Leave(std::move(next)); };
	sidebar.showEntries = [this](bool on, auto action)
	{
		bool keep = on && edit.IsOpen();
		edit.Leave([this, keep, on, action]
		{
			bool covered = ShowEntries();
			if (!keep && (!covered || !on)) action();
		});
	};
	sidebar.openDevices = [this]
	{
		edit.Leave([this] { ShowEntries(); devices.Show(true); });
	};
	devices.changePort = [this]
	{
		devices.Show(false);
		settings.ShowPort();
	};
	sidebar.toggleTheme = [this] { ToggleTheme(); };
	sidebar.lock = [this] { codeBook->Lock(); };
	sidebar.openSettings = [this]
	{
		edit.Leave([this]
		{
			devices.Show(false);
			settings.Show(!settings.IsShown());
		});
	};
	auto reload = [this]
	{
		changed = true;
		ui.Invalidate();
	};
	codeBook->GetCodes()->ItemChanged.Add([reload](vint, vint, vint) { reload(); });
	codeBook->SelectedCodeChanged.Add(reload);
	codeBook->SyncStatusChanged.Add(reload);
	tags->Changed.Add([=, this]
	{
		tagUndo.Refresh();
		reload();
	});
	tags->ErrorChanged.Add([this]
	{
		if (tags->GetError() != L"") toast.Show([error = tags->GetError()] { return ErrorText(error); }, 6000, false);
	});
	codeBook->ErrorChanged.Add([this]
	{
		if (codeBook->GetError() != L"") toast.Show([error = codeBook->GetError()] { return ErrorText(error); }, 6000, false);
	});

	// Dock 里的缩略图是最小化那一刻的画面，锁定后不会更新
	minimizeObserver = OnMinimize(GetNativeWindow(), [this](bool value)
	{
		covered = value;
		ui.Invalidate();
		if (!covered) return;
		ui.Tick(ui.now);
		GetGraphicsHost()->RenderImmediately();
	});

#if defined(__APPLE__) || defined(_WIN32)
	reopenObserver = OnReopen(GetNativeWindow(), browserReturn, [this]
	{
		if (phase != Phase::Locked || login->GetLoggedIn() || lockPage.IsRegistering()) return false;
		lockPage.Focus();
		return true;
	});
#endif
	AddAnimation(Ptr(new FrameAnimation([this](double now) { Update(now); })));
	ForceCalculateSizeImmediately();
	lockPage.Focus();
}

MainWindow::~MainWindow()
{
	edit.Clear();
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
		if (error != L"") return SubmitFailed(ErrorText(error));
	}
	else if (password == L"")
	{
		return SubmitFailed(T(Id::EnterMaster));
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
#if defined(__APPLE__) || defined(_WIN32)
	browserReturn.Cancel();
#endif
	phase = Phase::Locked;
	silk.Fail();
	lockPage.Fail(message);
	lockPage.Focus();
}

void MainWindow::Lock()
{
#if defined(__APPLE__) || defined(_WIN32)
	browserReturn.Cancel();
#endif
	phase = Phase::Locked;
	ui.drag.Cancel();
	menu.Clear();
	sidebar.Clear();
	vault.Clear();
	edit.Clear();
	devices.Clear();
	settings.Clear();
	toast.Clear();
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
	stops.push_back(sidebar.GetStop());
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
	if (devices.IsShown()) devices.Update(now);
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
		if (phase == Phase::Opening && (silk.IsOpened() || ReduceMotion() || ui.window.w != openingWindow.w || ui.window.h != openingWindow.h))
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
			sidebar.Reload();
		}
	}

	auto& p = *ui.palette;
	auto& canvas = ui.canvas;
	ui.Box(ui.window, 0, p.bg);
	bool shown = phase == Phase::Opening || phase == Phase::Open;
	double alpha = ui.Animate("app", shown, shown ? 0 : motion::LockFade);
	if (alpha > 0)
	{
		ui.interactive = phase == Phase::Open;
		canvas.alpha = alpha * silk.GetOpacity("nav");
		sidebar.Build(devices.IsShown(), devices.GetCount());
		BuildPages(alpha);
		sidebar.BuildOverlay();
		canvas.alpha = 1;
		ui.interactive = true;
	}
	else if (!ui.drawing)
	{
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
	auto area = GetPanel();
	if (edit.IsOpen()) area.h -= edit.FooterHeight();
	toast.Build(area);
	entryTags.BuildTop();
	menu.BuildTop();
	sidebar.BuildTop();
	ui.drag.DrawGhost();
}

void MainWindow::BuildPages(double alpha)
{
	auto& p = *ui.palette;
	auto panel = GetPanel(), inner = panel.Inset(1);
	bool narrow = ui.window.w < breakpoint::TwoScreens;
	Rect right = narrow ? inner : Rect{ inner.x + 316, inner.y, inner.w - 316, inner.h };
	double cover = std::min(devices.GetLeft(inner), settings.GetLeft(inner)), coverDetail = edit.IsOpen() ? right.x : cover;

	ui.canvas.alpha = alpha * silk.GetOpacity("panel");
	ui.Box(panel, radius::Panel, p.panel, p.line);
	ui.PushClip(inner, radius::Panel - 1);
	vault.adding = edit.IsNew();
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

bool MainWindow::ShowEntries()
{
	bool covered = devices.IsShown() || settings.IsShown();
	settings.Show(false);
	devices.Show(false);
	vault.ShowDetail(false);
	return covered;
}

void MainWindow::ToggleTheme()
{
	dark = !dark;
	SetSystemAppearance(GetNativeWindow(), dark);
	ui.SetPalette(GetPalette(dark));
	try
	{
		SaveDarkTheme(dataDir, dark);
	}
	catch (const std::exception&)
	{
		toast.Show([] { return T(Id::ThemeFailure); }, 6000, false);
	}
}
