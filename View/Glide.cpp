#include "Glide.h"
#include <algorithm>
#include <cmath>

using namespace view;

namespace
{
	constexpr double ShortDuration = 360, LongDuration = 1100;	// 滑行时长，剩下的路越长越久
	constexpr double ShortDistance = 40, ExtraDistance = 120;	// 不超过 40 像素用最短的时长，再多 120 像素达到最长
	constexpr double StartX = 0.2, EndX = 0.25;					// 贝塞尔曲线两个控制点的 x
	constexpr double MinStartSlope = 2.2;						// 静止时给一个快的起步
	constexpr double MaxOverscroll = 90, Resistance = 0.5;		// 越过两端后越拉越紧
	constexpr double BounceDelay = 90;							// 停止输入多久后弹回
	constexpr double BrakeSpeed = 0.1;							// 每毫秒像素数，按下时比它快就只刹车
	constexpr double Epsilon = 0.01;
}

CurvePoint view::Bezier(double x1, double y1, double x2, double y2, double x)
{
	if (x <= 0) return { 0, x1 > 0 ? y1 / x1 : 0 };
	if (x >= 1) return { 1, 0 };
	auto at = [](double a, double b, double t) { return 3 * a * t * (1 - t) * (1 - t) + 3 * b * t * t * (1 - t) + t * t * t; };
	auto slope = [](double a, double b, double t) { return 3 * a * (1 - t) * (1 - t) + 6 * (b - a) * t * (1 - t) + 3 * (1 - b) * t * t; };
	double low = 0, high = 1;
	for (int i = 0; i < 30; i++)
	{
		double middle = (low + high) / 2;
		(at(x1, x2, middle) < x ? low : high) = middle;
	}
	return { at(y1, y2, low), slope(y1, y2, low) / std::max(1e-6, slope(x1, x2, low)) };
}

double Glide::Bound(double value) const
{
	auto pull = [](double distance) { return MaxOverscroll * (1 - 1 / (distance * Resistance / MaxOverscroll + 1)); };
	return value < 0 ? -pull(-value) : value > limit ? limit + pull(value - limit) : value;
}

double Glide::Unbound(double value) const
{
	auto release = [](double distance) { return MaxOverscroll / Resistance * (1 / (1 - distance / MaxOverscroll) - 1); };
	return value < 0 ? -release(-value) : value > limit ? limit + release(value - limit) : value;
}

bool Glide::SetLimit(double value)
{
	// 内容高度由浮点数加减得出，每帧会差一点点
	if (std::abs(value - limit) < Epsilon) return false;
	// 目标还在范围内时，画面上的位置也可能已经越界
	bool stale = target > std::min(value, limit) || (value < limit && position > value) || value <= 0;
	limit = value;
	if (!stale) return false;
	double old = position;
	Jump(position);
	return position != old;
}

void Glide::Scroll(double delta, double now, Source source)
{
	// 内容不足一屏
	if (limit <= 0) return;
	Step(now);
	if (source != Source::Momentum) ignoreMomentum = false;
	else if (ignoreMomentum) return;

	if (source == Source::Wheel)
	{
		// 反向时丢掉没走完的，立刻掉头
		if (moving && delta * (to - position) < 0) target = position;
	}
	else if (moving)
	{
		// 触控板从画面上的位置接着走
		target = Unbound(position);
	}
	target += delta;
	lastInput = now;
	to = Bound(target);
	if (source == Source::Wheel) return Go(now);

	position = to;
	velocity = 0;
	moving = false;
	if (source == Source::Momentum && position != target)
	{
		ignoreMomentum = true;
		target = to = std::clamp(target, 0.0, limit);
		Go(now);
	}
}

void Glide::Jump(double value)
{
	position = target = to = std::clamp(value, 0.0, limit);
	velocity = 0;
	moving = false;
}

bool Glide::Hold()
{
	bool fast = std::abs(velocity) > BrakeSpeed;
	// 越过两端时继续弹回
	if (moving && position >= 0 && position <= limit) Jump(position);
	return fast;
}

void Glide::Go(double now)
{
	double distance = to - position;
	if (std::abs(distance) < Epsilon)
	{
		position = to;
		velocity = 0;
		moving = false;
		return;
	}
	duration = ShortDuration + (LongDuration - ShortDuration) * std::clamp((std::abs(distance) - ShortDistance) / ExtraDistance, 0.0, 1.0);
	// 起始斜率接上当前速度
	double slope = std::max(velocity * duration / distance, MinStartSlope);
	bool steep = slope * StartX > 1;
	x1 = steep ? 1 / slope : StartX;
	y1 = steep ? 1 : slope * StartX;
	from = position;
	start = now;
	moving = true;
}

void Glide::Step(double now)
{
	if ((target < 0 || target > limit) && now - lastInput > BounceDelay)
	{
		target = to = std::clamp(target, 0.0, limit);
		Go(now);
	}
	if (!moving) return;
	double progress = (now - start) / duration;
	auto curve = Bezier(x1, y1, EndX, 1, progress);
	position = from + (to - from) * curve.value;
	velocity = (to - from) * curve.slope / duration;
	if (progress >= 1)
	{
		position = to;
		velocity = 0;
		moving = false;
	}
}
