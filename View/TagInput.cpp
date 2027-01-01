#include "LocalizedText.h"
#include "TagInput.h"
#include "Menu.h"
#include "Utf8.h"
#include <algorithm>
#include <cmath>

using namespace vl;
using namespace i18n;
using namespace view;

namespace
{
	constexpr double Padding = 6, RowHeight = 34;
	constexpr double MinWidth = 190, MaxWidth = 280, MaxHeight = 360, Margin = 8;
	const std::string InputId = "tag.input", ListId = "tag.options";

	std::string GetRowId(const gacpass::Tag& tag)
	{
		return ListId + "." + ToUtf8(tag.id);
	}
}

TagInput::TagInput(Ui& _ui, Ptr<gacpass::ITagViewModel> _tags)
	: ui(_ui)
	, tags(_tags)
	, field(_ui, Font::Regular, 13)
{
	field.changed = [this]
	{
		if (draft) draft->changed();
		options = GetOptions();
		current = 0;
	};
	field.arrow = [this](int step)
	{
		vint count = static_cast<vint>(options.size());
		if (count == 0) return;
		current = (current + count + step) % count;
		// 选中的滚进可见范围
		ui.Reveal(GetRowId(options[current].tag));
	};
	field.enter = [this] { if (current < options.size()) Pick(options[current].tag.id); };
	field.erase = [this] { if (erase) erase(); };
	field.cancel = [this]
	{
		if (draft) Close();
		ui.ReleaseFocus();
	};
	field.blur = [this]
	{
		if (draft) AcceptTypedName();
		Close();
	};
}

void TagInput::Open(const std::string& _owner, Ptr<gacpass::ICode> _code, std::function<void(const WString&)> _pick, Draft* _draft)
{
	draft = _draft;
	owner = _owner;
	code = _code;
	pick = std::move(_pick);
	open = true;
	Restart();
	ui.Focus(InputId);
}

void TagInput::Close()
{
	if (!open) return;
	open = false;
	draft = nullptr;
	code = nullptr;
	pick = {};
	erase = {};
	options.clear();
	field.SetText(L"");
}

void TagInput::Restart()
{
	field.SetText(L"");
	options = GetOptions();
	current = 0;
}

std::vector<TagInput::Option> TagInput::GetOptions()
{
	std::vector<Option> result;
	auto& groups = tags->GetGroups();
	for (auto& tag : tags->Suggest(field.GetText(), draft ? nullptr : code))
	{
		if (draft && std::ranges::contains(draft->own, tag.id, &gacpass::Tag::id)) continue;
		auto group = std::ranges::find(groups, tag.group, &gacpass::TagGroup::id);
		result.push_back({ tag, group == groups.end() ? WString(L"") : group->name });
	}
	if (tags->IsNewName(field.GetText()))
	{
		gacpass::Tag next;
		if (draft)
		{
			next = tags->DraftTag(field.GetText(), draft->own);
			for (auto& tag : draft->own) if (wlower(tag.name) == wlower(next.name)) return result;
		}
		result.push_back({ next, {} });
	}
	return result;
}

void TagInput::AcceptTypedName()
{
#ifdef _WIN32
	if (ui.IsComposing()) return;
#endif
	auto typed = tags->DraftTag(field.GetText(), draft->own);
	auto name = wlower(typed.name);
	auto matches = [&](const gacpass::Tag& tag) { return wlower(tag.name) == name; };
	if (name == L"" || std::ranges::any_of(draft->own, matches)) return;
	// Use the first exact match in sidebar order, even if a partial match is highlighted.
	auto& all = tags->GetTags();
	auto existing = std::ranges::find_if(all, matches);
	draft->own.push_back(existing == all.end() ? typed : *existing);
}

void TagInput::Pick(WString id)
{
	if (draft)
	{
		auto choices = GetOptions();
		auto option = std::ranges::find_if(choices, [&](auto& item) { return item.tag.id == id; });
		if (option == choices.end()) return;
		draft->own.push_back(option->tag);
		draft->changed();
		Restart();
		return;
	}
	if (id == L"") id = tags->AddTag(field.GetText(), L"");
	// 列出之后可能被另一台设备删掉
	else if (!std::ranges::contains(tags->GetTags(), id, &gacpass::Tag::id)) return;
	// 没建成时留着输入的内容，错误由主窗口提示
	if (id == L"") return;
	auto action = pick;
	action(id);
}

void TagInput::Build(double x, double y)
{
	Rect rect{ x, y, Width, Height };
	if (!ui.drawing) box = rect;
	InputStyle style;
	style.placeholder = T(Id::TagName);
	style.left = style.right = 10;
	style.radius = 9;
	style.focusRing = false;
	ui.Input(InputId, field, rect, style);
	ui.canvas.Stroke(Path::Round(rect.Inset(0.5), 8.5), ui.palette->accent, 1);
}

void TagInput::BuildTop()
{
	if (!open || !ui.interactive) return;
	if (!ui.drawing) options = GetOptions();
	if (options.empty()) return;
	current = std::min(current, options.size() - 1);

	auto& p = *ui.palette;
	TextStyle style{ Font::Regular, 14, p.ink }, note{ Font::Regular, 13, p.sub };
	auto getText = [&](const Option& option) { return option.tag.id == L"" ? T(Id::CreateTag, field.GetText()) : option.tag.name; };
	double width = MinWidth;
	for (auto& option : options)
	{
		width = std::max(width, Padding * 2 + 40 + ui.canvas.Measure(getText(option), style) + 16 + ui.canvas.Measure(option.group, note) + 10);
	}
	width = std::ceil(std::min(width, MaxWidth));
	double top = box.Bottom() + 6;
	double height = std::min(options.size() * RowHeight + Padding * 2, MaxHeight);
	double below = (draft ? draft->bottom : ui.window.h) - top - Margin;
	double above = box.y - 6 - Margin;
	if (draft && height > below && above > below)
	{
		height = std::min(height, above);
		top = box.y - 6 - height;
	}
	else height = std::min(height, below);
	Rect frame{ std::clamp(box.x, Margin, std::max(Margin, ui.window.w - width - Margin)), top, width, height };
	ui.SetTopBounds(frame);
	auto& background = ui.Hit(ListId, frame, {});
	background.focusable = false;
	background.keepFocus = true;

	Menu::DrawFrame(ui, frame);
	double y = ui.BeginScroll(ListId, frame.Inset(1)) + Padding - 1;
	for (size_t i = 0; i < options.size(); i++)
	{
		auto& option = options[i];
		auto id = GetRowId(option.tag);
		Rect row{ frame.x + Padding, y, width - Padding * 2, RowHeight };
		auto& region = ui.Hit(id, row, [this, tag = option.tag.id] { Pick(tag); });
		region.focusable = false;
		region.keepFocus = true;
		if (i == current || ui.IsHovered(id)) ui.Box(row, 7, p.hover);
		bool create = option.tag.id == L"";
		if (create) DrawIcon(ui.canvas, Icon::Plus, row.x + 10, y + 7, p.sub, p.card);
		else ui.Box({ row.x + 15, y + RowHeight / 2 - 5, 10, 10 }, 4, p.tiles[option.tag.color].fg);
		double right = row.Right() - 10;
		if (option.group != L"")
		{
			ui.TextRight(option.group, right, y, RowHeight, note);
			right -= ui.canvas.Measure(option.group, note) + 12;
		}
		ui.Text(getText(option), row.x + 40, y, RowHeight, style, right - row.x - 40);
		y += RowHeight;
	}
	ui.EndScroll(y + Padding - 1);
}
