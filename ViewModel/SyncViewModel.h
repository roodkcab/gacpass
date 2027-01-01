#pragma once
#include "Session.h"

class SyncDevice : public vl::Object, public virtual gacpass::ISyncDevice
{
private:
	SyncEngine::Device device;

public:
	SyncDevice(const SyncEngine::Device& _device);
	void Update(const SyncEngine::Device& value);
	const std::string& GetDeviceId() const override { return device.id; }

	vl::WString GetName()override;
	vl::WString GetAddress()override;
	vl::WString GetStatus()override;
	bool IsConnected()override { return device.connected; }
	bool HasClockWarning()override { return device.clockWarning; }
	vl::WString StatusText()override;
};

// 只转述 SyncEngine 的状态和操作，不含同步逻辑
class SyncViewModel : public vl::Object, public virtual gacpass::ISyncViewModel
{
private:
	vl::Ptr<Session> session;
	vl::Ptr<vl::EventHandler> stateChangedHandler;
	vl::Ptr<vl::EventHandler> syncChangedHandler;
	vl::Ptr<vl::EventHandler> browserChangedHandler;
	vl::collections::ObservableList<vl::Ptr<gacpass::ISyncDevice>> devices;
	vl::Ptr<gacpass::ISyncDevice> selectedDevice;
	vl::WString port;
	vl::WString peerAddress;
	vl::WString error;

	void Refresh();
	// 执行并把异常显示在界面上
	void Run(const std::function<void(SyncEngine&)>& action);

public:
	SyncViewModel(vl::Ptr<Session> _session);
	~SyncViewModel();

	bool GetEnabled()override;
	void SetEnabled(bool value)override;
	vl::WString GetPort()override;
	void SetPort(const vl::WString& value)override;
	void SavePort()override;
	std::vector<std::string> GetAddresses()override;
	vl::Ptr<vl::reflection::description::IValueObservableList> GetDevices()override;
	vl::Ptr<gacpass::ISyncDevice> GetSelectedDevice()override;
	void SetSelectedDevice(vl::Ptr<gacpass::ISyncDevice> value)override;
	void RemoveDevice()override;
	vl::WString GetPeerAddress()override;
	void SetPeerAddress(const vl::WString& value)override;
	void BeginDevicePairing(bool wait)override;
	bool PortFailed()override;
	void WaitForPairing()override;
	void PairWithPeer()override;
	void ConfirmPairing()override;
	void CancelPairing()override;
	bool GetPairing()override;
	bool GetCanConfirm()override;
	vl::WString GetPairingCode()override;
	std::string PairedId()override { return session->GetSync().GetPairedId(); }
	bool HasPaired()override;
	vl::WString ActionError()override { return error; }
	vl::WString IssueText()override;
	vl::WString PairingText()override;
	vl::WString GetMessage()override;

	const BrowserStatus& GetBrowserStatus()override;
	void PairBrowser()override;
	void ConfirmBrowser()override;
	void CancelBrowser()override;
	void RemoveBrowser(const std::string& id)override;
};
