#pragma once
#include "Ui.h"

namespace view
{
	struct MenuItem
	{
		enum class Kind { Action, Caption, Line, Colors };

		Kind kind = Kind::Action;
		vl::WString text;
		std::function<void()> click;
		bool checked = false;
		// 一排颜色，选了之后菜单不关
		std::vector<Color> colors;
		size_t current = 0;
		std::function<void(size_t)> pick;
	};

	// 弹出的菜单，同时只有一个。不知道自己用在哪里
	class Menu
	{
	public:
		Menu(Ui& _ui) : ui(_ui) {}

		// at 是菜单的左上角，放不下时往里挪。用键盘关掉后焦点回到 owner
		void Open(const Point& _at, const std::string& _owner, std::vector<MenuItem> _items);
		void Close();
		// 锁定时用，不管焦点
		void Clear() { items.clear(); }
		// 是不是由 owner 打开的
		bool IsOpen(const std::string& _owner) const { return !items.empty() && owner == _owner; }
		void BuildTop();

		// 弹出内容的外框
		static void DrawFrame(Ui& ui, const Rect& rect);

	private:
		Ui& ui;
		Point at;
		std::string owner;
		std::vector<MenuItem> items;
	};
}
