#pragma once
#include "LocalizedText.h"
#include <cstdint>

namespace view
{
	// 某个时刻离现在多久，都是 Unix 毫秒
	vl::WString CalendarDate(int64_t time, int64_t now);
	vl::WString DescribeTime(int64_t time, int64_t now);
}
