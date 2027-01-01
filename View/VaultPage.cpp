#include "VaultPage.h"
#include "Messages.h"
#include "Totp.h"
#include "Utf8.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <numbers>

using namespace vl;
using namespace i18n;
using namespace vl::collections;
using namespace view;

namespace
{
	constexpr double RowPitch = 62, RowHeight = 60;

	int64_t NowMilliseconds()
	{
		using namespace std::chrono;
		return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
	}
}

const Color& view::GetCharColor(const Palette& palette, wchar_t c)
{
	if (c == L'\x2022') return palette.sub;
	if (c >= L'0' && c <= L'9') return palette.digit;
	if ((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || c > 127) return palette.ink;
	return palette.symbol;
}

size_t view::GetTile(const std::string& id)
{
	// FNV-1a，插件弹窗里用同样的算法，颜色一致
	uint32_t hash = 2166136261u;
	for (unsigned char c : id) hash = (hash ^ c) * 16777619u;
	return hash % 8;
}

WString view::GetInitial(const WString& title)
{
	return title == L"" ? WString(L"?") : wupper(title.Sub(0, TextBoundary(title, 1)));
}

void view::DrawTile(Ui& ui, const Rect& rect, double radius, double size, size_t tile, const WString& initial)
{
	auto& colors = ui.palette->tiles[tile];
	ui.Box(rect, radius, colors.bg);
	ui.TextCenter(initial, rect.Center().x, rect.y, rect.h, { Font::SemiBold, size, colors.fg });
}

VaultPage::VaultPage(Ui& _ui, Toast& _toast, EntryTags& _entryTags, Ptr<gacpass::ICodeBookViewModel> _viewModel, Ptr<gacpass::ITagViewModel> _tags)
	: ui(_ui)
	, toast(_toast)
	, entryTags(_entryTags)
	, viewModel(_viewModel)
	, tags(_tags)
	, search(_ui, Font::Regular, 14)
{
	search.changed = [this] { viewModel->SetSearch(search.GetText()); };
	search.arrow = [this](int step)
	{
		vint count = static_cast<vint>(rows.size());
		for (vint i = 0; i < count; i++)
		{
			if (rows[i].id == detail.id)
			{
				Select(rows[std::clamp(i + step, vint(0), count - 1)].id);
				return;
			}
		}
	};
	search.enter = [this]
	{
		if (detail.id != L"") Copy("copy.password", detail.password, Id::Password);
	};
	viewModel->SearchChanged.Add([this]
	{
		if (search.GetText() != viewModel->GetSearch()) search.SetText(viewModel->GetSearch());
	});
}

/***********************************************************************
内容
***********************************************************************/

void VaultPage::Reload()
{
	period = NowMilliseconds() / 1000 / TotpPeriod;
	auto fill = [this](Row& row, Ptr<gacpass::ICode> code)
	{
		row.id = code->GetId();
		row.title = code->GetTitle();
		row.username = code->GetUsername();
		row.code = code->GetGoogleCode();
		row.tile = GetTile(ToUtf8(row.id));
		row.initial = GetInitial(row.title);
		row.tags = tags->GetCodeTags(code);
	};
	loaded = true;
	rows.clear();
	std::vector<WString> visible;
	for (auto code : GetLazyList<Ptr<gacpass::ICode>>(viewModel->GetCodes()))
	{
		fill(rows.emplace_back(), code);
		visible.push_back(code->GetId());
	}
	entryTags.Reload(visible);

	auto code = viewModel->GetSelectedCode();
	auto previous = detail.id;
	detail = {};
	if (code)
	{
		fill(detail, code);
		detail.source = code;
		detail.password = code->GetPassword();
		detail.totp = detail.code != L"";
		for (auto reference : GetLazyList<Ptr<gacpass::IReference>>(code->GetReferences()))
		{
			detail.references.push_back(reference->GetContent());
		}
		detail.history = viewModel->GetHistory(code);
	}
	if (detail.id != previous)
	{
		// 换了条目，密码回到隐藏
		visits++;
		passwordShown = false;
		historyShown = false;
		copied.clear();
	}
	ui.Invalidate();
}

void VaultPage::Clear()
{
	loaded = false;
	rows.clear();
	detail = {};
	entryTags.Clear();
	passwordShown = historyShown = false;
	copied.clear();
}

void VaultPage::ShowDetail(bool value)
{
	detailShown = value;
	ui.Invalidate();
}

void VaultPage::Select(const WString& id)
{
	select([this, id]
	{
		for (auto code : GetLazyList<Ptr<gacpass::ICode>>(viewModel->GetCodes()))
			if (code->GetId() == id) viewModel->SetSelectedCode(code);
	});
}

void VaultPage::Copy(const std::string& id, const WString& text, Id name)
{
	if (!viewModel->Copy(text))
	{
		toast.Show([] { return T(Id::ClipboardFailure); }, 2400, false);
		return;
	}
	copied = id;
	copies++;
	copiedAt = ui.now;
	toast.Show([name] { return T(Id::Copied, T(name)); }, 30000, true);
}

/***********************************************************************
画面
***********************************************************************/

void VaultPage::Part(const std::string& name)
{
	ui.canvas.alpha = alpha * silk->GetOpacity("panel") * silk->GetOpacity(name);
}

void VaultPage::AddStop(const std::string& part, const Rect& rect, double radius)
{
	// 只走完整显示在面板里的控件
	if (!ui.drawing && rect.Bottom() <= panel.Bottom()) stops.push_back({ part, rect, radius });
}

std::vector<Silk::Stop> VaultPage::GetStops() const
{
	auto result = stops;
	// 列表图标从下往上，其余按固定顺序
	auto order = [](const Silk::Stop& stop)
	{
		static const std::string Names[] = { "row", "search", "plus", "head", "card1", "card2" };
		auto name = stop.part.starts_with("row.") ? "row" : stop.part;
		return std::ranges::find(Names, name) - Names;
	};
	std::stable_sort(result.begin(), result.end(), [&](auto& a, auto& b)
	{
		if (order(a) != order(b)) return order(a) < order(b);
		return order(a) == 0 && a.rect.y > b.rect.y;
	});
	result.insert(result.begin(), { "panel", panel, radius::Panel });
	if (ui.window.w >= breakpoint::TwoScreens)
	{
		result.insert(result.begin() + 1, { "divider", { panel.x + 316.5, panel.y + 0.5, 0, panel.h - 1 }, 0, Silk::Kind::Divider });
	}
	return result;
}

void VaultPage::Build(const Rect& _panel, const Silk& _silk, double _alpha, double coverList, double coverDetail)
{
	panel = _panel;
	silk = &_silk;
	alpha = _alpha;
	if (!ui.drawing) stops.clear();
	// 不等定时器通知，到点就换新的验证码
	if (!ui.drawing && ui.interactive && NowMilliseconds() / 1000 / TotpPeriod != period) Reload();

	bool narrow = ui.window.w < breakpoint::TwoScreens;
	auto area = panel.Inset(1);
	Rect list{ area.x, area.y, narrow ? area.w : 316, area.h };
	if (!narrow || !detailShown || detail.id == L"") BuildList(list, coverList);
	if ((!narrow || detailShown) && coverDetail > (narrow ? area.x : list.Right()))
	{
		Rect rest = narrow ? area : Rect{ list.Right(), area.y, area.w - list.w, area.h };
		ui.PushClip({ rest.x, rest.y, std::max(0.0, std::min(rest.Right(), coverDetail) - rest.x), rest.h });
		BuildDetail(rest);
		ui.PopClip();
	}
	ui.canvas.alpha = 1;
}

void VaultPage::BuildList(const Rect& area, double cover)
{
	auto& p = *ui.palette;
	bool narrow = ui.window.w < breakpoint::TwoScreens;
	ui.PushClip({ area.x, area.y, std::max(0.0, std::min(area.Right(), cover) - area.x), area.h });
	double width = narrow ? area.w : area.w - 1;
	if (!narrow)
	{
		ui.canvas.alpha = alpha * silk->GetOpacity("panel");
		ui.Box({ area.Right() - 1, area.y, 1, area.h }, 0, p.line);
	}

	Rect box{ area.x + 12, area.y + 12, width - 24 - 8 - 44, 44 };
	Part("search");
	AddStop("search", box, radius::Input);
	InputStyle style;
	style.placeholder = T(Id::Search);
	style.left = 41;
	ui.Input("search", search, box, style);
	DrawIcon(ui.canvas, Icon::Search, box.x + 13, box.y + 12, p.sub, p.field);

	Part("plus");
	Rect plus{ box.Right() + 8, box.y, 44, 44 };
	AddStop("plus", plus, radius::Button);
	ui.Hit("plus", plus, addEntry);
	auto fill = Mix(p.ink, p.inkHover, ui.Animate("plus", ui.IsHovered("plus"), motion::Hover));
	ui.Box(plus, radius::Button, fill);
	DrawIcon(ui.canvas, Icon::Plus, plus.x + 12, plus.y + 12, p.inverse, fill);
	ui.FocusRing("plus", plus, radius::Button);

	Part("search");
	double bar = entryTags.BuildBar(area.x + 14, area.y + 68, width - 28);
	double header = 68 + (bar > 0 ? bar + 10 : 0);
	Rect viewport{ area.x, area.y + header, width, area.h - header };
	double top = ui.BeginScroll("list", viewport);
	for (size_t i = 0; i < rows.size(); i++)
	{
		auto& row = rows[i];
		auto name = ToUtf8(row.id);
		// 筛选后剩下的行滑到新位置
		double y = top + ui.Animate("row." + name, i * RowPitch, motion::Selection);
		if (!adding && row.id == detail.id)
		{
			Part("row." + name);
			Rect highlight{ area.x + 8, top + ui.Animate("highlight", i * RowPitch, motion::Selection), width - 16, RowHeight };
			ui.Box(highlight, radius::Row, p.hover);
		}
	}
	for (size_t i = 0; i < rows.size(); i++)
	{
		auto& row = rows[i];
		auto name = ToUtf8(row.id);
		Rect rect{ area.x + 8, top + ui.Animate("row." + name, i * RowPitch, motion::Selection), width - 16, RowHeight };
		if (rect.Bottom() < viewport.y || rect.y > viewport.Bottom()) continue;
		Part("row." + name);
		auto& region = ui.Hit("row." + name, rect, [this, id = row.id]
		{
			if (ui.IsCombining()) return entryTags.Toggle(id);
			entryTags.ClearSelection();
			Select(id);
			ShowDetail(true);
		});
		region.doubleClick = [this, id = row.id]
		{
			if (detail.id == id && !ui.IsCombining()) Copy("copy.password", detail.password, Id::Password);
		};
		region.lift = [this, id = row.id, title = row.title] { entryTags.Lift(id, title); };
		if (entryTags.IsSelected(row.id)) ui.canvas.Stroke(Path::Round(rect.Inset(0.75), radius::Row - 0.75), p.accent, 1.5);
		Rect tile{ rect.x + 10, rect.y + 10, 40, 40 };
		AddStop("row." + name, tile, radius::Icon);
		DrawTile(ui, tile, radius::Icon, 17, row.tile, row.initial);
		double x = tile.Right() + 12, right = rect.Right() - 12;
		// 色点靠右居中，有验证码时两个一上一下
		double dots = entryTags.DrawDots(row.tags, right, row.code == L"" ? rect.Center().y : rect.y + 41.25), code = 0;
		if (row.code != L"")
		{
			TextStyle style{ Font::Mono, 13, p.sub };
			auto text = row.code.Sub(0, 3) + L" " + row.code.Sub(3, 3);
			ui.TextRight(text, right, row.tags.empty() ? rect.y : rect.y + 9, row.tags.empty() ? RowHeight : 22.5, style);
			code = ui.canvas.Measure(text, style);
		}
		double most = std::max(code, dots);
		if (most > 0) right -= most + 12;
		ui.Text(row.title, x, rect.y + 9, 22.5, { Font::Medium, 15, p.ink }, right - x);
		ui.Text(LeftToRight(row.username), x, rect.y + 31.5, 19.5, { Font::Regular, 13, p.sub }, right - x);
		ui.FocusRing("row." + name, rect, radius::Row);
	}
	double bottom = top + rows.size() * RowPitch + 80;
	if (rows.empty() && loaded)
	{
		Part("search");
		auto& filter = tags->GetFilter();
		bool filtered = viewModel->GetSearch() != L"" || !filter.tags.empty() || filter.group != L"" || filter.untagged;
		ui.Text(filtered ? T(Id::NoMatch) : T(Id::Empty), area.x + 20, top + 12, 22.5, { Font::Medium, 15, p.ink }, width - 40);
		if (filtered)
		{
			ui.Button("clear", area.x + 20, top + 46.5, T(Id::ClearFilters), false, [this]
			{
				entryTags.filter([this] { tags->ShowAll(); viewModel->SetSearch(L""); });
			});
		}
	}
	ui.EndScroll(bottom);
	ui.PopClip();
}

EntryLayout::EntryLayout(const Ui& ui, const Rect& area)
{
	double padding = ui.window.w < breakpoint::Compact ? 16 : 28;
	width = std::min(600.0, area.w - padding * 2);
	x = area.Center().x - width / 2;
}

void VaultPage::BuildDetail(const Rect& area)
{
	if (detail.id == L"") return;
	auto& p = *ui.palette;
	bool narrow = ui.window.w < breakpoint::TwoScreens;
	auto [x, width] = EntryLayout(ui, area);
	double top = ui.BeginScroll("detail", area);

	// 换条目时各块从下面 10 像素处依次升起。解锁时由走线带出来，不再叠加
	double elapsed = ui.Elapsed("rise", visits, 360);
	auto rise = [&](double duration) { return silk->IsOpening() ? 0 : 10 * (1 - Ui::Curve(std::min(1.0, elapsed / duration), Ease::Default)); };

	Part("head");
	double y = top + 12, right = x + width + 12;
	if (narrow) ui.IconButton("back", x - 12, y, Icon::Back, p.panel, [this] { ShowDetail(false); });
	ui.IconButton("edit", right - 88, y, Icon::Edit, p.panel, editEntry);
	ui.IconButton("remove", right - 44, y, Icon::Trash, p.panel, [this]
	{
		auto title = detail.title;
		viewModel->RemoveCode(viewModel->GetSelectedCode());
		ShowDetail(false);
		toast.Show([title] { return T(Id::Deleted, title); }, 6000, true, [this]
		{
			viewModel->UndoRemove();
			toast.Hide();
		});
	});

	y = top + EntryLayout::Top;
	double offset = rise(240);
	TextStyle heading{ Font::SemiBold, 28, p.ink, -0.02 };
	auto lines = ui.canvas.Wrap(detail.title, heading, width - EntryLayout::Title);
	WString edited;
	if (!detail.history.empty()) edited = T(Id::Edited, DescribeTime(detail.history.front().time, NowMilliseconds()));
	TextStyle subtitle{ Font::Regular, 14, p.sub };
	double subtitleHeight = Current() != Language::Chinese ? ui.canvas.Wrap(edited, subtitle, width - EntryLayout::Title, true).size() * 21.0 : 21;
	double textHeight = lines.size() * 33.6 + 6 + subtitleHeight, headHeight = std::max(EntryLayout::Tile, textHeight);
	Rect tile{ x, y + (headHeight - EntryLayout::Tile) / 2 + offset, EntryLayout::Tile, EntryLayout::Tile };
	AddStop("head", tile, 20);
	DrawTile(ui, tile, 18, 30, detail.tile, detail.initial);
	double line = y + (headHeight - textHeight) / 2 + offset;
	for (auto& text : lines)
	{
		ui.Text(text, x + EntryLayout::Title, line, 33.6, heading);
		line += 33.6;
	}
	if (!detail.history.empty())
	{
		if (Current() != Language::Chinese) ui.TextBlock(edited, x + EntryLayout::Title, line + 6, width - EntryLayout::Title, 21, subtitle);
		else ui.Text(edited, x + EntryLayout::Title, line + 6, 21, subtitle);
	}

	y += headHeight + EntryLayout::Tags;
	y += entryTags.BuildChips(detail.source, detail.tags, x, y + offset, width) + EntryLayout::BelowTags;
	Part("card1");
	double height = BuildCard(x, y + rise(280), width);
	y += height + EntryLayout::Gap;
	Part("card2");
	height = BuildReferences(x, y + rise(320), width);
	y += height + EntryLayout::Gap;
	y += BuildHistory(x, y + rise(360), width);
	ui.EndScroll(y + 28);
}

WString VaultPage::GetShownPassword()
{
	vint length = detail.password.Length();
	vint shown = passwordShown ? static_cast<vint>(std::min<double>(length, ui.Elapsed("reveal", reveals, length * motion::RevealStep) / motion::RevealStep + 1)) : 0;
	// 隐藏时固定 12 个点，看不出长度
	shown = TextBoundary(detail.password, shown);
	vint hidden = passwordShown ? std::max(vint(0), std::min(length, vint(12)) - shown) : 12;
	return detail.password.Sub(0, shown) + std::wstring(hidden, L'\x2022').c_str();
}

void VaultPage::Secret(double x, double y, double width, const std::vector<WString>& lines)
{
	for (auto& line : lines)
	{
		double left = x;
		// 颜色相同的连续字符一起画
		for (vint i = 0; i < line.Length();)
		{
			auto& color = GetCharColor(*ui.palette, line[i]);
			vint end = i + 1;
			while (end < line.Length() && &GetCharColor(*ui.palette, line[end]) == &color) end++;
			TextStyle style{ Font::Mono, 16, color };
			auto run = line.Sub(i, end - i);
			ui.Text(run, left, y, 24, style);
			left += ui.canvas.Measure(run, style);
			i = end;
		}
		y += 24;
	}
}

double VaultPage::BuildCard(double x, double y, double width)
{
	auto& p = *ui.palette;
	bool compact = ui.window.w < breakpoint::Compact;
	TextStyle label{ Font::Regular, 13, p.sub }, value{ Font::Regular, 15, p.ink };
	double left = x + EntryLayout::Inset, right = x + width - 11;

	// 左边文字的宽度：两侧留白和按钮
	auto usernames = ui.canvas.Wrap(detail.username == L"" ? T(Id::Missing) : detail.username, value, right - 44 - left);
	auto passwords = ui.canvas.Wrap(GetShownPassword(), { Font::Mono, 16, p.ink }, right - 88 - left);
	double first = std::max(EntryLayout::Row, EntryLayout::Label + EntryLayout::Value * usernames.size()), second = std::max(EntryLayout::Row, EntryLayout::Label + EntryLayout::Value * passwords.size());
	double height = 2 + first + 1 + second + (detail.totp ? 1 + EntryLayout::Row : 0);
	Rect card{ x, y, width, height };
	AddStop("card1", card, radius::Card);
	ui.Box(card, radius::Card, p.card, p.line);

	double top = y + 1, text = top + (first - EntryLayout::Label - EntryLayout::Value * usernames.size()) / 2;
	ui.Text(T(Id::Username), left, text, 19.5, label);
	for (size_t i = 0; i < usernames.size(); i++)
	{
		auto& line = usernames[i];
		ui.Text(detail.username == L"" ? line : LeftToRight(line), left, text + EntryLayout::Label + EntryLayout::Value * i, EntryLayout::Value, value);
	}
	CopyButton("copy.username", right - 44, top + first / 2 - 22, detail.username, Id::Username);
	top += first;

	ui.Box({ left, top, width - 20, 1 }, 0, p.line);
	top += 1;
	text = top + (second - EntryLayout::Label - EntryLayout::Value * passwords.size()) / 2;
	ui.Text(T(Id::Password), left, text, 19.5, label);
	Secret(left, text + EntryLayout::Label, right - 88 - left, passwords);
	ui.IconButton("reveal", right - 88, top + second / 2 - 22, Icon::Eye, p.card, [this]
	{
		passwordShown = !passwordShown;
		reveals++;
	});
	CopyButton("copy.password", right - 44, top + second / 2 - 22, detail.password, Id::Password);
	top += second;
	if (!detail.totp) return height;

	ui.Box({ left, top, width - 20, 1 }, 0, p.line);
	top += 1;
	ui.Text(T(Id::Code), left, top + 8, 19.5, label);
	double seconds = std::fmod(NowMilliseconds() / 1000.0, TotpPeriod), remaining = TotpPeriod - seconds;
	double urgent = ui.Animate("urgent", remaining <= 5, motion::Fade);
	if (!ui.drawing) ui.WakeAfter(66);

	// 换新时六位数字依次从下面滚上来
	TextStyle digit{ Font::MonoMedium, compact ? 22.0 : 28.0, Mix(p.ink, p.warn, urgent), -0.02 };
	Rect window{ left, top + 25, right - 104 - left, 40 };
	double elapsed = ui.Elapsed("roll", period + visits * 1000000000, motion::CodeRoll + 5 * motion::CodeRollStagger);
	double advance = ui.canvas.Measure(L"0", digit);
	ui.PushClip(window);
	for (int i = 0; i < 6; i++)
	{
		double t = silk->IsOpening() ? 1 : std::clamp((elapsed - i * motion::CodeRollStagger) / motion::CodeRoll, 0.0, 1.0);
		ui.Text(detail.code.Sub(i, 1), left + i * (advance + 2) + (i > 2 ? 12 : 0), window.y + 40 * (1 - Ui::Curve(t, Ease::Default)), 40, digit);
	}
	ui.PopClip();

	DrawCountdown(ui, { right - 66, top + EntryLayout::Row / 2 }, 12, remaining, urgent);
	CopyButton("copy.code", right - 44, top + EntryLayout::Row / 2 - 22, detail.code, Id::Code);
	return height;
}

void view::DrawCountdown(Ui& ui, Point center, double radius, double remaining, double urgent)
{
	auto& p = *ui.palette;
	constexpr double Turn = std::numbers::pi * 2;
	ui.canvas.Stroke(Path::Circle(center.x, center.y, radius), p.line, 2.5);
	Path ring;
	ring.Arc(center.x, center.y, radius, -Turn / 4, -Turn / 4 + Turn * remaining / TotpPeriod);
	ui.canvas.Stroke(ring, Mix(p.accent, p.warn, urgent), 2.5);
	ui.TextCenter(itow(static_cast<vint>(std::ceil(remaining))), center.x, center.y - 10, 20, { Font::Medium, 12, p.ink });
}

double VaultPage::BuildReferences(double x, double y, double width)
{
	if (detail.references.empty()) return -14;
	auto& p = *ui.palette;
	TextStyle value{ Font::Regular, 15, p.ink };
	double left = x + EntryLayout::Inset;
	std::vector<std::vector<WString>> texts;
	double height = 1;
	for (auto& content : detail.references)
	{
		texts.push_back(ui.canvas.Wrap(content, value, width - 2 * EntryLayout::Inset));
		height += EntryLayout::Row + 1 + (texts.back().size() - 1) * EntryLayout::Value;
	}
	Rect card{ x, y, width, height };
	AddStop("card2", card, radius::Card);
	ui.Box(card, radius::Card, p.card, p.line);
	double top = y + 1;
	for (auto& lines : texts)
	{
		if (top > y + 1) ui.Box({ x, top - 1, width, 1 }, 0, p.line);
		ui.Text(T(Id::Site), left, top + 11, EntryLayout::Label, { Font::Regular, 13, p.sub });
		double line = top + 11 + EntryLayout::Label;
		for (auto& text : lines)
		{
			ui.Text(LeftToRight(text), left, line, EntryLayout::Value, value);
			line += EntryLayout::Value;
		}
		top += EntryLayout::Row + 1 + (lines.size() - 1) * EntryLayout::Value;
	}
	return height;
}

double VaultPage::BuildHistory(double x, double y, double width)
{
	auto& p = *ui.palette;
	double count = detail.history.size();
	WString text = historyShown ? T(Id::HideHistory) : T(Id::History, itow(static_cast<vint>(count)));
	TextStyle style{ Font::Medium, 14, p.sub };
	Rect button{ x + 4, y, 14 + 20 + 10 + ui.canvas.Measure(text, style) + 14, 44 };
	ui.Hit("history", button, [this] { historyShown = !historyShown; });
	double hover = ui.Animate("history.hover", ui.IsHovered("history"), motion::Hover);
	style.color = Mix(p.sub, p.ink, hover);
	ui.Box(button, radius::Button, p.hover.Alpha(hover));
	DrawIcon(ui.canvas, Icon::History, button.x + 14, y + 12, style.color, p.panel);
	ui.Text(text, button.x + 44, y, 44, style);
	ui.FocusRing("history", button, radius::Button);

	TextStyle sub{ Font::Regular, 14, p.sub }, body{ Font::Regular, 14, p.ink };
	const bool translated = Current() != Language::Chinese;
	double total = count * 40;
	if (translated && historyShown)
	{
		total = 0;
		for (auto& change : detail.history)
			total += 32 + ui.canvas.Wrap(FromUtf8(change.text), body, width - 36, true).size() * 21;
	}
	double height = ui.Animate("history.height", historyShown ? total : 0, motion::Selection);
	if (height > 0)
	{
		Rect rect{ x, y + 44, width, height };
		ui.PushClip(rect);
		double top = rect.y;
		for (auto& change : detail.history)
		{
			WString device = change.local ? T(Id::ThisComputer) : T(Id::OtherDevice);
			auto time = DescribeTime(change.time, NowMilliseconds());
			if (translated)
			{
				ui.Text(time, x + 18, top, 24, sub);
				ui.TextRight(device, x + width - 18, top, 24, sub);
				top += 32 + ui.TextBlock(FromUtf8(change.text), x + 18, top + 24, width - 36, 21, body);
				continue;
			}
			ui.Text(time, x + 18, top, 40, sub, 90);
			ui.Text(FromUtf8(change.text), x + 118, top, 40, body, width - 118 - 18 - 16 - ui.canvas.Measure(device, sub));
			ui.TextRight(device, x + width - 18, top, 40, sub);
			top += 40;
		}
		ui.PopClip();
	}
	return 44 + height;
}

void VaultPage::CopyButton(const std::string& id, double x, double y, const WString& text, Id name)
{
	auto copy = [=, this] { Copy(id, text, name); };
	double elapsed = ui.now - copiedAt;
	if (copied != id || elapsed >= motion::CopyShown)
	{
		ui.IconButton(id, x, y, Icon::Copy, ui.palette->card, copy);
		return;
	}
	// 圆环画满一圈，接着画出对勾
	double progress = ui.Elapsed("copied", copies, motion::CopyCheckDelay + motion::CopyCheck);
	ui.WakeAfter(motion::CopyShown - elapsed);
	auto& p = *ui.palette;
	Rect rect{ x, y, 44, 44 };
	ui.Hit(id, rect, copy);
	ui.Box(rect, radius::Button, p.hover.Alpha(ui.Animate(id, ui.IsHovered(id), motion::Hover)));
	ui.canvas.Save();
	ui.canvas.Translate(x + 11, y + 11);
	double ring = Ui::Curve(std::min(1.0, progress / motion::CopyRing), Ease::Ring);
	Path arc;
	arc.Arc(11, 11, 9, 0, std::numbers::pi * 2 * ring);
	ui.canvas.Stroke(arc, p.accent, 1.8);
	double check = std::clamp((progress - motion::CopyCheckDelay) / motion::CopyCheck, 0.0, 1.0);
	DrawCheck(ui.canvas, { { 7, 11.3 }, { 9.8, 14.1 }, { 15.2, 8.5 } }, Ui::Curve(check, Ease::Out), p.accent, 2);
	ui.canvas.Restore();
}
