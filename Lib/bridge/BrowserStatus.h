#pragma once
#include "LocalizedText.h"
#include <optional>
#include <string>
#include <vector>

struct BrowserStatus
{
	bool listening = false;
	bool pairing = false;
	bool confirmedByBrowser = false;
	std::string code;
	std::optional<i18n::Id> message;
	std::vector<std::string> browsers;
};
