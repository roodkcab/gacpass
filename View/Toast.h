#pragma once
#include "Ui.h"

namespace view
{
	// 底部提示。带倒计时的画一个慢慢走完的小圆环
	class Toast
	{
	public:
		Toast(Ui& _ui) : ui(_ui) {}

		void Show(const vl::WString& _text, double _duration, bool _timed, std::function<void()> _undo = {});
		void Hide();
		// area 是主面板，提示不超出它
		void Build(const Rect& area);

	private:
		Ui& ui;
		vl::WString text;
		std::function<void()> undo;
		double start = 0, duration = 0;
		bool visible = false, timed = false;
	};
}
