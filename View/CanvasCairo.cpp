#include "LocalizedText.h"
#include "Canvas.h"
#include "Utf8.h"
#include <cairo.h>
#include <cmath>
#include <fontconfig/fontconfig.h>
#include <map>
#include <pango/pangocairo.h>
#include <tuple>

using namespace vl;
using namespace view;

namespace
{
	constexpr const char* SansFamily = "Geist,Noto Sans CJK SC,Noto Sans SC,sans-serif";
	constexpr const char* MonoFamily = "Geist Mono,Noto Sans CJK SC,Noto Sans SC,monospace";

	struct Layout
	{
		PangoLayout* layout = nullptr;
		double width = 0;
		bool used = true;
	};

	void AddPath(cairo_t* cr, const Path& path)
	{
		cairo_new_path(cr);
		for (auto& [type, p] : path.commands)
		{
			switch (type)
			{
			case 'M': cairo_move_to(cr, p[0].x, p[0].y); break;
			case 'L': cairo_line_to(cr, p[0].x, p[0].y); break;
			case 'C': cairo_curve_to(cr, p[0].x, p[0].y, p[1].x, p[1].y, p[2].x, p[2].y); break;
			case 'Z': cairo_close_path(cr); break;
			}
		}
	}
}

struct Canvas::Impl
{
	using Key = std::tuple<std::string, Font, double, double, double, bool, bool>;

	cairo_t* cr = nullptr;
	PangoContext* context = pango_font_map_create_context(pango_cairo_font_map_get_default());
	// 只留上一帧用到的，不再显示的文字随即释放
	std::map<Key, Layout> layouts;

	Impl()
	{
		// 不取整字距，缩放后的位置才和设计一致
		pango_context_set_round_glyph_positions(context, false);
		auto options = cairo_font_options_create();
		cairo_font_options_set_hint_style(options, CAIRO_HINT_STYLE_NONE);
		cairo_font_options_set_hint_metrics(options, CAIRO_HINT_METRICS_OFF);
		cairo_font_options_set_antialias(options, CAIRO_ANTIALIAS_GRAY);
		pango_cairo_context_set_font_options(context, options);
		cairo_font_options_destroy(options);
	}

	~Impl()
	{
		for (auto& [key, layout] : layouts) g_object_unref(layout.layout);
		g_object_unref(context);
	}

	Layout& Get(const WString& text, const TextStyle& style, double maxWidth)
	{
		bool rtl = style.RightToLeft(text);
		bool japanese = i18n::Current() == i18n::Language::Japanese;
		auto [item, isNew] = layouts.try_emplace(Key{ ToUtf8(text), style.font, style.size, style.spacing, maxWidth, japanese, rtl });
		auto& result = item->second;
		result.used = true;
		if (!isNew) return result;

		auto description = pango_font_description_new();
		bool mono = style.font == Font::Mono || style.font == Font::MonoMedium;
		pango_font_description_set_family(description, japanese
			? (mono ? "Geist Mono,Noto Sans CJK JP,Noto Sans JP,monospace" : "Geist,Noto Sans CJK JP,Noto Sans JP,sans-serif")
			: (mono ? MonoFamily : SansFamily));
		pango_font_description_set_weight(description,
			style.font == Font::SemiBold ? PANGO_WEIGHT_SEMIBOLD :
			style.font == Font::Medium || style.font == Font::MonoMedium ? PANGO_WEIGHT_MEDIUM : PANGO_WEIGHT_NORMAL);
		pango_font_description_set_absolute_size(description, style.size * PANGO_SCALE);
		result.layout = pango_layout_new(context);
		pango_layout_set_font_description(result.layout, description);
		pango_font_description_free(description);
		auto& utf8 = std::get<0>(item->first);
		// A leading mark also sets the paragraph direction for lines starting with a product name.
		if (rtl) pango_layout_set_text(result.layout, ("\u200f" + utf8).c_str(), -1);
		else pango_layout_set_text(result.layout, utf8.data(), static_cast<int>(utf8.size()));
		pango_layout_set_single_paragraph_mode(result.layout, true);
		if (rtl || style.spacing != 0 || japanese)
		{
			auto attributes = pango_attr_list_new();
			if (rtl || japanese) pango_attr_list_insert(attributes, pango_attr_language_new(pango_language_from_string(rtl ? "ar" : "ja")));
			if (!rtl) pango_attr_list_insert(attributes, pango_attr_letter_spacing_new(static_cast<int>(style.spacing * style.size * PANGO_SCALE)));
			pango_layout_set_attributes(result.layout, attributes);
			pango_attr_list_unref(attributes);
		}
		PangoRectangle logical;
		pango_layout_get_extents(result.layout, nullptr, &logical);
		result.width = static_cast<double>(logical.width) / PANGO_SCALE;
		if (result.width > maxWidth)
		{
			pango_layout_set_ellipsize(result.layout, PANGO_ELLIPSIZE_END);
			pango_layout_set_width(result.layout, static_cast<int>(maxWidth * PANGO_SCALE));
			result.width = maxWidth;
		}
		return result;
	}

