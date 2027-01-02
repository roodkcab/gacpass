#include "LocalizedText.h"
#include "Sidebar.h"
#include "Utf8.h"
#include "VaultPage.h"
#include <algorithm>
#include <cmath>
#include <numbers>

using namespace vl;
using namespace i18n;
using namespace view;

namespace
{
	constexpr double Left = 12, WideWidth = 180, RailWidth = 44;
	constexpr double GroupGap = 10, GroupHeight = 30, RailGroupHeight = 13;
	constexpr double TagText = 40;			// 标签名离行左边的距离
	constexpr double MoreSize = 24, TileSize = 30;
	constexpr double EditHeight = 26;
	const std::string TagDrag = "tag", EditId = "side.edit";

	std::string GetId(const WString& id) { return "side." + ToUtf8(id); }
}

Sidebar::Sidebar(Ui& _ui, Toast& _toast, Menu& _menu, TagUndo& _undo, EntryTags& _entries, Ptr<gacpass::ITagViewModel> _tags)
	: ui(_ui)
	, toast(_toast)
	, menu(_menu)
	, undo(_undo)
	, entries(_entries)
	, tags(_tags)
	, field(_ui, Font::Regular, 14)
{
	field.enter = [this] { ui.ReleaseFocus(); };
	field.cancel = [this]
	{
		editing = {};
		ui.ReleaseFocus();
	};
	field.blur = [this] { Commit(); };
}

bool Sidebar::IsWide() const
{
	return ui.window.w >= breakpoint::IconRail;
}

/***********************************************************************
内容
***********************************************************************/

void Sidebar::Reload()
{
	rows = tags->GetTags();
	groups = tags->GetGroups();
	filter = tags->GetFilter();
	total = tags->GetTotalCount();
	untagged = tags->GetUntaggedCount();
}

void Sidebar::Clear()
{
	editing = {};
	field.SetText(L"");
	dragged = L"";
	rows.clear();
	groups.clear();
	filter = {};
	total = untagged = 0;
	hint = L"";
}

void Sidebar::Edit(Editing::Kind kind, const WString& id, const WString& name)
{
	auto start = [this, kind, id, name]
	{
		editing = { kind, id };
		field.SetText(name);
		ui.Focus(EditId);
		field.SelectAll();
	};
	if (IsWide()) start();
	else showEntries(false, start);
}

void Sidebar::Commit()
{
	auto [kind, id] = std::exchange(editing, {});
	auto text = field.GetText();
	switch (kind)
	{
	case Editing::Kind::None:
		break;
	case Editing::Kind::NewTag:
		if (tags->HasTag(text, id)) toast.Show([] { return T(Id::NameTaken); }, 2400, false);
		else tags->AddTag(text, id);
		break;
	case Editing::Kind::NewGroup:
		{
			auto group = tags->AddGroup(text);
			if (group != L"" && id != L"") tags->MoveTag(id, group, L"");
		}
		break;
	case Editing::Kind::RenameTag:
		tags->RenameTag(id, text);
		undo.Offer();
		break;
	case Editing::Kind::RenameGroup:
		tags->RenameGroup(id, text);
		break;
	}
	ui.Invalidate();
}

void Sidebar::Show(bool on, std::function<void()> action)
{
	showEntries(on, std::move(action));
}

/***********************************************************************
菜单
***********************************************************************/

