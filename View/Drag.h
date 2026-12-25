#pragma once
#include "Canvas.h"
#include <functional>
#include <string>
#include <vector>

namespace view
{
	// 拖放。只管按下、移动和松手，不知道拖的是什么：来源给出种类和跟着鼠标走的图形，目标给出范围和松手时做什么
	class Drag
	{
	public:
		using Draw = std::function<void(const Point&)>;

		// 按在能拖的东西上，lift 在真正拖起来时调用，里面调用 Lift
		void Press(const Point& p, std::function<void()> lift);
		void Lift(const std::string& _kind, Draw _ghost);
		// 返回 true 表示这次移动属于拖动
		bool Move(const Point& p);
		// 松手。返回 true 表示刚才在拖动，不算点击
		bool Release(const Point& p);
		void Cancel();

		// 正在拖的东西的种类，没有拖动时为空
		const std::string& GetKind() const { return kind; }
		bool IsActive() const { return kind != ""; }

		// 每次布局重新登记目标，后登记的盖住先登记的
		void ClearTargets();
		void AddTarget(const std::string& id, const Rect& rect, std::function<void()> drop);
		bool IsOver(const std::string& id) const;
		void DrawGhost() const;

		// 拖到滚动区上下边缘或外面时的滚动速度，像素每毫秒
		static double GetScrollSpeed(double y, double top, double bottom);

	private:
		struct Target
		{
			std::string id;
			Rect rect;
			std::function<void()> drop;
		};

		const Target* Find(const Point& p) const;

		std::function<void()> lift;
		Point pressed, mouse;
		std::string kind;
		Draw ghost;
		std::vector<Target> targets;
	};
}
