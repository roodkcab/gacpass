#import <AppKit/AppKit.h>
#include "Summon.h"

bool SummonWindow()
{
	@autoreleasepool
	{
		NSURL* host = NSBundle.mainBundle.bundleURL;
		if ([host.pathExtension isEqual:@"appex"])
			host = host.URLByDeletingLastPathComponent.URLByDeletingLastPathComponent.URLByDeletingLastPathComponent;
		if (![host.pathExtension isEqual:@"app"]) return false;

		// A normal Dock/Finder reopen has no 'summ' parameter. Capture the browser
		// before Launch Services changes the active application.
		auto event = [NSAppleEventDescriptor appleEventWithEventClass:kCoreEventClass eventID:kAEReopenApplication
			targetDescriptor:nil returnID:kAutoGenerateReturnID transactionID:kAnyTransactionID];
		auto browser = NSWorkspace.sharedWorkspace.frontmostApplication;
		[event setParamDescriptor:[NSAppleEventDescriptor descriptorWithInt32:browser.processIdentifier] forKeyword:'summ'];
		auto config = [NSWorkspaceOpenConfiguration configuration];
		config.appleEvent = event;
		config.activates = YES;
		config.allowsRunningApplicationSubstitution = NO;
		config.promptsUserIfNeeded = NO;
		config.addsToRecentItems = NO;
		auto complete = dispatch_semaphore_create(0);
		__block bool opened = false;
		[NSWorkspace.sharedWorkspace openApplicationAtURL:host configuration:config completionHandler:^(NSRunningApplication* app, NSError* error)
		{
			opened = !error && [app.bundleURL.path isEqual:host.path];
			dispatch_semaphore_signal(complete);
		}];
		return dispatch_semaphore_wait(complete, dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_SEC)) == 0 && opened;
	}
}