void Sidebar::OpenTagMenu(const WString& id, const std::string& owner, const Rect& rect)
{
	auto tag = std::ranges::find(rows, id, &gacpass::Tag::id);
	if (tag == rows.end()) return;
	using Kind = MenuItem::Kind;
	std::vector<MenuItem> items;
	items.push_back({ .text = T(Id::Rename), .click = [this, id, name = tag->name] { Edit(Editing::Kind::RenameTag, id, name); } });
	items.push_back({ .kind = Kind::Caption, .text = T(Id::Color) });
	std::vector<Color> colors;
	for (auto& tile : ui.palette->tiles) colors.push_back(tile.fg);
	items.push_back({ .kind = Kind::Colors, .colors = colors, .current = static_cast<size_t>(tag->color), .pick = [this, id](size_t color) { tags->SetTagColor(id, color); } });
	items.push_back({ .kind = Kind::Line });
	items.push_back({ .kind = Kind::Caption, .text = T(Id::Group) });
	auto move = [&](const WString& group, const WString& name)
	{
		bool current = tag->group == group;
		items.push_back({ .text = name, .click = [=, this]
		{
			if (current) return;
			tags->MoveTag(id, group, L"");
			undo.Offer();
		}, .checked = current });
	};
	move(L"", T(Id::Ungrouped));
	for (auto& group : groups) move(group.id, group.name);
	items.push_back({ .text = T(Id::CreateGroup), .click = [this, id] { Edit(Editing::Kind::NewGroup, id); } });
	items.push_back({ .kind = Kind::Line });
	items.push_back({ .text = T(Id::DeleteTag), .click = [this, id]
	{
		tags->RemoveTag(id);
		undo.Offer();
	} });
	menu.Open({ rect.x, rect.Bottom() + 4 }, owner, std::move(items));
}

void Sidebar::OpenGroupMenu(const WString& id, const std::string& owner, const Rect& rect)
{
	auto group = std::ranges::find(groups, id, &gacpass::TagGroup::id);
	if (group == groups.end()) return;
	std::vector<MenuItem> items;
	items.push_back({ .text = T(Id::CreateHere), .click = [this, id, collapsed = group->collapsed]
	{
		if (collapsed) tags->SetCollapsed(id, false);
		Edit(Editing::Kind::NewTag, id);
	} });
	items.push_back({ .text = T(Id::Rename), .click = [this, id, name = group->name] { Edit(Editing::Kind::RenameGroup, id, name); } });
	items.push_back({ .text = T(Id::MoveUp), .click = [this, id] { tags->MoveGroup(id, true); } });
	items.push_back({ .text = T(Id::MoveDown), .click = [this, id] { tags->MoveGroup(id, false); } });
	items.push_back({ .kind = MenuItem::Kind::Line });
	items.push_back({ .text = T(Id::Dissolve), .click = [this, id]
	{
		tags->RemoveGroup(id);
		undo.Offer();
	} });
	menu.Open({ rect.x, rect.Bottom() + 4 }, owner, std::move(items));
}

void Sidebar::OpenNewMenu(const Rect& rect)
{
	std::vector<MenuItem> items;
	items.push_back({ .text = T(Id::NewTag), .click = [this] { Edit(Editing::Kind::NewTag, L""); } });
	items.push_back({ .text = T(Id::NewGroup), .click = [this] { Edit(Editing::Kind::NewGroup, L""); } });
	menu.Open({ rect.x, rect.Bottom() + 4 }, "side.new", std::move(items));
}

/***********************************************************************
画面
***********************************************************************/

void Sidebar::Build(bool devicesShown, vint deviceCount)
{
	bool wide = IsWide();
	if (!ui.drawing) hint = L"";
	if (wide) ui.Text(T(Id::App), 62, 16, 44, { Font::SemiBold, 16, ui.palette->ink, -0.02 });
	double bottom = ui.window.h - (wide ? 116 : 212);
	// 四周留出焦点框的位置
	BuildTree({ 4, 72, (wide ? WideWidth : RailWidth) + 16, bottom - 72 }, !devicesShown);
	BuildFooter(devicesShown, deviceCount);
}

Silk::Stop Sidebar::GetStop() const
{
	return { "nav", { selected.x + 10, selected.Bottom(), selected.w - 20, 0 }, 0, Silk::Kind::Nav };
}

Rect Sidebar::Next(const std::string& id, double height, double margin)
{
	double y = ui.Animate((IsWide() ? "wide." : "rail.") + id, offset + margin, motion::Selection);
	offset += margin + height;
	return { Left, top + y, IsWide() ? WideWidth : RailWidth, height };
}

