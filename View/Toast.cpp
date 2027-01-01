#include "LocalizedText.h"
#include "Toast.h"
#include <cmath>
#include <numbers>

using namespace vl;
using namespace i18n;
using namespace view;

int64_t Toast::Show(std::function<WString()> _message, double _duration, bool _timed, std::function<void()> _undo)
{
	message = std::move(_message);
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
	message = {};
	undo = {};
}

void Toast::Build(const Rect& area)
{
	double elapsed = ui.now - start;
	if (elapsed >= duration) visible = false;
	double hidden = ui.Animate("toast", visible ? 0 : 1, motion::Toast);
	if (hidden >= 1 || !message) return;
	auto text = message();
	if (visible) ui.WakeAfter(std::min(duration - elapsed, timed ? 50.0 : duration));

	auto& p = *ui.palette;
	TextStyle style{ Font::Medium, 14, p.inverse }, button{ Font::SemiBold, 14, p.inverse };
	double left = timed ? 50 : 16, right = undo ? 6 + ui.canvas.Measure(T(Id::Undo), button) + 28 + 12 : 20;
	double room = std::min(area.w, area.w - 32) - left - right;
	const bool wrap = Current() != Language::Chinese && ui.canvas.Measure(text, style) > room;
	double height = wrap ? 20 + ui.canvas.Wrap(text, style, room, true).size() * 21 : 52;
	double width = left + std::min(room, ui.canvas.Measure(text, style)) + right;
	Rect rect{ area.Center().x - width / 2, area.Bottom() - 16 - height + (height + 38) * hidden, width, height };
	// 滑出面板的部分不画
	Rect visibleRect = rect.Intersect(area);
	ui.SetTopBounds({ std::floor(visibleRect.x) - 1, visibleRect.y, visibleRect.w + 3, visibleRect.h });

	ui.PushClip(area);
	ui.Box(rect, 26, p.ink);
	if (timed)
	{
		// 从顶上开始顺时针缩短
		double done = std::min(1.0, elapsed / duration);
		Path ring;
		constexpr double Turn = std::numbers::pi * 2;
		ring.Arc(rect.x + 27, rect.Center().y, 9, Turn * (-0.25), Turn * (-0.25 + 1 - done));
		if (done < 1) ui.canvas.Stroke(ring, p.inverse, 2.4);
	}
	if (wrap) ui.TextBlock(text, rect.x + left, rect.y + 10, room, 21, style);
	else ui.Text(text, rect.x + left, rect.y, height, style, room);
	if (undo)
	{
		Rect target{ rect.Right() - right + 12, rect.Center().y - 22, right - 18, 44 };
		ui.Hit("undo", target, undo);
		ui.TextCenter(T(Id::Undo), target.Center().x, rect.y, height, button);
		if (ui.IsHovered("undo"))
		{
			double half = ui.canvas.Measure(T(Id::Undo), button) / 2;
			ui.Box({ target.Center().x - half, rect.Center().y + 9, half * 2, 1 }, 0, p.inverse);
		}
	}
	ui.PopClip();
}
