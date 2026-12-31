#include "SyncViewModel.h"
#include "Utf8.h"

using namespace vl;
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
	return FromUtf8(device.status);
}

/***********************************************************************
SyncViewModel
***********************************************************************/

SyncViewModel::SyncViewModel(Ptr<Session> _session)
	: session(_session)
	, port(itow(static_cast<vint>(session->GetSync().GetPort())))
{
	stateChangedHandler = session->StateChanged.Add([this] { Closing(); });
#ifndef _WIN32
	browserChangedHandler = session->BrowserChanged.Add([this] { Changed(); });
#endif
	syncChangedHandler = session->SyncChanged.Add([this] { Refresh(); });
	Refresh();
}

SyncViewModel::~SyncViewModel()
{
	session->StateChanged.Remove(stateChangedHandler);
	session->SyncChanged.Remove(syncChangedHandler);
#ifndef _WIN32
	session->BrowserChanged.Remove(browserChangedHandler);
#endif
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

WString SyncViewModel::GetAddresses()
{
	if (!GetEnabled()) return L"";
	std::string text;
	for (auto& address : session->GetSync().GetAddresses()) text += (text.empty() ? "" : ", ") + address;
	return FromUtf8(text);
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
	return FromUtf8(sync.GetPairingMessage().empty() ? sync.GetSummary() : sync.GetPairingMessage());
}

#ifndef _WIN32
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
#endif