void Sidebar::BuildTree(const Rect& viewport, bool highlight)
{
	bool wide = IsWide();
	double height = wide ? 36 : 44;
	top = ui.BeginScroll("side", viewport);
	offset = 4;

	bool all = filter.tags.empty() && filter.group == L"" && !filter.untagged;
	auto rect = Next("side.all", height);
	if (all) selected = rect;
	PlainRow("side.all", rect, T(Id::All), total, highlight && all, [this, all] { Show(all, [this] { tags->ShowAll(); }); });
	DropTag("side.all", rect, L"", L"");

	auto add = [&](const WString& group)
	{
		size_t count = 0;
		for (size_t i = 0; i < rows.size(); i++)
		{
			if (rows[i].group != group) continue;
			TagRow(i, highlight);
			count++;
		}
		if (IsEditing(Editing::Kind::NewTag, group))
		{
			EditRow(Next(EditId, height));
			count++;
		}
		return count > 0;
	};
	add(L"");
	for (auto& group : groups)
	{
		GroupRow(group, highlight);
		if (group.collapsed || add(group.id)) continue;
		auto id = GetId(group.id) + ".add";
		rect = Next(id, height);
		AddRow(id, rect, T(Id::NewTag), [this, group = group.id] { Edit(Editing::Kind::NewTag, group); });
		DropTag(id, rect, group.id, L"");
	}
	if (editing.kind == Editing::Kind::NewGroup) EditRow(Next(EditId, height, GroupGap));

	bool none = !rows.empty() && untagged > 0;
	if (none)
	{
		rect = Next("side.none", height, GroupGap);
		bool on = filter.untagged;
		if (on) selected = rect;
		PlainRow("side.none", rect, T(Id::Untagged), untagged, highlight && on, [this, on] { Show(on, [this] { tags->ShowUntagged(); }); }, true);
	}
	rect = Next("side.new", height, none ? 0 : GroupGap);
	AddRow("side.new", rect, T(Id::NewItem), [this, rect] { OpenNewMenu(rect); });
	ui.EndScroll(top + offset + 8);
}

void Sidebar::BuildFooter(bool devicesShown, vint deviceCount)
{
	auto& p = *ui.palette;
	bool wide = IsWide();
	double bottom = ui.window.h, height = wide ? 36 : 44;
	Rect devices{ Left, bottom - (wide ? 104 : 200), wide ? WideWidth : RailWidth, height };
	ui.Box({ devices.x, devices.y - 8, devices.w, 1 }, 0, p.line);
	PlainRow("side.devices", devices, T(Id::Devices), deviceCount, devicesShown, openDevices);

	// 宽的时候排成一行，窄的时候排成一列
	auto place = [&](int i) { return wide ? Point{ Left + i * 46, bottom - 60 } : Point{ Left, bottom - 60 - (2 - i) * 46 }; };
	ui.IconButton("theme", place(0).x, place(0).y, Icon::Theme, p.bg, toggleTheme);
	ui.IconButton("lock", place(1).x, place(1).y, Icon::Lock, p.bg, lock);
	ui.IconButton("gear", place(2).x, place(2).y, Icon::Gear, p.bg, openSettings);
}

Color Sidebar::Background(const std::string& id, const Rect& rect, bool current, bool hovered)
{
	auto& p = *ui.palette;
	double on = ui.Animate(id + ".on", current, motion::Hover), over = ui.Animate(id + ".hover", hovered, motion::Hover);
	ui.Box(rect, radius::Button, p.hover.Alpha(std::max(on, over * 0.5)));
	ui.FocusRing(id, rect, radius::Button);
	return Mix(p.sub, p.ink, on);
}

void Sidebar::DropMark(const std::string& id, const Rect& rect)
{
	if (!ui.drag.IsOver(id)) return;
	auto& p = *ui.palette;
	ui.Box(rect, radius::Button, Mix(p.bg, p.accent, 0.12));
	ui.canvas.Stroke(Path::Round(rect.Inset(0.75), radius::Button - 0.75), p.accent, 1.5);
}

void Sidebar::DropTag(const std::string& id, const Rect& rect, const WString& group, const WString& before)
{
	if (ui.drag.GetKind() != TagDrag) return;
	ui.DropTarget(id, rect, [this, group, before]
	{
		tags->MoveTag(dragged, group, before);
		undo.Offer();
	});
}

