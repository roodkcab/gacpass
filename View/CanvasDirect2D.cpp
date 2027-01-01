#include "LocalizedText.h"
#include "Canvas.h"
#include "GacUI.Windows.h"
#include <dwrite_3.h>
#include <wrl/client.h>
#include <map>
#include <stdexcept>

using namespace view;
using vl::WString;
using namespace vl::presentation::windows;

namespace
{
	template<class T> using Com = Microsoft::WRL::ComPtr<T>;

	void Check(HRESULT result)
	{
		if (FAILED(result)) throw std::runtime_error("Direct2D/DirectWrite error " + std::to_string(result));
	}

	// The resource bytes live as long as the executable. Keep the loader registered
	// until both the fields and the canvas have released their text layouts.
	struct Fonts
	{
		Com<IDWriteFactory5> factory;
		Com<IDWriteInMemoryFontFileLoader> loader;
		Com<IDWriteFontCollection1> collection;

		~Fonts()
		{
			collection.Reset();
			if (loader) factory->UnregisterFontFileLoader(loader.Get());
		}
	};

	Fonts fonts;

	D2D1_POINT_2F Pt(Point p)
	{
		return D2D1::Point2F(static_cast<float>(p.x), static_cast<float>(p.y));
	}

	D2D1_COLOR_F Rgba(Color color, double alpha)
	{
		return D2D1::ColorF(color.r, color.g, color.b, color.a * alpha);
	}

	Com<ID2D1PathGeometry> Geometry(const Path& path)
	{
		Com<ID2D1PathGeometry> geometry;
		Check(GetDirect2DFactory()->CreatePathGeometry(&geometry));
		Com<ID2D1GeometrySink> sink;
		Check(geometry->Open(&sink));
		sink->SetFillMode(D2D1_FILL_MODE_WINDING);
		bool open = false;
		for (auto& [type, p] : path.commands)
		{
			switch (type)
			{
			case 'M':
				if (open) sink->EndFigure(D2D1_FIGURE_END_OPEN);
				sink->BeginFigure(Pt(p[0]), D2D1_FIGURE_BEGIN_FILLED);
				open = true;
				break;
			case 'L': sink->AddLine(Pt(p[0])); break;
			case 'C': sink->AddBezier(D2D1::BezierSegment(Pt(p[0]), Pt(p[1]), Pt(p[2]))); break;
			case 'Z':
				sink->EndFigure(D2D1_FIGURE_END_CLOSED);
				open = false;
				break;
			}
		}
		if (open) sink->EndFigure(D2D1_FIGURE_END_OPEN);
		Check(sink->Close());
		return geometry;
	}
}

IDWriteFontCollection* GetApplicationFonts()
{
	return fonts.collection.Get();
}

bool Canvas::LoadFonts(const std::filesystem::path&)
{
	if (FAILED(GetDirectWriteFactory()->QueryInterface(IID_PPV_ARGS(&fonts.factory)))) return false;
	Com<IDWriteInMemoryFontFileLoader> loader;
	if (FAILED(fonts.factory->CreateInMemoryFontFileLoader(&loader)) ||
		FAILED(fonts.factory->RegisterFontFileLoader(loader.Get()))) return false;
	fonts.loader = loader;
	Com<IDWriteFontSetBuilder1> builder;
	if (FAILED(fonts.factory->CreateFontSetBuilder(&builder))) return false;
	for (int id = 101; id <= 105; ++id)
	{
		auto resource = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
		if (!resource) return false;
		auto data = LockResource(LoadResource(nullptr, resource));
		Com<IDWriteFontFile> file;
		if (!data || FAILED(loader->CreateInMemoryFontFileReference(fonts.factory.Get(), data,
			SizeofResource(nullptr, resource), nullptr, &file)) || FAILED(builder->AddFontFile(file.Get()))) return false;
	}
	Com<IDWriteFontSet> set;
	return SUCCEEDED(builder->CreateFontSet(&set)) && set->GetFontCount() == 5 &&
		SUCCEEDED(fonts.factory->CreateFontCollectionFromFontSet(set.Get(), &fonts.collection));
}

struct Canvas::Impl
{
	struct State
	{
		D2D1_MATRIX_3X2_F transform;
		unsigned layers = 0;
	};
	struct Line
	{
		Com<IDWriteTextLayout> layout;
		double width, ascent;
		bool used;
	};

	ID2D1RenderTarget* rt = nullptr;
	Com<ID2D1StrokeStyle> round;
	Com<ID2D1SolidColorBrush> solid;
	std::vector<State> stack;
	std::map<std::tuple<WString, Font, double, double, double, bool, bool>, Line> lines;

	Impl()
	{
		auto cap = D2D1_CAP_STYLE_ROUND;
		Check(GetDirect2DFactory()->CreateStrokeStyle(D2D1::StrokeStyleProperties(cap, cap, cap, D2D1_LINE_JOIN_ROUND), nullptr, 0, &round));
	}

	void Transform(const D2D1::Matrix3x2F& transform)
	{
		if (!rt) return;
		D2D1::Matrix3x2F previous;
		rt->GetTransform(&previous);
		rt->SetTransform(transform * previous);
	}

