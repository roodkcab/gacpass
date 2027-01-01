#include "Test.h"
#include "LocalizedText.h"
#include "Utf8.h"
#include "View/Messages.h"
#include "View/Canvas.h"
#include <ctime>
#include <fstream>

using namespace i18n;

TEST(Desktop_strings)
{
	for (auto folder : { "View", "ViewModel" })
	{
		for (auto& file : std::filesystem::recursive_directory_iterator(std::filesystem::path(SOURCE_DIR) / folder))
		{
			if (!file.is_regular_file()) continue;
			std::ifstream stream(file.path());
			CHECK_EQ(stream.good(), true);
			std::string line;
			bool block = false;
			while (std::getline(stream, line))
			{
				auto text = FromUtf8(line);
				wchar_t quote = 0;
				for (vl::vint i = 0; i < text.Length(); ++i)
				{
					auto c = text[i], next = text.Buffer()[i + 1];
					if (block)
					{
						if (c == '*' && next == '/') { block = false; ++i; }
					}
					else if (quote)
					{
						if (c == '\\') ++i;
						else if (c == quote) quote = 0;
						else if (c >= 0x3400 && c <= 0x9fff)
							throw std::runtime_error(file.path().string() + ": " + line);
					}
					else if (c == '/' && next == '/') break;
					else if (c == '/' && next == '*') { block = true; ++i; }
					else if (c == '"' || c == '\'') quote = c;
				}
			}
		}
	}
}

TEST(Language_preference_and_lock_screen)
{
	for (auto name : { "zh", "zh-Hans", "zh-Hant", "zh_TW.UTF-8", "ZH-cn", "zh_CN:en", "zhx" })
		CHECK_EQ(FromLocale(name) == Language::Chinese, true);
	for (auto name : { "en", "en_US", "it", "ko", "C", "" })
		CHECK_EQ(FromLocale(name) == Language::English, true);

	CHECK_EQ(FromLocale("ar") == Language::Arabic, true);
	CHECK_EQ(FromLocale("ar-EG") == Language::Arabic, true);
	CHECK_EQ(FromLocale("ar_SA.UTF-8") == Language::Arabic, true);
	CHECK_EQ(FromLocale("ja-JP") == Language::Japanese, true);
	CHECK_EQ(FromLocale("ja") == Language::Japanese, true);
	CHECK_EQ(FromLocale("fr-CA") == Language::French, true);
	CHECK_EQ(FromLocale("de-AT") == Language::German, true);
	CHECK_EQ(FromLocale("es-MX") == Language::Spanish, true);
	CHECK_EQ(FromLocale("es_MX.UTF-8") == Language::Spanish, true);
	TempDir dir;
	LoadLanguage(dir);
	CHECK_EQ(Preference() == Language::System, true);
	CHECK_EQ(Current() == SystemLanguage(), true);
	const char* titles[]{ "", "主密码", "Master password", "マスターパスワード", "Mot de passe principal", "Hauptpasswort", "Contraseña principal", "كلمة المرور الرئيسية" };
	for (auto& locale : locales)
	{
		auto language = locale.language;
		CHECK_EQ(SaveLanguage(dir, language), true);
		auto actual = language == Language::System ? SystemLanguage() : language;
		CHECK_EQ(Current() == actual, true);
		auto other = actual == Language::Chinese ? Language::English : Language::Chinese;
		TempDir another;
		CHECK_EQ(SaveLanguage(another, other), true);
		LoadLanguage(dir);
		CHECK_EQ(Preference() == language, true);
		CHECK_EQ(ToUtf8(T(Id::Master)), titles[static_cast<size_t>(actual)]);
	}
	for (auto invalid : { "", "it", "en extra", "zh-CN\njunk", "\xFF", "zh-CN 01234567890123456789" })
	{
		std::ofstream(dir / "language") << invalid;
		LoadLanguage(dir);
		CHECK_EQ(Preference() == Language::System, true);
		CHECK_EQ(Current() == SystemLanguage(), true);
	}
	CHECK_EQ(SaveLanguage(dir / "absent", Language::English), false);
	CHECK_EQ(Preference() == Language::System, true);
}

