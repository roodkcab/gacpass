#import "Native.h"
#include "Bridge/Summon.h"
#include "Platform.h"
#include "Sync/Message.h"
#include "bridge/BrowserClient.h"
#include <stdexcept>

namespace
{
	NSDictionary* Status(NSString* status)
	{
		return @{ @"status": status };
	}

	void Save(NSURL* file, NSDictionary* data)
	{
		NSError* error = nil;
		NSData* bytes = [NSJSONSerialization dataWithJSONObject:data options:0 error:&error];
		if (![bytes writeToURL:file options:NSDataWritingAtomic error:&error])
			throw std::runtime_error("Cannot save pairing state.");
	}

	NSDictionary* Load(NSURL* file)
	{
		NSError* error = nil;
		NSData* bytes = [NSData dataWithContentsOfURL:file options:0 error:&error];
		if (!bytes && [error.domain isEqual:NSCocoaErrorDomain] && error.code == NSFileReadNoSuchFileError) return nil;
		id data = bytes ? [NSJSONSerialization JSONObjectWithData:bytes options:0 error:&error] : nil;
		if (![data isKindOfClass:NSDictionary.class]) throw std::runtime_error("Invalid pairing state.");
		return data;
	}

	// Safari 可把不同消息交给不同的处理实例。锁随配对进程退出而释放，
	// 容器内只交换本轮标识、短码、选择和结果，绝不保存 list/get 的内容。
	NSDictionary* PairMessage(NSURL* dir, const std::filesystem::path& identity, NSString* cmd, NSString* attempt)
	{
		NSURL* state = [dir URLByAppendingPathComponent:@"state"];
		NSURL* decision = [dir URLByAppendingPathComponent:@"decision"];
		if ([cmd isEqual:@"pair"])
		{
			InstanceLock lock(dir.fileSystemRepresentation);
			if (!lock.Acquired()) return Status(@"pair_failed");
			bool shown = false;
			bool paired = false;
			try
			{
				paired = browser::Pair(identity, [&](const std::string& code)
				{
					@autoreleasepool
					{
						if (!shown)
						{
							Save(state, @{ @"attempt": attempt, @"status": @"compare", @"code": @(code.c_str()) });
							shown = true;
						}
						auto choice = Load(decision);
						if (![choice[@"attempt"] isEqual:attempt]) return browser::Decision::Pending;
						return [choice[@"cmd"] isEqual:@"confirm"] ? browser::Decision::Confirm : browser::Decision::Cancel;
					}
				});
			}
			catch (const std::exception&)
			{
				// 对端取消或锁定也会断开连接。覆盖已显示的短码，重新打开时可查询失败结果。
			}
			NSString* result = paired ? @"paired" : @"pair_failed";
			Save(state, @{ @"attempt": attempt, @"status": result });
			return Status(result);
		}

		NSDictionary* current = Load(state);
		bool matches = [current[@"attempt"] isEqual:attempt];
		if ([cmd isEqual:@"compare"])
			return matches ? current : Status(@"connecting");
		if ([cmd isEqual:@"result"])
		{
			if (!matches) return Status(@"pair_failed");
			if ([current[@"status"] isEqual:@"paired"]) return Status(@"paired");
			if ([current[@"status"] isEqual:@"compare"] && !InstanceLock(dir.fileSystemRepresentation).Acquired())
				return Status(@"waiting");
			return Status(@"pair_failed");
		}
		// 关窗可以早于收到短码。只有显示本次短码后才允许确认。
		if ([cmd isEqual:@"cancel"] || ([cmd isEqual:@"confirm"] && matches && [current[@"status"] isEqual:@"compare"]))
		{
			Save(decision, @{ @"attempt": attempt, @"cmd": cmd });
			return Status(@"waiting");
		}
		return Status(@"pair_failed");
	}
}

NSDictionary* SafariRequest(NSDictionary* message)
{
	try
	{
		if (![message isKindOfClass:NSDictionary.class]) return Status(@"error");
		if ([message isEqual:@{ @"cmd": @"summon" }])
			return Status(SummonWindow() ? @"opened" : @"error");
		NSString* profile = message[@"profile"];
		if (![profile isKindOfClass:NSString.class] || profile.length != 32 ||
			[profile rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@"0123456789abcdef"].invertedSet].location != NSNotFound)
			return Status(@"error");
		NSURL* root = [NSURL fileURLWithPath:NSHomeDirectory() isDirectory:YES];
		NSURL* dir = [[root URLByAppendingPathComponent:@"Library/Application Support/GacPass"] URLByAppendingPathComponent:profile];
		NSError* error = nil;
		if (![NSFileManager.defaultManager createDirectoryAtURL:dir withIntermediateDirectories:YES
			attributes:@{ NSFilePosixPermissions: @0700 } error:&error]) return Status(@"error");
		auto identity = std::filesystem::path(dir.fileSystemRepresentation) / "identity";
		NSString* cmd = message[@"cmd"];
		if ([cmd isEqual:@"status"] || [cmd isEqual:@"list"] || [cmd isEqual:@"get"])
		{
			NSData* data = [NSJSONSerialization dataWithJSONObject:message options:0 error:&error];
			if (!data || data.length > MaxBridgeRequest) return Status(@"error");
			auto reply = browser::Request(identity, std::string(static_cast<const char*>(data.bytes), data.length));
			id result = [NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:reply.data() length:reply.size()] options:0 error:&error];
			return [result isKindOfClass:NSDictionary.class] ? result : Status(@"error");
		}
		NSString* attempt = message[@"attempt"];
		if (![attempt isKindOfClass:NSString.class] || ![[NSUUID alloc] initWithUUIDString:attempt]) return Status(@"error");
		return PairMessage(dir, identity, cmd, attempt);
	}
	catch (const std::exception&)
	{
		return Status(@"error");
	}
}
