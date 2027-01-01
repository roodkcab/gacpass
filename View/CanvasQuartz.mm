#include "LocalizedText.h"
#include "Canvas.h"
#include "NativeWindow/OSX/CocoaBaseView.h"
#include "NativeWindow/OSX/CocoaWindow.h"
#include "NativeWindow/OSX/ServicesImpl/CocoaInputService.h"
#include "Utf8.h"
#import <Carbon/Carbon.h>
#import <Cocoa/Cocoa.h>
#import <CoreText/CoreText.h>
#include <cmath>
#include <iostream>
#include <map>
#include <tuple>

using namespace vl;
using namespace view;

namespace
{
	struct Line
	{
		CTLineRef line = nullptr;
		double width = 0;
		bool used = true;
	};

	CGColorRef MakeColor(const Color& color, double alpha)
	{
		static CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
		CGFloat components[] = { color.r, color.g, color.b, color.a * alpha };
		return CGColorCreate(space, components);
	}

	void AddPath(CGContextRef context, const Path& path)
	{
		CGContextBeginPath(context);
		for (auto& [type, p] : path.commands)
		{
			switch (type)
			{
			case 'M': CGContextMoveToPoint(context, p[0].x, p[0].y); break;
			case 'L': CGContextAddLineToPoint(context, p[0].x, p[0].y); break;
			case 'C': CGContextAddCurveToPoint(context, p[0].x, p[0].y, p[1].x, p[1].y, p[2].x, p[2].y); break;
			case 'Z': CGContextClosePath(context); break;
			}
		}
	}

	// 有焦点的密码框所在的窗口
	NSWindow* passwordWindow = nil;
	bool secureInput = false;

	// 安全键盘输入对整个系统生效，只在 passwordWindow 能收到按键时打开
	void UpdateSecureInput(bool front)
	{
		bool enable = front && passwordWindow && passwordWindow.keyWindow && NSApp.active;
		if (enable == secureInput) return;
		OSStatus status = enable ? EnableSecureEventInput() : DisableSecureEventInput();
		if (status == noErr) secureInput = enable;
		else std::cerr << "Cannot switch secure keyboard input: " << status << "\n";
	}

	void WatchFrontWindow()
	{
		auto watch = [](NSNotificationName name, bool front)
		{
			[[NSNotificationCenter defaultCenter] addObserverForName:name object:nil queue:nil usingBlock:^(NSNotification* notification)
			{
				// 其他窗口关闭时不受影响
				if (front || notification.object == NSApp || notification.object == passwordWindow) UpdateSecureInput(front);
			}];
		};
		for (auto name : { NSWindowDidBecomeKeyNotification, NSApplicationDidBecomeActiveNotification }) watch(name, true);
		for (auto name : { NSWindowDidResignKeyNotification, NSWindowDidMiniaturizeNotification, NSWindowWillCloseNotification,
			NSApplicationDidResignActiveNotification, NSApplicationDidHideNotification, NSApplicationWillTerminateNotification }) watch(name, false);
	}
}

struct Canvas::Impl
{
	using Key = std::tuple<std::string, Font, double, double, double, bool, bool>;

	CGContextRef context = nullptr;
	std::map<std::pair<Font, double>, CTFontRef> fonts;
	// 只留上一帧用到的，不再显示的文字随即释放
	std::map<Key, Line> lines;

	~Impl()
	{
		for (auto& [key, line] : lines) CFRelease(line.line);
		for (auto& [key, font] : fonts) CFRelease(font);
	}

	CTFontRef GetFont(Font font, double size)
	{
		auto& result = fonts[{ font, size }];
		if (!result)
		{
			static const CFStringRef Names[] = { CFSTR("Geist-Regular"), CFSTR("Geist-Medium"), CFSTR("Geist-SemiBold"), CFSTR("GeistMono-Regular"), CFSTR("GeistMono-Medium") };
			result = CTFontCreateWithName(Names[static_cast<int>(font)], size, nullptr);
		}
		return result;
	}