TEST(Localized_messages)
{
	TempDir dir;
	for (auto& locale : locales)
	{
		auto language = locale.language;
		if (language == Language::System) continue;
		CHECK_EQ(SaveLanguage(dir, language), true);
		bool zh = language == Language::Chinese;
		const char* incomplete[] = { "", "收到不完整的消息。", "Incomplete message.", "受信したメッセージが不完全です。",
			"Message incomplet.", "Unvollständige Nachricht.", "Mensaje incompleto.", "وصلت رسالة غير مكتملة." };
		const char* key[] = { "", "密钥不完整", "Incomplete key", "鍵が不完全です", "Clé incomplète",
			"Schlüssel unvollständig", "Clave incompleta", "المفتاح غير مكتمل" };
		CHECK_EQ(ToUtf8(ErrorText(L"Received an incomplete message.")), incomplete[static_cast<size_t>(language)]);
		CHECK_EQ(ToUtf8(T(Id::IncompleteKey)), key[static_cast<size_t>(language)]);
		for (int i = 0; i < static_cast<int>(Id::Count); ++i)
		{
			auto id = static_cast<Id>(i);
			auto raw = Diagnostic(id);
			if (raw != L"" && ToUtf8(raw).find("{0}") == std::string::npos) CHECK_EQ(ToUtf8(ErrorText(raw)), ToUtf8(T(id)));
			auto value = ToUtf8(T(id, L"1", L"2"));
			CHECK_EQ(value.empty(), false);
			CHECK_EQ(value.find_first_of("{}") == std::string::npos, true);
			if (language == Language::Arabic && id != Id::App && id != Id::Example && id != Id::AddressExample &&
				id != Id::FirstDay && id != Id::MonthDay && id != Id::YearMonth && id != Id::Separator)
				CHECK_EQ(view::TextStyle{}.RightToLeft(T(id)), true);
			if (!zh && language != Language::Japanese)
				for (auto c : std::wstring(T(id).Buffer())) CHECK_EQ(c >= 0x3400 && c <= 0x9fff, false);
		}
		if (!zh && language != Language::English)
		{
			auto index = static_cast<size_t>(language) - static_cast<size_t>(Language::Japanese);
			const char* errors[] = {
				"マスターパスワードが違います。もう一度お試しください。", "Mot de passe principal incorrect. Réessayez.",
				"Falsches Hauptpasswort. Versuchen Sie es erneut.", "Contraseña principal incorrecta. Vuelva a intentarlo.",
				"كلمة المرور الرئيسية غير صحيحة. حاول مجددًا."
			};
			const char* saved[] = { "保存しました。", "Enregistré.", "Gespeichert.", "Guardado.", "تم الحفظ." };
			CHECK_EQ(ToUtf8(ErrorText(L"Wrong password.")), errors[index]);
			CHECK_EQ(ToUtf8(ErrorText(L"Auto lock saved.")), saved[index]);
			continue;
		}
		CHECK_EQ(ToUtf8(ErrorText(L"Wrong password.")), zh ? "主密码不对，再试一次。" : "Wrong master password. Try again.");
		CHECK_EQ(ToUtf8(ErrorText(L"Password changed.")), zh ? "主密码已修改。" : "Master password changed.");
		CHECK_EQ(ToUtf8(ErrorText(L"Auto lock saved.")), zh ? "已保存。" : "Saved.");
		CHECK_EQ(ToUtf8(ErrorText(L"There is no vault in Offline.")), zh ? "在 Offline 中没有找到保险库。" : "No vault found in Offline.");
		CHECK_EQ(ToUtf8(ErrorText(L"prefix Wrong password.")), "prefix Wrong password.");
		CHECK_EQ(ToUtf8(T(Id::PairFailed, ErrorText(L"Disconnected."))), zh ? "配对失败：连接断开。" : "Pairing failed: Disconnected.");
		CHECK_EQ(ToUtf8(T(Id::SyncWarning, L"Offline {1}", L"X")), zh ? "与「Offline {1}」同步：X" : "Sync with Offline {1}: X");
		CHECK_EQ(ToUtf8(T(Id::Compare)), zh ? "两台电脑上的数字一样吗？" : "Do the codes on both computers match?");
		CHECK_EQ(ToUtf8(T(Id::BrowserConfirmed)), zh ? "插件已确认。两边的数字一样吗？" : "Browser confirmed. Do the codes match?");
		CHECK_EQ(ToUtf8(T(Id::SameNetwork)), zh ? "两台要在同一个网络里，并且都已解锁。"
			: "Unlock both computers and connect them to the same network.");
		CHECK_EQ(ToUtf8(T(Id::RemoveDevice)), zh ? "它不再同步，但已有的密码还在那台设备上。"
			: "Sync stops, but passwords already on that device stay there.");
		CHECK_EQ(ToUtf8(T(Id::Requirement)), zh ? "至少要有一个小写字母、一个大写字母和一个数字。主密码忘了就找不回数据。"
			: "Use a lowercase letter, an uppercase letter and a digit. If you forget your master password, you can’t recover your data.");
	}
}

