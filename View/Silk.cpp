#include "Silk.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>

using namespace view;

namespace
{
	constexpr double Pi = std::numbers::pi;
	constexpr double RingSpeed = -1.6;					// 弧度每秒
	constexpr double LineWidth = 1.6, HeadWidth = 3.4;
	constexpr double TailLength = 620, RevealLength = 700;
	constexpr double SettleFrom = 1.35, SettleTo = 1.65;
	constexpr double IdleSeconds = 10, FailSeconds = 1.2;

	struct Pace { double length, speed; };
	constexpr Pace IdlePace{ 150, 170 }, KeyPace{ 330, 900 }, WaitingPace{ 520, 1500 };

	double Clamp(double t) { return std::clamp(t, 0.0, 1.0); }
	double Stage(double t, double from, double to) { return Clamp((t - from) / (to - from)); }
	double Lerp(double a, double b, double t) { return a + (b - a) * t; }

	// 线头：前端亮，向后渐隐渐细。at 给出离前端多远处的点，返回 false 表示到头了
	void DrawComet(Canvas& canvas, const Palette& palette, const std::function<bool(double, Point&)>& at, double length, int count, double width, double heat, double alpha)
	{
		Point from, to;
		at(0, from);
		for (int i = 1; i <= count && at(static_cast<double>(i) / count * length, to); i++)
		{
			double t = 1 - static_cast<double>(i) / count;
			auto color = [&](double opacity)
			{
				if (heat > 0) return Mix(palette.gradient2, palette.warn, heat).Alpha(t * opacity);
				if (t > 0.85) return Mix(palette.gradient2, palette.Tip(), Clamp((t - 0.85) * 6)).Alpha(opacity);
				return Mix(palette.gradient1, palette.gradient2, t).Alpha(t * opacity);
			};
			Path path;
			path.Move(from.x, from.y).Line(to.x, to.y);
			canvas.Stroke(path, color(alpha), Lerp(1, width, t));
			// 外面一圈淡淡的光
			canvas.Stroke(path, color(alpha * 0.16), width * 4.5 * t);
			from = to;
		}
	}

	// 胶囊形外沿上，沿边走 s 之后的点
	Point GetRim(const Rect& r, double s)
	{
		double h = r.h / 2, straight = r.w - r.h, round = Pi * h, total = 2 * (straight + round);
		s = std::fmod(std::fmod(s, total) + total, total);
		if (s < straight) return { r.x + h + s, r.y };
		s -= straight;
		if (s < round) return { r.Right() - h + std::cos(s / h - Pi / 2) * h, r.y + h + std::sin(s / h - Pi / 2) * h };
		s -= round;
		if (s < straight) return { r.Right() - h - s, r.Bottom() };
		s -= straight;
		return { r.x + h + std::cos(s / h + Pi / 2) * h, r.y + h + std::sin(s / h + Pi / 2) * h };
	}
}

void Silk::Advance(double seconds)
{
	auto approach = [&](double& value, double target, double rate) { value += (target - value) * (1 - std::exp(-seconds * rate)); };
	bool isWaiting = waiting >= 0;
	if (isWaiting)
	{
		waiting += seconds;
		idle = 0;
		angle += RingSpeed * seconds;
	}
	else if (opening < 0)
	{
		angle = std::atan2(std::sin(angle), std::cos(angle));
		approach(angle, 0, 12);
	}
	auto& pace = isWaiting ? WaitingPace : IdlePace;
	idle += seconds;
	approach(speed, pace.speed, 6);
	approach(length, pace.length, 5);
	position += speed * seconds;
	approach(brightness, idle > IdleSeconds ? 0 : 1, idle > IdleSeconds ? 2 : 14);
	if (opening >= 0) opening += seconds;
	if (failing >= 0 && (failing += seconds) > FailSeconds) failing = -1;
	if (returning >= 0 && (returning += seconds) > motion::LockMarkReturn / 1000) returning = -1;
}

bool Silk::IsActive() const
{
	// 多跑 3 秒让亮线完全淡出
	return idle <= IdleSeconds + 3 || waiting >= 0 || opening >= 0 || failing >= 0 || returning >= 0;
}

void Silk::Key()
{
	idle = 0;
	speed = std::max(speed, KeyPace.speed);
	length = std::max(length, KeyPace.length);
	failing = -1;
}

void Silk::StartWaiting()
{
	waiting = 0;
	failing = -1;
}

void Silk::Fail()
{
	waiting = -1;
	failing = 0;
	idle = 0;
}

