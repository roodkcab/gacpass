#pragma once
#include <filesystem>
#include <functional>
#include <string>

// 供原生客户端在非界面线程调用。文件只含客户端身份和服务端指纹。
namespace browser
{
	enum class Decision { Pending, Confirm, Cancel };
	using Decide = std::function<Decision(const std::string& code)>;

	// 显示短码后反复调用 decide，确认后在原生端等对方确认并保存。
	bool Pair(const std::filesystem::path& file, const Decide& decide);
	std::string Request(const std::filesystem::path& file, const std::string& json);
}
