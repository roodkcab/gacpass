#include "Messages.h"
#include <ctime>
#include <string>

using namespace vl;

namespace
{
	const std::pair<std::wstring_view, std::wstring_view> Phrases[] =
	{
		// 主密码
		{ L"Wrong password.", L"主密码不对，再试一次。" },
		{ L"Confirm Password should not be empty.", L"再输入一次新的主密码。" },
		{ L"Confirm Password should be equal\nto Password.", L"两次输入的主密码不一样。" },
		{ L"Password should not be empty.", L"先输入新的主密码。" },
		{ L"Password should contains at least\none lower case letter, one upper\ncase letter and one digit.", L"至少要有一个小写字母、一个大写字母和一个数字。" },
		{ L"Password changed.", L"主密码已修改。" },
		// 保险库
		{ L"Auto lock saved.", L"已保存。" },
		{ L"Auto lock should be between 1 and 1440 minutes.", L"空闲时间要在 1 到 1440 分钟之间。" },
		{ L"This entry has been deleted on another device.", L"这个条目已在另一台设备上删除。" },
		{ L"The vault is locked.", L"已锁定。" },
		// 标签和分组
		{ L"There is already a tag with this name.", L"已经有同名的标签。" },
		{ L"The tag name should not be empty.", L"标签要有名称。" },
		{ L"The group name should not be empty.", L"分组要有名称。" },
		{ L"This tag has been deleted on another device.", L"这个标签已在另一台设备上删除。" },
		{ L"This group has been deleted on another device.", L"这个分组已在另一台设备上删除。" },
		{ L"Unknown tag color.", L"没有这种颜色。" },
		// 同步
		{ L"The port should be between 1024 and 65535.", L"端口要在 1024 到 65535 之间。" },
		{ L"The address should look like 192.0.2.1:21847.", L"地址要写成 192.0.2.1:21847 这样。" },
		{ L"Please enable sync first.", L"先打开同步。" },
		{ L"Sync error: ", L"同步出错：" },
		{ L"cannot listen on port ", L"无法监听端口 " },
		{ L"Rejected changes dated more than 24 hours ahead. Check the clocks of your devices.", L"有些改动的时间超前 24 小时以上，没有接收。检查两台设备的时钟。" },
		{ L"Pairing timed out.", L"配对超时了。" },
		{ L"Pairing cancelled.", L"已中止，没有保存对方的任何信息。" },
		{ L"Pairing failed: ", L"配对失败：" },
		{ L" Waiting for another attempt.", L"可以再试一次。" },
		{ L"Waiting for the other device to confirm.", L"等另一台设备确认。" },
		{ L"Waiting for the other device.", L"正在等另一台设备连接。" },
		{ L"Connecting.", L"正在连接。" },
		{ L"The other device did not respond.", L"对方没有回应。" },
		{ L"The other device runs an incompatible version of GacPass.", L"GacPass 版本不兼容，两台都升级后才能同步。" },
		{ L"The other device uses a copy of this vault.", L"对方用的是这个保险库的副本。" },
		{ L"The other device changed its random number.", L"对方中途改了随机数。" },
		{ L"The other device refused the connection.", L"对方拒绝了连接。" },
		{ L"The other device is not the paired one.", L"对方不是配对过的那台。" },
		{ L"The other side is not GacPass.", L"对方不是 GacPass。" },
		{ L"This is the same device.", L"这是同一台设备。" },
		{ L"Another device is pairing.", L"另一台设备正在配对。" },
		{ L"Received an unexpected message.", L"收到意外的消息。" },
		{ L"Received an invalid message.", L"收到无效的消息。" },
		{ L"Received an invalid id.", L"收到无效的编号。" },
		{ L"Received an invalid field.", L"收到无效的内容。" },
		{ L"Received an unknown kind of record.", L"收到不认识的记录类型。" },
		{ L"Received a message that is too long.", L"收到的消息太长。" },
		{ L"Disconnected.", L"连接断开。" },
		{ L"Connection refused", L"连接被拒绝" },
		{ L"Offline: ", L"离线，" },
		{ L"Offline", L"离线" },
		{ L"Connected", L"在线" },
	};
}

WString view::Translate(const WString& message)
{
	std::wstring text = message.Buffer();
	for (auto& [english, chinese] : Phrases)
	{
		for (size_t i = text.find(english); i != std::wstring::npos; i = text.find(english, i + chinese.size()))
		{
			text.replace(i, english.size(), chinese);
		}
	}
	return text.c_str();
}

WString view::DescribeTime(int64_t time, int64_t now)
{
	int64_t minutes = (now - time) / 60000;
	if (minutes < 1) return L"刚刚";
	if (minutes < 60) return itow(minutes) + L" 分钟前";
	if (minutes < 24 * 60) return itow(minutes / 60) + L" 小时前";
	int64_t days = minutes / 60 / 24;
	if (days < 7) return itow(days) + L" 天前";
	if (days < 14) return L"上周";
	tm then{}, today{};
	time_t seconds = time / 1000, current = now / 1000;
#ifdef _WIN32
	if (localtime_s(&then, &seconds) || localtime_s(&today, &current)) return L"";
#else
	localtime_r(&seconds, &then);
	localtime_r(&current, &today);
#endif
	if (then.tm_year == today.tm_year) return itow(then.tm_mon + 1) + L" 月 " + itow(then.tm_mday) + L" 日";
	return itow(then.tm_year + 1900) + L" 年 " + itow(then.tm_mon + 1) + L" 月";
}
