#include "LocalizedText.h"
#include "EditPage.h"
#include "VaultPage.h"
#include <algorithm>
#include <cmath>
#include <cwctype>

using namespace vl;
using namespace i18n;
using namespace vl::collections;
using namespace view;

namespace
{
	double GeneratorHeight(double width, vint length)
	{
		if (Current() == Language::Chinese || width >= 320) return 208;
		// Reserve a line above the buttons for strength, and a third row for long passwords.
		return 242 + (length * 13 > 2 * (width - 38) ? 30 : 0);
	}

	WString Filter(const WString& text, bool everywhere)
	{
		std::wstring value = text.Buffer();
		if (everywhere)
		{
			std::erase_if(value, [](wchar_t c) { return iswspace(c); });
		}
		else
		{
			auto space = [](wchar_t c) { return iswspace(c); };
			value.erase(value.begin(), std::ranges::find_if_not(value, space));
			value.erase(std::find_if_not(value.rbegin(), value.rend(), space).base(), value.end());
		}
		return value.c_str();
	}

	WString Trim(const WString& text) { return Filter(text, false); }
}

void EditPage::Input::Load(const WString& text)
{
	field.SetText(text);
	original = field.GetText();
}

EditPage::EditPage(Ui& _ui, Toast& _toast, Ptr<gacpass::ICodeBookViewModel> _viewModel)
	: ui(_ui)
	, toast(_toast)
	, viewModel(_viewModel)
	, title(_ui, Font::Regular, 16)
	, username(_ui, Font::Regular, 16)
	, password(_ui, Font::Mono, 15)
	, key(_ui, Font::Mono, 15)
{
	title.field.changed = [this] { titleMissing = false; };
}

void EditPage::Open(Ptr<gacpass::ICode> code)
{
	edit = viewModel->CreateEditCodeViewModel();
	isNew = !code;
	open = true;
	titleMissing = false;
	auto target = edit->GetCode();
	if (code) target->Update(code); else target->AddReference();
	title.Load(target->GetTitle());
	username.Load(target->GetUsername());
	password.Load(target->GetPassword());
	key.Load(target->GetGoogleKey());
	references.clear();
	for (auto reference : GetLazyList<Ptr<gacpass::IReference>>(target->GetReferences())) AddReference(reference);
	generating = isNew;
	if (isNew) Roll();
	ui.Focus("edit.title");
}

void EditPage::Close()
{
	if (!open) return;
	open = false;
	ui.ReleaseFocus();
	ui.Invalidate();
}

void EditPage::Clear()
{
	open = false;
	generating = false;
	edit = nullptr;
	references.clear();
	generated = L"";
	for (auto input : { &title, &username, &password, &key }) input->Load(L"");
	for (auto& input : contents) input->Load(L"");
}

void EditPage::AddReference(Ptr<gacpass::IReference> reference)
{
	auto used = [&](auto& input) { return std::ranges::any_of(references, [&](auto& r) { return r.input == input.get(); }); };
	auto input = std::ranges::find_if_not(contents, used);
	if (input == contents.end()) input = contents.insert(contents.end(), std::make_unique<Input>(ui, Font::Regular, 15));
	(*input)->Load(reference->GetContent());
	references.push_back({ reference, input->get() });
}

void EditPage::Save()
{
	auto name = Trim(title.field.GetText());
	if (name == L"")
	{
		titleMissing = true;
		ui.Focus("edit.title");
		return;
	}
	auto code = edit->GetCode();
	if (title.IsChanged()) code->SetTitle(name);
	if (username.IsChanged()) code->SetUsername(Trim(username.field.GetText()));
	if (password.IsChanged()) code->SetPassword(password.field.GetText());
	if (key.IsChanged()) code->SetGoogleKey(Filter(key.field.GetText(), true));
	for (auto& [reference, input] : references)
	{
		auto content = Trim(input->field.GetText());
		if (content == L"") code->RemoveReference(reference);
		if (input->IsChanged()) reference->SetContent(content);
	}
	if (isNew) viewModel->AddCode(code); else viewModel->UpdateCode(code);
	// 出错时留在页面上，错误由主窗口提示
	if (viewModel->GetError() != L"") return;
	Close();
	toast.Show([] { return T(Id::Saved); }, 2400, false);
}

