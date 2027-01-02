#pragma once
#include <filesystem>
#include <string_view>

namespace browser
{
	inline constexpr std::wstring_view ExtensionOrigins[] = {
		L"chrome-extension://knldjmfmopnpolahpmmgbagdohdnhkik/", // Local development
		L"chrome-extension://mfdmkganclmlmlhngflpehddekddgplf/", // Chrome Web Store
		L"chrome-extension://mbnpkddofokbngnmphndhjiajobmomih/", // Microsoft Edge Add-ons
	};

	inline bool IsAllowedOrigin(std::wstring_view origin)
	{
		for (auto allowed : ExtensionOrigins)
		{
			if (origin == allowed) return true;
		}
		return false;
	}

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
