#pragma once
#include "Ui.h"
#include "ViewModel/GacPass.h"

namespace view
{
	// 设备与同步，从右侧滑入盖住主面板
	class DevicePage
	{
	public:
		DevicePage(Ui& _ui, vl::Ptr<gacpass::ICodeBookViewModel> _viewModel);

		// 解锁后、锁定时调用
		void Load();
		void Clear();
		void Show(bool value);
		bool IsShown() const { return shown; }
		// 含这台电脑
		vl::vint GetCount();

		double GetLeft(const Rect& area);
		void Build(const Rect& area);

	private:
		double BuildDevices(double x, double y, double width);
		double BuildBrowsers(double x, double y, double width);
		double BuildPairing(double x, double y, double width);

		Ui& ui;
		vl::Ptr<gacpass::ICodeBookViewModel> viewModel;
		vl::Ptr<gacpass::ISyncViewModel> sync;
		Field address;
#ifdef _WIN32
		void BrowserAction(void (*action)());
		bool connected = false;
		bool registrationError = false;
#endif
		std::string removingBrowser;
		bool shown = false;
		bool dismissed = false;				// 配对完成后点了“再配对一台”
		vl::Ptr<gacpass::ISyncDevice> removing;	// 等待二次确认
	};
}
