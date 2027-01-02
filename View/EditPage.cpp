#include "EditPage.h"
#include "VaultPage.h"
#include "Totp.h"
#include "Qr.h"
#include "bridge/HostMatch.h"
#include "Utf8.h"
#include <algorithm>
#include <cmath>
#include <ctime>
#include <cwctype>

using namespace vl;
using namespace i18n;
using namespace vl::collections;
using namespace view;
using Layout = EntryLayout;

namespace
{
	WString Filter(const WString& text, bool everywhere)
	{
		std::wstring value = text.Buffer();
		auto space = [](wchar_t c) { return iswspace(c) || c == 0x3000; };
		if (everywhere) std::erase_if(value, space);
		else
		{
			value.erase(value.begin(), std::ranges::find_if_not(value, space));
			value.erase(std::find_if_not(value.rbegin(), value.rend(), space).base(), value.end());
		}
		return value.c_str();
	}

	WString Trim(const WString& text) { return Filter(text, false); }

	// Keep the parenthesized app name together, including in right-to-left layouts.
	std::vector<WString> KeyTitle(Canvas& canvas, double width)
	{
		auto title = T(Id::CodeKey);
		TextStyle style{ Font::Regular, 13 };
		if (canvas.Measure(title, style) <= width) return { title };
		auto split = std::max(title.IndexOf(L'（'), title.IndexOf(L'('));
		auto lines = canvas.Wrap(Trim(title.Left(split)), style, width, true);
		lines.push_back(title.Right(title.Length() - split));
		return lines;
	}
}

void EditPage::Input::Load(const WString& text)
{
	field.SetText(text);
	original = field.GetText();
}

EditPage::EditPage(Ui& _ui, Toast& _toast, Ptr<gacpass::ICodeBookViewModel> _viewModel,
	EntryTags& _entryTags, Ptr<gacpass::ITagViewModel> _tags)
	: ui(_ui)
	, toast(_toast)
	, viewModel(_viewModel)
	, entryTags(_entryTags)
	, tags(_tags)
	, title(_ui, Font::SemiBold, 28)
	, username(_ui, Font::Regular, 15)
	, password(_ui, Font::Mono, 16)
	, key(_ui, Font::Mono, 15)
{
	for (auto input : { &title, &username, &password, &key }) input->field.enter = [this] { Save(); };
	draft.changed = username.field.changed = [this] { Changed(); };
	title.field.changed = [this] { titleMissing = false; Changed(); };
	key.field.changed = [this] { keyBlurred = false; Changed(); };
	key.field.pasteKey = [this](const ClipboardPaste& content)
	{
		std::string secret;
		auto result = content.text.Length() > MaxKeyInput ? KeyResult::Unsupported :
			content.text.Length() ? ParseKey(ToUtf8(content.text), false, secret) : ReadQr(content.image.Obj(), secret);
		if (result != KeyResult::Ready)
		{
			auto message = result == KeyResult::NotFound ? Id::NoQr : Id::UnsupportedKey;
			toast.Show([message] { return T(message); }, 3000, false);
			return;
		}
		key.field.SetText(FromUtf8(secret));
		key.field.changed();
	};
	key.field.blur = [this] { keyBlurred = true; ui.Invalidate(); };
	password.field.copySelection = [this](const WString& value) { return Copy(value); };
	password.field.blur = [this] { typing = false; };
	password.field.changed = [this]
	{
		if (!typing) Remember(Replacement::Typing);
		typing = true;
		auto value = password.field.GetText();
		current = { value, value == password.original ? Id::RestoreSaved : Id::RestoreTyped };
		Changed();
	};
}

void EditPage::Open(Ptr<gacpass::ICode> code)
{
	edit = viewModel->CreateEditCodeViewModel();
	isNew = !code;
	auto target = edit->GetCode();
	if (code) target->Update(code);
	title.Load(target->GetTitle());
	username.Load(target->GetUsername());
	password.Load(target->GetPassword());
	current = { password.original };
	key.Load(target->GetGoogleKey());
	originalTags = draft.own = tags->GetCodeTags(target);
	for (auto reference : GetLazyList<Ptr<gacpass::IReference>>(target->GetReferences())) AddReference(reference);
	if (references.empty()) AddReference();
	if (isNew) Roll();
	ui.Focus("edit.title");
}