void Sidebar::Tile(const Rect& rect, const WString& text, const Color& background, const Color& color)
{
	Rect tile{ rect.Center().x - TileSize / 2, rect.Center().y - TileSize / 2, TileSize, TileSize };
	ui.Box(tile, 9, background);
	ui.TextCenter(text, tile.Center().x, tile.y, tile.h, { Font::SemiBold, 13, color });
}

void Sidebar::DashedTile(const Rect& rect)
{
	auto& p = *ui.palette;
	ui.DashedBorder({ rect.Center().x - TileSize / 2, rect.Center().y - TileSize / 2, TileSize, TileSize }, 9, Mix(p.line, p.sub, 0.3));
}

void Sidebar::Hint(const std::string& id, const Rect& rect, const WString& text)
{
	if (IsWide() || ui.drawing || !(ui.IsHovered(id) || ui.drag.IsOver(id))) return;
	hint = text;
	hintRow = rect;
}

void Sidebar::PlainRow(const std::string& id, const Rect& rect, const WString& name, vint count, bool current, std::function<void()> click, bool dashed)
{
	auto& p = *ui.palette;
	ui.Hit(id, rect, std::move(click));
	auto color = Background(id, rect, current, ui.IsHovered(id));
	DropMark(id, rect);
	Hint(id, rect, name);
	if (!IsWide())
	{
		if (dashed) DashedTile(rect);
		Tile(rect, dashed ? WString(L"–") : name.Sub(0, TextBoundary(name, 1)), p.bg.Alpha(0), color);
		return;
	}
	TextStyle number{ Font::Regular, 13, p.sub };
	auto text = itow(count);
	ui.Text(name, rect.x + 12, rect.y, rect.h, { Font::Medium, 14, color });
	ui.TextRight(text, rect.Right() - 12, rect.y, rect.h, number);
}

void Sidebar::AddRow(const std::string& id, const Rect& rect, const WString& name, std::function<void()> click)
{
	auto& p = *ui.palette;
	bool wide = IsWide();
	ui.Hit(id, rect, std::move(click));
	auto color = Background(id, rect, false, ui.IsHovered(id) || menu.IsOpen(id));
	DropMark(id, rect);
	Hint(id, rect, name);
	DrawIcon(ui.canvas, Icon::Plus, wide ? rect.x + 10 : rect.Center().x - 10, rect.Center().y - 10, color, p.bg);
	if (wide) ui.Text(name, rect.x + TagText, rect.y, rect.h, { Font::Medium, 14, color });
}

bool Sidebar::MoreButton(const std::string& owner, const Rect& rect, std::function<void(const std::string&, const Rect&)> open)
{
	auto& p = *ui.palette;
	auto id = owner + ".more";
	Rect button{ rect.Right() - 6 - MoreSize, rect.Center().y - MoreSize / 2, MoreSize, MoreSize };
	// 不显示时也登记，键盘能走到
	ui.Hit(id, button, [=] { open(id, button); });
	bool focused = ui.IsTabbing() && (ui.IsFocused(owner) || ui.IsFocused(id));
	if (!focused && !ui.IsHovered(owner) && !ui.IsHovered(id) && !menu.IsOpen(owner) && !menu.IsOpen(id)) return false;
	bool active = ui.IsHovered(id) || menu.IsOpen(id);
	if (active) ui.Box(button, 7, p.line);
	for (int i = -1; i <= 1; i++) ui.canvas.Fill(Path::Circle(button.Center().x + i * 4.5, button.Center().y, 1.3), active ? p.ink : p.sub);
	ui.FocusRing(id, button.Inset(2), 7);
	return true;
}

