#include "Test.h"
#include "View/Summon.h"
#import <AppKit/AppKit.h>
#import <JavaScriptCore/JavaScriptCore.h>

TEST(Popup_summon)
{
	JSContext* js = [JSContext new];
	__block NSString* failure = @"Script did not complete";
	js.exceptionHandler = ^(JSContext*, JSValue* error) { failure = error.toString; };
	js[@"complete"] = ^(NSString* error) { failure = error; };
	auto read = [](NSString* file)
	{
		auto path = [@SOURCE_DIR stringByAppendingPathComponent:file];
		NSError* error = nil;
		auto text = [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:&error];
		if (!text) throw std::runtime_error(error.localizedDescription.UTF8String);
		return text;
	};
	js[@"scripts"] = @{ @"main": read(@"Chrome/main.js"), @"background": read(@"Chrome/background.js"),
		@"ar": read(@"Chrome/_locales/ar/messages.json"),
		@"ja": read(@"Chrome/_locales/ja/messages.json"), @"fr": read(@"Chrome/_locales/fr/messages.json"),
		@"de": read(@"Chrome/_locales/de/messages.json"), @"es": read(@"Chrome/_locales/es/messages.json"),
		@"zh_CN": read(@"Chrome/_locales/zh_CN/messages.json"), @"en": read(@"Chrome/_locales/en/messages.json"),
		@"chrome": read(@"Chrome/bridge.js"), @"safari": read(@"Safari/native.js") };
	[js evaluateScript:read(@"tests/Summon.js")];
	CHECK_EQ(std::string(failure.UTF8String), "");
}

TEST(Restore_window)
{
	[NSApplication sharedApplication];
	[NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
	[NSApp finishLaunching];
	auto window = [[NSWindow alloc] initWithContentRect:NSMakeRect(-30000, -30000, 200, 100)
		styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskMiniaturizable backing:NSBackingStoreBuffered defer:NO];
	window.releasedWhenClosed = NO;
	window.animationBehavior = NSWindowAnimationBehaviorNone;
	[window setFrameOrigin:NSMakePoint(-30000, -30000)];
	view::RestoreWindow(nil);
	// Miniaturization is asynchronous even with window animations disabled.
	auto waitForWindow = [&](BOOL minimized)
	{
		auto deadline = [NSDate dateWithTimeIntervalSinceNow:3];
		while ((window.miniaturized != minimized || (!minimized && !window.visible)) && deadline.timeIntervalSinceNow > 0)
		{
			auto event = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]
				inMode:NSDefaultRunLoopMode dequeue:YES];
			if (event) [NSApp sendEvent:event];
			[NSApp updateWindows];
		}
	};
	auto restore = [&]
	{
		view::RestoreWindow(window);
		waitForWindow(NO);
		CHECK_EQ(window.visible, YES);
		CHECK_EQ(window.miniaturized, NO);
	};
	[window makeKeyAndOrderFront:nil];
	waitForWindow(NO);
	CHECK_EQ(window.visible, YES);
	[window miniaturize:nil];
	waitForWindow(YES);
	CHECK_EQ(window.miniaturized, YES);
	restore();
	[window orderOut:nil];
	CHECK_EQ(window.visible, NO);
	restore();
	restore();
	[window close];
}

void GuiMain() {}

int main(int argc, char** argv)
{
	@autoreleasepool { return RunTest(argc, argv); }
}
