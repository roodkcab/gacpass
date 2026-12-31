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
		@"chrome": read(@"Chrome/bridge.js"), @"safari": read(@"Safari/native.js") };
	[js evaluateScript:read(@"tests/Summon.js")];
	CHECK_EQ(std::string(failure.UTF8String), "");
}

TEST(Restore_window)
{
	[NSApplication sharedApplication];
	[NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
	auto window = [[NSWindow alloc] initWithContentRect:NSMakeRect(-30000, -30000, 200, 100)
		styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskMiniaturizable backing:NSBackingStoreBuffered defer:NO];
	window.releasedWhenClosed = NO;
	window.animationBehavior = NSWindowAnimationBehaviorNone;
	[window setFrameOrigin:NSMakePoint(-30000, -30000)];
	view::RestoreWindow(nil);
	auto restore = [&]
	{
		view::RestoreWindow(window);
		CHECK_EQ(window.visible, YES);
		CHECK_EQ(window.miniaturized, NO);
	};
	[window orderFront:nil];
	[window miniaturize:nil];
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
