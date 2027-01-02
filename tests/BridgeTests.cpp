#include "Test.h"
#include "Utf8.h"
#include "ViewModel/BrowserRequest.h"
#include "bridge/BridgeServer.h"
#include "bridge/BrowserProtocol.h"
#include <ifaddrs.h>
#include <net/if.h>
#include <poll.h>
#include "bridge/HostMatch.h"
#include <csignal>
#include <cstring>
#include <fstream>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>

namespace fs = std::filesystem;
extern char** environ;

struct BridgeTestAccess
{
	static int Listener(BridgeServer& server) { return server.listener; }
	static size_t Connections(BridgeServer& server) { return server.connections.size(); }
};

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
			std::string browser;
			return HandleBrowserRequest(*session.Obj(), request, 59, browser);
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

	const std::string Profile = Frame(R"("0123456789abcdef0123456789abcdef")");

	std::string Native(const std::string& input, int& exitCode, const std::function<void()>& poll = [] {})
	{
		return RunBridge(Profile + input, exitCode, poll);
	}

	struct Listener
	{
		int fd = socket(AF_INET, SOCK_STREAM, 0);
		explicit Listener(uint16_t port)
		{
			auto address = BrowserAddress(port);
			int on = 1;
			CHECK_EQ(setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on)), 0);
			CHECK_EQ(bind(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)), 0);
			CHECK_EQ(listen(fd, 16), 0);
		}
		~Listener() { close(fd); }
	};

	int Dial(uint16_t port, uint32_t ip = htonl(INADDR_LOOPBACK))
	{
		auto address = BrowserAddress(port);
		address.sin_addr.s_addr = ip;
		int fd = socket(AF_INET, SOCK_STREAM, 0);
		if (connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0) return fd;
		close(fd);
		return -1;
	}

	struct Client
	{
		Identity identity;
		TlsContext context;
		std::unique_ptr<Channel> channel;

		explicit Client(Identity key = GenerateIdentity())
			: identity(std::move(key))
			, context(identity, { {}, [](const Channel& c)
				{ return c.GetExpectedPeer().empty() || c.GetExpectedPeer() == Fingerprint(c.GetPeerCertificate()); } })
		{
		}

		void Connect(Purpose purpose, const std::string& pin = "")
		{
			auto address = BrowserAddress(BrowserPorts[0]);
			channel = Channel::Connect(context, reinterpret_cast<sockaddr*>(&address), sizeof(address), purpose, pin);
		}

		Message Receive(BridgeServer& server)
		{
			for (int i = 0; i < 3000; i++)
			{
				server.Poll();
				if (channel->Open() && channel->Flush())
				{
					if (auto message = channel->Receive()) return *message;
				}
				usleep(1000);
			}
			throw std::runtime_error("Timed out waiting for bridge");
		}

		void ExpectClosed(BridgeServer& server)
		{
			try { Receive(server); }
			catch (const ConnectionError&) { return; }
			throw std::runtime_error("Unexpected reply");
		}

		std::string Compare(BridgeServer& server)
		{
			server.Begin();
			Connect(Purpose::BrowserPair);
			PairExchange exchange;
			exchange.Start(*channel);
			auto nonce = Receive(server);
			auto code = exchange.Handle(*channel, identity.certificate, nonce);
			for (int i = 0; i < 1000 && server.GetStatus().code.empty(); i++)
			{
				channel->Flush();
				server.Poll();
				usleep(1000);
			}
			CHECK_EQ(code.size(), 6u);
			CHECK_EQ(server.GetStatus().code, code);
			return code;
		}

		void Pair(BridgeServer& server)
		{
			auto count = server.GetStatus().browsers.size();
			auto code = Compare(server);
			server.Confirm();
			CHECK_EQ(server.GetStatus().browsers.size(), count);
			channel->Send(MessageType::PairConfirm, code);
			for (int i = 0; i < 1000 && !server.GetStatus().confirmedByBrowser; i++)
			{
				channel->Flush();
				server.Poll();
				usleep(1000);
			}
			CHECK_EQ(server.GetStatus().confirmedByBrowser, true);
			CHECK_EQ(server.GetStatus().browsers.size(), count);
			server.Confirm();
			CHECK_EQ(Receive(server).body, code);
			CHECK_EQ(server.GetStatus().browsers.size(), count + 1);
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
浏览器连接与桥接程序
***********************************************************************/

TEST(Locked_browser_ports)
{
	App app;
	app.session->Unlock("Master-1");
	app.session->GetBrowser().Begin();
	app.session->Lock();
	for (auto port : { 21848, 21849, 21850, 21851 }) CHECK_EQ(Dial(port), -1);
	CHECK_EQ(app.Ask(R"({"cmd":"list","host":"other.test"})"), R"({"status":"locked"})");
	CHECK_EQ(app.Ask(R"({"cmd":"get","host":"other.test","id":")" + app.first + R"("})"), R"({"status":"locked"})");
	setenv("GACPASS_HOME", static_cast<const fs::path&>(app.dir).c_str(), 1);
	int exitCode;
	CHECK_EQ(Native(Frame(R"("pair")"), exitCode), Frame(R"({"status":"pair_failed"})"));
	CHECK_EQ(exitCode, 0);
}

TEST(Bridge_end_to_end)
{
	App app;
	setenv("GACPASS_HOME", static_cast<const fs::path&>(app.dir).c_str(), 1);
	auto request = Frame(R"({"cmd":"list","host":"other.test"})");
	auto status = Frame(R"({"cmd":"status"})");
	int exitCode;
	CHECK_EQ(Native(request, exitCode), Frame(R"({"status":"unpaired"})"));
	CHECK_EQ(exitCode, 0);
	CHECK_EQ(Native(status, exitCode), Frame(R"({"status":"unpaired"})"));

	// 第一个端口被其他服务占用，客户端要继续寻找。
	Listener busy(BrowserPorts[0]);
	app.session->Unlock("Master-1");
	auto poll = [&]
	{
		app.session->PollBrowser();
		auto& server = app.session->GetBrowser();
		if (server.GetStatus().confirmedByBrowser) server.Confirm();
	};
	auto& server = app.session->GetBrowser();
	server.Begin();
	auto result = Native(Frame(R"("pair")") + Frame(R"("confirm")"), exitCode, poll);
	CHECK_EQ(exitCode, 0);
	CHECK_EQ(server.GetStatus().browsers.size(), 1u);
	CHECK_EQ(result.size(), Frame(R"({"status":"compare","code":"000000"})").size() + Frame(R"({"status":"paired"})").size());
	CHECK_EQ(result.ends_with(Frame(R"({"status":"paired"})")), true);
	struct stat info;
	CHECK_EQ(stat((app.dir / "browser-0123456789abcdef0123456789abcdef").c_str(), &info), 0);
	CHECK_EQ(info.st_mode & 0777, 0600u);
	for (auto& item : fs::directory_iterator(static_cast<const fs::path&>(app.dir))) CHECK_EQ(item.is_socket(), false);

	auto expected = Frame(R"({"status":"ok","entries":[{"id":")" + app.first + R"(","title":"a\"\\\/\n标题","username":"用户\"\\"}]})");
	CHECK_EQ(Native(request, exitCode, poll), expected);
	auto get = R"({"cmd":"get","host":"login.example.com","id":")" + app.second + "\"}";
	CHECK_EQ(Native(Frame(get), exitCode, poll), Frame(R"({"status":"ok","username":"","password":"second","code":""})"));
	CHECK_EQ(Native(request.substr(0, 10), exitCode, poll), "");
	CHECK_EQ(exitCode, 1);
	CHECK_EQ(Native(Frame(std::string(MaxBridgeRequest + 1, ' ')), exitCode, poll), "");
	CHECK_EQ(exitCode, 1);
	app.session->Lock();
	CHECK_EQ(Dial(BrowserPorts[1]), -1);
	CHECK_EQ(Native(request, exitCode), Frame(R"({"status":"not_running"})"));
	app.session = vl::Ptr(new Session(app.dir, [] { return now; }));
	app.session->Unlock("Master-1");
	CHECK_EQ(app.session->GetBrowser().GetStatus().browsers.size(), 1u);
	CHECK_EQ(Native(request, exitCode, poll), expected);
	CHECK_EQ(Native(status, exitCode, poll), Frame(R"({"status":"ok"})"));
	auto& reopened = app.session->GetBrowser();
	auto id = reopened.GetStatus().browsers.begin()->first;
	reopened.Remove(id);
	CHECK_EQ(Native(status, exitCode, poll), Frame(R"({"status":"unpaired"})"));
	CHECK_EQ(Native(request, exitCode, poll), Frame(R"({"status":"unpaired"})"));
}

