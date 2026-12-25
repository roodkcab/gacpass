#include "Drag.h"
#include <algorithm>
#include <cmath>
#include <utility>

using namespace view;

namespace
{
	constexpr double Threshold = 5;						// 移动这么远才算拖动，否则仍是点击
	constexpr double Edge = 36, FastestScroll = 0.6;
}

void Drag::Press(const Point& p, std::function<void()> _lift)
{
	Cancel();
	pressed = p;
	lift = std::move(_lift);
}

void Drag::Lift(const std::string& _kind, Draw _ghost)
{
	kind = _kind;
	ghost = std::move(_ghost);
}

bool Drag::Move(const Point& p)
{
	mouse = p;
	if (lift && std::hypot(p.x - pressed.x, p.y - pressed.y) >= Threshold) std::exchange(lift, {})();
	return IsActive();
}

bool Drag::Release(const Point& p)
{
	bool active = IsActive();
	std::function<void()> drop;
	if (active)
	{
		if (auto target = Find(p)) drop = target->drop;
	}
	Cancel();
	if (drop) drop();
	return active;
}

void Drag::Cancel()
{
	lift = {};
	kind.clear();
	ghost = {};
	targets.clear();
}

void Drag::ClearTargets()
{
	targets.clear();
}

void Drag::AddTarget(const std::string& id, const Rect& rect, std::function<void()> drop)
{
	targets.push_back({ id, rect, std::move(drop) });
}

const Drag::Target* Drag::Find(const Point& p) const
{
	auto target = std::find_if(targets.rbegin(), targets.rend(), [&](const Target& target) { return target.rect.Contains(p); });
	return target == targets.rend() ? nullptr : &*target;
}

bool Drag::IsOver(const std::string& id) const
{
	auto target = IsActive() ? Find(mouse) : nullptr;
	return target && target->id == id;
}

void Drag::DrawGhost() const
{
	if (ghost) ghost(mouse);
}

double Drag::GetScrollSpeed(double y, double top, double bottom)
{
	// 矮的滚动区留出中间不滚的部分
	double edge = std::min(Edge, (bottom - top) / 4);
	double above = top + edge - y, below = y - (bottom - edge);
	double depth = std::max(above, below);
	if (depth <= 0) return 0;
	return (above > below ? -1 : 1) * FastestScroll * std::min(1.0, depth / edge);
}