void EditPage::Changed()
{
	dirty = true;
	asking = false;
	pending = {};
	ui.Invalidate();
}

void EditPage::Leave(std::function<void()> next)
{
	if (!edit) { if (next) next(); return; }
	pending = std::move(next);
	if (!dirty) return Discard();
	asking = true;
	ui.Focus("edit.stay");
}

void EditPage::Discard()
{
	auto next = std::move(pending);
	Clear();
	if (next) next();
}

void EditPage::Clear()
{
	if (!edit) return;
	ui.ReleaseFocus();
	entryTags.CloseInput();
	edit = nullptr;
	pending = {};
	references.clear();
	originalTags.clear();
	draft.own.clear();
	backups.clear();
	current = {};
	typing = false;
	asking = dirty = titleMissing = keyBlurred = false;
	for (auto input : { &title, &username, &password, &key }) input->Load(L"");
	for (auto& input : contents) input->Load(L"");
	ui.Invalidate();
}

void EditPage::AddReference(Ptr<gacpass::IReference> source)
{
	auto used = [&](auto& input) { return std::ranges::any_of(references, [&](auto& r) { return r.input == input.get(); }); };
	auto input = std::ranges::find_if_not(contents, used);
	if (input == contents.end()) input = contents.insert(contents.end(), std::make_unique<Input>(ui, Font::Regular, 15));
	(*input)->Load(source ? source->GetContent() : WString());
	(*input)->field.changed = title.field.changed;
	(*input)->field.enter = title.field.enter;
	references.push_back({ source, input->get() });
}

WString EditPage::SuggestedName()
{
	std::wstring host;
	for (auto& row : references)
	{
		host = Trim(row.input->field.GetText()).Buffer();
		if (!host.empty()) break;
	}
	if (host.starts_with(L"//")) host.erase(0, 2);
	auto authority = std::wstring_view(host).substr(0, host.find_first_of(L"/?#"));
	if (!authority.contains(L'@') && !authority.starts_with(L"[") && authority.find(L':') != authority.rfind(L':'))
		return std::wstring(authority).c_str();
	host = FromUtf8(HostOf(ToUtf8(host.c_str()))).Buffer();
	if (host.starts_with(L"[")) return host.substr(1, host.size() - 2).c_str();
	if (host.ends_with(L'.')) host.pop_back();
	auto dot = host.rfind(L'.');
	if (dot == host.npos || host.find_first_not_of(L"0123456789.") == host.npos) return host.c_str();

	host = wlower(host.c_str()).Buffer();
	bool country = host.size() - dot == 3;
	host.resize(dot);
	auto label = host.substr(host.rfind(L'.') + 1);
	constexpr std::wstring_view secondLevel[] = { L"co", L"com", L"org", L"net", L"ac", L"edu", L"gov", L"ne", L"or" };
	if (country && host.contains(L'.') && std::ranges::contains(secondLevel, label))
	{
		host.resize(host.rfind(L'.'));
		label = host.substr(host.rfind(L'.') + 1);
	}
	if (!label.empty()) label.front() = towupper(label.front());
	return label.c_str();
}