void Sidebar::TagRow(size_t index, bool highlight)
{
	auto& tag = rows[index];
	auto& p = *ui.palette;
	auto id = GetId(tag.id);
	bool wide = IsWide();
	auto rect = Next(id, wide ? 36 : 44);
	bool editingThis = IsEditing(Editing::Kind::RenameTag, tag.id);
	if (editingThis) EditRow(rect);
	if (editingThis && wide) return;

	bool on = std::ranges::contains(filter.tags, tag.id);
	if (on) selected = rect;
	auto& region = ui.Hit(id, rect, [this, id = tag.id, only = on && filter.tags.size() == 1]
	{
		bool combine = ui.IsCombining();
		Show(only && !combine, [=, this] { tags->ShowTag(id, combine); });
	});
	region.menu = [=, this, tagId = tag.id](const Point&) { OpenTagMenu(tagId, id, rect); };
	region.lift = [this, tag]
	{
		dragged = tag.id;
		ui.drag.Lift(TagDrag, [this, tag](const Point& mouse)
		{
			auto& p = *ui.palette;
			TextStyle style{ Font::Medium, 14, p.ink };
			Rect ghost{ mouse.x + 12, mouse.y + 8, std::min<double>(WideWidth, ui.canvas.Measure(tag.name, style) + 42), 32 };
			ui.SetTopBounds(ghost);
			ui.Box(ghost, radius::Button, p.card, p.accent);
			ui.Box({ ghost.x + 12, ghost.y + 11, 10, 10 }, 4, p.tiles[tag.color].fg);
			ui.Text(tag.name, ghost.x + 30, ghost.y, ghost.h, style, ghost.w - 42);
		});
	};
	Hint(id, rect, tag.label);
	auto color = Background(id, rect, highlight && on, ui.IsHovered(id) || ui.IsHovered(id + ".more") || menu.IsOpen(id) || menu.IsOpen(id + ".more"));

	auto& tile = p.tiles[tag.color];
	bool entry = ui.drag.GetKind() == EntryTags::DragKind;
	if (entry)
	{
		ui.DropTarget(id, rect, [this, id = tag.id] { entries.Drop(id); });
		DropMark(id, rect);
	}
	else if (ui.drag.GetKind() == TagDrag && tag.id != dragged)
	{
		// 上半行排到它前面，下半行排到它后面
		WString after;
		for (size_t i = index + 1; i < rows.size() && after == L""; i++)
		{
			if (rows[i].group == tag.group && rows[i].id != dragged) after = rows[i].id;
		}
		auto mark = [&](const std::string& target, double y, double line, const WString& before)
		{
			DropTag(target, { rect.x, y, rect.w, rect.h / 2 }, tag.group, before);
			if (!ui.drag.IsOver(target)) return;
			ui.Box(rect, radius::Button, Mix(p.bg, p.accent, 0.12));
			ui.Box({ rect.x + 4, line - 1, rect.w - 8, 2 }, 1, p.accent);
			if (!wide && !ui.drawing)
			{
				hint = tag.label;
				hintRow = rect;
			}
		};
		mark(id + ".before", rect.y, rect.y + 1, tag.id);
		mark(id + ".after", rect.Center().y, rect.Bottom() - 1, after);
	}

	if (!wide)
	{
		Tile(rect, GetInitial(tag.name), tile.bg, tile.fg);
		return;
	}
	ui.Box({ rect.x + 15, rect.Center().y - 5, 10, 10 }, 4, tile.fg);
	bool more = MoreButton(id, rect, [this, tagId = tag.id](auto& owner, auto& button) { OpenTagMenu(tagId, owner, button); });
	TextStyle number{ Font::Regular, 13, p.sub };
	auto count = itow(tag.count);
	if (!more) ui.TextRight(count, rect.Right() - 12, rect.y, rect.h, number);
	double right = more ? 6 + MoreSize : 12 + ui.canvas.Measure(count, number);
	ui.Text(tag.name, rect.x + TagText, rect.y, rect.h, { Font::Medium, 14, color }, rect.w - TagText - right - 8);
}

