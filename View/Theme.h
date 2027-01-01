#pragma once
#include <cstdint>
#include <filesystem>
#include <string>

namespace view
{
	// 颜色、圆角、动效时长只在这里和 Theme.cpp 里定义

	struct Color
	{
		double r = 0, g = 0, b = 0, a = 1;

		Color() = default;
		// 0xRRGGBB
		constexpr Color(uint32_t rgb)
			: r(((rgb >> 16) & 255) / 255.0), g(((rgb >> 8) & 255) / 255.0), b((rgb & 255) / 255.0) {}
		Color Alpha(double value) const { auto c = *this; c.a *= value; return c; }
	};

	Color Mix(const Color& from, const Color& to, double t);

	struct Palette
	{
		bool dark;
		Color bg, panel, card, field, hover, line;
		Color ink, inkHover, inverse, sub;
		Color accent, gradient1, gradient2, warn;
		Color digit, symbol;
		struct Tile { Color bg, fg; } tiles[8];

		// 解锁动画的线头
		const Color& Tip() const { return dark ? ink : gradient1; }
	};

	const Palette& GetPalette(bool dark);

	namespace radius
	{
		constexpr double Button = 10, Input = 10, Icon = 11, Row = 12, Card = 14, Panel = 16;
	}

	// 毫秒
	namespace motion
	{
		constexpr double UnlockTotal = 1700, UnlockThread = 1600;
		constexpr double LockMarkReturn = 420, LockFade = 180, LockForm = 160;
		constexpr double CopyRing = 300, CopyCheck = 180, CopyCheckDelay = 200, CopyShown = 1600;
		constexpr double CodeRoll = 320, CodeRollStagger = 28;
		constexpr double Selection = 260, Expand = 280, Hover = 140, Fade = 240, Switch = 220;
		constexpr double EditPanel = 320, DevicePanel = 360, Toast = 320;
		constexpr double PairPulse = 1600, PairEnter = 320, PairBack = 260, PairFresh = 2200, PairExpand = 200;
		constexpr double PairJoin = 620, PairCheck = 260, PairCheckDelay = 480;
		constexpr double Shake = 320, SettleStep = 24, RevealStep = 18;
	}

	// 窗口宽度小于它们时换一种布局
	namespace breakpoint
	{
		constexpr double IconRail = 1000, TwoScreens = 820, Compact = 560;
	}

	// 深浅色在解锁之前就要用，所以单独存成一个文件，不进保险库
	bool LoadDarkTheme(const std::filesystem::path& dataDir);
	void SaveDarkTheme(const std::filesystem::path& dataDir, bool dark);
}