void EditPage::Save()
{
	if (!edit) return;
	// A save shortcut, unlike a mouse click, does not blur the tag field.
	if (ui.IsFocused("tag.input")) ui.ReleaseFocus();
	auto name = Trim(title.field.GetText());
	if (name == L"") name = SuggestedName();
	if (name == L"")
	{
		titleMissing = true;
		ui.Focus("edit.title");
		return;
	}

	// Work on a copy when editing. Failure leaves the original snapshot and all
	// reference identities intact for the next attempt.
	auto source = edit->GetCode();
	auto code = isNew ? source : viewModel->CreateEditCodeViewModel()->GetCode();
	if (!isNew) code->Update(source);
	if (isNew || title.IsChanged() || (Trim(title.original) == L"" && std::ranges::any_of(references, [](auto& row) { return row.input->IsChanged(); })))
		code->SetTitle(name);
	if (isNew || username.IsChanged()) code->SetUsername(Trim(username.field.GetText()));
	if (isNew || password.IsChanged()) code->SetPassword(password.field.GetText());
	if (isNew || key.IsChanged()) code->SetGoogleKey(Filter(key.field.GetText(), true));
	code->SetTagChanges(originalTags, draft.own);

	std::vector<Ptr<gacpass::IReference>> existing;
	for (auto ref : GetLazyList<Ptr<gacpass::IReference>>(code->GetReferences())) existing.push_back(ref);
	for (auto ref : existing)
	{
		auto row = std::ranges::find_if(references, [&](auto& r) { return r.source && r.source->GetId() == ref->GetId(); });
		if (row == references.end()) code->RemoveReference(ref);
		else if (row->input->IsChanged())
		{
			auto content = Trim(row->input->field.GetText());
			if (content == L"") code->RemoveReference(ref);
			else ref->SetContent(content);
		}
	}
	for (auto& row : references)
	{
		if (row.source) continue;
		auto content = Trim(row.input->field.GetText());
		if (content == L"") continue;
		code->AddReference();
		GetLazyList<Ptr<gacpass::IReference>>(code->GetReferences()).Last()->SetContent(content);
	}
	if (isNew) viewModel->AddCode(code); else viewModel->UpdateCode(code);
	if (viewModel->GetError() != L"") return;
	Clear();
	toast.Show([] { return T(Id::Saved); }, 2400, false);
}

void EditPage::Remember(Replacement reason)
{
	if (current.value == L"") return;
	// An uncopied generated password is only a fallback when typing over it.
	if (current.label == Id::RestoreGenerated && (reason != Replacement::Typing || !backups.empty())) return;
	std::erase_if(backups, [this](const Password& item) { return item.value == current.value; });
	// Restore from the back. Cycle the outgoing password behind every other choice.
	if (reason == Replacement::Restore) backups.insert(backups.begin(), current);
	else backups.push_back(current);
}

void EditPage::Roll()
{
	Remember(Replacement::Roll);
	current = { edit->GeneratePassword(length, special), Id::RestoreGenerated, edit->GetStrength(length, special) };
	typing = false;
	password.field.SetText(current.value);
	rolls++;
	if (!isNew || dirty) Changed();
}

bool EditPage::Copy(const WString& value)
{
	if (value == L"") return false;
	if (!viewModel->Copy(value))
	{
		toast.Show([] { return T(Id::ClipboardFailure); }, 2400, false);
		return false;
	}
	current.label = Id::RestoreCopied;
	typing = false;
	if (current.bits) Changed();
	toast.Show([] { return T(Id::Copied, T(Id::Password)); }, 30000, true);
	return true;
}

void EditPage::Restore()
{
	if (backups.empty()) return; // A second click can arrive before the next layout.
	Remember(Replacement::Restore);
	current = std::move(backups.back());
	backups.pop_back();
	typing = false;
	password.field.SetText(current.value);
	Changed();
}

int EditPage::Strength()
{
	if (current.bits) return current.bits >= 90 ? 4 : current.bits >= 65 ? 3 : current.bits >= 45 ? 2 : 1;
	auto value = password.field.GetText();
	if (!value.Length()) return 0;
	std::wstring lower = wlower(value).Buffer();
	constexpr std::wstring_view rows[] = { L"1234567890", L"qwertyuiop", L"asdfghjkl", L"zxcvbnm", L"abcdefghijklmnopqrstuvwxyz",
		L"1qaz2wsx3edc4rfv5tgb6yhn7ujm8ik,9ol.", L"qazwsxedcrfvtgbyhnujm", L"qweasdzxc", L"1q2w3e4r5t6y7u8i9o0p" };
	for (auto row : rows)
		for (size_t i = 3; i < row.size(); ++i)
		{
			std::wstring run(row.substr(i - 3, 4));
			if (lower.contains(run)) return 1;
			std::ranges::reverse(run);
			if (lower.contains(run)) return 1;
		}
	bool upper = false, small = false, number = false, symbol = false;
	for (auto c : std::wstring_view(value.Buffer()))
	{
		if (iswdigit(c)) number = true;
		else if (iswupper(c)) upper = true;
		else if (iswlower(c)) small = true;
		else symbol = true;
	}
	int kinds = upper + small + number + symbol;
	if (lower.size() < 8 || kinds == 1 || lower.find_first_not_of(lower.front()) == lower.npos) return 1;
	if (lower.size() < 12 || kinds < 3) return 2;
	return lower.size() >= 16 && kinds == 4 ? 4 : 3;
}

