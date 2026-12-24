#pragma once
#include "Vlpp.h"
#include <cstdint>

namespace view
{
	// 保险库、同步模块给出的英文提示换成中文，没有对应译文的部分原样保留
	vl::WString Translate(const vl::WString& message);

	// 某个时刻离现在多久，都是 Unix 毫秒
	vl::WString DescribeTime(int64_t time, int64_t now);
}
