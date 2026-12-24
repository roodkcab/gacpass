#pragma once
#include "Canvas.h"
#include <map>
#include <string>

namespace view
{
	// 锁屏上的圆环标志和绕着输入框跑的亮线，以及解锁动画「抽丝成形」：
	// 圆环抽成一根线，依次画过界面里各个控件的边框，最后绕成左上角的小标志
	class Silk
	{
	public:
		enum class Kind { Box, Divider, Nav };		// 边框；竖线；分类栏里的横线

		struct Stop
		{
			std::string part;
			Rect rect;
			double radius = 0;
			Kind kind = Kind::Box;
		};

		// 以下时间单位都是秒
		void Advance(double seconds);
		// 还需要继续重绘
		bool IsActive() const;

		// 按了一键：加速、变长，只和按键次数有关
		void Key();
		void StartWaiting();
		void Fail();
		// 从左上角回到中间
		void Return();
		// 沿 stops 依次走线，坐标由调用方按控件的实际位置给出
		void Open(const Point& center, const std::vector<Stop>& stops, const Point& corner);
		bool IsOpening() const { return opening >= 0; }
		bool IsOpened() const;
		// 开锁过程中某个控件的不透明度
		double GetOpacity(const std::string& part) const;
		void Reset();

		// pill 是输入框，corner 是左上角小标志的中心
		void DrawLocked(Canvas& canvas, const Palette& palette, const Point& center, const Rect& pill, const Point& corner) const;
		void DrawOpening(Canvas& canvas, const Palette& palette, const Point& center, const Point& corner) const;
		// ring 是圆环留下的比例，angle 是圆环转过的弧度，heat 是变红的程度
		static void DrawMark(Canvas& canvas, const Palette& palette, const Point& center, double size, double ring = 1, double key = 1, double angle = 0, double heat = 0);

	private:
		struct Sample
		{
			double x, y;
			double length;		// 从起点走到这里的长度
		};

		struct Segment
		{
			std::string part;
			size_t from, to;
		};

		double GetHead() const;
		static double GetSettled(double opening);

		double speed = 170, length = 150, position = 0;
		double idle = 0, brightness = 1;
		double angle = 0;
		// 小于 0 表示没有进行
		double waiting = -1, opening = -1, failing = -1, returning = -1;
		std::vector<Sample> samples;
		std::vector<Segment> segments;
	};
}