void Sidebar::GroupRow(const gacpass::TagGroup& group, bool highlight)
{
	auto& p = *ui.palette;
	auto id = GetId(group.id);
	if (!IsWide())
	{
		auto rect = Next(id, RailGroupHeight);
		ui.Box({ rect.Center().x - 12, rect.Center().y - 0.5, 24, 1 }, 0, p.line);
		if (IsEditing(Editing::Kind::RenameGroup, group.id)) EditRow(rect);
		return;
	}
	auto rect = Next(id, GroupHeight, GroupGap);
	if (IsEditing(Editing::Kind::RenameGroup, group.id)) return EditRow(rect);

	auto fold = id + ".fold";
	Rect arrow{ rect.x + 4, rect.y + 4, 22, 22 }, name{ arrow.Right(), rect.y, rect.Right() - arrow.Right(), rect.h };
	bool on = filter.group == group.id;
	if (on) selected = rect;
	auto openMenu = [this, groupId = group.id](const std::string& owner, const Rect& at) { OpenGroupMenu(groupId, owner, at); };
	ui.Hit(fold, arrow, [this, id = group.id, collapsed = group.collapsed] { tags->SetCollapsed(id, !collapsed); }).menu = [=](const Point&) { openMenu(id, rect); };
	ui.Hit(id, name, [this, id = group.id, on] { Show(on, [=, this] { tags->ShowGroup(id); }); }).menu = [=](const Point&) { openMenu(id, rect); };
	DropTag(id, rect, group.id, L"");
	DropMark(id, rect);

	double hover = ui.Animate(id + ".hover", ui.IsHovered(id) || ui.IsHovered(id + ".more"), motion::Hover);
	auto color = Mix(Mix(p.sub, p.ink, hover), p.accent, ui.Animate(id + ".on", highlight && on, motion::Hover));
	ui.canvas.Save();
	ui.canvas.Translate(arrow.Center().x, arrow.Center().y);
	// 折叠时箭头转向右边
	double angle = ui.Animate(fold, group.collapsed ? -std::numbers::pi / 2 : 0, motion::Selection);
	auto turn = [&](double x, double y) { return Point{ x * std::cos(angle) - y * std::sin(angle), x * std::sin(angle) + y * std::cos(angle) }; };
	Point a = turn(-3.5, -1.75), b = turn(0, 1.75), c = turn(3.5, -1.75);
	Path chevron;
	chevron.Move(a.x, a.y).Line(b.x, b.y).Line(c.x, c.y);
	ui.canvas.Stroke(chevron, Mix(color, p.ink, ui.Animate(fold + ".hover", ui.IsHovered(fold), motion::Hover)), 1.5);
	ui.canvas.Restore();
	ui.FocusRing(fold, arrow.Inset(2), 6);

	MoreButton(id, rect, openMenu);
	ui.Text(group.name, rect.x + 30, rect.y, rect.h, { Font::Medium, 13, color }, rect.w - 30 - MoreSize - 14);
	ui.FocusRing(id, name.Inset(2), 6);
}

void Sidebar::EditRow(const Rect& rect)
{
	editRow = rect;
	if (IsWide()) EditBox({ rect.x + 6, rect.Center().y - EditHeight / 2, rect.w - 12, EditHeight });
	// 改名时色块还在原处，新建的先画一个虚框占住位置
	else if (editing.kind == Editing::Kind::NewTag || editing.kind == Editing::Kind::NewGroup) DashedTile(rect);
}

void Sidebar::EditBox(const Rect& box)
{
	InputStyle style;
	style.placeholder = editing.kind == Editing::Kind::NewGroup || editing.kind == Editing::Kind::RenameGroup ? T(Id::GroupName) : T(Id::TagName);
	style.left = style.right = 9;
	style.radius = 7;
	style.focusRing = false;
	ui.Input(EditId, field, box, style);
	ui.canvas.Stroke(Path::Round(box.Inset(0.5), 6.5), ui.palette->accent, 1);
}

void Sidebar::BuildOverlay()
{
	if (IsWide() || editing.kind == Editing::Kind::None) return;
	Rect frame{ Left + RailWidth + 4, std::clamp(editRow.Center().y - 21, 72.0, ui.window.h - 50), WideWidth, 42 };
	Menu::DrawFrame(ui, frame);
	EditBox(frame.Inset(6));
}

void Sidebar::BuildTop()
{
	if (hint == L"") return;
	auto& p = *ui.palette;
	TextStyle style{ Font::Regular, 13, p.ink };
	Rect rect{ hintRow.Right() + 8, hintRow.Center().y - 15, std::min(280.0, ui.canvas.Measure(hint, style) + 24), 30 };
	ui.SetTopBounds(rect);
	ui.Box(rect, 9, p.card, p.line);
	ui.Text(hint, rect.x + 12, rect.y, rect.h, style, rect.w - 24);
}