	Line& Get(const WString& text, const TextStyle& style, double width = 1e6)
	{
		bool rtl = style.RightToLeft(text);
		bool japanese = i18n::Current() == i18n::Language::Japanese;
		auto [it, created] = lines.try_emplace(std::make_tuple(text, style.font, style.size, style.spacing, width, japanese, rtl));
		auto& line = it->second;
		line.used = true;
		if (!created) return line;
		bool mono = style.font == Font::Mono || style.font == Font::MonoMedium;
		auto weight = style.font == Font::SemiBold ? DWRITE_FONT_WEIGHT_SEMI_BOLD :
			style.font == Font::Medium || style.font == Font::MonoMedium ? DWRITE_FONT_WEIGHT_MEDIUM : DWRITE_FONT_WEIGHT_NORMAL;
		auto factory = GetDirectWriteFactory();
		Com<IDWriteTextFormat> format;
		Check(factory->CreateTextFormat(mono ? L"Geist Mono" : L"Geist", fonts.collection.Get(), weight,
			DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, style.size, rtl ? L"ar" : japanese ? L"ja-JP" : L"zh-CN", &format));
		if (rtl)
		{
			Check(format->SetReadingDirection(DWRITE_READING_DIRECTION_RIGHT_TO_LEFT));
			// Trailing alignment keeps the existing left origin of the measured run.
			Check(format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING));
		}
		Check(format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP));
		auto count = static_cast<UINT32>(text.Length());
		Check(factory->CreateTextLayout(text.Buffer(), count, format.Get(), width, 1e6f, &line.layout));
		if (!rtl && style.spacing != 0)
		{
			Com<IDWriteTextLayout1> spaced;
			Check(line.layout.As(&spaced));
			Check(spaced->SetCharacterSpacing(0, style.size * style.spacing, 0, { 0, count }));
		}
		DWRITE_TEXT_METRICS metrics;
		Check(line.layout->GetMetrics(&metrics));
		line.width = metrics.widthIncludingTrailingWhitespace;
		if (line.width > width)
		{
			Com<IDWriteInlineObject> sign;
			Check(factory->CreateEllipsisTrimmingSign(format.Get(), &sign));
			DWRITE_TRIMMING trim{ DWRITE_TRIMMING_GRANULARITY_CHARACTER };
			Check(line.layout->SetTrimming(&trim, sign.Get()));
			line.width = width;
		}
		DWRITE_LINE_METRICS first{};
		UINT32 n;
		auto result = line.layout->GetLineMetrics(&first, 1, &n);
		if (result != E_NOT_SUFFICIENT_BUFFER) Check(result);
		line.ascent = first.baseline;
		return line;
	}
};

Canvas::Canvas() : impl(std::make_unique<Impl>()) {}
Canvas::~Canvas() = default;

void Canvas::Begin(void* context)
{
	impl->rt = static_cast<ID2D1RenderTarget*>(context);
	float x, y;
	impl->rt->GetDpi(&x, &y);
	scale = y / 96;
	Check(impl->rt->CreateSolidColorBrush(D2D1::ColorF(0u), impl->solid.ReleaseAndGetAddressOf()));
}

void Canvas::End()
{
	impl->rt = nullptr;
	impl->solid.Reset();
	std::erase_if(impl->lines, [](auto& pair) { return !std::exchange(pair.second.used, false); });
}

void Canvas::Save()
{
	if (impl->rt) impl->rt->GetTransform(&impl->stack.emplace_back().transform);
}

void Canvas::Restore()
{
	if (!impl->rt) return;
	auto& state = impl->stack.back();
	for (unsigned i = 0; i < state.layers; ++i) impl->rt->PopLayer();
	impl->rt->SetTransform(state.transform);
	impl->stack.pop_back();
}

void Canvas::Translate(double x, double y)
{
	impl->Transform(D2D1::Matrix3x2F::Translation(x, y));
}

void Canvas::Scale(double s)
{
	impl->Transform(D2D1::Matrix3x2F::Scale(s, s));
}

void Canvas::Clip(const Path& path)
{
	if (!impl->rt) return;
	auto mask = Geometry(path);
	impl->rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), mask.Get()), nullptr);
	++impl->stack.back().layers;
}

void Canvas::Fill(const Path& path, const Color& color)
{
	if (!impl->rt || alpha * color.a <= 0) return;
	impl->solid->SetColor(Rgba(color, alpha));
	impl->rt->FillGeometry(Geometry(path).Get(), impl->solid.Get());
}

void Canvas::Stroke(const Path& path, const Paint& paint, double width)
{
	if (!impl->rt || alpha <= 0) return;
	Com<ID2D1LinearGradientBrush> gradient;
	ID2D1Brush* brush = impl->solid.Get();
	if (paint.gradient)
	{
		D2D1_GRADIENT_STOP colors[] = { { 0, Rgba(paint.color, alpha) }, { 1, Rgba(paint.end, alpha) } };
		Com<ID2D1GradientStopCollection> stops;
		Check(impl->rt->CreateGradientStopCollection(colors, 2, &stops));
		Check(impl->rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(Pt(paint.from), Pt(paint.to)), stops.Get(), &gradient));
		brush = gradient.Get();
	}
	else impl->solid->SetColor(Rgba(paint.color, alpha));
	impl->rt->DrawGeometry(Geometry(path).Get(), brush, width, impl->round.Get());
}

double Canvas::Measure(const WString& text, const TextStyle& style)
{
	return impl->Get(text, style).width;
}

double Canvas::Ascent(const WString& text, const TextStyle& style)
{
	return impl->Get(text, style).ascent;
}

void Canvas::Text(const WString& text, double x, double baseline, const TextStyle& style, double maxWidth)
{
	if (!impl->rt || text.Length() == 0 || alpha <= 0 || maxWidth <= 0) return;
	auto& line = impl->Get(text, style, maxWidth);
	impl->solid->SetColor(Rgba(style.color, alpha));
	impl->rt->DrawTextLayout(D2D1::Point2F(x, baseline - line.ascent), line.layout.Get(), impl->solid.Get(),
		D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
}