	CTLineRef CreateLine(NSString* text, const TextStyle& style, bool rtl = false)
	{
		NSMutableDictionary* attributes = [NSMutableDictionary dictionaryWithDictionary:@{
			(__bridge id)kCTFontAttributeName: (__bridge id)GetFont(style.font, style.size),
			(__bridge id)kCTForegroundColorFromContextAttributeName: @YES,
		}];
		if (rtl)
		{
			attributes[(__bridge id)kCTLanguageAttributeName] = @"ar";
			CTWritingDirection direction = kCTWritingDirectionRightToLeft;
			CTParagraphStyleSetting setting{ kCTParagraphStyleSpecifierBaseWritingDirection, sizeof(direction), &direction };
			auto paragraph = CTParagraphStyleCreate(&setting, 1);
			attributes[(__bridge id)kCTParagraphStyleAttributeName] = (__bridge id)paragraph;
			CFRelease(paragraph);
		}
		else attributes[(__bridge id)kCTKernAttributeName] = @(style.spacing * style.size);
		if (i18n::Current() == i18n::Language::Japanese) attributes[(__bridge id)kCTLanguageAttributeName] = @"ja";
		auto string = CFAttributedStringCreate(nullptr, (__bridge CFStringRef)text, (__bridge CFDictionaryRef)attributes);
		auto line = CTLineCreateWithAttributedString(string);
		CFRelease(string);
		return line;
	}

	Line& Get(const WString& text, const TextStyle& style, double maxWidth)
	{
		bool rtl = style.RightToLeft(text);
		bool japanese = i18n::Current() == i18n::Language::Japanese;
		auto [item, isNew] = lines.try_emplace(Key{ ToUtf8(text), style.font, style.size, style.spacing, maxWidth, japanese, rtl });
		auto& result = item->second;
		result.used = true;
		if (!isNew) return result;
		@autoreleasepool
		{
			auto& utf8 = std::get<0>(item->first);
			NSString* string = [[NSString alloc] initWithBytes:utf8.data() length:utf8.size() encoding:NSUTF8StringEncoding];
			result.line = CreateLine(string ? string : @"", style, rtl);
#if !__has_feature(objc_arc)
			[string release];
#endif
			result.width = CTLineGetTypographicBounds(result.line, nullptr, nullptr, nullptr);
			if (result.width > maxWidth)
			{
				auto token = CreateLine(@"…", style);
				auto truncated = CTLineCreateTruncatedLine(result.line, maxWidth, kCTLineTruncationEnd, token);
				CFRelease(token);
				// 窄得连省略号都放不下时什么也不画
				CFRelease(result.line);
				result.line = truncated ? truncated : CreateLine(@"", style);
				result.width = maxWidth;
			}
		}
		return result;
	}

	void SetFill(const Color& color, double alpha)
	{
		auto value = MakeColor(color, alpha);
		CGContextSetFillColorWithColor(context, value);
		CGColorRelease(value);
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
		auto path = (dir / name).string();
		auto url = CFURLCreateFromFileSystemRepresentation(nullptr, reinterpret_cast<const UInt8*>(path.data()), path.size(), false);
		bool loaded = CTFontManagerRegisterFontsForURL(url, kCTFontManagerScopeProcess, nullptr);
		CFRelease(url);
		if (!loaded) return false;
	}
	return true;
}

void Canvas::Begin(void* context)
{
	impl->context = static_cast<CGContextRef>(context);
	scale = std::abs(CGContextConvertSizeToDeviceSpace(impl->context, CGSizeMake(1, 1)).height);
}

void Canvas::End()
{
	impl->context = nullptr;
	std::erase_if(impl->lines, [](auto& item)
	{
		if (!item.second.used) CFRelease(item.second.line);
		return !std::exchange(item.second.used, false);
	});
}

void Canvas::Save()
{
	if (impl->context) CGContextSaveGState(impl->context);
}

void Canvas::Restore()
{
	if (impl->context) CGContextRestoreGState(impl->context);
}

void Canvas::Translate(double x, double y)
{
	if (impl->context) CGContextTranslateCTM(impl->context, x, y);
}

void Canvas::Scale(double s)
{
	if (impl->context) CGContextScaleCTM(impl->context, s, s);
}

void Canvas::Clip(const Path& path)
{
	if (!impl->context) return;
	AddPath(impl->context, path);
	CGContextClip(impl->context);
}

void Canvas::Fill(const Path& path, const Color& color)
{
	if (!impl->context || color.a * alpha <= 0) return;
	impl->SetFill(color, alpha);
	AddPath(impl->context, path);
	CGContextFillPath(impl->context);
}

