#pragma once
#include "Vlpp.h"
#include <filesystem>
#include <string_view>

namespace i18n
{
	enum class Language { System, Chinese, English };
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
	vl::WString Quantity(Id one, Id many, vl::vint count, const vl::WString& name = {});
	// The command line and existing model APIs keep their original diagnostics.
	vl::WString Diagnostic(Id id);
	vl::WString ErrorText(const vl::WString& diagnostic);
}
