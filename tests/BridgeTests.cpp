#include "Test.h"
#include "Utf8.h"
#include "ViewModel/BrowserRequest.h"
#include "bridge/BridgeServer.h"
#include "bridge/BridgeSocket.h"
#include "bridge/HostMatch.h"
#include <cstring>
#include <fstream>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>

namespace fs = std::filesystem;
extern char** environ;

namespace
{
	int64_t now = 1000;

	struct App
	{
		TempDir dir;
		vl::Ptr<Session> session = vl::Ptr(new Session(dir, [] { return now; }));
		std::string first, second;

		App()
		{
			Vault::Create(dir, "Master-1", [this](Vault& vault)
			{
				Entry a{ "", "a\"\\/\n标题", "用户\"\\", "p\"\\/\t</密码🔑", "GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ", { { "", 0, "https://example.com/login" }, { "", 0, "other.test" } } };
				Entry b{ "", "b", "", "second", "", { { "", 0, "login.example.com" } } };
				vault.Save(a);
				vault.Save(b);
				first = a.id;
				second = b.id;
			});
		}

		std::string Ask(const std::string& request)
		{
			return HandleBrowserRequest(*session.Obj(), request, 59);
		}
	};

	std::string Frame(const std::string& json)
	{
		uint32_t size = static_cast<uint32_t>(json.size());
		return std::string(reinterpret_cast<const char*>(&size), sizeof(size)) + json;
	}

	// 像浏览器一样启动程序，返回标准输出；poll 在等待期间反复调用
	std::string RunProgram(std::vector<std::string> args, const std::string& input, int& exitCode, const std::function<void()>& poll = [] {})
	{
		int in[2], out[2];
		if (pipe(in) != 0 || pipe(out) != 0) throw std::runtime_error("pipe failed");
		posix_spawn_file_actions_t actions;
		posix_spawn_file_actions_init(&actions);
		posix_spawn_file_actions_adddup2(&actions, in[0], 0);
		posix_spawn_file_actions_adddup2(&actions, out[1], 1);
		for (int fd : { in[0], in[1], out[0], out[1] }) posix_spawn_file_actions_addclose(&actions, fd);
		std::vector<char*> argv;
		for (auto& arg : args) argv.push_back(arg.data());
		argv.push_back(nullptr);
		pid_t pid;
		if (posix_spawn(&pid, argv[0], &actions, nullptr, argv.data(), environ) != 0) throw std::runtime_error("cannot start " + args[0]);
		posix_spawn_file_actions_destroy(&actions);
		close(in[0]);
		close(out[1]);
		if (write(in[1], input.data(), input.size()) != static_cast<ssize_t>(input.size())) throw std::runtime_error("write failed");
		close(in[1]);

		std::string output;
		std::thread reader([&]
		{
			char buffer[4096];
			for (ssize_t count; (count = read(out[0], buffer, sizeof(buffer))) > 0;) output.append(buffer, count);
		});
		int status;
		while (waitpid(pid, &status, WNOHANG) == 0)
		{
			poll();
			usleep(1000);
		}
		reader.join();
		close(out[0]);
		exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
		return output;
	}

	std::string RunBridge(const std::string& input, int& exitCode, const std::function<void()>& poll = [] {})
	{
		return RunProgram({ BRIDGE_PATH, "chrome-extension://test/" }, input, exitCode, poll);
	}

	// 已连上的客户端，析构时断开
	struct Client
	{
		int fd = OpenBridgeSocket();

		explicit Client(const fs::path& dir)
		{
			auto address = BridgeSocketAddress(BridgeSocketPath(dir));
			if (connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) throw std::runtime_error("connect failed");
		}
		~Client() { close(fd); }

		void Send(const std::string& data)
		{
			if (send(fd, data.data(), data.size(), 0) != static_cast<ssize_t>(data.size())) throw std::runtime_error("send failed");
		}

		// 对方尚未回复返回 "pending"，已断开返回 "closed"
		std::string Receive()
		{
			char buffer[256];
			ssize_t count = recv(fd, buffer, sizeof(buffer), MSG_DONTWAIT);
			if (count > 0) return { buffer, static_cast<size_t>(count) };
			return count < 0 && errno == EAGAIN ? "pending" : "closed";
		}
	};
}

/***********************************************************************
域名匹配
***********************************************************************/