WString EditPage::StrengthMessage(int level)
{
	constexpr Id levels[] = { Id::NoPassword, Id::TooWeak, Id::Fair, Id::Good, Id::Strong };
	auto message = T(levels[level]);
	if (!isNew && password.IsChanged() && level) return T(Id::ChangeOnSite, message);
	return message;
}

WString EditPage::PreviewCode(int64_t now)
{
	auto secret = ToUtf8(Filter(key.field.GetText(), true));
	if (!IsPreviewKey(secret)) return {};
	return FromUtf8(Totp(secret, now));
}

void EditPage::DrawPassword(const Rect& rect, bool mask)
{
	auto& p = *ui.palette;
	auto text = password.field.GetText();
	if (mask) text = std::wstring(12, L'\x2022').c_str();
	constexpr std::wstring_view Noise = L"!@#$%^&*0123456789abcdefXYZ";
	vint count = text.Length();
	double elapsed = current.bits ? ui.Elapsed("roll.password", rolls, (count / 3 + 1) * motion::SettleStep) : 0;
	vint settled = current.bits ? static_cast<vint>(std::floor(elapsed / motion::SettleStep) * 3) : count;
	TextStyle style{ Font::Mono, 16 };
	bool fade = count * ui.canvas.Measure(L"0", style) > rect.w;
	double left = rect.x;
	ui.PushClip(rect);
	for (vint i = 0; i < count && left < rect.Right();)
	{
		auto end = TextBoundary(text, i + 1);
		auto glyph = i < settled ? text.Sub(i, end - i) : WString::FromChar(Noise[(i * 7 + settled * 5) % Noise.size()]);
		style.color = GetCharColor(p, glyph[0]);
		if (fade) style.color = style.color.Alpha(std::clamp((rect.Right() - left - 4) / 20, 0.0, 1.0));
		ui.Text(glyph, left, rect.y, rect.h, style);
		left += ui.canvas.Measure(glyph, style);
		i = end;
	}
	ui.PopClip();
}

void EditPage::Row(const std::string& id, Id label, Input& input, Rect rect, const WString& hint)
{
	auto& p = *ui.palette;
	double left = rect.x + Layout::Inset;
	auto value = Rect{ left, rect.y + 11 + Layout::Label, rect.w - 2 * Layout::Inset, Layout::Value };
	bool focused = ui.IsFocused(id);
	bool preview = &input == &password && !focused && input.field.GetText() != L"";
	bool keyRow = &input == &key;
	if (keyRow)
	{
		auto title = KeyTitle(ui.canvas, value.w);
		value.y -= Layout::Label;
		for (auto& line : title)
		{
			TextStyle style{ Font::Regular, 13, p.sub };
			if (title.size() > 1 && Current() == Language::Arabic) ui.TextRight(line, value.Right(), value.y, Layout::Label, style);
			else ui.Text(line, left, value.y, Layout::Label, style);
			value.y += Layout::Label;
		}
		if (input.field.GetText() == L"") ui.TextBlock(hint, left, value.y + 2, value.w, 22, { Font::Regular, 15, p.sub });
	}
	else ui.Text(T(label), left, rect.y + 11, Layout::Label, { Font::Regular, 13, p.sub }, value.w);
	ui.Hit(id + ".label", rect, [this, id] { ui.Focus(id); }).focusable = false;
	ui.Input(id, input.field, value, { .placeholder = keyRow ? WString() : hint, .left = 0, .right = 0, .focusRing = false,
		.leftToRight = true, .frameless = true, .preview = preview });
	if (preview) DrawPassword(value, !isNew && !current.bits && !password.IsChanged());
	if (focused) ui.canvas.Stroke(Path::Round(rect.Inset(1), 10), p.accent, 2);
}

