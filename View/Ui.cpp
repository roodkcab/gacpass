#include "Ui.h"
#include "LocalizedText.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <numbers>
#ifdef __APPLE__
#include "GraphicsElement/CoreGraphics/GuiCocoaElement.h"
#elif defined(_WIN32)
#include "GacUI.Windows.h"
#else
#include "GuiWaylandElement.h"
#endif

using namespace vl;
using namespace vl::presentation::compositions;
using namespace vl::presentation::controls;
using namespace vl::presentation::elements;
using namespace vl::presentation::templates;
using namespace view;
namespace gac = vl::presentation;

namespace
{
#ifdef __APPLE__
	using PlatformElement = GuiCocoaElement;
	using PlatformElementArgs = GuiCocoaElementEventArgs;
#elif defined(_WIN32)
	using PlatformElement = GuiDirect2DElement;
	using PlatformElementArgs = GuiDirect2DElementEventArgs;
#else
	using PlatformElement = GuiWaylandElement;
	using PlatformElementArgs = GuiWaylandElementEventArgs;
#endif

	gac::Color ToGac(const Color& color)
	{
		auto part = [](double value) { return static_cast<unsigned char>(std::lround(value * 255)); };
		return gac::Color(part(color.r), part(color.g), part(color.b), part(color.a));
	}

	gac::Rect ToGac(const Rect& rect)
	{
		auto left = static_cast<vint>(std::lround(rect.x)), top = static_cast<vint>(std::lround(rect.y));
		return { left, top, static_cast<vint>(std::lround(rect.Right())), static_cast<vint>(std::lround(rect.Bottom())) };
	}

	class KeyboardControl : public GuiCustomControl
	{
	public:
		KeyboardControl()
			: GuiCustomControl(gac::theme::ThemeName::CustomControl)
		{
			// Tab 由 Ui 自己处理
			SetAcceptTabInput(true);
			SetFocusableComposition(boundsComposition);
		}
	};

	// previewKey 事件分不清按下和松开，快捷键管理器只在按下时、并且在文本框之前收到按键
	class KeyManager : public GuiShortcutKeyManager
	{
	public:
		KeyManager(std::function<bool(const gac::NativeWindowKeyInfo&)> _handler) : handler(std::move(_handler)) {}

		bool Execute(const gac::NativeWindowKeyInfo& info)override { return handler(info); }

	private:
		std::function<bool(const gac::NativeWindowKeyInfo&)> handler;
	};
}

void view::DrawCheck(Canvas& canvas, const Point (&points)[3], double progress, const Color& color, double width)
{
	double first = std::hypot(points[1].x - points[0].x, points[1].y - points[0].y);
	double second = std::hypot(points[2].x - points[1].x, points[2].y - points[1].y);
	double length = progress * (first + second);
	if (length <= 0) return;
	auto between = [](const Point& a, const Point& b, double t) { return Point{ a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t }; };
	auto p = between(points[0], points[1], std::min(1.0, length / first));
	Path path;
	path.Move(points[0].x, points[0].y).Line(p.x, p.y);
	if (length > first)
	{
		p = between(points[1], points[2], (length - first) / second);
		path.Line(p.x, p.y);
	}
	canvas.Stroke(path, color, width);
}

/***********************************************************************
Field
***********************************************************************/

Field::Field(Ui& _ui, Font _font, int _size, bool password)
	: ui(_ui)
	, font(_font)
	, size(_size)
{
	container = new GuiBoundsComposition;
	container->SetVisible(false);
	box = new GuiSinglelineTextBox(gac::theme::ThemeName::SinglelineTextBox);
	container->AddChild(box->GetBoundsComposition());
	// 顶层始终在输入框上面
	ui.container->InsertChild(ui.container->Children().Count() - 1, container);

	bool mono = font == Font::Mono || font == Font::MonoMedium;
	gac::FontProperties properties;
	properties.fontFamily = mono ? L"Geist Mono" : L"Geist";
	properties.size = _size;
	properties.bold = font == Font::SemiBold;
	box->SetFont(properties);
	if (password) box->SetPasswordChar(L'\x2022');
	box->TextChanged.AttachLambda([this](GuiGraphicsComposition*, GuiEventArgs&)
	{
		if (loading) return;
		if (changed) changed();
		ui.Invalidate();
	});
	box->GetFocusableComposition()->GetEventReceiver()->gotFocus.AttachLambda([this](GuiGraphicsComposition*, GuiEventArgs&)
	{
		ui.focused = id;
		bool secret = box->GetPasswordChar() != 0;
#ifdef _WIN32
		// The entry editor shows its password in clear text.
		secret = secret || id == "edit.password";
#endif
		SetFieldFocus(ui.container->GetRelatedControlHost()->GetNativeWindow(), secret);
		ui.Invalidate();
	});
	box->GetFocusableComposition()->GetEventReceiver()->lostFocus.AttachLambda([this](GuiGraphicsComposition*, GuiEventArgs&)
	{
		SetFieldFocus(ui.container->GetRelatedControlHost()->GetNativeWindow(), false);
		if (blur) blur();
	});
	ui.fields.push_back(this);
	// 先注册到界面再套用颜色，运行中新建的输入框也要有
	if (ui.palette) ApplyPalette(*ui.palette);
}

