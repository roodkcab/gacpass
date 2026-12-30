#pragma once
#include <string>
#include <vector>

struct BrowserStatus
{
	bool listening = false;
	bool pairing = false;
	bool confirmedByBrowser = false;
	std::string code;
	std::string message;
	std::vector<std::string> browsers;
};