#ifdef SAFARI_CLIENT
TEST(Safari_pairing)
{
	App app;
	app.session->Unlock("Master-1");
	auto& server = app.session->GetBrowser();
	auto& status = server.GetStatus();
	auto run = [&](std::string mode)
	{
		std::string code;
		int exitCode;
		auto output = RunProgram({ SAFARI_CLIENT, mode, app.first, app.second }, "", exitCode, [&]
		{
			server.Poll();
			if (!status.code.empty()) code = status.code;
			if (status.confirmedByBrowser && mode == "pair") server.Confirm();
		});
		CHECK_EQ(exitCode, 0);
		CHECK_EQ(output, code);
		if (mode != "read") CHECK_EQ(code.size(), 6u);
	};
	server.Begin();
	run("cancel");
	server.Poll();
	CHECK_EQ(status.pairing, false);
	CHECK_EQ(status.code, "");
	CHECK_EQ(status.confirmedByBrowser, false);
	CHECK_EQ(status.browsers.size(), 0u);
	std::cout << "PASS Safari close before confirmation cleared pairing and code\n";

	server.Begin();
	run("pair");
	CHECK_EQ(status.browsers.size(), 1u);
	CHECK_EQ(status.pairing, false);
	std::cout << "PASS Safari compare 30s, confirm, close, server confirm, identity 0600\n";
	run("read");
	std::cout << "PASS Safari new process, result, list/get, host, frame origins, document IDs, hidden inputs\n";
}
#endif

