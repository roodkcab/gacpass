#pragma once
#include <chrono>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// 主程序一侧的 socket。不开线程：由界面线程定时调用 Poll，所有操作都不阻塞
class BridgeServer
{
public:
	// 参数和返回值都是 JSON，不允许抛出异常
	using Handler = std::function<std::string(const std::string&)>;

	// 调用前必须已持有数据目录的单实例锁，上次异常退出残留的 socket 会被替换
	BridgeServer(const std::filesystem::path& dataDir, Handler handler);
	~BridgeServer();
	BridgeServer(const BridgeServer&) = delete;
	BridgeServer& operator=(const BridgeServer&) = delete;

	void Poll();

private:
	struct Connection
	{
		int fd;
		std::chrono::steady_clock::time_point deadline;
		std::string input;
		std::string output;
	};

	void Accept();
	// 返回 false 表示这个连接已结束
	bool Advance(Connection& connection);

	std::filesystem::path path;
	Handler handler;
	int listener;
	std::vector<Connection> connections;
};
