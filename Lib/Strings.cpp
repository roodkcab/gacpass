#include "LocalizedText.h"
#include <cstdlib>
#include <cctype>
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
	struct Arabic
	{
		const wchar_t* forms[6];
		constexpr Arabic(const wchar_t* text) : forms{ nullptr, nullptr, nullptr, nullptr, nullptr, text } {}
		constexpr Arabic(const wchar_t* zero, const wchar_t* one, const wchar_t* two,
			const wchar_t* few, const wchar_t* many, const wchar_t* other)
			: forms{ zero, one, two, few, many, other } {}
	};

	struct Translation
	{
		const wchar_t* text[std::size(locales) - 2];
		Arabic arabic;
		const wchar_t* diagnostic = nullptr;
	};

	constexpr Translation strings[] = {
#define GP_TEXT(id, zh, en, ja, fr, de, es, ar, ...) { { zh, en, ja, fr, de, es }, ar, __VA_ARGS__ },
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

	constexpr bool Complete(const Translation& row)
	{
		int expected = Arguments(row.text[0]);
		for (auto text : row.text)
			if (!text || expected < 0 || Arguments(text) != expected) return false;
		// Zero, singular and dual express the number in words.
		for (size_t i = row.arabic.forms[0] ? 0 : 5; i < 6; ++i)
			if (!row.arabic.forms[i] || Arguments(row.arabic.forms[i]) != (i < 3 ? expected & ~1 : expected)) return false;
		return true;
	}
#define GP_TEXT(id, ...) static_assert(Complete(strings[static_cast<size_t>(Id::id)]), #id);
#include "Strings.inc"
#undef GP_TEXT

	static_assert(strings[static_cast<size_t>(Id::MinutesAgo)].arabic.forms[0] &&
		strings[static_cast<size_t>(Id::HoursAgo)].arabic.forms[0] &&
		strings[static_cast<size_t>(Id::DaysAgo)].arabic.forms[0] &&
		strings[static_cast<size_t>(Id::TaggedMany)].arabic.forms[0]);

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
	if (primary.size() >= 2)
	{
		for (auto& item : locales)
		{
			if (item.language == Language::System || (primary.size() != 2 && item.language != Language::Chinese)) continue;
			if (std::tolower(static_cast<unsigned char>(primary[0])) == item.code[0] &&
				std::tolower(static_cast<unsigned char>(primary[1])) == item.code[1]) return item.language;
		}
	}
	return Language::English;
}

Language i18n::SystemLanguage()
{
#ifdef _WIN32
	switch (PRIMARYLANGID(GetUserDefaultUILanguage()))
	{
	case LANG_CHINESE: return Language::Chinese;
	case LANG_JAPANESE: return Language::Japanese;
	case LANG_FRENCH: return Language::French;
	case LANG_GERMAN: return Language::German;
	case LANG_ARABIC: return Language::Arabic;
	case LANG_SPANISH: return Language::Spanish;
	default: return Language::English;
	}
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
	for (auto& item : locales)
		if (value == item.code) return Select(item.language);
	Select(Language::System);
}

bool i18n::SaveLanguage(const std::filesystem::path& dir, Language language)
{
	std::ofstream file(dir / "language");
	file << locales[static_cast<size_t>(language)].code << '\n';
	file.close();
	if (!file) return false;
	Select(language);
	return true;
}

WString i18n::T(Id id)
{
	auto& row = strings[static_cast<size_t>(id)];
	if (current == Language::Arabic) return row.arabic.forms[static_cast<size_t>(Plural::Other)];
	return row.text[static_cast<size_t>(current) - 1];
}

static WString Format(const WString& pattern, const WString& first, const WString& second)
{
	// Only read placeholders from the template. User data can itself contain "{1}".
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

WString i18n::T(Id id, const WString& first, const WString& second)
{
	return Format(T(id), first, second);
}

WString i18n::Quantity(Forms forms, vint count, const WString& name)
{
	if (current == Language::Arabic)
	{
		auto tail = count % 100;
		auto category = count == 0 ? Plural::Zero : count == 1 ? Plural::One : count == 2 ? Plural::Two :
			tail >= 3 && tail <= 10 ? Plural::Few : tail >= 11 ? Plural::Many : Plural::Other;
		auto& arabic = strings[static_cast<size_t>(forms.other)].arabic;
		return Format(arabic.forms[static_cast<size_t>(category)], itow(count), name);
	}
	Plural category = Plural::Other;
	if (current != Language::Chinese && current != Language::Japanese &&
		(count == 1 || (current == Language::French && count == 0))) category = Plural::One;
	const Id ids[] = { forms.zero, forms.one, forms.two, forms.few, forms.many, forms.other };
	return T(ids[static_cast<size_t>(category)], itow(count), name);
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
