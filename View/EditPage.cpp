#include "EditPage.h"
#include "VaultPage.h"
#include <algorithm>
#include <cmath>
#include <cwctype>

using namespace vl;
using namespace vl::collections;
using namespace view;

namespace
{
	constexpr double GeneratorHeight = 208;
	constexpr const wchar_t* TypeNames[] = { L"网站", L"服务器", L"数据库" };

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
	selecting = -1;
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
	selecting = -1;
	ui.ReleaseFocus();
	ui.Invalidate();
}

void EditPage::Clear()
{
	open = false;
	selecting = -1;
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
	references.push_back({ reference, reference->GetType(), input->get() });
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
	for (auto& [reference, type, input] : references)
	{
		auto content = Trim(input->field.GetText());
		if (content == L"") code->RemoveReference(reference);
		if (input->IsChanged()) reference->SetContent(content);
		reference->SetType(type);
	}
	if (isNew) viewModel->AddCode(code); else viewModel->UpdateCode(code);
	// 出错时留在页面上，错误由主窗口提示
	if (viewModel->GetError() != L"") return;
	Close();
	toast.Show(L"已保存", 2400, false);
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

	ui.Text(isNew ? L"新增密码" : L"编辑", x, y, 44, { Font::SemiBold, 22, p.ink, -0.02 });
	double save = ui.Button("edit.save", x + width, y, L"保存", true, [this] { Save(); }, true);
	ui.Button("edit.cancel", x + width - save - 8, y, L"取消", false, [this] { Close(); }, true);
	y += 44 + 24;

	InputStyle style;
	style.error = titleMissing;
	y += BuildInput("edit.title", L"名称", title, x, y, width, style);
	if (titleMissing)
	{
		ui.Text(L"写个名称，之后才找得到它。", x, y + 8, 19.5, { Font::Regular, 13, p.warn });
		y += 27.5;
	}
	y += 16;
	y += BuildInput("edit.username", L"用户名", username, x, y, width) + 16;

	double button = ui.canvas.Measure(L"生成密码", { Font::Medium, 14 }) + 34;
	double height = BuildInput("edit.password", L"密码", password, x, y, width - button - 8);
	ui.Button("edit.generate", x + width - button, y + height - 46, L"生成密码", false, [this]
	{
		generating = !generating;
		if (generating) Roll();
	}, false, 46, generating);
	y += height + 16;

	double shown = ui.Animate("edit.generator", generating, motion::Expand);
	if (shown > 0)
	{
		ui.PushClip({ page.x, y, page.w, GeneratorHeight * shown });
		BuildGenerator(x, y, width);
		ui.PopClip();
		y += (GeneratorHeight + 16) * shown;
	}

	style = {};
	style.placeholder = L"没有就留空";
	y += BuildInput("edit.key", L"验证码密钥", key, x, y, width, style) + 16;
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
	ui.Text(L"网址", x, y, 19.5, { Font::Regular, 13, p.sub });
	y += 25.5;
	for (size_t i = 0; i < references.size(); i++)
	{
		auto id = "edit.reference" + std::to_string(i);
		Rect box{ x, y, 100, 46 };
		ui.Hit(id + ".type", box, [this, i, box]
		{
			selecting = static_cast<int>(i);
			selectBox = box;
		});
		ui.Box(box, radius::Input, p.field, p.line);
		ui.Text(TypeNames[static_cast<vint>(references[i].type)], box.x + 11, y, 46, { Font::Regular, 14, p.ink });
		DrawIcon(ui.canvas, Icon::Chevron, box.Right() - 28, y + 13, p.sub, p.field);
		ui.FocusRing(id + ".type", box, radius::Input);

		InputStyle style;
		style.placeholder = L"example.com";
		ui.Input(id, references[i].input->field, { x + 108, y, width - 108 - 52, 46 }, style);
		ui.IconButton(id + ".remove", x + width - 44, y + 1, Icon::Minus, p.panel, [this, i]
		{
			edit->GetCode()->RemoveReference(references[i].reference);
			references[i].input->Load(L"");
			references.erase(references.begin() + i);
		});
		y += 54;
	}
	ui.Button("edit.add", x, y, L"添加网址", false, [this]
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
	ui.Box({ x, y, width, GeneratorHeight }, radius::Card, p.card, p.line);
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
	bool wide = width >= 180 * 2 + 28;
	double slider = wide ? (width - 28) / 2 : width;
	Slider("edit.length", L"长度 ", { x, y + 70, slider, 32 }, gacpass::IEditCodeViewModel::MinLength, gacpass::IEditCodeViewModel::MaxLength, length);
	Slider("edit.special", L"符号 ", { wide ? x + slider + 28 : x, wide ? y + 70 : y + 98, slider, 32 }, 0, gacpass::IEditCodeViewModel::MaxSpecial, special);

	y += GeneratorHeight - 38 - 44;
	ui.Text(L"强度 " + itow(edit->GetStrength(length, special)) + L" 位", x, y, 44, { Font::Regular, 14, p.sub });
	double use = ui.Button("edit.use", x + width, y, L"使用", true, [this]
	{
		password.field.SetText(generated);
		generating = false;
	}, true);
	ui.Button("edit.again", x + width - use - 8, y, L"换一个", false, [this] { Roll(); }, true);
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

void EditPage::BuildTop()
{
	if (selecting < 0) return;
	auto& p = *ui.palette;
	ui.SetTopBounds(ui.window);
	ui.Hit("select", ui.window, [this] { selecting = -1; }).focusable = false;
	Rect list{ selectBox.x, selectBox.Bottom() + 4, 132, 3 * 40 + 8 };
	if (list.Bottom() > ui.window.h - 16) list.y = selectBox.y - 4 - list.h;
	ui.Box(list, radius::Input, p.card, p.line);
	for (int i = 0; i < 3; i++)
	{
		auto id = "select." + std::to_string(i);
		Rect item{ list.x + 4, list.y + 4 + i * 40, list.w - 8, 40 };
		ui.Hit(id, item, [this, i]
		{
			references[selecting].type = static_cast<gacpass::HostType>(i);
			selecting = -1;
		});
		if (ui.IsHovered(id)) ui.Box(item, 7, p.hover);
		bool current = static_cast<int>(references[selecting].type) == i;
		ui.Text(TypeNames[i], item.x + 10, item.y, 40, { current ? Font::Medium : Font::Regular, 14, p.ink });
		if (current) DrawCheck(ui.canvas, { { item.Right() - 26, item.y + 20 }, { item.Right() - 22, item.y + 24 }, { item.Right() - 13, item.y + 15 } }, 1, p.accent, 1.8);
		ui.FocusRing(id, item, 7);
	}
}
