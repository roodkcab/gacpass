#pragma once
#include "ViewModel/GacPass.h"
#include <functional>
#include <memory>
#include <utility>

#ifdef __OBJC__
@class NSWindow;
#endif

namespace view
{
	// Owned by the window. Login reports both success and failure through ErrorChanged.
	class BrowserReturn
	{
	public:
		BrowserReturn(gacpass::ILoginViewModel& login, int64_t (*now)())
			: login(login), now(now)
		{
			result = login.ErrorChanged.Add([this]
			{
				auto activate = std::exchange(pending, {});
				if (activate && this->login.GetLoggedIn() && this->login.GetError() == L"" && this->now() < deadline)
					activate();
			});
		}

		~BrowserReturn() { login.ErrorChanged.Remove(result); }

		void Arm(std::function<void()> activate)
		{
			pending = std::move(activate);
			deadline = now() + 60;
		}

		void Cancel() { pending = {}; }

	private:
		gacpass::ILoginViewModel& login;
		int64_t (*now)();
		vl::Ptr<vl::EventHandler> result;
		std::function<void()> pending;
		int64_t deadline = 0;
	};

#ifdef __OBJC__
	void RestoreWindow(NSWindow* window);
#endif
	std::shared_ptr<void> OnReopen(vl::presentation::INativeWindow* window, BrowserReturn& browser,
		std::function<bool()> focusPassword);
}
