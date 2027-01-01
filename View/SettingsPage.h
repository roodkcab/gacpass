#pragma once
#include "Ui.h"
#include "LocalizedText.h"
#include "ViewModel/GacPass.h"

namespace view
{
	// 改主密码、空闲锁定时间、监听端口，从右侧滑入盖住主面板
	class SettingsPage
	{
	public:
		SettingsPage(Ui& _ui, vl::Ptr<gacpass::ICodeBookViewModel> _viewModel);

		std::function<void(i18n::Language)> selectLanguage;
		void Show(bool value);
		void ShowPort();
		void Clear();
		bool IsShown() const { return shown; }

		double GetLeft(const Rect& area);
		void Build(const Rect& area);

	private:
		enum class Section { None, Password, AutoLock, Port };

		void ChangePassword();
		void SaveAutoLock();
		void SavePort();
		double BuildMessage(Section owner, double x, double y, double width);

		Ui& ui;
		vl::Ptr<gacpass::ICodeBookViewModel> viewModel;
		vl::Ptr<gacpass::ISettingsViewModel> settings;
		vl::Ptr<gacpass::ISyncViewModel> sync;
		Field current, next, confirm, minutes, port;
		bool shown = false, busy = false, openingPort = false;
		Section section = Section::None;	// message 属于哪一块
		vl::WString message;
		bool failed = false;
	};
}