void Silk::Return()
{
	Reset();
	returning = 0;
}

void Silk::Reset()
{
	*this = {};
}

bool Silk::IsOpened() const
{
	return opening >= motion::UnlockTotal / 1000;
}

void Silk::Open(const Point& center, const std::vector<Stop>& stops, const Point& corner)
{
	samples.clear();
	segments.clear();
	auto add = [&](double x, double y)
	{
		double total = 0;
		if (!samples.empty())
		{
			double step = std::hypot(x - samples.back().x, y - samples.back().y);
			if (step < 0.01) return;
			total = samples.back().length + step;
		}
		samples.push_back({ x, y, total });
	};
	auto line = [&](double x, double y)
	{
		auto p = samples.back();
		int count = std::max(1, static_cast<int>(std::ceil(std::hypot(x - p.x, y - p.y) / 10)));
		for (int i = 1; i <= count; i++) add(Lerp(p.x, x, static_cast<double>(i) / count), Lerp(p.y, y, static_cast<double>(i) / count));
	};
	// 圆环缺口处的切线方向
	Point start{ 0.9 * std::cos(angle) + 0.4 * std::sin(angle), 0.9 * std::sin(angle) - 0.4 * std::cos(angle) };
	// 顺着当前方向平滑地转到 (x, y)，到达时的方向是 (ux, uy)
	auto curve = [&](double x, double y, double ux, double uy)
	{
		auto p = samples.back();
		double vx = start.x, vy = start.y;
		if (samples.size() > 1)
		{
			auto& q = samples[samples.size() - 2];
			double m = std::hypot(p.x - q.x, p.y - q.y);
			vx = (p.x - q.x) / m;
			vy = (p.y - q.y) / m;
		}
		double distance = std::hypot(x - p.x, y - p.y), d = std::clamp(distance * 0.45, 12.0, 170.0);
		double ax = p.x + vx * d, ay = p.y + vy * d, bx = x - ux * d, by = y - uy * d;
		int count = static_cast<int>(std::ceil(distance / 9)) + 8;
		for (int i = 1; i <= count; i++)
		{
			double t = static_cast<double>(i) / count, u = 1 - t;
			add(u * u * u * p.x + 3 * u * u * t * ax + 3 * u * t * t * bx + t * t * t * x,
				u * u * u * p.y + 3 * u * u * t * ay + 3 * u * t * t * by + t * t * t * y);
		}
	};

	add(center.x + 42 * std::cos(angle), center.y + 42 * std::sin(angle));
	for (auto& [part, r, radius, kind] : stops)
	{
		size_t from;
		if (kind == Kind::Divider)
		{
			line(r.x - 8, r.y);
			curve(r.x, r.y + 8, 0, 1);
			from = samples.size() - 1;
			line(r.x, r.Bottom() - 2);
		}
		else if (kind == Kind::Nav)
		{
			curve(r.Right(), r.y, -1, 0);
			from = samples.size() - 1;
			line(r.x, r.y);
		}
		else
		{
			double q = std::min(radius, r.h / 2);
			auto corner = [&](double cx, double cy, double angle)
			{
				for (int i = 1; i <= 5; i++) add(cx + std::cos(angle + i / 5.0 * Pi / 2) * q, cy + std::sin(angle + i / 5.0 * Pi / 2) * q);
			};
			// 主面板从上边偏右的地方开始，和圆环抽出来的方向顺着
			curve(r.x + (&part == &stops.front().part ? r.w * 0.7 : q), r.y, 1, 0);
			from = samples.size() - 1;
			line(r.Right() - q, r.y);
			corner(r.Right() - q, r.y + q, -Pi / 2);
			line(r.Right(), r.Bottom() - q);
			corner(r.Right() - q, r.Bottom() - q, 0);
			line(r.x + q, r.Bottom());
			corner(r.x + q, r.Bottom() - q, Pi / 2);
			line(r.x, r.y + q);
			corner(r.x + q, r.y + q, Pi);
		}
		segments.push_back({ part, from, samples.size() - 1 });
	}
	curve(corner.x + 10, corner.y, 0, -1);
	waiting = -1;
	opening = 0;
}

double Silk::GetHead() const
{
	double t = Clamp(opening / (motion::UnlockThread / 1000));
	return samples.back().length * (t < 0.5 ? 2 * t * t : 1 - std::pow(-2 * t + 2, 2.4) / 2);
}

double Silk::GetSettled(double opening)
{
	return Stage(opening, SettleFrom, SettleTo);
}

