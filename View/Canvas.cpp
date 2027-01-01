#include "Canvas.h"
#include <algorithm>
#include <cmath>
#include <numbers>

using namespace vl;
using namespace view;

Rect Rect::Intersect(const Rect& other) const
{
	double left = std::max(x, other.x), top = std::max(y, other.y);
	return { left, top, std::max(0.0, std::min(Right(), other.Right()) - left), std::max(0.0, std::min(Bottom(), other.Bottom()) - top) };
}

Path& Path::Move(double x, double y)
{
	commands.push_back({ 'M', { { x, y } } });
	return *this;
}

Path& Path::Line(double x, double y)
{
	commands.push_back({ 'L', { { x, y } } });
	return *this;
}

Path& Path::Curve(double x1, double y1, double x2, double y2, double x, double y)
{
	commands.push_back({ 'C', { { x1, y1 }, { x2, y2 }, { x, y } } });
	return *this;
}

Path& Path::Close()
{
	commands.push_back({ 'Z', {} });
	return *this;
}

Path& Path::Arc(double cx, double cy, double r, double from, double to)
{
	double x = cx + r * std::cos(from), y = cy + r * std::sin(from);
	if (commands.empty()) Move(x, y); else Line(x, y);
	// 每段不超过 90 度
	int count = static_cast<int>(std::ceil(std::abs(to - from) / (std::numbers::pi / 2) - 1e-9));
	double step = count ? (to - from) / count : 0;
	double k = 4.0 / 3 * std::tan(step / 4) * r;
	for (int i = 0; i < count; i++)
	{
		double a = from + step * i, b = a + step;
		Curve(cx + r * std::cos(a) - k * std::sin(a), cy + r * std::sin(a) + k * std::cos(a),
			cx + r * std::cos(b) + k * std::sin(b), cy + r * std::sin(b) - k * std::cos(b),
			cx + r * std::cos(b), cy + r * std::sin(b));
	}
	return *this;
}

Path Path::Box(const Rect& r)
{
	Path path;
	path.Move(r.x, r.y).Line(r.Right(), r.y).Line(r.Right(), r.Bottom()).Line(r.x, r.Bottom()).Close();
	return path;
}

Path Path::Round(const Rect& r, double radius)
{
	constexpr double Quarter = std::numbers::pi / 2;
	radius = std::min({ radius, r.w / 2, r.h / 2 });
	Path path;
	path.Arc(r.Right() - radius, r.y + radius, radius, -Quarter, 0);
	path.Arc(r.Right() - radius, r.Bottom() - radius, radius, 0, Quarter);
	path.Arc(r.x + radius, r.Bottom() - radius, radius, Quarter, Quarter * 2);
	path.Arc(r.x + radius, r.y + radius, radius, Quarter * 2, Quarter * 3);
	path.Close();
	return path;
}

Path Path::Circle(double cx, double cy, double r)
{
	Path path;
	path.Arc(cx, cy, r, 0, std::numbers::pi * 2).Close();
	return path;
}

std::vector<WString> Canvas::Wrap(const WString& text, const TextStyle& style, double width, bool words)
{
	std::vector<WString> lines;
	vint start = 0, space = -1;
	// Arabic advances depend on adjacent letters. Measure the shaped line as a unit.
	bool joined = style.RightToLeft(text);
	double used = 0;
	vl::vint previous = 0;
	for (vint i = 0; i < text.Length();)
	{
		if ((words || joined) && text[i] == L' ') space = i;
		auto next = TextBoundary(text, i + 1);
		double total = joined ? Measure(text.Sub(start, next - start), style) : used + Measure(text.Sub(i, next - i), style);
		if (i > start && total > width)
		{
			// 标点不放在行首，连同前一个字一起换行
			if (space > start) i = space;
			else if (previous > start && wcschr(L"，。、；：？！）」", text[i])) i = previous;
			lines.push_back(text.Sub(start, i - start));
			if (i == space) i++;
			start = i;
			used = 0;
			continue;
		}
		used = total;
		previous = i;
		i = next;
	}
	lines.push_back(text.Sub(start, text.Length() - start));
	return lines;
}