TEST(Arabic_text_direction)
{
	TempDir dir;
	view::TextStyle label, secret{ view::Font::Mono }, code{ view::Font::MonoMedium };
	for (auto language : { Language::Chinese, Language::English, Language::Arabic })
	{
		CHECK_EQ(SaveLanguage(dir, language), true);
		auto check = [&](const wchar_t* line, const char* expected)
		{
			auto display = view::LeftToRight(line);
			CHECK_EQ(ToUtf8(display), expected);
			CHECK_EQ(label.RightToLeft(display), false);
		};
		check(L"example.org", "\u200eexample.\u200eorg");
		check(L"bank.example.دفع.attacker.test", "\u200ebank.\u200eexample.\u200eدفع.\u200eattacker.\u200etest");
		check(L"https://bank.example/دفع/attacker.test", "\u200ehttps:\u200e/\u200e/\u200ebank.\u200eexample/\u200eدفع/\u200eattacker.\u200etest");
		check(L"دفع.attacker.test", "\u200eدفع.\u200eattacker.\u200etest");
		check(L"دفع@example.org", "\u200eدفع@\u200eexample.\u200eorg");
		check(L"attacker.دفع/بنك.example", "\u200eattacker.\u200eدفع/\u200eبنك.\u200eexample");
		check(L"دفع.بنك.attacker.test", "\u200eدفع.\u200eبنك.\u200eattacker.\u200etest");
		check(L"bank.دفع.123.test", "\u200ebank.\u200eدفع.\u200e123.\u200etest");
		check(L"دفع123.test", "\u200eدفع\u200e123.\u200etest");
	}
	CHECK_EQ(label.RightToLeft(T(Id::Settings)), true);
	CHECK_EQ(label.RightToLeft(L"中文 Mail البريد 123"), true);
	CHECK_EQ(label.RightToLeft(T(Id::App)), false);
	CHECK_EQ(label.RightToLeft(L"https://example.org/a?id=17"), false);
	CHECK_EQ(label.RightToLeft(L"192.0.2.10:21847"), false);
	CHECK_EQ(label.RightToLeft(L"1234"), false);
	CHECK_EQ(secret.RightToLeft(L"Ab-12!ع"), false);
	CHECK_EQ(code.RightToLeft(L"031 825"), false);
	CHECK_EQ(code.RightToLeft(L"071825"), false);
	CHECK_EQ(ToUtf8(T(Id::AddressExample)), "192.0.2.10:21847");
	CHECK_EQ(ToUtf8(T(Id::BrowserCompare)), "قارن الرمزين القصيرين. إذا تطابقا، فانقر أولًا على «متطابقان» في الإضافة.");
	CHECK_EQ(ToUtf8(T(Id::Requirement)), "استخدم حرفًا صغيرًا وحرفًا كبيرًا ورقمًا على الأقل. إذا نسيت كلمة المرور الرئيسية، فلن تتمكن من استعادة بياناتك.");
	CHECK_EQ(ToUtf8(T(Id::SameNetwork)), "افتح قفل الحاسوبين وصلهما بالشبكة نفسها.");
	CHECK_EQ(ToUtf8(T(Id::RemoveDevice)), "ستتوقف المزامنة وتبقى كلمات المرور الموجودة على ذلك الجهاز.");
	CHECK_EQ(SaveLanguage(dir, Language::German), true);
	CHECK_EQ(ToUtf8(T(Id::Match)), "Identisch");
	CHECK_EQ(label.RightToLeft(T(Id::Settings)), false);
}

