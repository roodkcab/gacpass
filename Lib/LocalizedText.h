#pragma once
#include "Vlpp.h"
#include <filesystem>
#include <iterator>
#include <string_view>

namespace i18n
{
	enum class Language { System, Chinese, English, Japanese, French, German, Spanish, Arabic, Count };
	enum class Direction { LeftToRight, RightToLeft };
	struct Locale
	{
		Language language;
		const char* code;
		const wchar_t* name;
		Direction direction = Direction::LeftToRight;
	};
	inline constexpr Locale locales[] = {
		{ Language::System, "system", nullptr },
		{ Language::Chinese, "zh-CN", L"简体中文" },
		{ Language::English, "en", L"English" },
		{ Language::Japanese, "ja", L"日本語" },
		{ Language::French, "fr", L"Français" },
		{ Language::German, "de", L"Deutsch" },
		{ Language::Spanish, "es", L"Español" },
		{ Language::Arabic, "ar", L"العربية", Direction::RightToLeft },
	};
	static_assert(std::size(locales) == static_cast<size_t>(Language::Count));
	Language FromLocale(std::string_view locale);
	Language SystemLanguage();
	Language Preference();
	Language Current();
	void LoadLanguage(const std::filesystem::path& dir);
	bool SaveLanguage(const std::filesystem::path& dir, Language language);

	enum class Id
	{
#define GP_TEXT(id, zh, en, ...) id,
#include "Strings.inc"
#undef GP_TEXT
		Count
	};

	vl::WString T(Id id);
	vl::WString T(Id id, const vl::WString& first, const vl::WString& second = {});
	enum class Plural { Zero, One, Two, Few, Many, Other };
	struct Forms
	{
		Id one, other;
		Id zero = other, two = other, few = other, many = other;
	};
	vl::WString Quantity(Forms forms, vl::vint count, const vl::WString& name = {});
	// The command line and existing model APIs keep their original diagnostics.
	vl::WString Diagnostic(Id id);
	vl::WString ErrorText(const vl::WString& diagnostic);
}