WString Field::GetText()
{
	return box->GetText();
}

void Field::SetText(const WString& text)
{
	loading = true;
	box->LoadTextAndClearUndoRedo(text);
	loading = false;
	ui.Invalidate();
}

void Field::SelectAll()
{
	box->SetCaret(gac::TextPos(0, 0), gac::TextPos(0, box->GetText().Length()));
}

void Field::Place(const Rect& visible, const Rect& bounds)
{
	container->SetVisible(!visible.Empty());
	container->SetExpectedBounds(ToGac(visible));
	// 文字行高由字体决定，在框内垂直居中
	double height = std::ceil(size * 1.3), rise = 0;
#if !defined(_WIN32) && !defined(__APPLE__)
	// Pango can otherwise choose a tall calligraphic face outside the one-line clip.
	if (font == Font::Regular && !box->GetPasswordChar())
	{
		bool arabic = TextStyle{ font, size }.RightToLeft(box->GetText());
		auto family = arabic ? L"Geist,DejaVu Sans,Noto Sans Arabic" : L"Geist";
		auto properties = box->GetFont().Value();
		if (properties.fontFamily != family)
		{
			properties.fontFamily = family;
			box->SetFont(properties);
		}
		if (arabic) height = std::ceil(size * 1.6);
	}
#endif
	// 有中文时文本框会把整行放低，这里抵消掉，和画布上的文字对齐
	if (!box->GetPasswordChar() && std::ranges::any_of(std::wstring_view(box->GetText().Buffer()), [](wchar_t c) { return c >= 0x2E80; }))
	{
		TextStyle style{ font, size };
		rise = ui.canvas.Ascent(WString::FromChar(0x4E2D), style) - ui.canvas.Ascent(L"a", style);
	}
	Rect inner{ bounds.x - visible.x, bounds.Center().y - height / 2 - rise - visible.y, bounds.w, height };
	// 文本框的文字四周固定留 2 像素
	inner = inner.Inset(-2);
	box->GetBoundsComposition()->SetExpectedBounds(ToGac(inner));
}

void Field::Hide()
{
	id.clear();
	container->SetVisible(false);
}

void Field::ApplyPalette(const Palette& value)
{
	if (palette == &value) return;
	palette = &value;
	box->SetControlTemplate([&value](const reflection::description::Value&) -> GuiControlTemplate*
	{
		auto text = Ptr(new gac::DocumentStyle), selection = Ptr(new gac::DocumentStyle);
		text->styles = Ptr(new gac::DocumentStyleProperties);
		text->styles->color = ToGac(value.ink);
		text->styles->backgroundColor = gac::Color(0, 0, 0, 0);
		selection->styles = Ptr(new gac::DocumentStyleProperties);
		selection->styles->color = ToGac(value.ink);
		selection->styles->backgroundColor = ToGac(Mix(value.field, value.accent, 0.35));
		auto baseline = Ptr(new gac::DocumentModel);
		baseline->styles.Add(L"#Default-Override", text);
		baseline->styles.Add(L"#Selection-Override", selection);
		auto result = new GuiDocumentLabelTemplate;
		result->SetBaselineDocument(baseline);
		result->SetCaretColor(ToGac(value.accent));
		return result;
	});
}

/***********************************************************************
Ui：每帧更新
***********************************************************************/

