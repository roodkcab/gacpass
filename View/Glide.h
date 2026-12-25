#pragma once

namespace view
{
	struct CurvePoint
	{
		double value, slope;
	};

	// 三次贝塞尔缓动曲线，两端固定在 (0,0) 和 (1,1)
	CurvePoint Bezier(double x1, double y1, double x2, double y2, double x);

	// 一个滚动区的位置：滚轮滑行、两端回弹、按下即停。单位是像素和毫秒，时间由调用方给出
	class Glide
	{
	public:
		// 触控板的惯性由系统给出，Momentum 是松手之后的部分
		enum class Source { Wheel, Touch, Momentum };

		double GetPosition() const { return position; }
		double GetLimit() const { return limit; }
		// 正在滑行，或者越过了两端还没弹回
		bool IsMoving() const { return moving || target < 0 || target > limit; }

		// 最远能滚到的位置。变化后目标或当前位置不再有效时立即停在范围内，返回 true
		bool SetLimit(double value);
		void Scroll(double delta, double now, Source source);
		// 立即到位，取消滑行和回弹
		void Jump(double value);
		// 按下鼠标：停在当前位置。返回 true 表示滚得太快，这次点击只用来刹车
		bool Hold();
		// 推进到 now
		void Step(double now);

	private:
		double Bound(double value) const;
		double Unbound(double value) const;
		void Go(double now);

		double limit = 0;
		double position = 0, velocity = 0;
		double target = 0;				// 没有限制在两端之内
		double lastInput = 0;
		bool ignoreMomentum = false;	// 惯性已经碰到边界，剩下的不再理会

		// 从 from 滑到 to
		bool moving = false;
		double from = 0, to = 0, start = 0, duration = 0;
		double x1 = 0, y1 = 0;
	};
}