TEST(Loopback_only_and_ports_busy)
{
	App app;
	app.session->Unlock("Master-1");
	auto& server = app.session->GetBrowser();
	int listener = BridgeTestAccess::Listener(server);
	sockaddr_in address{};
	socklen_t length = sizeof(address);
	CHECK_EQ(getsockname(listener, reinterpret_cast<sockaddr*>(&address), &length), 0);
	CHECK_EQ(ntohl(address.sin_addr.s_addr), INADDR_LOOPBACK);
	CHECK_EQ(ntohs(address.sin_port), 21848);
	pollfd incoming{ listener, POLLIN, 0 };
	auto fd = Dial(BrowserPorts[0]);
	CHECK_EQ(fd >= 0, true);
	CHECK_EQ(poll(&incoming, 1, 1000), 1);
	close(fd);
	server.Poll();
	ifaddrs* interfaces;
	CHECK_EQ(getifaddrs(&interfaces), 0);
	for (auto item = interfaces; item; item = item->ifa_next)
	{
		if (!item->ifa_addr || item->ifa_addr->sa_family != AF_INET) continue;
		auto ip = reinterpret_cast<sockaddr_in*>(item->ifa_addr)->sin_addr.s_addr;
		if (ip == INADDR_ANY || (item->ifa_flags & IFF_LOOPBACK)) continue;
		// 同一端口在另一地址上可以属于别的程序。检查本监听器确实没有收到连接。
		int other = Dial(BrowserPorts[0], ip);
		CHECK_EQ(poll(&incoming, 1, 100), 0);
		if (other >= 0) close(other);
	}
	freeifaddrs(interfaces);
	app.session->Lock();
	CHECK_EQ(Dial(BrowserPorts[0]), -1);
	std::vector<std::unique_ptr<Listener>> busy;
	for (auto port : BrowserPorts) busy.push_back(std::make_unique<Listener>(port));
	app.session->Unlock("Master-1");
	auto& status = app.session->GetBrowser().GetStatus();
	CHECK_EQ(status.listening, false);
	CHECK_EQ(ToUtf8(i18n::T(status.message.value())), "本机端口 21848–21851 均被占用。请释放一个端口后重新解锁。");
	CHECK_EQ(app.session->GetVault().List().size(), 2u);
}