void EditPage::Build(const Rect& area)
{
	if (!edit) return;
	auto& p = *ui.palette;
	auto [x, width] = Layout(ui, area);
	double right = x + width;
	auto cancel = T(asking ? Id::Discard : Id::Cancel), save = T(asking ? Id::KeepEditing : Id::Save);
	TextStyle secondary{ Font::Medium, 14, asking ? p.warn : p.ink }, primary{ Font::SemiBold, 14, p.inverse };
	double cancelWidth = ui.canvas.Measure(cancel, secondary) + 38;
	double saveWidth = std::max(104.0, ui.canvas.Measure(save, primary) + 44);
	bool stack = cancelWidth + 8 + saveWidth > width;
	auto alert = T(Id::Unsaved);
	bool above = asking && ui.canvas.Measure(alert, secondary) + cancelWidth + saveWidth + 24 > width;
	footerHeight = 76 + (above ? 28 : 0) + (stack ? 52 : 0);
	Rect viewport{ area.x, area.y, area.w, area.h - footerHeight };
	auto cancelEdit = [this]
	{
		if (!asking) return Leave();
		asking = false;
		pending = {};
		ui.Focus("edit.title");
	};
	ui.OnEscape(cancelEdit);
	draft.bottom = viewport.Bottom();
	double top = ui.BeginScroll("edit", viewport);
	ui.Text(T(isNew ? Id::NewPassword : Id::Edit), x, top + 12, 44, { Font::SemiBold, 16, p.ink });
	double y = top + Layout::Top;
	auto suggestion = SuggestedName(), name = Trim(title.field.GetText());
	if (name == L"") name = suggestion;
	Rect tile{ x, y, Layout::Tile, Layout::Tile };
	if (name == L"")
	{
		ui.Box(tile, 18, p.hover);
		ui.TextCenter(L"?", tile.Center().x, y, tile.h, { Font::SemiBold, 30, p.sub });
	}
	else DrawTile(ui, tile, 18, 30, GetTile(ToUtf8(edit->GetCode()->GetId())), GetInitial(name));
	double titleWidth = width - Layout::Title;
	Rect heading{ x + Layout::Title, y, titleWidth, 42 };
	ui.Input("edit.title", title.field, heading, { .placeholder = suggestion == L"" ? T(Id::Name) : suggestion,
		.left = 0, .right = 0, .focusRing = false, .frameless = true });
	ui.Box({ heading.x, heading.Bottom(), titleWidth, 1 }, 0, titleMissing ? p.warn : ui.IsFocused("edit.title") ? p.accent : p.line);
	double headHeight = Layout::Tile;
	if (titleMissing)
		headHeight = std::max(headHeight, 48 + ui.TextBlock(T(Id::NeedName), heading.x, y + 48, titleWidth, 20, { Font::Regular, 13, p.warn }));
	y += headHeight + Layout::Tags;
	y += entryTags.BuildChips(edit->GetCode(), draft.own, x, y, width, &draft) + Layout::BelowTags;

	auto value = password.field.GetText();
	bool changed = !isNew && password.IsChanged();
	auto next = std::find_if(backups.rbegin(), backups.rend(), [&](const Password& item) { return item.value != value; });
	bool restore = next != backups.rend();
	bool strength = isNew || changed || current.bits || restore || value == L"";
	int level = strength ? Strength() : 0;
	auto message = StrengthMessage(level);
	double inner = width - 2 * Layout::Inset;
	TextStyle note{ Font::Regular, 13, level <= 1 ? p.warn : p.sub }, link{ Font::Medium, 13, p.accent };
	double messageWidth = ui.canvas.Measure(message, note);
	auto restoreText = restore ? T(next->label) : WString();
	double restoreWidth = ui.canvas.Measure(restoreText, link);
	bool wrap = messageWidth + 107 > inner;
	double noteHeight = wrap ? 22 + ui.canvas.Wrap(message, note, inner, Current() != Language::Chinese).size() * 20 : 24;
	bool below = restore && (wrap || messageWidth + restoreWidth + 127 > inner);
	double extra = strength ? noteHeight + (below ? 28 : 0) + 13 : 0;
	bool wide = inner >= 408;
	double controls = wide ? 46 : 86;
	bool compact = width < 320;
	double tools = compact ? 44 : 0;
	auto now = std::time(nullptr);
	auto code = PreviewCode(now);
	bool incomplete = code == L"" && keyBlurred && !ui.IsFocused("edit.key") && Trim(key.field.GetText()) != L"";
	double previewWidth = code != L"" ? 160 : incomplete ? ui.canvas.Measure(T(Id::IncompleteKey), note) + Layout::Inset + 12 : 0;
	bool keyBelow = previewWidth && inner - previewWidth < std::max(120.0, ui.canvas.Measure(T(Id::CodeKey), note));
	double keyWidth = inner - (keyBelow ? 0 : previewWidth);
	double keyHeight = Layout::Row + Layout::Label * (KeyTitle(ui.canvas, keyWidth).size() - 1);
	if (key.field.GetText() == L"")
		keyHeight += 22 * (ui.canvas.Wrap(T(Id::Optional), { Font::Regular, 15 }, keyWidth, Current() != Language::Chinese).size() - 1);
	double height = 2 + Layout::Row * 2 + keyHeight + 2 + extra + controls + tools + (keyBelow ? 38 : 0);
	ui.Box({ x, y, width, height }, radius::Card, p.field, p.line);
	double left = x + Layout::Inset;
	y += 1;
	Row("edit.username", Id::Username, username, { x, y, width, Layout::Row }, T(Id::UserHint));
	y += Layout::Row;
	auto divider = [&] { ui.Box({ x, y, width, 1 }, 0, p.line); y++; };
	divider();
	Row("edit.password", Id::Password, password, { x, y, width - (compact ? 0 : 96), Layout::Row }, T(Id::PasswordHint));
	double iconY = y + (compact ? Layout::Row : (Layout::Row - 44) / 2);
	ui.IconButton("edit.again", right - 97, iconY, Icon::Regenerate, p.field, [this] { Roll(); });
	ui.IconButton("edit.copy", right - 53, iconY, Icon::Copy, p.field, [this] { Copy(password.field.GetText()); });
	y += Layout::Row + tools;
	double slider = wide ? (inner - 28) / 2 : inner;
	using Limits = gacpass::IEditCodeViewModel;
	Slider("edit.length", T(Id::Length), { left, y + 2, slider, 32 }, Limits::MinLength, Limits::MaxLength, length);
	Slider("edit.special", T(Id::Symbols), { wide ? left + slider + 28 : left, y + (wide ? 2 : 42), slider, 32 }, 0, Limits::MaxSpecial, special);
	y += controls;
	if (strength)
	{
		for (int i = 0; i < 4; ++i)
			ui.Box({ left + i * 25, y + 10, 22, 4 }, 2, i >= level ? p.line : level == 1 ? p.warn : p.gradient2);
		if (wrap) ui.TextBlock(message, left, y + 22, inner, 20, note);
		else ui.Text(message, left + 107, y, 24, note);
		if (restore)
		{
			Rect button{ below ? left : left + messageWidth + 127, below ? y + noteHeight + 4 : y, restoreWidth, 24 };
			ui.Hit("edit.restore", button, [this] { Restore(); });
			ui.Text(restoreText, button.x, button.y, 24, link);
			ui.FocusRing("edit.restore", button, 5);
		}
		y += extra;
	}
	divider();
	Row("edit.key", Id::CodeKey, key, { x, y, keyWidth + 2 * Layout::Inset, keyHeight }, T(Id::Optional));
	double center = y + (keyBelow ? keyHeight + 14 : keyHeight / 2);
	if (code != L"")
	{
		ui.TextRight(code.Sub(0, 3) + L" " + code.Sub(3, 3), right - 62, center - 16, 32, { Font::MonoMedium, 20, p.ink });
		double remaining = TotpPeriod - now % TotpPeriod;
		DrawCountdown(ui, { right - 33, center }, 12, remaining, remaining <= 5);
		ui.WakeAfter(200);
	}
	else if (incomplete) ui.TextRight(T(Id::IncompleteKey), right - Layout::Inset, center - 10, 20, { Font::Regular, 13, p.warn });
	y += keyHeight + 1 + (keyBelow ? 38 : 0) + Layout::Gap;
	y = BuildReferences(x, y, width);
	ui.EndScroll(y);

	y = std::min(y, viewport.Bottom());
	footerHeight = area.Bottom() - y;
	y += 16;
	if (asking)
	{
		ui.Text(alert, x, y, above ? 20 : 44, { Font::Medium, 14, p.ink });
		if (above) y += 28;
	}
	auto action = [&](std::string id, double w, bool main, const WString& text, TextStyle style, std::function<void()> click)
	{
		Rect button{ right - w - (main || stack ? 0 : saveWidth + 8), y, w, 44 };
		ui.Hit(id, button, std::move(click)).saveShortcut = main && !asking;
		double hover = ui.Animate(id, ui.IsHovered(id), motion::Hover);
		if (main) ui.Box(button, radius::Button, Mix(p.ink, p.inkHover, hover));
		else ui.Box(button, radius::Button, p.hover.Alpha(hover), p.line);
		ui.TextCenter(text, button.Center().x, y, 44, style);
		ui.FocusRing(id, button, radius::Button);
	};
	action(asking ? "edit.discard" : "edit.cancel", cancelWidth, false, cancel, secondary, [this] { if (asking) Discard(); else Leave(); });
	if (stack) y += 52;
	action(asking ? "edit.stay" : "edit.save", saveWidth, true, save, primary, [this, cancelEdit] { if (asking) cancelEdit(); else Save(); });
}

