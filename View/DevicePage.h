#pragma once
#include "Menu.h"
#include "Toast.h"
#include "ViewModel/GacPass.h"

namespace view
{
	class DevicePage
	{
	public:
		DevicePage(Ui& ui, Toast& toast, Menu& menu, vl::Ptr<gacpass::ICodeBookViewModel> model);
		std::function<void()> changePort;
		void Load();
		void Clear();
		void Show(bool value);
		bool IsShown() const { return shown; }
		vl::vint GetCount();
		void Update(double now);
		double GetLeft(const Rect& area);
		void Build(const Rect& area);

	private:
		enum class Page { List, Choose, Wait, Address, Compare, Confirmed, Done, Pick, Register, Load, Pair, Paired };
		void Go(Page next, const std::string& focus);
		void Back();
		void Cancel();
		void BeginDevice(bool wait);
		void BrowserStep(Page next);
#ifdef _WIN32
		void BrowserAction(void (*action)());
#endif
		double List(double x, double y, double width, bool browser);
		double Pairing(Rect area);
		double BrowserSetup(Rect area);
		double Warning(double x, double y, double width, const vl::WString& text, bool port = false);
		double Height(const vl::WString& text, const TextStyle& style, double width, double line);
		void Copy(const std::string& key, double x, double y, const vl::WString& value);
		double Waiting(double x, double y, double width, const vl::WString& text, bool center);
		double Confirm(double x, double y, double width, bool browser);
		double Choices(double x, double y, double width, bool safari);
		Ui& ui;
		Toast& toast;
		Menu& menu;
		vl::Ptr<gacpass::ICodeBookViewModel> viewModel;
		vl::Ptr<gacpass::ISyncViewModel> sync;
		Field address;
		Page page = Page::List;
		bool reduced = false;
		bool shown = false, connected = false, registrationError = false;
		bool safari = false, waiting = false, attempted = false;
		std::string removing, copied, fresh;
		double copiedUntil = 0, returnAt = 0;
		int64_t transition = 0;
		std::vector<std::string> addresses;
		vl::WString code, installCommand;
	};
}
