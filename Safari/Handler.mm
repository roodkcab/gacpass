#import <SafariServices/SafariServices.h>
#import "Native.h"
#include <csignal>

@interface SafariWebExtensionHandler : NSObject <NSExtensionRequestHandling>
@end

@implementation SafariWebExtensionHandler
- (void)beginRequestWithExtensionContext:(NSExtensionContext*)context
{
	NSExtensionItem* input = context.inputItems.firstObject;
	NSDictionary* message = input.userInfo[SFExtensionMessageKey];
	dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
		signal(SIGPIPE, SIG_IGN);
		NSExtensionItem* result = [NSExtensionItem new];
		result.userInfo = @{ SFExtensionMessageKey: SafariRequest(message) };
		[context completeRequestReturningItems:@[result] completionHandler:nil];
	});
}
@end