TEST(Host_match)
{
	struct { const char* stored; const char* host; bool expected; } cases[] = {
		{ "example.com", "example.com", true },
		{ "example.com", "login.example.com", true },
		{ "example.com", "a.b.example.com", true },
		{ "example.com", "evil-example.com", false },
		{ "example.com", "example.com.evil.com", false },
		{ "example.com", "evilexample.com", false },
		{ "login.example.com", "example.com", false },
		{ "a.example.com", "b.example.com", false },
		{ "example.com", "com", false },
		{ "", "example.com", false },
		{ "example.com", "", false },
		{ ".", "example.com", false },
		// 大小写、末尾的点、空白
		{ " Example.COM\t\r\n", "EXAMPLE.com.", true },
		{ "example.com.", "login.example.com", true },
		// 完整网址
		{ "https://user:pass@example.com:8443/path?next=evil.com#x", "example.com", true },
		{ "https://evil.com/example.com", "example.com", false },
		{ "https://evil.com?example.com", "example.com", false },
		{ "https://example.com@evil.com/", "example.com", false },
		{ "localhost:3000", "localhost", true },
		// IP 地址只能完全相等
		{ "10.0.0.1:8080", "10.0.0.1", true },
		{ "0.0.1", "10.0.0.1", false },
		{ "http://[::1]:8080/", "[::1]", true },
		{ "http://[::1]:8080/", "[::2]", false },
	};
	for (auto& [stored, host, expected] : cases)
	{
		if (HostMatches(stored, host) != expected) throw std::runtime_error(std::string(stored) + " / " + host);
	}
}

/***********************************************************************
请求处理
***********************************************************************/

TEST(List_and_get)
{
	App app;
	app.session->Unlock("Master-1");
	CHECK_EQ(app.Ask(R"({"cmd":"list","host":"example.com"})"),
		R"({"status":"ok","entries":[{"id":")" + app.first + R"(","title":"a\"\\\/\n标题","username":"用户\"\\"}]})");
	CHECK_EQ(app.Ask(R"({"cmd":"list","host":"login.example.com"})"),
		R"({"status":"ok","entries":[{"id":")" + app.first + R"(","title":"a\"\\\/\n标题","username":"用户\"\\"},{"id":")" + app.second + R"(","title":"b","username":""}]})");
	CHECK_EQ(app.Ask(R"({"cmd":"list","host":"evil-example.com"})"), R"({"status":"ok","entries":[]})");

	// 验证码是 RFC 6238 在第 59 秒的测试向量
	CHECK_EQ(app.Ask(R"({"cmd":"get","host":"example.com","id":")" + app.first + "\"}"),
		R"({"status":"ok","username":"用户\"\\","password":"p\"\\\/\t<\/密码🔑","code":"287082"})");
	// 知道 id 也不能取到其他网站的条目
	CHECK_EQ(app.Ask(R"({"cmd":"get","host":"example.com.evil.com","id":")" + app.first + "\"}"), R"({"status":"not_found"})");
	CHECK_EQ(app.Ask(R"({"cmd":"get","host":"example.com","id":")" + app.second + "\"}"), R"({"status":"not_found"})");
}

TEST(Request_json)
{
	App app;
	app.session->Unlock("Master-1");
	std::string error = R"({"status":"error"})", empty = R"({"status":"ok","entries":[]})";
	std::pair<std::string, std::string> cases[] = {
		// 转义写法与直接写等价，未知字段忽略
		{ " { \"\\u0063md\" : \"l\\u0069st\", \"x\": [1, {}, null], \"host\": \"中文\" } ", empty },
		{ "", error },
		{ "[]", error },
		{ "{}", error },
		{ R"({"cmd":"list"})", error },
		{ R"({"cmd":"list","host":1})", error },
		{ R"({"cmd":"get","host":"example.com"})", error },
		{ R"({"cmd":"drop","host":"example.com"})", error },
		{ R"({"cmd":"list","host":"x"}})", error },
		{ R"({"cmd":"list","host":"x"} !)", error },
		{ R"({"cmd":"list","host":"x)", error },
		{ "{\"cmd\":\"list\",\"host\":\"x\ny\"}", error },
		{ std::string(MaxBridgeRequest, '['), error },
		// 非法 UTF-8：截断、过长编码、代理区、超界、孤立的后续字节
		{ "{\"cmd\":\"list\",\"host\":\"\xE4\xB8\"}", error },
		{ "{\"cmd\":\"list\",\"host\":\"\xC1\xA1\"}", error },
		{ "{\"cmd\":\"list\",\"host\":\"\xED\xA0\x80\"}", error },
		{ "{\"cmd\":\"list\",\"host\":\"\xF4\x90\x80\x80\"}", error },
		{ "{\"cmd\":\"list\",\"host\":\"\x80\"}", error },
	};
	for (auto& [request, expected] : cases)
	{
		if (app.Ask(request) != expected) throw std::runtime_error(request + " -> " + app.Ask(request));
	}
}