void EditPage::Roll()
{
	generated = edit->GeneratePassword(length, special);
	rolls++;
	ui.Invalidate();
}

double EditPage::GetLeft(const Rect& area)
{
	double position = ui.Animate("edit.slide", open ? 0 : 1.02, motion::EditPanel);
	// 滑出去之后丢掉明文
	if (!ui.drawing && !open && position >= 1.02 && edit) Clear();
	return area.x + area.w * position;
}

/***********************************************************************
画面
***********************************************************************/

void EditPage::Build(const Rect& area)
{
	double offset = GetLeft(area) - area.x;
	if (offset >= area.w || !edit) return;
	auto& p = *ui.palette;
	ui.PushClip(area);
	Rect page{ area.x + offset, area.y, area.w, area.h };
	ui.Box(page, 0, p.panel);
	double padding = ui.window.w < breakpoint::Compact ? 16 : 28;
	double width = std::min(600.0, area.w - padding * 2);
	double x = page.Center().x - width / 2;
	double y = ui.BeginScroll("edit", page) + 12;

	auto heading = T(isNew ? Id::NewPassword : Id::Edit);
	TextStyle titleStyle{ Font::SemiBold, 22, p.ink, -0.02 };
	ui.Text(heading, x, y, 44, titleStyle);
	double actions = ui.canvas.Measure(T(Id::Save), { Font::SemiBold, 14 }) + 40 + 8
		+ ui.canvas.Measure(T(Id::Cancel), { Font::Medium, 14 }) + 34;
	if (ui.canvas.Measure(heading, titleStyle) + 8 + actions > width) y += 48;
	double save = ui.Button("edit.save", x + width, y, T(Id::Save), true, [this] { Save(); }, true);
	ui.Button("edit.cancel", x + width - save - 8, y, T(Id::Cancel), false, [this] { Close(); }, true);
	y += 44 + 24;

	InputStyle style;
	style.error = titleMissing;
	y += BuildInput("edit.title", T(Id::Name), title, x, y, width, style);
	if (titleMissing)
	{
		y += 8 + ui.TextBlock(T(Id::NeedName), x, y + 8, width, 19.5, { Font::Regular, 13, p.warn });
	}
	y += 16;
	y += BuildInput("edit.username", T(Id::Username), username, x, y, width, { .leftToRight = true }) + 16;

	double button = ui.canvas.Measure(T(Id::Generate), { Font::Medium, 14 }) + 34;
	double height = BuildInput("edit.password", T(Id::Password), password, x, y, width - button - 8);
	ui.Button("edit.generate", x + width - button, y + height - 46, T(Id::Generate), false, [this]
	{
		generating = !generating;
		if (generating) Roll();
	}, false, 46, generating);
	y += height + 16;

	double shown = ui.Animate("edit.generator", generating, motion::Expand);
	if (shown > 0)
	{
		double cardHeight = GeneratorHeight(width, generated.Length());
		ui.PushClip({ page.x, y, page.w, cardHeight * shown });
		BuildGenerator(x, y, width);
		ui.PopClip();
		y += (cardHeight + 16) * shown;
	}

	style = {};
	style.placeholder = T(Id::Optional);
	y += BuildInput("edit.key", T(Id::CodeKey), key, x, y, width, style) + 16;
	y += BuildReferences(x, y, width);
	ui.EndScroll(y + 28);
	ui.PopClip();
}

double EditPage::BuildInput(const std::string& id, const WString& label, Input& input, double x, double y, double width, const InputStyle& style)
{
	ui.Text(label, x, y, 19.5, { Font::Regular, 13, ui.palette->sub });
	ui.Input(id, input.field, { x, y + 25.5, width, 46 }, style);
	return 71.5;
}

