#include "Cli.h"
#include "GacPass.h"
#include "Platform.h"
#include "ViewModel/BrowserRequest.h"
#include "ViewModel/ViewModel.h"
#include "bridge/BridgeServer.h"
#include "Skins/DarkSkin/DarkSkin.h"
#include <ctime>
#include <iostream>
#include <sys/resource.h>
#include <sys/stat.h>

#ifdef __APPLE__
#include "NativeWindow/OSX/CoreGraphics/CoreGraphicsApp.h"
#else
#include "Renderers/WGacRenderer.h"
#endif

using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;

class DefaultSkinPlugin : public Object, public IGuiPlugin
{
public:
	GUI_PLUGIN_NAME(Custom_DefaultSkinPlugin)
	{
		GUI_PLUGIN_DEPEND(GacGen_DarkSkinResourceLoader);
	}

	void Load(bool, bool controllerRelatedPlugins)override
	{
		if (controllerRelatedPlugins) theme::RegisterTheme(Ptr(new darkskin::Theme));
	}

	void Unload(bool, bool)override
	{
	}
};
GUI_REGISTER_PLUGIN(DefaultSkinPlugin)

// 所有窗口的键盘和鼠标输入都算活动；定时检查空闲时间、刷新验证码、处理浏览器请求
class ActivityMonitor : public Object, public INativeControllerListener, public INativeWindowListener
{
private:
	Ptr<Session> session;
	Ptr<ViewModel> viewModel;
	std::unique_ptr<BridgeServer> bridge;
	int64_t lastCheck = 0;

public:
	ActivityMonitor(Ptr<Session> _session, Ptr<ViewModel> _viewModel, std::unique_ptr<BridgeServer> _bridge)
		: session(_session)
		, viewModel(_viewModel)
		, bridge(std::move(_bridge))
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
		session->PollSync();
		if (bridge) bridge->Poll();
		int64_t now = MonotonicSeconds();
		if (now == lastCheck) return;
		lastCheck = now;
		session->CheckIdle();
		viewModel->RefreshGoogleCodes(time(nullptr));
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

	// 浏览器连不上时不影响主程序使用
	std::unique_ptr<BridgeServer> StartBridge(Ptr<Session> session)
	{
		try
		{
			return std::make_unique<BridgeServer>(dataDir, [session](const std::string& request)
			{
				return HandleBrowserRequest(*session.Obj(), request, time(nullptr));
			});
		}
		catch (const std::exception& error)
		{
			std::cerr << "The browser extension is unavailable: " << error.what() << "\n";
			return nullptr;
		}
	}
}

void GuiMain()
{
	auto session = Ptr(new Session(dataDir, MonotonicSeconds));
	auto viewModel = Ptr(new ViewModel(session));
	ActivityMonitor monitor(session, viewModel, StartBridge(session));

	gacpass::MainWindow window(viewModel);
	window.ForceCalculateSizeImmediately();
	window.MoveToScreenCenter();
	GetApplication()->Run(&window);
}

int main(int argc, char** argv)
{
	// 数据只给本用户；崩溃时不留下含明文的转储文件
	umask(077);
	rlimit noCore{ 0, 0 };
	setrlimit(RLIMIT_CORE, &noCore);

	if (argc > 1) return RunCommandLine(argc, argv);
	try
	{
		dataDir = PrepareDataDir();
		InstanceLock lock(dataDir);
		if (!lock.Acquired())
		{
			std::cerr << "GacPass is already running.\n";
			return 1;
		}
#ifdef __APPLE__
		return SetupOSXCoreGraphicsRenderer();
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
