#include "Strings.h"
#include <cstdlib>
#include <fstream>
#include <string>
#ifdef _WIN32
#include <windows.h>
#elif defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#endif

using namespace vl;
using namespace i18n;

namespace
{
	struct Translation
	{
		const wchar_t* zh;
		const wchar_t* en;
		const wchar_t* diagnostic = nullptr;
	};

	constexpr Translation strings[] = {
#define GP_TEXT(id, zh, en, ...) { zh, en, __VA_ARGS__ },
#include "Strings.inc"
#undef GP_TEXT
	};
	static_assert([] {
		for (auto& row : strings) if (!*row.zh || !*row.en) return false;
		return true;
	}());

	// The single desktop window owns language changes on the UI thread.
	Language preference = Language::System;
	Language current = Language::Chinese;

	void Select(Language language)
	{
		preference = language;
		current = language == Language::System ? SystemLanguage() : language;
	}
}

Language i18n::FromLocale(std::string_view locale)
{
	auto primary = locale.substr(0, locale.find_first_of("-_.@:"));
	return primary == "zh" || primary == "ZH" || primary == "Zh" || primary == "zH"
		? Language::Chinese : Language::English;
}

Language i18n::SystemLanguage()
{
#ifdef _WIN32
	return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CHINESE ? Language::Chinese : Language::English;
#elif defined(__APPLE__)
	auto languages = CFLocaleCopyPreferredLanguages();
	if (!languages) return Language::English;
	char name[128]{};
	if (CFArrayGetCount(languages))
	{
		auto first = static_cast<CFStringRef>(CFArrayGetValueAtIndex(languages, 0));
		CFStringGetCString(first, name, sizeof(name), kCFStringEncodingUTF8);
	}
	CFRelease(languages);
	return FromLocale(name);
#else
	for (auto key : { "LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG" })
	{
		if (auto value = std::getenv(key); value && *value) return FromLocale(value);
	}
	return Language::English;
#endif
}

Language i18n::Preference() { return preference; }
Language i18n::Current() { return current; }

void i18n::LoadLanguage(const std::filesystem::path& dir)
{
	char data[16];
	std::ifstream file(dir / "language", std::ios::binary);
	file.read(data, sizeof(data));
	std::string_view value(data, file.gcount());
	if (value.ends_with('\n')) value.remove_suffix(1);
	if (value.ends_with('\r')) value.remove_suffix(1);
	Select(value == "zh-CN" ? Language::Chinese : value == "en" ? Language::English : Language::System);
}

bool i18n::SaveLanguage(const std::filesystem::path& dir, Language language)
{
	std::ofstream file(dir / "language");
	file << (language == Language::Chinese ? "zh-CN" : language == Language::English ? "en" : "system") << '\n';
	file.close();
	if (!file) return false;
	Select(language);
	return true;
}

WString i18n::T(Id id)
{
	auto& row = strings[static_cast<size_t>(id)];
	return current == Language::Chinese ? row.zh : row.en;
}

WString i18n::T(Id id, const WString& first, const WString& second)
{
	// Only read placeholders from the template. User data can itself contain "{1}".
	auto pattern = T(id);
	std::wstring_view source(pattern.Buffer());
	std::wstring result;
	while (!source.empty())
	{
		auto pos = source.find(L'{');
		result.append(source.substr(0, pos));
		if (pos == source.npos) break;
		result += source[pos + 1] == L'0' ? first.Buffer() : second.Buffer();
		source.remove_prefix(pos + 3);
	}
	return result.c_str();
}

WString i18n::Quantity(Id one, Id many, vint count, const WString& name)
{
	return T(count == 1 ? one : many, itow(count), name);
}

WString i18n::Diagnostic(Id id)
{
	return strings[static_cast<size_t>(id)].diagnostic;
}

WString i18n::ErrorText(const WString& diagnostic)
{
	for (auto& row : strings)
	{
		if (row.diagnostic && diagnostic == row.diagnostic)
			return current == Language::Chinese ? row.zh : row.en;
	}
	// Keep unknown OS and library diagnostics intact.
	return diagnostic;
}
