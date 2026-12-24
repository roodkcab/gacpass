#pragma once
#include "Vlpp.h"
#include <string>
#include <string_view>

// WString 与 UTF-8 互转。保险库和文件路径一律用 UTF-8
std::string ToUtf8(const vl::WString& text);
vl::WString FromUtf8(std::string_view text);