	void SetColor(const Color& color, double alpha)
	{
		cairo_set_source_rgba(cr, color.r, color.g, color.b, color.a * alpha);
	}
};

Canvas::Canvas()
	: impl(std::make_unique<Impl>())
{
}

Canvas::~Canvas() = default;

bool Canvas::LoadFonts(const std::filesystem::path& dir)
{
	for (auto name : { "Geist-Regular.ttf", "Geist-Medium.ttf", "Geist-SemiBold.ttf", "GeistMono-Regular.ttf", "GeistMono-Medium.ttf" })
	{
		if (!FcConfigAppFontAddFile(nullptr, reinterpret_cast<const FcChar8*>((dir / name).c_str()))) return false;
	}
	return true;
}

void Canvas::Begin(void* context)
{
	impl->cr = static_cast<cairo_t*>(context);
	double x = 1, y = 1;
	cairo_user_to_device_distance(impl->cr, &x, &y);
	scale = std::abs(y);
}

void Canvas::End()
{
	impl->cr = nullptr;
	std::erase_if(impl->layouts, [](auto& item)
	{
		if (!item.second.used) g_object_unref(item.second.layout);
		return !std::exchange(item.second.used, false);
	});
}

void Canvas::Save()
{
	if (impl->cr) cairo_save(impl->cr);
}

void Canvas::Restore()
{
	if (impl->cr) cairo_restore(impl->cr);
}

void Canvas::Translate(double x, double y)
{
	if (impl->cr) cairo_translate(impl->cr, x, y);
}

void Canvas::Scale(double s)
{
	if (impl->cr) cairo_scale(impl->cr, s, s);
}

void Canvas::Clip(const Path& path)
{
	if (!impl->cr) return;
	AddPath(impl->cr, path);
	cairo_clip(impl->cr);
}

void Canvas::Fill(const Path& path, const Color& color)
{
	if (!impl->cr || color.a * alpha <= 0) return;
	impl->SetColor(color, alpha);
	AddPath(impl->cr, path);
	cairo_fill(impl->cr);
}

void Canvas::Stroke(const Path& path, const Paint& paint, double width)
{
	if (!impl->cr || alpha <= 0) return;
	auto cr = impl->cr;
	if (paint.gradient)
	{
		auto pattern = cairo_pattern_create_linear(paint.from.x, paint.from.y, paint.to.x, paint.to.y);
		cairo_pattern_add_color_stop_rgba(pattern, 0, paint.color.r, paint.color.g, paint.color.b, paint.color.a * alpha);
		cairo_pattern_add_color_stop_rgba(pattern, 1, paint.end.r, paint.end.g, paint.end.b, paint.end.a * alpha);
		cairo_set_source(cr, pattern);
		cairo_pattern_destroy(pattern);
	}
	else
	{
		impl->SetColor(paint.color, alpha);
	}
	cairo_set_line_width(cr, width);
	cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
	cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
	AddPath(cr, path);
	cairo_stroke(cr);
}

double Canvas::Measure(const WString& text, const TextStyle& style)
{
	return impl->Get(text, style, 1e6).width;
}

double Canvas::Ascent(const WString& text, const TextStyle& style)
{
	return static_cast<double>(pango_layout_get_baseline(impl->Get(text, style, 1e6).layout)) / PANGO_SCALE;
}

void Canvas::Text(const WString& text, double x, double baseline, const TextStyle& style, double maxWidth)
{
	auto& layout = impl->Get(text, style, maxWidth);
	if (!impl->cr || alpha <= 0) return;
	impl->SetColor(style.color, alpha);
	cairo_move_to(impl->cr, x, baseline);
	pango_cairo_show_layout_line(impl->cr, pango_layout_get_line_readonly(layout.layout, 0));
	cairo_new_path(impl->cr);
}

bool view::ReduceMotion()
{
	return false;
}

Glide::Source view::GetScrollSource(double)
{
	return Glide::Source::Wheel;
}

bool view::IsKeyRepeat(bool)
{
	return false;
}

void view::SetFastTimer(bool)
{
}

void view::SetSystemAppearance(vl::presentation::INativeWindow*, bool)
{
}

std::shared_ptr<void> view::OnMinimize(vl::presentation::INativeWindow*, std::function<void(bool)>)
{
	// Wayland 不通知最小化。任务栏的缩略图取自窗口当前的内容，锁定后会跟着更新
	return nullptr;
}

void view::SetFieldFocus(vl::presentation::INativeWindow*, bool)
{
}
