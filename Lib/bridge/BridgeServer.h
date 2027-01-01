#pragma once
#include "Sync/PairExchange.h"
#include "vault/Vault.h"
#include "BrowserStatus.h"
#include <list>

// 与解锁会话同寿命。界面线程定时调用 Poll，所有网络操作都不阻塞。
class BridgeServer
{
public:
	using Handler = std::function<std::string(const std::string&, std::string&)>;
	using Clock = int64_t(*)();

	BridgeServer(Vault& vault, Clock clock, Handler handler);
	~BridgeServer();
	BridgeServer(const BridgeServer&) = delete;
	BridgeServer& operator=(const BridgeServer&) = delete;

	// 返回界面是否需要刷新
	bool Poll();
	void Begin();
	void Cancel();
	void Confirm();
	void Remove(const std::string& id);

	const BrowserStatus& GetStatus() const { return status; }

private:
	friend struct BridgeTestAccess;
	enum class Stage { Opening, Request, Exchange, Confirm, Waiting, Sending };
	struct Connection
	{
		std::unique_ptr<Channel> channel;
		int64_t deadline;
		Stage stage = Stage::Opening;
	};
	void Listen();
	void Accept(int64_t now);
	bool Advance(Connection& connection, int64_t now);
	void End(i18n::Id message);

	Vault& vault;
	Clock clock;
	Handler handler;
	SocketHandle listener = InvalidSocket;
	std::unique_ptr<TlsContext> context;
	std::string certificate;
	std::map<std::string, std::string> peers;
	std::list<Connection> connections;
	BrowserStatus status;
	bool changed = false;
	Connection* pairing = nullptr;
	int64_t deadline = 0;
	PairExchange exchange;
};
