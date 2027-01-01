#include "SyncViewModel.h"
#include "Utf8.h"
#include "LocalizedText.h"

using namespace vl;
using namespace i18n;
using namespace vl::reflection::description;

/***********************************************************************
SyncDevice
***********************************************************************/

SyncDevice::SyncDevice(const SyncEngine::Device& _device)
	: device(_device)
{
}

void SyncDevice::Update(const SyncEngine::Device& value)
{
	device = value;
}

WString SyncDevice::GetName()
{
	return FromUtf8(device.name);
}

WString SyncDevice::GetAddress()
{
	return FromUtf8(device.address);
}

WString SyncDevice::GetStatus()
{
	return FromUtf8(device.Status());
}

WString SyncDevice::StatusText()
{
	auto status = device.connected ? T(Id::Online)
		: device.reason.empty() ? T(Id::Offline) : T(Id::OfflineReason, ErrorText(FromUtf8(device.reason)));
	return HasClockWarning() ? status + L" · " + T(Id::ClockWarning) : status;
}

/***********************************************************************
SyncViewModel
***********************************************************************/

SyncViewModel::SyncViewModel(Ptr<Session> _session)
	: session(_session)
	, port(itow(static_cast<vint>(session->GetSync().GetPort())))
{
	stateChangedHandler = session->StateChanged.Add([this] { Closing(); });
	browserChangedHandler = session->BrowserChanged.Add([this] { Changed(); });
	syncChangedHandler = session->SyncChanged.Add([this] { Refresh(); });
	Refresh();
}

SyncViewModel::~SyncViewModel()
{
	session->StateChanged.Remove(stateChangedHandler);
	session->SyncChanged.Remove(syncChangedHandler);
	session->BrowserChanged.Remove(browserChangedHandler);
}

void SyncViewModel::Refresh()
{
	auto latest = session->GetSync().GetDevices();
	bool same = static_cast<size_t>(devices.Count()) == latest.size();
	for (vint i = 0; same && i < devices.Count(); i++)
	{
		same = devices[i].Cast<SyncDevice>()->GetDeviceId() == latest[i].id;
	}
	if (same)
	{
		// 逐行更新，保留选中项
		for (vint i = 0; i < devices.Count(); i++)
		{
			devices[i].Cast<SyncDevice>()->Update(latest[i]);
			devices.NotifyUpdate(i);
		}
	}
	else
	{
		devices.Clear();
		for (auto& device : latest) devices.Add(Ptr(new SyncDevice(device)));
	}
	Changed();
}

void SyncViewModel::Run(const std::function<void(SyncEngine&)>& action)
{
	error = L"";
	try
	{
		action(session->GetSync());
	}
	catch (const std::exception& e)
	{
		error = FromUtf8(e.what());
	}
	Refresh();
}

bool SyncViewModel::GetEnabled()
{
	return session->GetSync().IsEnabled();
}

void SyncViewModel::SetEnabled(bool value)
{
	if (GetEnabled() != value) Run([&](SyncEngine& sync) { sync.SetEnabled(value); });
}

WString SyncViewModel::GetPort()
{
	return port;
}

void SyncViewModel::SetPort(const WString& value)
{
	port = value;
}

void SyncViewModel::SavePort()
{
	Run([&](SyncEngine& sync)
	{
		// 不是数字时按超出范围处理
		bool valid = false;
		vint value = wtoi_test(port, valid);
		sync.SetPort(valid ? value : 0);
	});
}

std::vector<std::string> SyncViewModel::GetAddresses()
{
	return session->GetSync().GetAddresses();
}

bool SyncViewModel::PortFailed()
{
	return session->GetSync().GetIssue().listenPort != 0;
}

void SyncViewModel::BeginDevicePairing(bool wait)
{
	Run([&](SyncEngine& sync)
	{
		sync.BeginPairing(wait ? std::nullopt : std::optional(ToUtf8(peerAddress)));
	});
}

Ptr<IValueObservableList> SyncViewModel::GetDevices()
{
	return GetValueCollectionFromCollection<IValueObservableList, IValueObservableList, ValueObservableListWrapper>(&devices);
}

