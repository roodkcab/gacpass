#include "LocalizedText.h"
#include "EntryTags.h"
#include "Utf8.h"
#include <algorithm>

using namespace vl;
using namespace i18n;
using namespace vl::collections;
using namespace view;

namespace
{
	constexpr double ChipHeight = TagInput::Height, ChipGap = 6, ChipRadius = 9;
	const TextStyle ChipText{ Font::Regular, 13 };
	constexpr const char* BatchInput = "batch";
}

EntryTags::EntryTags(Ui& _ui, TagUndo& _undo, Ptr<gacpass::ICodeBookViewModel> _codeBook, Ptr<gacpass::ITagViewModel> _tags)
	: ui(_ui)
	, undo(_undo)
	, codeBook(_codeBook)
	, tags(_tags)
	, input(_ui, _tags)
{
}

/***********************************************************************
内容
***********************************************************************/

void EntryTags::Reload(const std::vector<WString>& visible)
{
	// 筛掉的条目看不见，不能再对它们操作
	auto hidden = [&](const WString& id) { return !std::ranges::contains(visible, id); };
	std::erase_if(selected, hidden);
	std::erase_if(dragged, hidden);
	if (selected.empty() && input.IsOpen(BatchInput)) input.Close();

	auto& filter = tags->GetFilter();
	filterTags.clear();
	for (auto& id : filter.tags)
	{
		for (auto& tag : tags->GetTags()) if (tag.id == id) filterTags.push_back(tag);
	}
	filterGroup = L"";
	for (auto& group : tags->GetGroups()) if (group.id == filter.group) filterGroup = group.name;
	untagged = filter.untagged;
}

void EntryTags::Clear()
{
	selected.clear();
	dragged.clear();
	filterTags.clear();
	filterGroup = L"";
	untagged = false;
	input.Close();
}

bool EntryTags::IsSelected(const WString& id) const
{
	return std::ranges::contains(selected, id);
}

void EntryTags::Toggle(const WString& id)
{
	if (!std::erase(selected, id)) selected.push_back(id);
}

void EntryTags::ClearSelection()
{
	selected.clear();
}

void EntryTags::Lift(const WString& id, const WString& title)
{
	dragged = IsSelected(id) ? selected : std::vector{ id };
	auto text = dragged.size() == 1 ? title : T(Id::Entries, itow(static_cast<vint>(dragged.size())));
	ui.drag.Lift(DragKind, [this, text](const Point& mouse)
	{
		auto& p = *ui.palette;
		TextStyle style{ Font::Medium, 13, p.ink };
		Rect rect{ mouse.x + 12, mouse.y + 8, std::min(200.0, ui.canvas.Measure(text, style) + 24), 32 };
		ui.SetTopBounds(rect);
		ui.Box(rect, radius::Button, p.card, p.accent);
		ui.Text(text, rect.x + 12, rect.y, rect.h, style, rect.w - 24);
	});
}

void EntryTags::Drop(const WString& tagId)
{
	Apply(dragged, tagId);
	selected.clear();
}

void EntryTags::Apply(const std::vector<WString>& ids, const WString& tagId)
{
	// 期间可能有条目被另一台设备删掉
	std::vector<Ptr<gacpass::ICode>> codes;
	for (auto code : GetLazyList<Ptr<gacpass::ICode>>(codeBook->GetCodes())) if (std::ranges::contains(ids, code->GetId())) codes.push_back(code);
	if (codes.empty()) return;
	tags->TagCodes(codes, tagId);
	undo.Offer();
}

/***********************************************************************
画面
***********************************************************************/

Point EntryTags::Flow::Place(double width)
{
	if (x > left && x + width > right)
	{
		x = left;
		y += ChipHeight + ChipGap;
	}
	Point place{ x, y };
	x += width + ChipGap;
	return place;
}

double EntryTags::Flow::GetBottom() const
{
	return y + ChipHeight;
}

void EntryTags::Chip(const std::string& id, Flow& flow, const WString& text, const Color& background, const Color& color, std::function<void()> remove)
{
	constexpr double Cross = 26;
	auto style = ChipText;
	style.color = color;
	double width = std::min(10 + ui.canvas.Measure(text, style) + Cross, flow.right - flow.left);
	auto [x, y] = flow.Place(width);
	ui.Box({ x, y, width, ChipHeight }, ChipRadius, background);
	ui.Text(text, x + 10, y, ChipHeight, style, width - 10 - Cross);

	Rect button{ x + width - Cross, y, Cross, ChipHeight };
	ui.Hit(id, button, std::move(remove));
	double cx = button.x + 12, cy = button.Center().y;
	Path cross;
	cross.Move(cx - 3.5, cy - 3.5).Line(cx + 3.5, cy + 3.5).Move(cx + 3.5, cy - 3.5).Line(cx - 3.5, cy + 3.5);
	ui.canvas.Stroke(cross, color.Alpha(0.65 + 0.35 * ui.Animate(id, ui.IsHovered(id), motion::Hover)), 1.3);
	ui.FocusRing(id, { cx - 8, cy - 8, 16, 16 }, 5);
}

