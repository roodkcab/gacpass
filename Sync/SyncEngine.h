#pragma once
#include "PairExchange.h"
#include "Wire.h"
#include <list>

// 两台设备间的配对与同步。只在界面线程使用：由定时器反复调用 Poll，从不阻塞。
// 只在保险库解锁期间存在，析构时断开全部连接并停止监听
class SyncEngine
{
public:
	using Clock = int64_t(*)();		// 单调时钟，秒

	struct Device
	{
		std::string id;
		std::string name;
		std::string address;		// 空表示等对方连过来
		bool connected;
		std::string reason;
		bool clockWarning;
		std::string Status() const;
	};

	enum class PairNotice { None, Waiting, Connecting, Compare, Confirmed, Paired, Timeout, Cancelled, Failed, Retry };
	struct Issue
	{
		std::string reason;
		int64_t listenPort = 0;
		std::optional<std::string> clockPeer;
	};

	enum class PairingStage
	{
		Idle,
		Waiting,		// 监听方等对方连接
		Connecting,		// 正在连接或交换随机数
		Comparing,		// 已显示短码，等用户核对
		Confirmed,		// 本机已确认，等对方确认
	};

	// 上次 Poll 之后有变化的部分
	struct Changes
	{
		bool status = false;
		bool data = false;
	};

	SyncEngine(Vault& vault, Clock clock);
	~SyncEngine();
	SyncEngine(const SyncEngine&) = delete;
	SyncEngine& operator=(const SyncEngine&) = delete;

	bool IsEnabled() const { return enabled; }
	// 首次启用时生成设备身份
	void SetEnabled(bool value);
	int64_t GetPort() const { return port; }
	void SetPort(int64_t value);
	// 可以告诉另一台设备的 地址:端口
	std::vector<std::string> GetAddresses() const;
	std::vector<Device> GetDevices() const;
	void RemoveDevice(const std::string& id);
	// 一句话的总体状态，出问题时是问题本身
	std::string GetSummary() const;
	Issue GetIssue() const;

	// A wizard started with sync off only persists the switch together with a new peer.
	void BeginPairing(const std::optional<std::string>& address);
	void WaitForPairing();
	// address 形如 192.0.2.1:21847 或 [2001:db8::1]:21847
	void PairWith(const std::string& address);
	// 用户核对两端短码一致后调用。双方都确认才会保存
	void ConfirmPairing();
	void CancelPairing();
	PairingStage GetPairingStage() const { return pairing.stage; }
	// 6 位短码，没有时为空
	const std::string& GetPairingCode() const { return pairing.code; }
	std::string GetPairingMessage() const;
	PairNotice GetPairNotice() const { return pairing.notice; }
	const std::string& GetPairedId() const { return pairing.pairedId; }
	const std::string& GetPairDetail() const { return pairing.detail; }

	Changes Poll();

private:
	struct Peer
	{
		std::string certificate;
		std::string name;
		std::string address;
		bool connected = false;
		std::string reason;
		bool clockWarning = false;
		int64_t nextDial = 0;
	};

	struct Connection
	{
		std::unique_ptr<Channel> channel;	// 空表示已断开，等待移除
		int64_t deadline = 0;				// 在此之前要完成握手和问候
		int64_t lastReceived = 0;
		int64_t lastPing = 0;
		bool open = false;
		bool helloSent = false;
		bool greeted = false;				// 已收到 Hello
		bool finishing = false;				// 发完剩余数据就断开
		VersionVector known;				// 对方已有的版本
		int64_t sentChange = -1;			// 已发送到保险库的哪次改动
	};

	struct Pairing
	{
		PairingStage stage = PairingStage::Idle;
		int64_t deadline = 0;
		int failures = 0;
		std::string address;				// 空表示本机是监听方
		Connection* connection = nullptr;
		PairExchange exchange;
		std::optional<PairConfirm> remote;
		std::string code;
		PairNotice notice = PairNotice::None;
		std::string detail;
		std::string pairedId;
	};

	void Start();
	void Stop();
	void Listen(int64_t now);
	void Accept(int64_t now);
	void Dial(int64_t now);
	void Step(Connection& connection, int64_t now);
	void Drop(Connection& connection, const std::string& reason);
	void SetOffline(const Channel& channel, const std::string& reason);
	void SetStatus(const std::string& id, bool connected, const std::string& reason = {});
	void SavePeer(const std::string& id, const Peer* peer);

	void HandleSync(Connection& connection, const Message& message);
	void SendHello(Connection& connection);
	void SendChanges(Connection& connection);

	void StartPairing(PairingStage stage, const std::string& address);
	void EndPairing(PairNotice notice = PairNotice::None, const std::string& detail = {});
	void OpenPairing(Connection& connection);
	void HandlePair(Connection& connection, const Message& message);
	void CompletePairing();

	Vault& vault;
	Clock clock;
	bool enabled = false;
	bool temporary = false;
	int64_t port;
	std::string certificate;
	std::unique_ptr<TlsContext> context;	// 非空表示正在运行
	SocketHandle listener = InvalidSocket;
	int64_t nextListen = 0;
	int64_t failedPort = 0;
	std::string error;						// 无法启动或无法监听的原因
	std::map<std::string, Peer> peers;		// 以证书指纹为键
	std::list<Connection> connections;
	Pairing pairing;
	Changes changes;
};