Ptr<gacpass::ISyncDevice> SyncViewModel::GetSelectedDevice()
{
	return selectedDevice;
}

void SyncViewModel::SetSelectedDevice(Ptr<gacpass::ISyncDevice> value)
{
	selectedDevice = value;
}

void SyncViewModel::RemoveDevice()
{
	if (!selectedDevice) return;
	auto id = selectedDevice.Cast<SyncDevice>()->GetDeviceId();
	Run([&](SyncEngine& sync) { sync.RemoveDevice(id); });
}

WString SyncViewModel::GetPeerAddress()
{
	return peerAddress;
}

void SyncViewModel::SetPeerAddress(const WString& value)
{
	peerAddress = value;
}

void SyncViewModel::WaitForPairing()
{
	Run([](SyncEngine& sync) { sync.WaitForPairing(); });
}

void SyncViewModel::PairWithPeer()
{
	Run([this](SyncEngine& sync) { sync.PairWith(ToUtf8(peerAddress)); });
}

void SyncViewModel::ConfirmPairing()
{
	Run([](SyncEngine& sync) { sync.ConfirmPairing(); });
}

void SyncViewModel::CancelPairing()
{
	Run([](SyncEngine& sync) { sync.CancelPairing(); });
}

bool SyncViewModel::GetPairing()
{
	return session->GetSync().GetPairingStage() != SyncEngine::PairingStage::Idle;
}

bool SyncViewModel::GetCanConfirm()
{
	return session->GetSync().GetPairingStage() == SyncEngine::PairingStage::Comparing;
}

WString SyncViewModel::GetPairingCode()
{
	return FromUtf8(session->GetSync().GetPairingCode());
}

WString SyncViewModel::GetMessage()
{
	if (error != L"") return error;
	auto& sync = session->GetSync();
	return FromUtf8(sync.GetPairNotice() == SyncEngine::PairNotice::None ? sync.GetSummary() : sync.GetPairingMessage());
}

bool SyncViewModel::HasPaired()
{
	return error == L"" && session->GetSync().GetPairNotice() == SyncEngine::PairNotice::Paired;
}

WString SyncViewModel::IssueText()
{
	auto issue = session->GetSync().GetIssue();
	if (issue.clockPeer) return T(Id::SyncWarning, FromUtf8(*issue.clockPeer), T(Id::ClockWarning));
	if (issue.reason.empty()) return {};
	auto reason = ErrorText(FromUtf8(issue.reason));
	if (issue.listenPort) reason = T(Id::Listen, itow(issue.listenPort), reason);
	return T(Id::SyncError, reason);
}

WString SyncViewModel::PairingText()
{
	if (error != L"") return ErrorText(error);
	auto& sync = session->GetSync();
	using Notice = SyncEngine::PairNotice;
	switch (sync.GetPairNotice())
	{
	case Notice::Waiting: return T(Id::WaitPeer);
	case Notice::Connecting: return T(Id::Connecting);
	case Notice::Compare: return T(Id::Compare);
	case Notice::Confirmed: return T(Id::WaitConfirm);
	case Notice::Paired: return T(Id::Paired);
	case Notice::Timeout: return T(Id::PairTimeout);
	case Notice::Cancelled: return T(Id::PairCancel);
	case Notice::Failed: return T(Id::PairFailed, ErrorText(FromUtf8(sync.GetPairDetail())));
	case Notice::Retry: return T(Id::PairRetry, ErrorText(FromUtf8(sync.GetPairDetail())));
	case Notice::None: return T(Id::PairHint);
	}
	return {};
}

const BrowserStatus& SyncViewModel::GetBrowserStatus()
{
	return session->GetBrowser().GetStatus();
}

void SyncViewModel::PairBrowser()
{
	session->GetBrowser().Begin();
}

void SyncViewModel::ConfirmBrowser()
{
	session->GetBrowser().Confirm();
}

void SyncViewModel::CancelBrowser()
{
	session->GetBrowser().Cancel();
}

void SyncViewModel::RemoveBrowser(const std::string& id)
{
	session->GetBrowser().Remove(id);
}
