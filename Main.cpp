#include "Cli.h"
#include "Platform.h"
#include "View/MainWindow.h"
#include "ViewModel/ViewModel.h"
#include <ctime>
#include <future>
#include <iostream>
#ifndef _WIN32
#include <sys/resource.h>
#include <sys/stat.h>
#endif

#ifdef __APPLE__
#include <mach-o/dyld.h>
#include "NativeWindow/OSX/CoreGraphics/CoreGraphicsApp.h"
#elif defined(_WIN32)
#include "Utf8.h"
#include "Bridge/BrowserWindows.h"
#include "GacUI.Windows.h"
#else
#include "Renderers/WGacRenderer.h"
#endif

using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;

// 在后台线程执行，完成后由界面线程的定时器收尾
class BackgroundTasks : public Object
{
private:
	struct Task
	{
		std::future<void> work;
		std::function<void()> done;
	};
	std::vector<Task> tasks;

public:
	void Run(std::function<void()> work, std::function<void()> done)
	{
		tasks.push_back({ std::async(std::launch::async, std::move(work)), std::move(done) });
	}

	void Poll()
	{
		for (size_t i = 0; i < tasks.size();)
		{
			if (tasks[i].work.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
			{
				i++;
				continue;
			}
			auto task = std::move(tasks[i]);
			tasks.erase(tasks.begin() + i);
			task.work.get();
			task.done();
		}
	}
};

// 所有窗口的键盘和鼠标输入都算活动；定时检查空闲时间、刷新验证码、处理浏览器请求
class ActivityMonitor : public Object, public INativeControllerListener, public INativeWindowListener
{
private:
	Ptr<Session> session;
	Ptr<ViewModel> viewModel;
	Ptr<BackgroundTasks> tasks;
	int64_t lastCheck = 0;

public:
	ActivityMonitor(Ptr<Session> _session, Ptr<ViewModel> _viewModel, Ptr<BackgroundTasks> _tasks)
		: session(_session)
		, viewModel(_viewModel)
		, tasks(_tasks)
	{
		GetCurrentController()->CallbackService()->InstallListener(this);
	}

	~ActivityMonitor()
	{
		GetCurrentController()->CallbackService()->UninstallListener(this);
	}

	void NativeWindowCreated(INativeWindow* window)override
	{
		window->InstallListener(this);
	}

	void NativeWindowDestroying(INativeWindow* window)override
	{
		window->UninstallListener(this);
	}

	void GlobalTimer()override
	{
		tasks->Poll();
#ifdef _WIN32
		session->CheckIdle();
#endif
		session->PollSync();
		session->PollBrowser();
		int64_t now = MonotonicSeconds();
		if (now == lastCheck) return;
		lastCheck = now;
		viewModel->RefreshGoogleCodes(time(nullptr));
		viewModel->CheckTime();
	}

	void MouseDown(NativeMouseButton, const NativeWindowMouseInfo&)override { session->NotifyActivity(); }
	void MouseMoving(const NativeWindowMouseInfo&)override { session->NotifyActivity(); }
	void VerticalWheel(const NativeWindowMouseInfo&)override { session->NotifyActivity(); }
	void HorizontalWheel(const NativeWindowMouseInfo&)override { session->NotifyActivity(); }
	void PointDown(const NativeWindowPointInfo&)override { session->NotifyActivity(); }
	void KeyDown(const NativeWindowKeyInfo&)override { session->NotifyActivity(); }
	void Char(const NativeWindowCharInfo&)override { session->NotifyActivity(); }
};

namespace
{
	std::filesystem::path dataDir;

	// 安装后在 share 或 GacPass.app 的 Resources 里，直接运行编译结果时在程序旁边
	std::filesystem::path GetFontDir()
	{
#ifdef __APPLE__
		char path[PATH_MAX];
		uint32_t size = sizeof(path);
		if (_NSGetExecutablePath(path, &size)) return {};
		return std::filesystem::path(path).parent_path() / "../Resources/fonts";
#elif defined(_WIN32)
		return {}; // embedded resources
#else
		auto dir = std::filesystem::read_symlink("/proc/self/exe").parent_path();
		return std::filesystem::exists(dir / "fonts") ? dir / "fonts" : dir / "../share/gacpass/fonts";
#endif
	}
}

void GuiMain()
{
	if (!view::Canvas::LoadFonts(GetFontDir()))
	{
		std::cerr << "Cannot load the bundled fonts, using system fonts instead.\n";
	}
	auto tasks = Ptr(new BackgroundTasks);
	auto session = Ptr(new Session(dataDir, MonotonicSeconds, [tasks](auto work, auto done) { tasks->Run(work, done); }));
	auto viewModel = Ptr(new ViewModel(session));
	ActivityMonitor monitor(session, viewModel, tasks);

	view::MainWindow window(viewModel, dataDir);
	window.MoveToScreenCenter();
	GetApplication()->Run(&window);
	// 提交还能撤销的删除，清掉剪贴板里的密码
	session->Lock();
}

#ifdef _WIN32
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
	if (!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32)) return 1;
	if (__argc > 1)
	{
		if (std::wstring_view(__wargv[1]).starts_with(L"chrome-extension://")) return browser::RunHost();
		// Preserve redirected handles, attaching only to an existing terminal.
		if (AttachConsole(ATTACH_PARENT_PROCESS))
		{
			for (auto stream : { stdout, stderr })
			{
				if (_fileno(stream) >= 0) continue;
				FILE* output;
				if (freopen_s(&output, "CONOUT$", "w", stream)) return 1;
			}
		}
		std::vector<std::string> args(__argc);
		std::vector<char*> argv(__argc);
		for (int i = 0; i < __argc; ++i)
		{
			args[i] = ToUtf8(__wargv[i]);
			argv[i] = args[i].data();
		}
		return RunCommandLine(__argc, argv.data());
	}
#else
int main(int argc, char** argv)
{
	// 数据只给本用户；崩溃时不留下含明文的转储文件
	umask(077);
	rlimit noCore{ 0, 0 };
	setrlimit(RLIMIT_CORE, &noCore);

	if (argc > 1) return RunCommandLine(argc, argv);
#endif
	try
	{
		dataDir = PrepareDataDir();
		InstanceLock lock(dataDir);
		if (!lock.Acquired())
		{
#ifdef _WIN32
			return browser::Reopen(0) ? 0 : 1;
#else
			std::cerr << "GacPass is already running.\n";
			return 1;
#endif
		}
#ifdef __APPLE__
		return SetupOSXCoreGraphicsRenderer();
#elif defined(_WIN32)
		try { browser::RefreshRegistration(); }
		catch (const std::exception& error) { std::cerr << "Cannot update browser registration: " << error.what() << "\n"; }
		windows::SetWindowDefaultIcon(1);
		return SetupWindowsDirect2DRenderer();
#else
		return elements::wgac::SetupWGacRenderer();
#endif
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << "\n";
		return 1;
	}
}
