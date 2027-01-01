#pragma once
#include "Ui.h"

namespace view
{
	// 底部提示。带倒计时的画一个慢慢走完的小圆环
	class Toast
	{
	public:
		Toast(Ui& _ui) : ui(_ui) {}

		// 返回这条提示的编号
		int64_t Show(std::function<vl::WString()> _message, double _duration, bool _timed, std::function<void()> _undo = {});
		void Hide();
		// 立即丢掉内容，锁定时用
		void Clear();
		// 这条提示还没有消失，也没有被别的提示盖掉
		bool IsShowing(int64_t id) const { return visible && serial == id; }
		// area 是主面板，提示不超出它
		void Build(const Rect& area);

	private:
		Ui& ui;
		std::function<vl::WString()> message;
		std::function<void()> undo;
		double start = 0, duration = 0;
		bool visible = false, timed = false;
		int64_t serial = 0;
	};
}