Ui::Ui(GuiGraphicsComposition* _container, std::function<void()> _build, std::function<void()> _buildTop)
	: container(_container)
	, base{ nullptr, std::move(_build) }
	, top{ nullptr, std::move(_buildTop) }
{
	keyboard = new KeyboardControl;
	container->AddChild(keyboard->GetBoundsComposition());
	Attach(base);
	base.composition->SetAlignmentToParent(gac::Margin(0, 0, 0, 0));
	Attach(top);
	top.composition->SetVisible(false);

	auto events = container->GetEventReceiver();
	events->mouseMove.AttachLambda([this](GuiGraphicsComposition*, GuiMouseEventArgs& arguments) { MouseMove({ static_cast<double>(arguments.x), static_cast<double>(arguments.y) }); });
	events->mouseLeave.AttachLambda([this](GuiGraphicsComposition*, GuiEventArgs&) { MouseMove({ -1, -1 }); });
	events->verticalWheel.AttachLambda([this](GuiGraphicsComposition*, GuiMouseEventArgs& arguments) { Wheel({ static_cast<double>(arguments.x), static_cast<double>(arguments.y) }, arguments.wheel); });
	// 按在输入框上时由文本框处理，也要让列表停下
	events->mouseDown.AttachLambda([this](GuiGraphicsComposition*, GuiMouseEventArgs& arguments)
	{
		if (auto scroll = FindScroll({ static_cast<double>(arguments.x), static_cast<double>(arguments.y) })) scroll->Hold();
	});
	events->keyUp.AttachLambda([this](GuiGraphicsComposition*, GuiKeyEventArgs& arguments) { if (arguments.code == gac::VKEY::KEY_BACK) backHeld = false; });
	// 切换焦点的 Tab 不输入到文本框里
	events->previewCharInput.AttachLambda([](GuiGraphicsComposition*, GuiCharEventArgs& arguments) { arguments.handled = arguments.code == L'\t'; });
	container->GetRelatedControlHost()->SetShortcutKeyManager(new KeyManager([this](const gac::NativeWindowKeyInfo& info) { return KeyDown(info); }));
}

void Ui::Attach(Surface& surface)
{
	auto composition = surface.composition = new GuiBoundsComposition;
	auto element = Ptr(PlatformElement::Create());
	element->Rendering.AttachLambda([this, &surface](GuiGraphicsComposition*, PlatformElementArgs& arguments)
	{
#ifdef _WIN32
		Draw(surface, arguments.rt);
#else
		Draw(surface, arguments.context);
#endif
	});
	composition->SetOwnedElement(element);
	container->AddChild(composition);

	auto point = [composition](GuiMouseEventArgs& arguments)
	{
		auto bounds = composition->GetGlobalBounds();
		return Point{ static_cast<double>(arguments.x + bounds.x1), static_cast<double>(arguments.y + bounds.y1) };
	};
	auto on = [=, this](GuiMouseEvent& event, gac::NativeMouseButton button, void (Ui::*handler)(const Point&))
	{
		event.AttachLambda([=, this](GuiGraphicsComposition*, GuiMouseEventArgs& arguments)
		{
			if (arguments.button != button) return;
#ifdef __APPLE__
			combining = arguments.osSuper;
#else
			combining = arguments.ctrl;
#endif
			(this->*handler)(point(arguments));
		});
	};
	auto events = composition->GetEventReceiver();
	on(events->mouseDown, gac::NativeMouseButton::Left, &Ui::MouseDown);
	on(events->mouseUp, gac::NativeMouseButton::Left, &Ui::MouseUp);
	on(events->mouseDoubleClick, gac::NativeMouseButton::Left, &Ui::DoubleClick);
	on(events->mouseDown, gac::NativeMouseButton::Right, &Ui::RightMouseDown);
}

void Ui::SetPalette(const Palette& value)
{
	palette = &value;
	for (auto field : fields) field->ApplyPalette(value);
	Invalidate();
}

