#pragma once
#include "Session.h"

// 处理浏览器插件的一条 JSON 请求并返回 JSON，只在界面线程调用：
//   {"cmd":"list","host":主机名}            -> {"status":"ok","entries":[{"id","title","username"}]}
//   {"cmd":"get","host":主机名,"id":条目id} -> {"status":"ok","username","password","code"}
// 未解锁时一律返回 {"status":"locked"}；条目不存在或与主机名不匹配返回 "not_found"；其他错误返回 "error"
std::string HandleBrowserRequest(Session& session, const std::string& request, int64_t unixTime, std::string& browser);
