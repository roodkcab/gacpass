#pragma once
#include <filesystem>
#include <string_view>

namespace browser
{
	inline constexpr wchar_t ExtensionOrigin[] = L"chrome-extension://knldjmfmopnpolahpmmgbagdohdnhkik/";

	std::filesystem::path Executable();
	// Path that browsers launch. The Store package uses its execution alias, which survives updates.
	std::filesystem::path HostExecutable();
	std::filesystem::path PackagedHost(const wchar_t* family, const wchar_t* localAppData);
	bool Registered();
	void ConnectBrowsers();
	void DisconnectBrowsers();
	void RefreshRegistration();
	void OpenFolder();
	int RunHost();
	bool Reopen(unsigned long browserPid);
}
