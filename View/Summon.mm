#include "Summon.h"
#include "NativeWindow/OSX/CocoaWindow.h"
#import <AppKit/AppKit.h>

void view::RestoreWindow(NSWindow* window)
{
	if (!window) return;
	if (NSApp.hidden) [NSApp unhide:nil];
	if (window.miniaturized) [window deminiaturize:nil];
	[window makeKeyAndOrderFront:nil];
	[window makeFirstResponder:window.contentView];
}

std::shared_ptr<void> view::OnReopen(vl::presentation::INativeWindow* native, BrowserReturn& browser,
	std::function<bool()> focusPassword)
{
	if (!native) return {};
	auto window = vl::presentation::osx::GetNativeWindow(native);
	auto center = NSNotificationCenter.defaultCenter;
	auto reopen = [center addObserverForName:@"iGacApplicationReopen" object:nil queue:nil usingBlock:^(NSNotification* note)
	{
		browser.Cancel();
		NSAppleEventDescriptor* event = note.object;
		auto sender = [event paramDescriptorForKeyword:'summ'];
		if (!sender) return;
		RestoreWindow(window);
		[NSApp activateIgnoringOtherApps:YES];
		if (!focusPassword()) return;
		auto app = [NSRunningApplication runningApplicationWithProcessIdentifier:sender.int32Value];
		if (!app || ![@[@"com.apple.Safari", @"com.google.Chrome", @"com.microsoft.edgemac"] containsObject:app.bundleIdentifier]) return;
		browser.Arm([app]
		{
			if (!NSApp.active || app.terminated) return;
			BOOL requested;
			if (@available(macOS 14.0, *))
			{
				[NSApp yieldActivationToApplication:app];
				requested = [app activateFromApplication:NSRunningApplication.currentApplication options:0];
			}
			else
			{
				requested = [app activateWithOptions:0];
			}
			if (!requested) NSLog(@"Could not reactivate the browser.");
		});
	}];
	auto cancel = ^(NSNotification*) { browser.Cancel(); };
	auto resign = [center addObserverForName:NSApplicationDidResignActiveNotification object:NSApp queue:nil usingBlock:cancel];
	auto blur = [center addObserverForName:NSWindowDidResignKeyNotification object:window queue:nil usingBlock:cancel];
	return std::shared_ptr<void>(nullptr, [=](void*)
	{
		[center removeObserver:reopen];
		[center removeObserver:resign];
		[center removeObserver:blur];
	});
}
