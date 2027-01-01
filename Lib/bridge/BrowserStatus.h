#pragma once
#include "LocalizedText.h"
#include <optional>
#include <string>
#include <map>
#include <cstdint>

struct BrowserStatus
{
	bool listening = false;
	bool pairing = false;
	bool confirmedByBrowser = false;
	std::string code, pairedId;
	std::optional<i18n::Id> message;
	struct Browser
	{
		std::string name;
		int64_t paired = 0; // Unix milliseconds, absent for older pairings
	};
	std::map<std::string, Browser> browsers;
};