TEST(Handshake_and_revocation)
{
	TempDir dir;
	auto vault = Vault::Create(dir, "Master-1");
	int handled = 0;
	BridgeServer server(*vault, [] { return now; }, [&](const auto&, std::string&) { handled++; return "reply"; });
	Client client, other;
	client.Connect(Purpose::BrowserPair);
	client.ExpectClosed(server);
	client.Connect(Purpose::Browser);
	client.ExpectClosed(server);
	client.Pair(server);
	CHECK_EQ(vault->VersionsSince({}).size(), 0u);
	CHECK_EQ(vault->GetLocalSettings(Vault::Scope::Sync).size(), 0u);
	other.Connect(Purpose::Browser);
	other.ExpectClosed(server);
	client.Connect(Purpose::Browser, std::string(64, '0'));
	client.ExpectClosed(server);
	for (auto purpose : { Purpose::Sync, Purpose::Pair })
	{
		client.Connect(purpose);
		client.ExpectClosed(server);
	}
	client.Connect(Purpose::Browser);
	CHECK_EQ(client.Receive(server).type == MessageType::BrowserReady, true);
	server.Remove(Fingerprint(client.identity.certificate));
	CHECK_EQ(server.GetStatus().browsers.size(), 0u);
	client.ExpectClosed(server);
	client.Connect(Purpose::Browser);
	client.ExpectClosed(server);
	CHECK_EQ(handled, 0);
}

TEST(Browser_pairing_ends)
{
	App app;
	app.session->Unlock("Master-1");
	auto& server = app.session->GetBrowser();
	Client a, b;
	auto code = a.Compare(server);
	server.Begin();
	b.Connect(Purpose::BrowserPair);
	b.ExpectClosed(server);
	CHECK_EQ(server.GetStatus().code, code);
	a.channel->Send(MessageType::PairConfirm, code == "000000" ? "000001" : "000000");
	a.ExpectClosed(server);
	CHECK_EQ(server.GetStatus().pairing, false);
	a.Compare(server);
	server.Cancel();
	a.ExpectClosed(server);
	CHECK_EQ(server.GetStatus().code, "");
	a.Compare(server);
	now += 120;
	server.Poll();
	CHECK_EQ(ToUtf8(i18n::T(server.GetStatus().message.value())), "配对已超时。");
	a.ExpectClosed(server);
	a.Compare(server);
	app.session->Lock();
	CHECK_EQ(Dial(BrowserPorts[0]), -1);
	app.session->Unlock("Master-1");
	auto& reopened = app.session->GetBrowser();
	a.ExpectClosed(reopened);
	CHECK_EQ(reopened.GetStatus().pairing, false);
	CHECK_EQ(reopened.GetStatus().browsers.size(), 0u);
}

