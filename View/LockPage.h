#pragma once
#include "Silk.h"
#include "Ui.h"

namespace view
{
	// 锁屏，以及第一次使用时设置主密码。输入框外沿的亮线由 Silk 画
	class LockPage
	{
	public:
		LockPage(Ui& _ui);

		// 按回车或点箭头时调用，参数是两个输入框的内容，锁屏时第二个为空
		std::function<void(const vl::WString&, const vl::WString&)> submit;
		// 每按一键
		std::function<void()> key;

		void Reset(bool _registering);
		void Fail(const vl::WString& message);
		// 清掉输入的内容
		void Clear();
		bool IsRegistering() const { return registering; }
		void Focus();

		void Build(bool busy);
		// 亮线绕着哪个输入框跑，含晃动
		const Rect& GetPill() const { return pill; }

	private:
		void Submit();
		void Pill(const std::string& id, Field& field, const Rect& rect, const vl::WString& placeholder, bool button, bool busy);

		Ui& ui;
		Field password, confirm;
		bool registering = false;
		vl::WString error;
		int64_t failures = 0;
		Rect pill;
	};
}
