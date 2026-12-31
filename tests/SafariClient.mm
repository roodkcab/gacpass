#import <JavaScriptCore/JavaScriptCore.h>
#import "Safari/Native.h"
#include <csignal>
#include <filesystem>
#include <sys/stat.h>

// Only the browser APIs are supplied by the test. Dispatch each message just
// like the extension, keeping the JavaScript event loop free during pairing.
int main(int argc, char** argv)
{
	@autoreleasepool
	{
		if (argc != 4) return 2;
		signal(SIGPIPE, SIG_IGN);
		NSString* mode = @(argv[1]);
		NSString* attempt = @(argv[2]);
		NSString* profile = [attempt stringByReplacingOccurrencesOfString:@"-" withString:@""];
		if (![[NSUUID alloc] initWithUUIDString:attempt] || profile.length != 32) return 2;
		JSContext* js = [JSContext new];
		__block bool done = false;
		__block bool passed = false;
		js.exceptionHandler = ^(JSContext*, JSValue* exception) {
			fprintf(stderr, "FAIL Safari script: %s\n", exception.toString.UTF8String);
			done = true;
		};
		js[@"mode"] = mode;
		js[@"profile"] = profile;
		js[@"attempt"] = [mode isEqual:@"cancel"] ? NSUUID.UUID.UUIDString : attempt;
		js[@"entry"] = @(argv[3]);
		js[@"complete"] = ^(NSString* error) {
			passed = !error.length;
			if (!passed) fprintf(stderr, "FAIL Safari: %s\n", error.UTF8String);
			done = true;
		};
		js[@"displayCode"] = ^(NSString* code) { printf("%s", code.UTF8String); };
		js[@"later"] = ^(JSValue* callback, int ms) {
			dispatch_after(dispatch_time(DISPATCH_TIME_NOW, ms * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
				[callback callWithArguments:@[]];
			});
		};
		js[@"nativeMessage"] = ^(NSDictionary* request, JSValue* callback) {
			dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
				auto result = SafariRequest(request);
				dispatch_async(dispatch_get_main_queue(), ^{
					[callback callWithArguments:@[result]];
				});
			});
		};
		auto root = NSBundle.mainBundle.resourceURL;
		auto read = [&](NSString* file) {
			return [NSString stringWithContentsOfURL:[root URLByAppendingPathComponent:file] encoding:NSUTF8StringEncoding error:nil];
		};
		NSDictionary* manifest = [NSJSONSerialization JSONObjectWithData:[read(@"manifest.json") dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
		js[@"manifest"] = manifest;
		[js evaluateScript:read(@"SafariWeb.js")];
		for (NSString* file in manifest[@"background"][@"scripts"]) [js evaluateScript:read(file)];
		[js evaluateScript:@"test().then(() => complete(''), error => complete(String(error)))"];
		auto deadline = [NSDate dateWithTimeIntervalSinceNow:50];
		while (!done && deadline.timeIntervalSinceNow > 0)
			[NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];

		auto dir = std::filesystem::path(NSHomeDirectory().fileSystemRepresentation) / "Library/Application Support/GacPass" / profile.UTF8String;
		struct stat info{};
		bool saved = stat((dir / "identity").c_str(), &info) == 0;
		if ([mode isEqual:@"cancel"] ? saved : (!saved || (info.st_mode & 0777) != 0600)) passed = false;
		if (![mode isEqual:@"pair"] || !passed) std::filesystem::remove_all(dir);
		return passed ? 0 : 1;
	}
}