TEST(Browser_codes_bind_both_sessions)
{
	App app;
	app.session->Unlock("Master-1");
	auto& server = app.session->GetBrowser();
	server.Begin();
	Client first;
	// 同一对身份的两条 TLS 会话，转发相同的承诺、随机数和揭示。
	Listener proxy(BrowserPorts[1]);
	auto address = BrowserAddress(BrowserPorts[1]);
	auto outgoing = Channel::Connect(first.context, reinterpret_cast<sockaddr*>(&address), sizeof(address), Purpose::BrowserPair, "");
	auto settings = app.session->GetVault().GetLocalSettings(Vault::Scope::Browser);
	TlsContext context({ settings.at("key"), settings.at("certificate") },
		{ [](Purpose p) { return p == Purpose::BrowserPair; }, [](const Channel&) { return true; } });
	auto incoming = Channel::Accept(context, accept(proxy.fd, nullptr, nullptr));
	first.Connect(Purpose::BrowserPair);
	PairExchange exchange;
	exchange.Start(*outgoing);
	std::string code;
	for (int i = 0; i < 3000 && server.GetStatus().code.empty(); i++)
	{
		server.Poll();
		if (outgoing->Open())
		{
			outgoing->Flush();
			if (auto nonce = outgoing->Receive()) code = exchange.Handle(*outgoing, first.identity.certificate, *nonce);
		}
		if (incoming->Open() && first.channel->Open())
		{
			if (auto message = incoming->Receive()) first.channel->Send(message->type, message->body);
			if (auto message = first.channel->Receive()) incoming->Send(message->type, message->body);
			incoming->Flush();
			first.channel->Flush();
		}
		usleep(1000);
	}
	CHECK_EQ(code.size(), 6u);
	CHECK_EQ(server.GetStatus().code.size(), 6u);
	CHECK_EQ(code == server.GetStatus().code, false);
	server.Cancel();
	CHECK_EQ(server.GetStatus().browsers.size(), 0u);
}

TEST(Server_survives_bad_clients)
{
	TempDir dir;
	auto vault = Vault::Create(dir, "Master-1");
	int handled = 0;
	std::string reply(MaxBridgeReply, 'x');
	BridgeServer server(*vault, [] { return now; }, [&](const auto&, std::string&) { handled++; return reply; });
	Client client;
	client.Pair(server);
	for (bool oversized : { true, false })
	{
		client.Connect(Purpose::Browser);
		CHECK_EQ(client.Receive(server).type == MessageType::BrowserReady, true);
		client.channel->Send(oversized ? MessageType::BrowserRequest : MessageType::PairConfirm, std::string(oversized ? 4097 : 1, 'x'));
		client.ExpectClosed(server);
	}
	CHECK_EQ(handled, 0);
	client.Connect(Purpose::Browser);
	client.Receive(server);
	client.channel->Send(MessageType::BrowserRequest, "{}");
	CHECK_EQ(client.Receive(server).body == reply, true);
	CHECK_EQ(handled, 1);
}

TEST(Idle_connections_time_out)
{
	App app;
	app.session->Unlock("Master-1");
	auto& server = app.session->GetBrowser();
	Client client;
	client.Pair(server);
	std::vector<int> idle;
	for (int i = 0; i < 16; i++)
	{
		auto fd = Dial(BrowserPorts[0]);
		CHECK_EQ(fd >= 0, true);
		idle.push_back(fd);
	}
	for (int i = 0; i < 1000 && BridgeTestAccess::Connections(server) < 16; i++)
	{
		server.Poll();
		usleep(1000);
	}
	CHECK_EQ(BridgeTestAccess::Connections(server), 16u);
	client.Connect(Purpose::Browser);
	CHECK_EQ(client.Receive(server).type == MessageType::BrowserReady, true);
	client.channel->Send(MessageType::BrowserRequest, R"({"cmd":"list","host":"none.test"})");
	CHECK_EQ(client.Receive(server).body, R"({"status":"ok","entries":[]})");
	now += 5;
	server.Poll();
	CHECK_EQ(BridgeTestAccess::Connections(server), 0u);
	for (auto fd : idle)
	{
		// 服务器 close 后，客户端可能要等下一次内核调度才收到 FIN 或 RST。
		pollfd item{ fd, POLLIN, 0 };
		CHECK_EQ(poll(&item, 1, 1000), 1);
		char byte;
		auto count = recv(fd, &byte, 1, MSG_DONTWAIT);
		CHECK_EQ(count == 0 || (count == -1 && errno == ECONNRESET), true);
		close(fd);
	}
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
			CHECK_EQ(json->fields.Count(), 5);
			std::map<std::string, std::string> fields;
			std::vector<std::string> origins;
			for (auto field : json->fields)
			{
				auto name = ToUtf8(field->name.value);
				if (name == "allowed_origins")
				{
					for (auto item : field->value.Cast<vl::glr::json::JsonArray>()->items)
						origins.push_back(ToUtf8(item.Cast<vl::glr::json::JsonString>()->content.value));
				}
				else fields[name] = ToUtf8(field->value.Cast<vl::glr::json::JsonString>()->content.value);
			}
			CHECK_EQ(fields.size(), 4u);
			CHECK_EQ(fields["name"], "com.unifs.gacpass");
			CHECK_EQ(fields["path"], fs::canonical(bridge).string());
			CHECK_EQ(fields["type"], "stdio");
			CHECK_EQ(origins.size(), 3u);
			CHECK_EQ(origins[0], "chrome-extension://knldjmfmopnpolahpmmgbagdohdnhkik/");
			CHECK_EQ(origins[1], "chrome-extension://mfdmkganclmlmlhngflpehddekddgplf/");
			CHECK_EQ(origins[2], "chrome-extension://mbnpkddofokbngnmphndhjiajobmomih/");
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
	// 直接构造服务器的测试也沿用主程序的断连处理。
	signal(SIGPIPE, SIG_IGN);
	return RunTest(argc, argv);
}

