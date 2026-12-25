#include "Menu.h"
#include <algorithm>
#include <cmath>

using namespace vl;
using namespace view;

namespace
{
	constexpr double Padding = 6, RowHeight = 34, CaptionHeight = 26, LineHeight = 13, ColorsHeight = 32;
	constexpr double ColorSize = 16, ColorPitch = 23;
	constexpr double MinWidth = 190, MaxWidth = 280, Margin = 8;

	double GetHeight(const MenuItem& item)
	{
		switch (item.kind)
		{
		case MenuItem::Kind::Caption: return CaptionHeight;
		case MenuItem::Kind::Line: return LineHeight;
		case MenuItem::Kind::Colors: return ColorsHeight;
		default: return RowHeight;
		}
	}

	std::string GetId(size_t index) { return "menu." + std::to_string(index); }
}

void Menu::DrawFrame(Ui& ui, const Rect& rect)
{
	ui.Box(rect, radius::Row, ui.palette->card, ui.palette->line);
}

void Menu::Open(const Point& _at, const std::string& _owner, std::vector<MenuItem> _items)
{
	at = _at;
	owner = _owner;
	items = std::move(_items);
	if (ui.IsTabbing()) ui.Focus(GetId(0));
	ui.Invalidate();
}

void Menu::Close()
{
	if (items.empty()) return;
	items.clear();
	if (ui.IsTabbing()) ui.Focus(owner);
	ui.Invalidate();
}

void Menu::BuildTop()
{
	if (items.empty()) return;
	auto& p = *ui.palette;
	TextStyle style{ Font::Regular, 14, p.ink }, caption{ Font::Regular, 13, p.sub };
	double width = MinWidth, height = Padding * 2;
	for (auto& item : items)
	{
		if (item.kind == MenuItem::Kind::Action) width = std::max(width, ui.canvas.Measure(item.text, style) + (Padding + 10) * 2 + 24);
		if (item.kind == MenuItem::Kind::Colors) width = std::max(width, item.colors.size() * ColorPitch + Padding * 2 + 14);
		height += GetHeight(item);
	}
	width = std::ceil(std::min(width, MaxWidth));
	height = std::min(height, ui.window.h - Margin * 2);
	Rect frame{ std::clamp(at.x, Margin, std::max(Margin, ui.window.w - width - Margin)), std::clamp(at.y, Margin, ui.window.h - height - Margin), width, height };

	// 点别处只关菜单，不碰下面的控件
	ui.SetTopBounds(ui.window);
	ui.BeginModal();
	ui.OnEscape([this] { Close(); });
	auto& outside = ui.Hit("menu.outside", ui.window, [this] { Close(); });
	outside.focusable = false;
	outside.menu = [this](const Point&) { Close(); };
	ui.Hit("menu", frame, {}).focusable = false;

	DrawFrame(ui, frame);
	auto viewport = frame.Inset(1);
	double y = ui.BeginScroll("menu", viewport) + Padding - 1;
	for (size_t i = 0; i < items.size(); i++)
	{
		auto& item = items[i];
		auto id = GetId(i);
		Rect row{ frame.x + Padding, y, width - Padding * 2, GetHeight(item) };
		double x = row.x + 10;
		switch (item.kind)
		{
		case MenuItem::Kind::Caption:
			ui.Text(item.text, x, y, CaptionHeight, caption, row.w - 20);
			break;
		case MenuItem::Kind::Line:
			ui.Box({ row.x + 4, y + LineHeight / 2 - 0.5, row.w - 8, 1 }, 0, p.line);
			break;
		case MenuItem::Kind::Colors:
			for (size_t c = 0; c < item.colors.size(); c++)
			{
				auto color = id + "." + std::to_string(c);
				Rect box{ x + c * ColorPitch, y + (ColorsHeight - ColorSize) / 2, ColorSize, ColorSize };
				ui.Hit(color, box.Inset(-3), [this, i, c]
				{
					items[i].current = c;
					auto pick = items[i].pick;
					pick(c);
				});
				ui.Box(box, 6, item.colors[c]);
				if (item.current == c) ui.canvas.Stroke(Path::Round(box.Inset(-3), 9), p.ink, 1.6);
				ui.FocusRing(color, item.current == c ? box.Inset(-3) : box, 6);
			}
			break;
		case MenuItem::Kind::Action:
			ui.Hit(id, row, [this, i]
			{
				auto click = items[i].click;
				Close();
				click();
			});
			if (ui.IsHovered(id)) ui.Box(row, 7, p.hover);
			ui.Text(item.text, x, y, RowHeight, style, row.w - 20 - 24);
			if (item.checked) DrawCheck(ui.canvas, { { row.Right() - 26, y + 17 }, { row.Right() - 22, y + 21 }, { row.Right() - 13, y + 12 } }, 1, p.accent, 1.8);
			ui.FocusRing(id, row.Inset(2), 7);
			break;
		}
		y += row.h;
	}
	ui.EndScroll(y + Padding - 1);
}