TEST(Time_and_counts)
{
	TempDir dir;
	CHECK_EQ(SaveLanguage(dir, Language::English), true);
	auto ago = [](int64_t ms) { return ToUtf8(view::DescribeTime(0, ms)); };
	CHECK_EQ(ago(-60000), "just now");
	CHECK_EQ(ago(59999), "just now");
	CHECK_EQ(ago(60000), "1 minute ago");
	CHECK_EQ(ago(3599999), "59 minutes ago");
	CHECK_EQ(ago(3600000), "1 hour ago");
	CHECK_EQ(ago(86399999), "23 hours ago");
	CHECK_EQ(ago(86400000), "1 day ago");
	CHECK_EQ(ago(604799999), "6 days ago");
	CHECK_EQ(ago(604800000), "last week");
	CHECK_EQ(ago(1209599999), "last week");
	auto noon = [](int year, int month, int day)
	{
		tm t{};
		t.tm_year = year - 1900;
		t.tm_mon = month - 1;
		t.tm_mday = day;
		t.tm_hour = 12;
		t.tm_isdst = -1;
		return static_cast<int64_t>(std::mktime(&t)) * 1000;
	};
	auto date = [&](int y, int m, int d) { return ToUtf8(view::DescribeTime(noon(y, m, d), noon(2026, 1, 15))); };
	CHECK_EQ(date(2026, 1, 1), "Jan 1");
	CHECK_EQ(date(2025, 12, 31), "Dec 2025");
	auto tagged = [](int count) { return ToUtf8(Quantity({ Id::TaggedOne, Id::TaggedMany }, count, L"Work")); };
	CHECK_EQ(tagged(0), "Added “Work” to 0 entries");
	CHECK_EQ(tagged(1), "Added “Work” to 1 entry");
	CHECK_EQ(tagged(2), "Added “Work” to 2 entries");
	CHECK_EQ(SaveLanguage(dir, Language::Chinese), true);
	CHECK_EQ(ago(60000), "1 分钟前");
	CHECK_EQ(date(2026, 1, 1), "1 月 1 日");
	CHECK_EQ(date(2025, 12, 31), "2025 年 12 月");
	CHECK_EQ(tagged(1), "已给 1 条加上「Work」");
	CHECK_EQ(SaveLanguage(dir, Language::Arabic), true);
	CHECK_EQ(ago(59999), "الآن");
	CHECK_EQ(ago(60000), "منذ دقيقة واحدة");
	CHECK_EQ(ago(120000), "منذ دقيقتين");
	CHECK_EQ(ago(180000), "منذ 3 دقائق");
	CHECK_EQ(ago(600000), "منذ 10 دقائق");
	CHECK_EQ(ago(660000), "منذ 11 دقيقة");
	CHECK_EQ(ago(3600000), "منذ ساعة واحدة");
	CHECK_EQ(ago(7200000), "منذ ساعتين");
	CHECK_EQ(ago(86400000), "منذ يوم واحد");
	CHECK_EQ(ago(172800000), "منذ يومين");
	CHECK_EQ(ago(604799999), "منذ 6 أيام");
	CHECK_EQ(ago(604800000), "الأسبوع الماضي");
	CHECK_EQ(date(2026, 1, 1), "1 يناير");
	CHECK_EQ(date(2025, 12, 31), "ديسمبر 2025");
	CHECK_EQ(tagged(0), "لم يُضف الوسم «Work» إلى أي عنصر");
	CHECK_EQ(tagged(1), "أُضيف الوسم «Work» إلى عنصر واحد");
	CHECK_EQ(tagged(2), "أُضيف الوسم «Work» إلى عنصرين");
	CHECK_EQ(tagged(3), "أُضيف الوسم «Work» إلى 3 عناصر");
	CHECK_EQ(tagged(10), "أُضيف الوسم «Work» إلى 10 عناصر");
	CHECK_EQ(tagged(11), "أُضيف الوسم «Work» إلى 11 عنصرًا");
	CHECK_EQ(tagged(99), "أُضيف الوسم «Work» إلى 99 عنصرًا");
	CHECK_EQ(tagged(100), "أُضيف الوسم «Work» إلى 100 عنصر");
	CHECK_EQ(tagged(102), "أُضيف الوسم «Work» إلى 102 عنصر");
	CHECK_EQ(tagged(103), "أُضيف الوسم «Work» إلى 103 عناصر");
	struct Sample
	{
		Language language;
		const char *minute, *minutes, *day, *month, *zero, *two;
	};
	for (auto sample : {
		Sample{ Language::Japanese, "1 分前", "2 分前", "1月1日", "2025年12月", "0 件に「Work」を付けました", "2 件に「Work」を付けました" },
		Sample{ Language::French, "il y a 1 minute", "il y a 2 minutes", "1er janv.", "déc. 2025", "« Work » ajoutée à 0 entrée", "« Work » ajoutée à 2 entrées" },
		Sample{ Language::German, "vor 1 Minute", "vor 2 Minuten", "1. Jan.", "Dez. 2025", "„Work“ zu 0 Einträgen hinzugefügt", "„Work“ zu 2 Einträgen hinzugefügt" },
		Sample{ Language::Spanish, "hace 1 minuto", "hace 2 minutos", "1 ene", "dic 2025", "Se añadió «Work» a 0 entradas", "Se añadió «Work» a 2 entradas" } })
	{
		CHECK_EQ(SaveLanguage(dir, sample.language), true);
		CHECK_EQ(ago(60000), sample.minute);
		CHECK_EQ(ago(120000), sample.minutes);
		CHECK_EQ(date(2026, 1, 1), sample.day);
		CHECK_EQ(date(2025, 12, 31), sample.month);
		CHECK_EQ(tagged(0), sample.zero);
		CHECK_EQ(tagged(2), sample.two);
	}
}

int main(int argc, char** argv)
{
	return RunTest(argc, argv);
}