double Silk::GetOpacity(const std::string& part) const
{
	if (opening < 0) return 1;
	double passed = 0;
	for (auto& segment : segments)
	{
		if (segment.part == part) passed = Clamp((GetHead() - samples[segment.to].length) / RevealLength);
	}
	return std::max(1 - std::pow(1 - passed, 3), GetSettled(opening));
}

void Silk::DrawMark(Canvas& canvas, const Palette& palette, const Point& center, double size, double ring, double key, double angle, double heat)
{
	canvas.Save();
	canvas.Translate(center.x, center.y);
	if (ring > 0.004)
	{
		// 从 -40 度起逆时针画 320 度。渐变和圆环一起转
		Path arc;
		arc.Arc(0, 0, 0.35 * size, angle - Pi * 40 / 180, angle - Pi * (40 + 320 * ring) / 180);
		auto rotate = [&](double x, double y) { return Point{ x * std::cos(angle) - y * std::sin(angle), x * std::sin(angle) + y * std::cos(angle) }; };
		canvas.Stroke(arc, {
			rotate(-0.3 * size, 0.35 * size), Mix(palette.gradient1, palette.warn, heat),
			rotate(0.3 * size, -0.35 * size), Mix(palette.gradient2, palette.warn, heat) }, 0.1 * size);
	}
	if (key > 0)
	{
		Path bar;
		bar.Move(0.04 * size, 0).Line(0.2 * size, 0);
		canvas.Stroke(bar, palette.ink.Alpha(key), 0.08 * size);
		canvas.Fill(Path::Circle(0, 0, 0.1 * size), palette.ink.Alpha(key));
	}
	canvas.Restore();
}

void Silk::DrawLocked(Canvas& canvas, const Palette& palette, const Point& center, const Rect& pill, const Point& corner) const
{
	double t = returning >= 0 ? Clamp(returning / (motion::LockMarkReturn / 1000)) : 1;
	double q = t < 0.5 ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3) / 2;
	double heat = failing >= 0 ? 1 - Stage(failing, 0.5, 1.1) : 0;
	// 密码错误时标志跟着输入框一起晃
	double shake = pill.Center().x - center.x;
	DrawMark(canvas, palette, { Lerp(corner.x, center.x, q) + shake, Lerp(corner.y, center.y, q) }, Lerp(28, 120, q), 1, 1, angle, heat);
	if (t >= 1 && brightness > 0.01)
	{
		DrawComet(canvas, palette, [&](double back, Point& p) { p = GetRim(pill.Inset(0.5), position - back); return true; }, length, 40, 2.4, heat, brightness);
	}
}

void Silk::DrawOpening(Canvas& canvas, const Palette& palette, const Point& center, const Point& corner) const
{
	double head = GetHead(), settled = GetSettled(opening);
	for (auto& segment : segments)
	{
		if (settled >= 1 || head <= samples[segment.from].length) continue;
		double age = Clamp((head - samples[segment.to].length) / 2600);
		Path path;
		for (size_t i = segment.from; i <= segment.to && samples[i].length <= head; i++)
		{
			i == segment.from ? path.Move(samples[i].x, samples[i].y) : path.Line(samples[i].x, samples[i].y);
		}
		canvas.Stroke(path, Mix(palette.gradient2, palette.gradient1, age).Alpha((1 - age * 0.75) * (1 - settled)), LineWidth);
	}
	if (head < samples.back().length)
	{
		// 线头所在的那一小段的起点
		size_t last = samples.size() - 2;
		while (last > 0 && samples[last].length > head) last--;
		auto at = [&](double back, Point& p)
		{
			double s = head - back;
			if (s < 0) return false;
			while (last > 0 && samples[last].length > s) last--;
			auto& a = samples[last];
			auto& b = samples[last + 1];
			double u = (s - a.length) / (b.length - a.length);
			p = { Lerp(a.x, b.x, u), Lerp(a.y, b.y, u) };
			return true;
		};
		Point tip;
		at(0, tip);
		DrawComet(canvas, palette, at, TailLength, 60, HeadWidth, 0, 1);
		canvas.Fill(Path::Circle(tip.x, tip.y, 3.2), palette.Tip());
	}
	DrawMark(canvas, palette, center, 120, 1 - Stage(head, 0, 1700), 1 - Stage(opening, 0.1, 0.4), angle);
	DrawMark(canvas, palette, corner, 28, Stage(opening, 1.36, 1.62), Stage(opening, 1.45, 1.65));
}