TEST(Locked_vault_answers_nothing_else)
{
	App app;
	std::string locked = R"({"status":"locked"})", list = R"({"cmd":"list","host":"other.test"})";
	CHECK_EQ(app.Ask(list), locked);
	CHECK_EQ(app.Ask("not json"), locked);

	app.session->Unlock("Master-1");
	auto get = R"({"cmd":"get","host":"other.test","id":")" + app.first + "\"}";
	CHECK_EQ(app.Ask(get).substr(0, 15), R"({"status":"ok",)");
	app.session->Lock();
	CHECK_EQ(app.Ask(get), locked);

	// 空闲超时但定时器还没触发，请求也不算活动
	app.session->Unlock("Master-1");
	now += 599;
	CHECK_EQ(app.Ask(list).substr(0, 15), R"({"status":"ok",)");
	now += 1;
	CHECK_EQ(app.Ask(list), locked);
}

/***********************************************************************
socket 与桥接程序
***********************************************************************/

TEST(Bridge_end_to_end)
{
	App app;
	setenv("GACPASS_HOME", static_cast<const fs::path&>(app.dir).c_str(), 1);
	auto request = Frame(R"({"cmd":"list","host":"other.test"})");
	int exitCode;
	CHECK_EQ(RunBridge(request, exitCode), Frame(R"({"status":"not_running"})"));
	CHECK_EQ(exitCode, 0);

	// 主程序异常退出会留下没有人监听的 socket 文件
	{
		int stale = OpenBridgeSocket();
		auto address = BridgeSocketAddress(app.dir / "bridge.sock");
		CHECK_EQ(bind(stale, reinterpret_cast<sockaddr*>(&address), sizeof(address)), 0);
		close(stale);
	}
	CHECK_EQ(RunBridge(request, exitCode), Frame(R"({"status":"not_running"})"));
	{
		BridgeServer server(app.dir, [&](const std::string& json) { return app.Ask(json); });
		struct stat info;
		CHECK_EQ(stat((app.dir / "bridge.sock").c_str(), &info), 0);
		CHECK_EQ(info.st_mode & 0777, 0600u);

		auto poll = [&] { server.Poll(); };
		CHECK_EQ(RunBridge(request, exitCode, poll), Frame(R"({"status":"locked"})"));
		app.session->Unlock("Master-1");
		CHECK_EQ(RunBridge(Frame(R"({"cmd":"get","host":"other.test","id":")" + app.first + "\"}"), exitCode, poll),
			Frame(R"({"status":"ok","username":"用户\"\\","password":"p\"\\\/\t<\/密码🔑","code":"287082"})"));
		CHECK_EQ(exitCode, 0);

		// 没有完整的请求时不回复
		CHECK_EQ(RunBridge(request.substr(0, 10), exitCode, poll), "");
		CHECK_EQ(exitCode, 1);
		CHECK_EQ(RunBridge(Frame(std::string(MaxBridgeRequest + 1, ' ')), exitCode, poll), "");
		CHECK_EQ(exitCode, 1);
	}
	CHECK_EQ(fs::exists(app.dir / "bridge.sock"), false);
	CHECK_EQ(RunBridge(request, exitCode), Frame(R"({"status":"not_running"})"));
}

TEST(Server_survives_bad_clients)
{
	TempDir dir;
	int handled = 0;
	// 回复大于 socket 缓冲区，需要分多次发送
	std::string reply(MaxBridgeReply, 'x');
	BridgeServer server(dir, [&](const std::string&) { handled++; return reply; });

	// 长度超限、多余的字节：直接断开，不处理
	Client tooLong(dir), trailing(dir), partial(dir);
	tooLong.Send(std::string("\x01\x10\0\0", 4));
	trailing.Send(Frame("{}") + "x");
	partial.Send(Frame("{}").substr(0, 5));
	server.Poll();
	CHECK_EQ(tooLong.Receive(), "closed");
	CHECK_EQ(trailing.Receive(), "closed");
	CHECK_EQ(partial.Receive(), "pending");
	CHECK_EQ(handled, 0);

	// 分两次到达的请求，以及发完就断开的客户端
	{
		Client gone(dir);
		gone.Send(Frame("{}"));
		server.Poll();
	}
	server.Poll();
	CHECK_EQ(handled, 1);
	partial.Send("}");
	setenv("GACPASS_HOME", static_cast<const fs::path&>(dir).c_str(), 1);
	int exitCode;
	CHECK_EQ(RunBridge(Frame("{}"), exitCode, [&] { server.Poll(); }) == Frame(reply), true);
	CHECK_EQ(handled, 3);
}

