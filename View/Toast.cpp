#include "Toast.h"
#include <cmath>
#include <numbers>

using namespace vl;
using namespace view;

int64_t Toast::Show(const WString& _text, double _duration, bool _timed, std::function<void()> _undo)
{
	text = _text;
	duration = _duration;
	timed = _timed;
	undo = std::move(_undo);
	start = ui.now;
	visible = true;
	ui.Invalidate();
	return ++serial;
}

void Toast::Hide()
{
	visible = false;
	ui.Invalidate();
}

void Toast::Clear()
{
	Hide();
	text = L"";
	undo = {};
}

void Toast::Build(const Rect& area)
{
	constexpr double Height = 52;
	double elapsed = ui.now - start;
	if (elapsed >= duration) visible = false;
	double hidden = ui.Animate("toast", visible ? 0 : 1, motion::Toast);
	if (hidden >= 1) return;
	if (visible) ui.WakeAfter(std::min(duration - elapsed, timed ? 50.0 : duration));

	auto& p = *ui.palette;
	TextStyle style{ Font::Medium, 14, p.inverse }, button{ Font::SemiBold, 14, p.inverse };
	double left = timed ? 50 : 16, right = undo ? 6 + ui.canvas.Measure(L"撤销", button) + 28 + 12 : 20;
	double room = std::min(area.w, area.w - 32) - left - right;
	double width = left + std::min(room, ui.canvas.Measure(text, style)) + right;
	Rect rect{ area.Center().x - width / 2, area.Bottom() - 16 - Height + 90 * hidden, width, Height };
	// 滑出面板的部分不画
	Rect visibleRect = rect.Intersect(area);
	ui.SetTopBounds({ std::floor(visibleRect.x) - 1, visibleRect.y, visibleRect.w + 3, visibleRect.h });

	ui.PushClip(area);
	ui.Box(rect, Height / 2, p.ink);
	if (timed)
	{
		// 从顶上开始顺时针缩短
		double done = std::min(1.0, elapsed / duration);
		Path ring;
		constexpr double Turn = std::numbers::pi * 2;
		ring.Arc(rect.x + 27, rect.Center().y, 9, Turn * (-0.25), Turn * (-0.25 + 1 - done));
		if (done < 1) ui.canvas.Stroke(ring, p.inverse, 2.4);
	}
	ui.Text(text, rect.x + left, rect.y, Height, style, room);
	if (undo)
	{
		Rect target{ rect.Right() - right + 12, rect.y + 4, right - 18, 44 };
		ui.Hit("undo", target, undo);
		ui.TextCenter(L"撤销", target.Center().x, rect.y, Height, button);
		if (ui.IsHovered("undo"))
		{
			double half = ui.canvas.Measure(L"撤销", button) / 2;
			ui.Box({ target.Center().x - half, rect.Center().y + 9, half * 2, 1 }, 0, p.inverse);
		}
	}
	ui.PopClip();
}
