#pragma once
#include <cstdint>
#include <filesystem>
#include <sys/un.h>

// 桥接程序与主程序之间的本地 socket。一次连接只有一问一答，
// 消息格式与 native messaging 相同：4 字节本机字节序的长度，后接 UTF-8 的 JSON
constexpr uint32_t MaxBridgeRequest = 4096;
// 浏览器对 native messaging 回复的上限
constexpr uint32_t MaxBridgeReply = 1024 * 1024;

std::filesystem::path BridgeSocketPath(const std::filesystem::path& dataDir);
// 路径超过系统上限（约 100 字节）时抛出异常
sockaddr_un BridgeSocketAddress(const std::filesystem::path& path);
// 新建不会被子进程继承的 socket
int OpenBridgeSocket();
// 对端进程是否属于当前用户
bool IsPeerCurrentUser(int fd);