TEST(Browser_local_metadata)
{
	App app;
	app.session->Unlock("Master-1");
	auto& server = app.session->GetBrowser();
	Client client, other;
	client.Pair(server);
	auto id = Fingerprint(client.identity.certificate);
	auto& info = server.GetStatus().browsers.at(id);
	CHECK_EQ(info.name, "");
	CHECK_EQ(info.paired > 0, true);
	auto paired = info.paired;
	auto list = [&](const std::string& extra)
	{
		client.Connect(Purpose::Browser);
		CHECK_EQ(client.Receive(server).type == MessageType::BrowserReady, true);
		client.channel->Send(MessageType::BrowserRequest, R"({"cmd":"list","host":"example.com")" + extra + "}");
		auto reply = client.Receive(server);
		CHECK_EQ(reply.type == MessageType::BrowserReply, true);
		CHECK_EQ(reply.body.find("entries") != std::string::npos, true);
	};
	list("");
	list(R"(,"browser":"unknown")");
	list(",\"browser\":\"" + std::string(2048, 'a') + "\"");
	CHECK_EQ(info.name, "");
	CHECK_EQ(app.session->GetVault().GetLocalSettings(Vault::Scope::Browser).contains("name:" + id), false);
	other.Connect(Purpose::Browser);
	other.ExpectClosed(server);
	CHECK_EQ(info.name, "");
	other.Pair(server);
	auto otherId = Fingerprint(other.identity.certificate);
	auto status = [&](const std::string& name)
	{
		other.Connect(Purpose::Browser);
		CHECK_EQ(other.Receive(server).type == MessageType::BrowserReady, true);
		other.channel->Send(MessageType::BrowserRequest, R"({"cmd":"status","browser":")" + name + R"(","id":")" + id + R"("})");
		CHECK_EQ(other.Receive(server).body, R"({"status":"ok"})");
	};
	status("Other");
	CHECK_EQ(server.GetStatus().browsers.at(otherId).name, "");
	status("Edge");
	CHECK_EQ(server.GetStatus().browsers.at(otherId).name, "Edge");
	CHECK_EQ(info.name, "");
	list(R"(,"browser":"Chromium","id":"other")");
	list(R"(,"browser":"Chromium")");
	list(R"(,"browser":"Edge")");
	CHECK_EQ(info.name, "Chromium");
	CHECK_EQ(info.paired, paired);
	app.session->Lock();
	app.session->Unlock("Master-1");
	auto& reopened = app.session->GetBrowser();
	CHECK_EQ(reopened.GetStatus().browsers.at(id).name, "Chromium");
	CHECK_EQ(reopened.GetStatus().browsers.at(id).paired, paired);
	reopened.Remove(id);
	auto settings = app.session->GetVault().GetLocalSettings(Vault::Scope::Browser);
	CHECK_EQ(settings.contains("name:" + id), false);
	CHECK_EQ(settings.contains("paired:" + id), false);
}
