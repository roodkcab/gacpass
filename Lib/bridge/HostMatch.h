#pragma once
#include <string_view>

// stored 是条目里的关联网址，可以带协议、端口和路径；host 是浏览器给出的主机名。
// 主机名相等，或 host 是 stored 的子域（按 . 边界）时返回 true
bool HostMatches(std::string_view stored, std::string_view host);
