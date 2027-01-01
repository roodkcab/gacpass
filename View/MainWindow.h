#pragma once
#include "DevicePage.h"
#include "EditPage.h"
#include "LockPage.h"
#include "SettingsPage.h"
#include "Sidebar.h"
#include "VaultPage.h"
#if defined(__APPLE__) || defined(_WIN32)
#include "Summon.h"
#endif

namespace view
{
	// 注册只含本程序用到的几个控件的主题。窗口用系统标题栏
	void RegisterTheme();

	// 唯一的窗口：锁屏、侧边栏和主面板
	class MainWindow : public vl::presentation::controls::GuiWindow
	{
	public:
		// dataDir 里保存深浅色的选择
		MainWindow(vl::Ptr<gacpass::IViewModel> viewModel, const std::filesystem::path& _dataDir);
		~MainWindow();

	private:
		friend struct WindowTest;
		enum class Phase { Locked, Waiting, Opening, Open };

		void Update(double now);
		// 用当前的布局开始「抽丝成形」
		void StartOpening();
		void Submit(const vl::WString& password, const vl::WString& confirm);
		void SubmitFailed(const vl::WString& message);
		void Lock();
		// 关掉盖住条目列表的页面，返回之前有没有
		bool ShowEntries();
		void ToggleTheme();

		void Build();
		void BuildTop();
		void BuildPages(double alpha);
		Rect GetPanel() const;
		Point GetCenter() const;
		Point GetCorner() const;

		vl::Ptr<gacpass::IRegisterViewModel> registration;
		vl::Ptr<gacpass::ILoginViewModel> login;
		vl::Ptr<gacpass::ICodeBookViewModel> codeBook;
		vl::Ptr<gacpass::ITagViewModel> tags;
		std::filesystem::path dataDir;
		bool dark;

		Ui ui;
		Toast toast;
		Menu menu;
		TagUndo tagUndo;
		EntryTags entryTags;
		Sidebar sidebar;
		LockPage lockPage;
		VaultPage vault;
		EditPage edit;
		DevicePage devices;
		SettingsPage settings;
		Silk silk;

		Phase phase = Phase::Locked;
		bool loginChanged = false;	// 解锁或锁定了，下一帧处理
		bool changed = false;		// 条目或标签变了，下一帧重新加载
		bool leaving = false;		// 锁定后主界面还没有完全淡出
		bool covered = false;		// 最小化期间盖住全部内容
		std::shared_ptr<void> minimizeObserver;
#if defined(__APPLE__) || defined(_WIN32)
		BrowserReturn browserReturn;
		std::shared_ptr<void> reopenObserver;
#endif
		double silkTime = 0;
		Rect openingWindow;			// 开锁动画开始时的窗口大小
	};
}
