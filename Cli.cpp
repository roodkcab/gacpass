#include "Cli.h"
#include "Platform.h"
#include "vault/LegacyImport.h"
#include <charconv>
#include <cstring>
#include <iostream>

namespace
{
	constexpr int ExitError = 1;
	constexpr int ExitUsage = 2;
	constexpr int ExitDifferent = 3;

	int Usage()
	{
		std::cerr <<
			"Usage:\n"
			"  GacPass\n"
			"  GacPass --import <old database> [--set-username <old id>=<value>]...\n"
			"  GacPass --verify-import <old database>\n";
		return ExitUsage;
	}

	void PrintFields(const std::vector<FieldRef>& fields)
	{
		for (auto& field : fields)
		{
			std::cout << "  " << (field.kind == RecordKind::Entry ? "entry " : "reference ") << field.legacyId << ": " << field.field << "\n";
		}
	}

	int Import(const char* legacyPath, const std::map<int64_t, std::string>& usernames)
	{
		auto dir = PrepareDataDir();
		InstanceLock lock(dir);
		if (!lock.Acquired())
		{
			std::cerr << "GacPass is running, please close it first.\n";
			return ExitError;
		}
		auto report = ImportLegacy(dir, std::filesystem::u8path(legacyPath), usernames);
		std::cout << "Imported entries: " << report.entries << "\nImported references: " << report.references << "\n";
		if (!report.invalidUtf8.empty())
		{
			std::cout << "Fields that were not valid UTF-8 (imported byte by byte):\n";
			PrintFields(report.invalidUtf8);
		}
		return 0;
	}

	int Verify(const char* legacyPath)
	{
		auto report = VerifyLegacy(PrepareDataDir(), std::filesystem::u8path(legacyPath));
		std::cout
			<< "Entries: old " << report.legacyEntries << ", vault " << report.vaultEntries << "\n"
			<< "References: old " << report.legacyReferences << ", vault " << report.vaultReferences << "\n"
			<< "Differences: " << report.differences.size() << "\n";
		PrintFields(report.differences);
		bool same = report.differences.empty() && report.legacyEntries == report.vaultEntries && report.legacyReferences == report.vaultReferences;
		return same ? 0 : ExitDifferent;
	}
}

int RunCommandLine(int argc, char** argv)
{
	try
	{
		if (argc == 3 && !strcmp(argv[1], "--verify-import")) return Verify(argv[2]);
		if (argc < 3 || strcmp(argv[1], "--import")) return Usage();

		std::map<int64_t, std::string> usernames;
		for (int i = 3; i < argc; i += 2)
		{
			if (strcmp(argv[i], "--set-username") || i + 1 == argc) return Usage();
			std::string assignment = argv[i + 1];
			auto separator = assignment.find('=');
			if (separator == std::string::npos) return Usage();
			int64_t id = 0;
			auto end = assignment.data() + separator;
			auto parsed = std::from_chars(assignment.data(), end, id);
			if (parsed.ec != std::errc() || parsed.ptr != end) return Usage();
			usernames[id] = assignment.substr(separator + 1);
		}
		return Import(argv[2], usernames);
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << "\n";
		return ExitError;
	}
}
