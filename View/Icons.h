#pragma once
#include "Canvas.h"

namespace view
{
	enum class Icon { Theme, Lock, Gear, Search, Plus, Back, Edit, Trash, Copy, Eye, History, Arrow, Minus, Chevron, Computer, Browser, Broadcast, Connect, More, Regenerate, Sliders };

	// background 是图标所在处的底色，供互相遮挡的部分使用
	void DrawIcon(Canvas& canvas, Icon icon, double x, double y, const Color& color, const Color& background);
}