double EditPage::BuildReferences(double x, double y, double width)
{
	auto& p = *ui.palette;
	double top = y;
	ui.Text(T(Id::Site), x, y, 19.5, { Font::Regular, 13, p.sub });
	y += 25.5;
	for (size_t i = 0; i < references.size(); i++)
	{
		auto id = "edit.reference" + std::to_string(i);
		InputStyle style;
		style.placeholder = T(Id::Example);
		style.leftToRight = true;
		ui.Input(id, references[i].input->field, { x, y, width - 52, 46 }, style);
		ui.IconButton(id + ".remove", x + width - 44, y + 1, Icon::Minus, p.panel, [this, i]
		{
			edit->GetCode()->RemoveReference(references[i].reference);
			references[i].input->Load(L"");
			references.erase(references.begin() + i);
		});
		y += 54;
	}
	ui.Button("edit.add", x, y, T(Id::AddSite), false, [this]
	{
		auto code = edit->GetCode();
		code->AddReference();
		Ptr<gacpass::IReference> added;
		for (auto reference : GetLazyList<Ptr<gacpass::IReference>>(code->GetReferences())) added = reference;
		AddReference(added);
		ui.Focus("edit.reference" + std::to_string(references.size() - 1));
	});
	return y + 44 - top;
}

void EditPage::BuildGenerator(double x, double y, double width)
{
	auto& p = *ui.palette;
	double height = GeneratorHeight(width, generated.Length());
	ui.Box({ x, y, width, height }, radius::Card, p.card, p.line);
	x += 19;
	y += 19;
	width -= 38;

	// 每 24 毫秒定下 3 个字符，其余继续跳
	constexpr std::wstring_view Noise = L"!@#$%^&*0123456789abcdefXYZ";
	vint count = generated.Length();
	double elapsed = ui.Elapsed("roll.password", rolls, (count / 3 + 1) * motion::SettleStep);
	vint settled = static_cast<vint>(std::min<double>(count, std::floor(elapsed / motion::SettleStep) * 3));
	TextStyle style{ Font::Mono, 21, p.ink };
	double advance = ui.canvas.Measure(L"0", style);
	vint columns = std::max(vint(1), static_cast<vint>(width / advance));
	for (vint i = 0; i < count; i++)
	{
		wchar_t c = i < settled ? generated[i] : Noise[(i * 7 + settled * 5) % Noise.size()];
		style.color = GetCharColor(p, c);
		ui.Text(WString::FromChar(c), x + (i % columns) * advance, y + (i / columns) * 30, 30, style);
	}

	// 放得下时两个滑块并排
	if (height > 242) y += height - 242;
	bool wide = width >= 180 * 2 + 28;
	double slider = wide ? (width - 28) / 2 : width;
	Slider("edit.length", T(Id::Length), { x, y + 70, slider, 32 }, gacpass::IEditCodeViewModel::MinLength, gacpass::IEditCodeViewModel::MaxLength, length);
	Slider("edit.special", T(Id::Symbols), { wide ? x + slider + 28 : x, wide ? y + 70 : y + 98, slider, 32 }, 0, gacpass::IEditCodeViewModel::MaxSpecial, special);

	y += std::min(height, 242.0) - 38 - 44;
	ui.Text(T(Id::Strength, itow(edit->GetStrength(length, special))), x, height > 208 ? y - 34 : y, 44, { Font::Regular, 14, p.sub });
	double use = ui.Button("edit.use", x + width, y, T(Id::Use), true, [this]
	{
		password.field.SetText(generated);
		generating = false;
	}, true);
	ui.Button("edit.again", x + width - use - 8, y, T(Id::Again), false, [this] { Roll(); }, true);
}

void EditPage::Slider(const std::string& id, const WString& label, const Rect& rect, vint minimum, vint maximum, vint& value)
{
	auto& p = *ui.palette;
	TextStyle style{ Font::Regular, 14, p.ink };
	ui.Text(label + itow(value), rect.x, rect.y, rect.h, style);
	double left = rect.x + ui.canvas.Measure(label + L"40", style) + 12, right = rect.Right();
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