double EditPage::BuildReferences(double x, double y, double width)
{
	auto& p = *ui.palette;
	ui.Box({ x, y, width, 52 + references.size() * (Layout::Row + 1) }, radius::Card, p.field, p.line);
	y++;
	for (size_t i = 0; i < references.size(); ++i)
	{
		auto id = "edit.reference" + std::to_string(i);
		bool remove = references.size() > 1;
		Row(id, Id::Site, *references[i].input, { x, y, width - (remove ? 52 : 0), Layout::Row }, T(Id::Example));
		if (remove)
		{
			ui.IconButton(id + ".remove", x + width - 53, y + (Layout::Row - 44) / 2, Icon::Minus, p.field, [this, i]
			{
				if (references[i].source || references[i].input->IsChanged()) Changed();
				references[i].input->Load(L"");
				references.erase(references.begin() + i);
			});
		}
		y += Layout::Row;
		ui.Box({ x, y, width, 1 }, 0, p.line);
		y++;
	}
	Rect button{ x, y, width, 50 };
	ui.Hit("edit.add", button, [this]
	{
		AddReference();
		ui.Focus("edit.reference" + std::to_string(references.size() - 1));
	});
	DrawIcon(ui.canvas, Icon::Plus, x + 17, y + 15, p.accent, p.field);
	ui.Text(T(Id::AddSite), x + 47, y, 50, { Font::Medium, 14, p.accent });
	ui.FocusRing("edit.add", button.Inset(3), radius::Button);
	return y + 51;
}

