#include "LocalizedText.h"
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

	// A missing translation or argument is a build error, including reordered dates.
	constexpr int Arguments(std::wstring_view text)
	{
		int mask = 0;
		if (text.empty()) return -1;
		while (!text.empty())
		{
			if (text.starts_with(L"{0}")) mask |= 1;
			else if (text.starts_with(L"{1}")) mask |= 2;
			else if (text.front() == L'{' || text.front() == L'}') return -1;
			else
			{
				text.remove_prefix(1);
				continue;
			}
			text.remove_prefix(3);
		}
		return mask;
	}
#define GP_TEXT(id, zh, en, ...) static_assert(Arguments(zh) >= 0 && Arguments(zh) == Arguments(en), #id);
#include "Strings.inc"
#undef GP_TEXT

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
	if (value.ends_with("\r\n")) value.remove_suffix(2);
	else if (value.ends_with('\n')) value.remove_suffix(1);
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
	auto diagnostic = strings[static_cast<size_t>(id)].diagnostic;
	return diagnostic ? diagnostic : L"";
}

WString i18n::ErrorText(const WString& diagnostic)
{
	std::wstring_view input(diagnostic.Buffer(), diagnostic.Length());
	for (size_t i = 0; i < std::size(strings); ++i)
	{
		if (!strings[i].diagnostic) continue;
		auto id = static_cast<Id>(i);
		std::wstring_view pattern(strings[i].diagnostic);
		auto slot = pattern.find(L"{0}");
		if (slot == pattern.npos)
		{
			if (input == pattern) return T(id);
			continue;
		}
		auto suffix = pattern.substr(slot + 3);
		if (input.size() > slot + suffix.size() && input.starts_with(pattern.substr(0, slot)) && input.ends_with(suffix))
			return T(id, diagnostic.Sub(slot, input.size() - slot - suffix.size()));
	}
	// Keep unknown OS and library diagnostics intact.
	return diagnostic;
}