double Ui::Time()
{
	using namespace std::chrono;
	return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

void Ui::Tick(double time)
{
	if (time < wake) return;
	now = time;
	Layout();
	SetFastTimer(gliding);
	// 不等下一帧，否则移动时输入框里的文字会落后于边框
	container->GetRelatedControlHost()->ForceCalculateSizeImmediately();
	container->GetRelatedGraphicsHost()->RequestRender();
}

void Ui::Layout()
{
	auto bounds = container->GetCachedBounds();
	window = { 0, 0, static_cast<double>(bounds.Width()), static_cast<double>(bounds.Height()) };
	wake = INFINITY;
	regions.clear();
	ignored = {};
	scrolls.clear();
	escapes.clear();
	drag.ClearTargets();
	modalScroll = 0;
	gliding = false;
	for (auto& [id, transition] : transitions) transition.used = false;
	for (auto& [id, clock] : clocks) clock.used = false;
	std::vector<Field*> shown;
	for (auto field : fields)
	{
		if (!field->id.empty()) shown.push_back(field);
		field->id.clear();
	}

	topBounds = {};
	base.build();
	top.build();
	top.composition->SetVisible(!topBounds.Empty());
	top.composition->SetExpectedBounds(ToGac(topBounds));
	ScrollWhileDragging();

	// 不再显示的内容，下次出现时从头开始
	std::erase_if(transitions, [](auto& item) { return !item.second.used; });
	std::erase_if(clocks, [](auto& item) { return !item.second.used; });
	for (auto field : shown)
	{
		if (field->id.empty()) field->Hide();
	}
	for (auto& [id, glide] : glides)
	{
		if (std::ranges::find(scrolls, id, &Scroll::id) == scrolls.end()) glide.Jump(glide.GetPosition());
	}
	if (!focused.empty() && !FindRegion(focused)) ReleaseFocus();

	hovered.clear();
	for (auto& region : regions)
	{
		if (region.click && !drag.IsActive() && region.visible.Contains(mouse)) hovered = region.id;
	}
	auto cursor = hovered.empty() ? gac::INativeCursor::Arrow : gac::INativeCursor::Hand;
	auto resources = gac::GetCurrentController()->ResourceService();
	base.composition->SetAssociatedCursor(resources->GetSystemCursor(cursor));
	top.composition->SetAssociatedCursor(resources->GetSystemCursor(cursor));
}

void Ui::Draw(Surface& surface, void* context)
{
	drawing = true;
	canvas.Begin(context);
	surface.build();
	// 两层共用文字缓存，都画完才清理
	if (&surface == &top || !top.composition->GetVisible()) canvas.End();
	drawing = false;
}

void Ui::SetTopBounds(const Rect& bounds)
{
	if (drawing || bounds.Empty()) return;
	if (topBounds.Empty())
	{
		topBounds = bounds;
		return;
	}
	double left = std::min(topBounds.x, bounds.x), y = std::min(topBounds.y, bounds.y);
	topBounds = { left, y, std::max(topBounds.Right(), bounds.Right()) - left, std::max(topBounds.Bottom(), bounds.Bottom()) - y };
}

/***********************************************************************
Ui：动画
***********************************************************************/

double Ui::Curve(double t, Ease ease)
{
	switch (ease)
	{
	case Ease::Default: return Bezier(0.2, 0.9, 0.25, 1, t).value;
	case Ease::Out: return Bezier(0, 0, 0.58, 1, t).value;
	case Ease::Ring: return Bezier(0.3, 0, 0.2, 1, t).value;
	case Ease::Join: return Bezier(0.6, 0, 0.15, 1, t).value;
	default: return t;
	}
}

double Ui::Animate(const std::string& id, double target, double duration, Ease ease)
{
	auto [item, isNew] = transitions.try_emplace(id, Transition{ target, target, now, 0, ease, true });
	auto& t = item->second;
	t.used = true;
	auto value = [&]
	{
		double progress = t.duration > 0 ? std::min(1.0, (now - t.start) / t.duration) : 1;
		return progress >= 1 ? t.to : t.from + (t.to - t.from) * Curve(progress, t.ease);
	};
	if (t.to != target) t = { value(), target, now, ReduceMotion() ? 0 : duration, ease, true };
	if (now < t.start + t.duration) WakeAfter(0);
	return value();
}

double Ui::Elapsed(const std::string& id, int64_t key, double total)
{
	auto [item, isNew] = clocks.try_emplace(id, Clock{ key, now, true });
	auto& clock = item->second;
	clock.used = true;
	if (clock.key != key) clock = { key, now, true };
	if (ReduceMotion()) return 1e9;
	double elapsed = now - clock.start;
	if (elapsed < total) WakeAfter(0);
	return elapsed;
}

void Ui::WakeAfter(double milliseconds)
{
	wake = std::min(wake, now + milliseconds);
}

/***********************************************************************
Ui：交互
***********************************************************************/

Region& Ui::Hit(const std::string& id, const Rect& rect, std::function<void()> click)
{
	if (drawing || !interactive) return ignored;
	Region region;
	region.id = id;
	region.rect = region.visible = rect;
	if (!clips.empty()) region.visible = rect.Intersect(clips.back());
	region.click = std::move(click);
	if (!openScrolls.empty())
	{
		auto& scroll = scrolls[openScrolls.back()];
		region.scroll = scroll.glide;
		region.viewport = scroll.viewport;
	}
	region.focusable = !(region.scroll ? region.viewport : region.visible).Empty();
	regions.push_back(std::move(region));
	return regions.back();
}

Region* Ui::FindRegion(const std::string& id)
{
	auto region = std::ranges::find(regions, id, &Region::id);
	return region == regions.end() ? nullptr : &*region;
}

void Ui::Focus(const std::string& id)
{
	focused = id;
	if (id == "edit.title") glides["edit"].Jump(0);
	// 控件可能要等下一次布局才出现
	Layout();
	auto region = FindRegion(id);
	if (!region) return;
	if (region->field)
	{
		if (region->visible.Empty())
		{
			Reveal(id);
			Layout();
			region = FindRegion(id);
			if (!region) return;
		}
		region->field->box->SetFocused();
		focused = id;
	}
	else
	{
		keyboard->SetFocused();
	}
	Reveal(id);
}

void Ui::Reveal(const std::string& id)
{
	auto region = FindRegion(id);
	if (region && region->scroll)
	{
		double above = region->viewport.y + 8 - region->rect.y, below = region->rect.Bottom() + 8 - region->viewport.Bottom();
		region->scroll->Jump(region->scroll->GetPosition() + (above > 0 ? -above : std::max(below, 0.0)));
	}
	Invalidate();
}

void Ui::ReleaseFocus()
{
	focused.clear();
	keyboard->SetFocused();
}

void Ui::OnEscape(std::function<void()> action)
{
	if (!drawing && interactive) escapes.push_back(std::move(action));
}

void Ui::BeginModal()
{
	if (drawing) return;
	for (auto& region : regions) region.focusable = false;
	escapes.clear();
	modalScroll = scrolls.size();
}

void Ui::DropTarget(const std::string& id, const Rect& rect, std::function<void()> drop)
{
	if (drawing || !interactive) return;
	drag.AddTarget(id, clips.empty() ? rect : rect.Intersect(clips.back()), std::move(drop));
	if (!openScrolls.empty()) scrolls[openScrolls.back()].dropping = true;
}

void Ui::ScrollWhileDragging()
{
	double elapsed = std::min(now - std::exchange(dragTime, now), 50.0);
	if (!drag.IsActive()) return;
	for (auto& scroll : scrolls)
	{
		if (!scroll.dropping || mouse.x < scroll.viewport.x || mouse.x >= scroll.viewport.Right()) continue;
		double before = scroll.glide->GetPosition(), speed = Drag::GetScrollSpeed(mouse.y, scroll.viewport.y, scroll.viewport.Bottom());
		if (speed == 0) continue;
		scroll.glide->Jump(before + speed * elapsed);
		// 刚靠近边缘的那一帧时间可能是 0
		if (elapsed > 0 && scroll.glide->GetPosition() == before) continue;
		gliding = true;
		WakeAfter(0);
	}
}

void Ui::MouseMove(const Point& p)
{
	mouse = p;
	if (drag.Move(p))
	{
		pressed.clear();
	}
	else if (!pressed.empty())
	{
		auto region = FindRegion(pressed);
		if (region && region->drag) region->drag(p);
	}
	Invalidate();
}

void Ui::MouseDown(const Point& p)
{
	mouse = p;
	pressed.clear();
	focusVisible = false;
	for (auto& region : regions)
	{
		if (region.visible.Contains(p)) pressed = region.id;
	}
	auto region = FindRegion(pressed);
	auto scroll = FindScroll(p);
	// 盖在滚动区上面的控件照常点击
	brakedBefore = std::exchange(braked, scroll && (!region || region->scroll == scroll) && scroll->Hold());
	if (braked)
	{
		pressed.clear();
		Invalidate();
		return;
	}
	if (region && region->lift) drag.Press(p, region->lift);
	if (region && region->field)
	{
		// 点在输入框的边上也算点中输入框
		if (region->field->container->GetVisible()) region->field->box->SetFocused();
		else Focus(pressed);
	}
	else if (!region || !region->keepFocus)
	{
		ReleaseFocus();
		// 输入框失去焦点时可能重新布局
		region = FindRegion(pressed);
		if (region && region->drag) region->drag(p);
	}
	Invalidate();
}

void Ui::RightMouseDown(const Point& p)
{
	if (drag.IsActive()) return;
	mouse = p;
	focusVisible = false;
	std::function<void(const Point&)> menu;
	for (auto& region : regions)
	{
		if (region.visible.Contains(p)) menu = region.menu;
	}
	ReleaseFocus();
	if (menu) menu(p);
	Invalidate();
}

void Ui::MouseUp(const Point& p)
{
	if (drag.Release(p))
	{
		Invalidate();
		return;
	}
	auto region = FindRegion(pressed);
	pressed.clear();
	if (region && region->visible.Contains(p) && region->click)
	{
		auto click = region->click;
		click();
	}
	Invalidate();
}

void Ui::DoubleClick(const Point& p)
{
	// 第一下只是刹车，没有选中鼠标下的条目
	if (braked || brakedBefore) return;
	std::function<void()> action;
	for (auto& region : regions)
	{
		if (region.visible.Contains(p)) action = region.doubleClick;
	}
	if (action) action();
	Invalidate();
}

Glide* Ui::FindScroll(const Point& p)
{
	Glide* glide = nullptr;
	for (size_t i = modalScroll; i < scrolls.size(); i++)
	{
		if (scrolls[i].viewport.Contains(p)) glide = scrolls[i].glide;
	}
	return glide;
}

void Ui::Wheel(const Point& p, double delta)
{
	auto scroll = FindScroll(p);
	if (!scroll) return;
	double distance = -delta / 120 * 60;
	if (ReduceMotion()) scroll->Jump(scroll->GetPosition() + distance);
	else scroll->Scroll(distance, Time(), GetScrollSource(delta));
	Invalidate();
}

bool Ui::KeyDown(const gac::NativeWindowKeyInfo& arguments)
{
	if (arguments.code == gac::VKEY::KEY_ESCAPE && drag.IsActive())
	{
		// 此时可能还按着多选用的 ⌘ 或 Ctrl
		drag.Cancel();
		Invalidate();
		return true;
	}
#ifdef __APPLE__
	bool shortcut = arguments.osSuper;
#else
	bool shortcut = arguments.ctrl;
#endif
#ifdef _WIN32
	bool pasteShortcut = shortcut && !arguments.osSuper;
#elif defined(__APPLE__)
	bool pasteShortcut = shortcut && !arguments.ctrl && !arguments.shift;
#else
	bool pasteShortcut = shortcut && !arguments.osSuper && !arguments.shift;
#endif
	if (pasteShortcut && !arguments.alt && arguments.code == gac::VKEY::KEY_V)
	{
		auto region = FindRegion(focused);
		if (auto field = region ? region->field : nullptr)
		{
			auto content = paste(bool(field->pasteKey));
			if (field->pasteKey) field->pasteKey(content);
			else if (content.text != L"") field->box->SetSelectionText(content.text);
		}
		return true;
	}
	if (shortcut && !arguments.alt && !arguments.shift)
	{
		using Key = gac::VKEY;
		if (arguments.code == Key::KEY_S)
		{
			for (auto& region : regions)
			{
				if (!region.saveShortcut || !region.focusable) continue;
				auto save = region.click;
				save();
				return true;
			}
		}
		auto region = FindRegion(focused);
		auto field = region ? region->field : nullptr;
		if (field && field->copySelection && (arguments.code == Key::KEY_C || arguments.code == Key::KEY_X))
		{
			auto box = field->box;
			if (box->CanCopy() && field->copySelection(box->GetSelectionText()) && arguments.code == Key::KEY_X)
				box->SetSelectionText(L"");
			return true;
		}
	}
#ifdef _WIN32
	// Native text-box shortcuts otherwise bypass ClipboardGuard.
	if (arguments.ctrl && !arguments.alt && !arguments.osSuper)
	{
		auto region = FindRegion(focused);
		auto box = region && region->field ? region->field->box : nullptr;
		if (arguments.code == gac::VKEY::KEY_C || arguments.code == gac::VKEY::KEY_X)
		{
			if (box && box->CanCopy() && copy(box->GetSelectionText()) && arguments.code == gac::VKEY::KEY_X)
				box->SetSelectionText(L"");
			return true;
		}
	}
#endif
	if (arguments.ctrl || arguments.alt || arguments.osSuper) return false;
	combining = false;
	auto region = FindRegion(focused);
	auto field = region ? region->field : nullptr;
	switch (arguments.code)
	{
	case gac::VKEY::KEY_TAB:
		{
			std::vector<std::string> order;
			vint current = -1;
			for (auto& candidate : regions)
			{
				if (!candidate.focusable) continue;
				if (candidate.id == focused) current = static_cast<vint>(order.size());
				order.push_back(candidate.id);
			}
			if (order.empty()) return true;
			vint count = static_cast<vint>(order.size());
			vint next = current == -1 ? (arguments.shift ? count - 1 : 0) : (current + (arguments.shift ? count - 1 : 1)) % count;
			focusVisible = true;
			Focus(order[next]);
			return true;
		}
	case gac::VKEY::KEY_ESCAPE:
		{
			auto action = field && field->cancel ? field->cancel : escapes.empty() ? nullptr : escapes.back();
			if (!action) return false;
			action();
		}
		break;
	case gac::VKEY::KEY_BACK:
		{
			// 组字时的按键不会传到这里，按住退格清空组字后，第一次收到的就是自动重复
			bool held = std::exchange(backHeld, true) || IsKeyRepeat(arguments.autoRepeatKeyDown);
			if (!field || !field->erase || field->GetText() != L"") return false;
			if (!held) field->erase();
		}
		break;
	case gac::VKEY::KEY_UP:
	case gac::VKEY::KEY_DOWN:
		if (!field || !field->arrow) return false;
		field->arrow(arguments.code == gac::VKEY::KEY_UP ? -1 : 1);
		break;
	case gac::VKEY::KEY_LEFT:
	case gac::VKEY::KEY_RIGHT:
		if (!region || !region->step) return false;
		{
			auto step = region->step;
			step(arguments.code == gac::VKEY::KEY_LEFT ? -1 : 1);
		}
		break;
	case gac::VKEY::KEY_RETURN:
		if (field)
		{
			if (!field->enter) return false;
			field->enter();
			break;
		}
		[[fallthrough]];
	case gac::VKEY::KEY_SPACE:
		if (field || !region || !region->click) return false;
		{
			auto click = region->click;
			click();
		}
		break;
	default:
		return false;
	}
	Invalidate();
	return true;
}

/***********************************************************************
Ui：容器
***********************************************************************/

void Ui::PushClip(const Rect& rect, double radius)
{
	clips.push_back(clips.empty() ? rect : rect.Intersect(clips.back()));
	canvas.Save();
	canvas.Clip(radius > 0 ? Path::Round(rect, radius) : Path::Box(rect));
}

void Ui::PopClip()
{
	clips.pop_back();
	canvas.Restore();
}

double Ui::BeginScroll(const std::string& id, const Rect& viewport)
{
	PushClip(viewport);
	auto& glide = glides[id];
	if (!drawing)
	{
		glide.Step(now);
		if (glide.IsMoving())
		{
			gliding = true;
			WakeAfter(0);
		}
		scrolls.push_back({ id, clips.back(), &glide });
	}
	auto scroll = std::ranges::find(scrolls, id, &Scroll::id);
	// 动画里用小数，画在整数的物理像素上，慢慢滑时文字才不发虚
	scroll->offset = std::round(glide.GetPosition() * canvas.scale) / canvas.scale;
	openScrolls.push_back(scroll - scrolls.begin());
	return viewport.y - scroll->offset;
}

void Ui::EndScroll(double bottom)
{
	auto& [id, viewport, glide, offset, dropping] = scrolls[openScrolls.back()];
	openScrolls.pop_back();
	PopClip();
	if (viewport.Empty()) return;
	double height = bottom + offset - viewport.y;
	double limit = std::max(0.0, height - viewport.h);
	// 内容变短了，下一帧按新位置重排
	if (!drawing && glide->SetLimit(limit)) WakeAfter(0);
	if (limit > 0)
	{
		double length = std::max(24.0, viewport.h * viewport.h / height);
		double y = viewport.y + 2 + (viewport.h - 4 - length) * std::clamp(offset / limit, 0.0, 1.0);
		Box({ viewport.Right() - 6, y, 4, length }, 2, palette->line);
	}
}

/***********************************************************************
Ui：控件
***********************************************************************/

double Ui::Baseline(double top, double line, double size)
{
	// Geist 和 Geist Mono 的上伸 1.005、下伸 0.295。中文也按它们的基线对齐
	return top + (line - size * 1.3) / 2 + size * 1.005;
}

void Ui::Text(const WString& text, double x, double top, double line, const TextStyle& style, double maxWidth)
{
	double baseline = Baseline(top, line, style.size);
	if (style.RightToLeft(text) && canvas.Measure(text, style) > maxWidth)
	{
		// A native trimming sign can follow an embedded Latin run into the middle
		// of the line. Shape the logical prefix with an RTL mark before the ellipsis.
		const WString ending = L"\u200f…";
		if (canvas.Measure(ending, style) > maxWidth) return;
		vint low = 0, high = text.Length();
		while (low + 1 < high)
		{
			auto middle = TextBoundary(text, (low + high) / 2);
			if (middle == high) break;
			if (canvas.Measure(text.Left(middle) + ending, style) <= maxWidth) low = middle;
			else high = middle;
		}
		canvas.Text(text.Left(low) + ending, x, baseline, style);
	}
	else canvas.Text(text, x, baseline, style, maxWidth);
}

void Ui::TextCenter(const WString& text, double center, double top, double line, const TextStyle& style, double maxWidth)
{
	Text(text, center - std::min(maxWidth, canvas.Measure(text, style)) / 2, top, line, style, maxWidth);
}

void Ui::TextRight(const WString& text, double right, double top, double line, const TextStyle& style)
{
	Text(text, right - canvas.Measure(text, style), top, line, style);
}

double Ui::TextBlock(const WString& text, double x, double top, double width, double line, const TextStyle& style, bool center)
{
	double y = top;
	auto rows = canvas.Wrap(text, style, width, i18n::Current() != i18n::Language::Chinese);
	bool right = rows.size() > 1 && style.RightToLeft(text);
	for (auto& row : rows)
	{
		if (right) TextRight(row, x + width, y, line, style);
		else if (center) TextCenter(row, x + width / 2, y, line, style);
		else Text(row, x, y, line, style);
		y += line;
	}
	return y - top;
}

void Ui::Box(const Rect& rect, double radius, const Color& fill)
{
	canvas.Fill(Path::Round(rect, radius), fill);
}

void Ui::Box(const Rect& rect, double radius, const Color& fill, const Color& border)
{
	Box(rect, radius, fill);
	canvas.Stroke(Path::Round(rect.Inset(0.5), radius - 0.5), border, 1);
}

void Ui::DashedBorder(const Rect& rect, double radius, const Color& color)
{
	constexpr double On = 3, Period = 6, HalfPi = std::numbers::pi / 2;
	auto r = rect.Inset(0.5);
	Path path;
	auto dash = [&](double length, auto&& at)
	{
		// 每条边放整数段，两端各留半个空
		double period = length / std::max(1.0, std::round(length / Period)), gap = (period - On) / 2;
		for (double s = 0; s < length - 0.01; s += period)
		{
			auto a = at(s + gap), b = at(s + gap + On);
			path.Move(a.x, a.y).Line(b.x, b.y);
		}
	};
	auto corner = [&](double cx, double cy, double from)
	{
		dash(radius * HalfPi, [=](double s) { return Point{ cx + std::cos(from + s / radius) * radius, cy + std::sin(from + s / radius) * radius }; });
	};
	double w = r.w - radius * 2, h = r.h - radius * 2;
	dash(w, [&](double s) { return Point{ r.x + radius + s, r.y }; });
	dash(w, [&](double s) { return Point{ r.x + radius + s, r.Bottom() }; });
	dash(h, [&](double s) { return Point{ r.x, r.y + radius + s }; });
	dash(h, [&](double s) { return Point{ r.Right(), r.y + radius + s }; });
	corner(r.x + radius, r.y + radius, HalfPi * 2);
	corner(r.Right() - radius, r.y + radius, HalfPi * 3);
	corner(r.Right() - radius, r.Bottom() - radius, 0);
	corner(r.x + radius, r.Bottom() - radius, HalfPi);
	canvas.Stroke(path, color, 1);
}

void Ui::FocusRing(const std::string& id, const Rect& rect, double radius)
{
	if (!IsFocused(id)) return;
	auto region = FindRegion(id);
	if (!focusVisible && !(region && region->field)) return;
	canvas.Stroke(Path::Round(rect.Inset(-2), radius + 2), palette->accent, 2);
}

void Ui::IconButton(const std::string& id, double x, double y, Icon icon, const Color& background, std::function<void()> click)
{
	Rect rect{ x, y, 44, 44 };
	Hit(id, rect, std::move(click));
	double hover = Animate(id, IsHovered(id), motion::Hover);
	auto fill = Mix(background, palette->hover, hover);
	Box(rect, radius::Button, palette->hover.Alpha(hover));
	DrawIcon(canvas, icon, x + 12, y + 12, Mix(palette->sub, palette->ink, hover), fill);
	FocusRing(id, rect, radius::Button);
}

double Ui::Button(const std::string& id, double x, double y, const WString& text, bool primary, std::function<void()> click, bool alignRight, double height, bool active)
{
	TextStyle style{ primary ? Font::SemiBold : Font::Medium, 14, primary ? palette->inverse : palette->ink };
	double width = canvas.Measure(text, style) + (primary ? 40 : 34);
	Rect rect{ alignRight ? x - width : x, y, width, height };
	Hit(id, rect, std::move(click));
	double hover = Animate(id, IsHovered(id) || active, motion::Hover);
	if (primary)
	{
		Box(rect, radius::Button, Mix(palette->ink, palette->inkHover, hover));
	}
	else
	{
		Box(rect, radius::Button, palette->hover.Alpha(hover), palette->line);
	}
	TextCenter(text, rect.Center().x, y + (height - 21) / 2, 21, style);
	FocusRing(id, rect, radius::Button);
	return width;
}

void Ui::Input(const std::string& id, Field& field, const Rect& rect, const InputStyle& style)
{
	Rect inner{ rect.x + style.left, rect.y, rect.w - style.left - style.right, rect.h };
	if (!drawing && interactive)
	{
		Hit(id, rect, {}).field = &field;
		field.id = id;
		field.Place(style.preview ? Rect{} : clips.empty() ? inner : inner.Intersect(clips.back()), inner);
	}
	if (!style.frameless) Box(rect, style.radius, style.fill ? *style.fill : palette->field, Mix(palette->line, palette->warn, Animate(id, style.error, motion::Hover)));
	if (style.focusRing) FocusRing(id, rect, style.radius);
	auto text = field.GetText();
	if (style.preview) return;
	if (!interactive && text != L"")
	{
		// 文本框此时隐藏，由画布代替
		if (field.box->GetPasswordChar()) text = std::wstring(text.Length(), L'\x2022').c_str();
		Text(style.leftToRight ? LeftToRight(text) : text, inner.x, rect.y, rect.h, { field.font, field.size, palette->ink }, inner.w);
	}
	else if (style.placeholder != L"" && text == L"")
	{
		TextStyle hint{ (style.frameless && field.font == Font::Mono) || TextStyle{}.RightToLeft(style.placeholder) ? Font::Regular : field.font, field.size, palette->sub };
		if (style.frameless || i18n::Current() != i18n::Language::Chinese)
		{
			double needed = canvas.Measure(style.placeholder, hint);
			if (needed > inner.w)
			{
				hint.size *= (inner.w - 1) / needed;
				if (style.frameless) hint.size = std::max(11.0, hint.size);
			}
		}
		Text(style.placeholder, inner.x, rect.y, rect.h, hint, inner.w);
	}
}