void EditPage::Slider(const std::string& id, const WString& label, const Rect& rect, vint minimum, vint maximum, vint& value)
{
	auto& p = *ui.palette;
	TextStyle style{ Font::Regular, 14, p.ink };
	ui.Text(label + itow(value), rect.x, rect.y, rect.h, style);
	double left = rect.x + std::max(72.0, ui.canvas.Measure(label + L"40", style) + 12), right = rect.Right();
	auto set = [this, &value](vint next)
	{
		if (next == value) return;
		value = next;
		Roll();
	};
	auto& region = ui.Hit(id, { left, rect.y, right - left, rect.h }, [] {});
	region.drag = [=](const Point& point)
	{
		double t = std::clamp((point.x - left - 8) / (right - left - 16), 0.0, 1.0);
		set(minimum + static_cast<vint>(std::lround(t * (maximum - minimum))));
	};
	region.step = [=, &value](int step) { set(std::clamp(value + step, minimum, maximum)); };
	double x = left + 8 + (right - left - 16) * (value - minimum) / (maximum - minimum), y = rect.Center().y;
	ui.Box({ left, y - 2, right - left, 4 }, 2, p.line);
	ui.Box({ left, y - 2, x - left, 4 }, 2, p.accent);
	ui.canvas.Fill(Path::Circle(x, y, 8), p.accent);
	ui.FocusRing(id, { x - 8, y - 8, 16, 16 }, 8);
}
