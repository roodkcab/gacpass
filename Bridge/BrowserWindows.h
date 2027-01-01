#pragma once
#include <filesystem>
#include <string_view>

namespace browser
{
	inline constexpr wchar_t ExtensionOrigin[] = L"chrome-extension://knldjmfmopnpolahpmmgbagdohdnhkik/";

	std::filesystem::path Executable();
	bool Registered();
	void ConnectBrowsers();
	void DisconnectBrowsers();
	void RefreshRegistration();
	void OpenFolder();
	int RunHost();
	bool Reopen(unsigned long browserPid);
}