void Canvas::Stroke(const Path& path, const Paint& paint, double width)
{
	if (!impl->context || alpha <= 0) return;
	auto context = impl->context;
	CGContextSetLineWidth(context, width);
	CGContextSetLineCap(context, kCGLineCapRound);
	CGContextSetLineJoin(context, kCGLineJoinRound);
	auto color = MakeColor(paint.color, alpha);
	if (paint.gradient)
	{
		auto end = MakeColor(paint.end, alpha);
		const void* values[] = { color, end };
		auto colors = CFArrayCreate(nullptr, values, 2, &kCFTypeArrayCallBacks);
		auto gradient = CGGradientCreateWithColors(nullptr, colors, nullptr);
		CGContextSaveGState(context);
		AddPath(context, path);
		CGContextReplacePathWithStrokedPath(context);
		CGContextClip(context);
		CGContextDrawLinearGradient(context, gradient, CGPointMake(paint.from.x, paint.from.y), CGPointMake(paint.to.x, paint.to.y),
			kCGGradientDrawsBeforeStartLocation | kCGGradientDrawsAfterEndLocation);
		CGContextRestoreGState(context);
		CGGradientRelease(gradient);
		CFRelease(colors);
		CGColorRelease(end);
	}
	else
	{
		CGContextSetStrokeColorWithColor(context, color);
		AddPath(context, path);
		CGContextStrokePath(context);
	}
	CGColorRelease(color);
}

double Canvas::Measure(const WString& text, const TextStyle& style)
{
	return impl->Get(text, style, 1e6).width;
}

double Canvas::Ascent(const WString& text, const TextStyle& style)
{
	CGFloat ascent = 0;
	CTLineGetTypographicBounds(impl->Get(text, style, 1e6).line, &ascent, nullptr, nullptr);
	return ascent;
}

void Canvas::Text(const WString& text, double x, double baseline, const TextStyle& style, double maxWidth)
{
	auto& line = impl->Get(text, style, maxWidth);
	if (!impl->context || alpha <= 0) return;
	impl->SetFill(style.color, alpha);
	// 上下文的 y 轴向下，字形要翻过来
	CGContextSetTextMatrix(impl->context, CGAffineTransformMakeScale(1, -1));
	CGContextSetTextPosition(impl->context, x, baseline);
	CTLineDraw(line.line, impl->context);
}

bool view::ReduceMotion()
{
	return [[NSWorkspace sharedWorkspace] accessibilityDisplayShouldReduceMotion];
}

Glide::Source view::GetScrollSource(double)
{
	NSEvent* event = NSApp.currentEvent;
	if (event.type != NSEventTypeScrollWheel || !event.hasPreciseScrollingDeltas) return Glide::Source::Wheel;
	return event.momentumPhase == NSEventPhaseNone ? Glide::Source::Touch : Glide::Source::Momentum;
}

bool view::IsKeyRepeat(bool)
{
	NSEvent* event = NSApp.currentEvent;
	return event.type == NSEventTypeKeyDown && event.isARepeat;
}

void view::SetFastTimer(bool fast)
{
	// 定时器实际会晚一点，5 毫秒约合每秒 165 帧
	constexpr double FastInterval = 5;
	using vl::presentation::osx::CocoaInputService;
	vl::presentation::osx::GetCocoaInputService()->SetTimerInterval(fast ? FastInterval : CocoaInputService::DefaultTimerInterval);
}

void view::SetSystemAppearance(vl::presentation::INativeWindow*, bool dark)
{
	NSApp.appearance = [NSAppearance appearanceNamed:dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
}

std::shared_ptr<void> view::OnMinimize(vl::presentation::INativeWindow*, std::function<void(bool)> handler)
{
	auto center = [NSNotificationCenter defaultCenter];
	id minimizing = [center addObserverForName:NSWindowWillMiniaturizeNotification object:nil queue:nil usingBlock:^(NSNotification* notification)
	{
		handler(true);
		[notification.object display];
	}];
	id restored = [center addObserverForName:NSWindowDidDeminiaturizeNotification object:nil queue:nil usingBlock:^(NSNotification*) { handler(false); }];
	return std::shared_ptr<void>(nullptr, [=](void*)
	{
		[center removeObserver:minimizing];
		[center removeObserver:restored];
	});
}

void view::SetFieldFocus(vl::presentation::INativeWindow* window, bool password)
{
	[[maybe_unused]] static bool watching = (WatchFrontWindow(), true);
	NSWindow* native = vl::presentation::osx::GetNativeWindow(window);
	auto content = static_cast<CocoaBaseView*>(native.contentView);
	[content discardMarkedText];
	// 离开密码框后系统自动换回用户原来的输入法
	content.inputContext.allowedInputSourceLocales = password ? @[NSAllRomanInputSourcesLocaleIdentifier] : nil;
	passwordWindow = password ? native : nil;
	UpdateSecureInput(true);
}