TEST(Idle_connections_time_out)
{
	TempDir dir;
	BridgeServer server(dir, [](const std::string& json) { return json; });
	// 占满全部名额后，新连接要等旧连接超时
	std::vector<std::unique_ptr<Client>> idle;
	for (int i = 0; i < 16; i++) idle.push_back(std::make_unique<Client>(dir));
	server.Poll();
	Client next(dir);
	next.Send(Frame("{}"));
	server.Poll();
	CHECK_EQ(next.Receive(), "pending");
	sleep(5);
	server.Poll();
	server.Poll();
	CHECK_EQ(idle[0]->Receive(), "closed");
	CHECK_EQ(next.Receive(), Frame("{}"));
}

/***********************************************************************
安装脚本
***********************************************************************/

TEST(Install_script)
{
	TempDir temp;
	auto home = temp / "home";
	auto prefix = temp / "安装 \"目录\\";
#ifdef __APPLE__
	auto script = prefix / "Contents/Resources/install.sh", bridge = prefix / "Contents/MacOS/gacpass-bridge";
	fs::path manifests[] = { home / "Library/Application Support/Google/Chrome", home / "Library/Application Support/Microsoft Edge" };
#else
	auto script = prefix / "share/gacpass/install.sh", bridge = prefix / "bin/gacpass-bridge";
	fs::path manifests[] = { home / ".config/google-chrome", home / ".config/chromium" };
#endif
	for (auto& manifest : manifests) manifest = manifest / "NativeMessagingHosts/com.unifs.gacpass.json";
	fs::create_directories(script.parent_path());
	fs::create_directories(bridge.parent_path());
	fs::copy_file(INSTALLER_PATH, script);
	setenv("HOME", home.c_str(), 1);
	unsetenv("XDG_CONFIG_HOME");

	auto run = [&](std::vector<std::string> args)
	{
		args.insert(args.begin(), { "/bin/sh", script.string() });
		int exitCode;
		RunProgram(args, "", exitCode);
		return exitCode;
	};
	// 找不到桥接程序时不写清单
	CHECK_EQ(run({}), 1);
	CHECK_EQ(fs::exists(manifests[0]), false);

	fs::copy_file(BRIDGE_PATH, bridge);
	for (int i = 0; i < 2; i++)
	{
		CHECK_EQ(run({}), 0);
		for (auto& manifest : manifests)
		{
			std::ifstream file(manifest);
			std::string text{ std::istreambuf_iterator<char>(file), {} };
			auto json = vl::glr::json::JsonParse(FromUtf8(text), vl::glr::json::Parser()).Cast<vl::glr::json::JsonObject>();
			std::map<std::string, std::string> fields;
			for (auto field : json->fields)
			{
				auto value = field->value;
				if (auto items = value.Cast<vl::glr::json::JsonArray>()) value = items->items[0];
				fields[ToUtf8(field->name.value)] = ToUtf8(value.Cast<vl::glr::json::JsonString>()->content.value);
			}
			CHECK_EQ(fields.size(), 5u);
			CHECK_EQ(fields["name"], "com.unifs.gacpass");
			CHECK_EQ(fields["path"], fs::canonical(bridge).string());
			CHECK_EQ(fields["type"], "stdio");
			CHECK_EQ(fields["allowed_origins"], "chrome-extension://knldjmfmopnpolahpmmgbagdohdnhkik/");
		}
	}
	for (int i = 0; i < 2; i++)
	{
		CHECK_EQ(run({ "--uninstall" }), 0);
		for (auto& manifest : manifests) CHECK_EQ(fs::exists(manifest), false);
	}
	CHECK_EQ(run({ "--other" }), 2);
}

// GacUI 要求程序提供这个入口，测试不启动界面
void GuiMain()
{
}

int main(int argc, char** argv)
{
	return RunTest(argc, argv);
}