void EntryTags::AddButton(const std::string& id, Flow& flow, const WString& text, std::function<void()> click)
{
	auto& p = *ui.palette;
	auto style = ChipText;
	double width = ui.canvas.Measure(text, style) + 20;
	auto [x, y] = flow.Place(width);
	Rect rect{ x, y, width, ChipHeight };
	ui.Hit(id, rect, std::move(click));
	double hover = ui.Animate(id, ui.IsHovered(id), motion::Hover);
	style.color = Mix(p.sub, p.ink, hover);
	ui.DashedBorder(rect, ChipRadius, Mix(Mix(p.line, p.sub, 0.3), p.sub, hover));
	ui.Text(text, x + 10, y, ChipHeight, style);
	ui.FocusRing(id, rect, ChipRadius);
}

void EntryTags::Label(Flow& flow, const WString& text)
{
	TextStyle style{ Font::Regular, 13, ui.palette->sub };
	auto [x, y] = flow.Place(ui.canvas.Measure(text, style));
	ui.Text(text, x, y, ChipHeight, style);
}

double EntryTags::DrawDots(const std::vector<gacpass::Tag>& own, double right, double centerY)
{
	constexpr double Size = 7, Pitch = 10;
	constexpr size_t Most = 8;		// 再多就挤掉名称了
	size_t count = std::min(own.size(), Most);
	if (count == 0) return 0;
	double width = count * Pitch - (Pitch - Size);
	for (size_t i = 0; i < count; i++) ui.Box({ right - width + i * Pitch, centerY - Size / 2, Size, Size }, 3, ui.palette->tiles[own[i].color].fg);
	return width;
}

double EntryTags::BuildBar(double x, double y, double width)
{
	auto& p = *ui.palette;
	Flow flow{ x, x + width, x, y };
	double bottom = y;
	if (untagged || filterGroup != L"")
	{
		auto text = untagged ? T(Id::Untagged) : T(Id::AnyIn, filterGroup);
		Chip("filter.other", flow, text, p.hover, p.ink, [this] { filter([this] { tags->ShowAll(); }); });
		bottom = flow.GetBottom();
	}
	for (size_t i = 0; i < filterTags.size(); i++)
	{
		if (i > 0) Label(flow, T(Id::And));
		auto& tag = filterTags[i];
		auto& colors = p.tiles[tag.color];
		Chip("filter." + ToUtf8(tag.id), flow, tag.label, colors.bg, colors.fg, [this, id = tag.id] { filter([this, id] { tags->ShowTag(id, true); }); });
		bottom = flow.GetBottom();
	}
	if (!selected.empty())
	{
		if (bottom > y) flow = { x, x + width, x, bottom + ChipGap };
		Label(flow, T(Id::Selected, itow(static_cast<vint>(selected.size()))));
		if (input.IsOpen(BatchInput))
		{
			auto place = flow.Place(TagInput::Width);
			input.Build(place.x, place.y);
		}
		else
		{
			AddButton("batch.add", flow, T(Id::AddTag), [this]
			{
				input.erase = {};
				input.Open(BatchInput, nullptr, [this](const WString& id)
				{
					Apply(selected, id);
					selected.clear();
					ui.ReleaseFocus();
				});
			});
		}
		TextStyle style{ Font::Regular, 13, Mix(p.sub, p.ink, ui.Animate("batch.cancel", ui.IsHovered("batch.cancel"), motion::Hover)) };
		double length = ui.canvas.Measure(T(Id::Cancel), style);
		auto place = flow.Place(length);
		Rect rect{ place.x, place.y, length, ChipHeight };
		ui.Hit("batch.cancel", rect.Inset(-2), [this] { ClearSelection(); });
		ui.Text(T(Id::Cancel), rect.x, rect.y, rect.h, style);
		ui.Box({ rect.x, rect.Bottom() - 6, rect.w, 1 }, 0, style.color);
		ui.FocusRing("batch.cancel", rect, 5);
		ui.OnEscape([this] { ClearSelection(); });
		bottom = flow.GetBottom();
	}
	return bottom - y;
}

double EntryTags::BuildChips(Ptr<gacpass::ICode> code, const std::vector<gacpass::Tag>& own, double x, double y, double width, TagInput::Draft* draft)
{
	Flow flow{ x, x + width, x, y };
	auto remove = [this, code, draft](size_t index, const WString& id)
	{
		if (!draft) return tags->SetTagged(code, id, false);
		draft->own.erase(draft->own.begin() + index);
		draft->changed();
	};
	for (size_t i = 0; i < own.size(); i++)
	{
		auto& tag = own[i];
		auto& colors = ui.palette->tiles[tag.color];
		auto id = draft ? "edit.chip." + std::to_string(i) : "chip." + ToUtf8(tag.id);
		Chip(id, flow, tag.label, colors.bg, colors.fg, [remove, i, id = tag.id] { remove(i, id); });
	}
	auto owner = code ? ToUtf8(code->GetId()) : std::string();
	if (code && input.IsOpen(owner))
	{
		auto place = flow.Place(TagInput::Width);
		input.Build(place.x, place.y);
	}
	else
	{
		AddButton("chip.add", flow, T(Id::PlusTag), [this, code, owner, draft, remove]
		{
			input.erase = [this, code, draft, remove]
			{
				auto current = draft ? draft->own : tags->GetCodeTags(code);
				if (!current.empty()) remove(current.size() - 1, current.back().id);
			};
			input.Open(owner, code, [this, code](const WString& id)
			{
				tags->SetTagged(code, id, true);
				input.Restart();
			}, draft);
		});
	}
	return flow.GetBottom() - y;
}
