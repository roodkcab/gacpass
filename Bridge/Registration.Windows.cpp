#include "BrowserWindows.h"
#include "Platform.h"
#include "Utf8.h"
#include <windows.h>
#include <appmodel.h>
#include <shellapi.h>
#include <fstream>
#include <system_error>

namespace fs = std::filesystem;

namespace
{
	constexpr const wchar_t* Hosts[] = {
		L"Software\\Microsoft\\Edge\\NativeMessagingHosts\\com.unifs.gacpass",
		L"Software\\Google\\Chrome\\NativeMessagingHosts\\com.unifs.gacpass",
	};
	constexpr const wchar_t* Files[] = {
		L"manifest.json", L"background.js", L"bridge.js", L"main.js", L"main.html",
		L"icon-16.png", L"icon-32.png", L"icon-48.png", L"icon-128.png",
		L"toolbar-16.png", L"toolbar-24.png", L"toolbar-32.png", L"toolbar-48.png",
#include "BrowserLocales.inc"
	};

	fs::path Manifest() { return DataDir() / L"com.unifs.gacpass.json"; }
	fs::path Folder() { return DataDir() / L"Chrome"; }

	bool Owns(const wchar_t* key)
	{
		std::wstring value(32768, L'\0');
		DWORD bytes = static_cast<DWORD>(value.size() * sizeof(wchar_t));
		auto result = RegGetValueW(HKEY_CURRENT_USER, key, nullptr, RRF_RT_REG_SZ, nullptr, value.data(), &bytes);
		if (result == ERROR_FILE_NOT_FOUND || result == ERROR_PATH_NOT_FOUND) return false;
		if (result) throw std::system_error(result, std::system_category(), "Read browser registration");
		return Manifest() == value.c_str();
	}

	void Update(const fs::path& path, const std::string& data)
	{
		std::ifstream old(path, std::ios::binary);
		if (old && std::string(std::istreambuf_iterator<char>(old), {}) == data) return;
		old.close();
		WritePrivateFile(path, data);
	}

	void Install()
	{
		for (int i = 0; i < std::size(Files); ++i)
		{
			auto resource = FindResourceW(nullptr, MAKEINTRESOURCEW(201 + i), RT_RCDATA);
			auto data = resource ? LockResource(LoadResource(nullptr, resource)) : nullptr;
			if (!data) throw std::runtime_error("Missing extension resource.");
			auto file = Folder() / Files[i];
			fs::create_directories(file.parent_path());
			Update(file, { static_cast<const char*>(data), SizeofResource(nullptr, resource) });
		}
		std::string path;
		for (char c : ToUtf8(browser::HostExecutable().c_str()))
		{
			if (c == '\\') path += '\\';
			path += c;
		}
		std::string origins;
		for (auto origin : browser::ExtensionOrigins)
		{
			if (!origins.empty()) origins += ',';
			origins += '"' + ToUtf8(origin.data()) + '"';
		}
		Update(Manifest(), R"({"name":"com.unifs.gacpass","description":"GacPass","type":"stdio","path":")"
			+ path + R"(","allowed_origins":[)" + origins + R"(]})");
	}
}

fs::path browser::Executable()
{
	std::wstring path(32768, L'\0');
	auto length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
	if (!length || length == path.size()) throw std::runtime_error("Cannot locate GacPass.");
	path.resize(length);
	return path;
}

fs::path browser::HostExecutable()
{
	auto query = reinterpret_cast<decltype(&GetCurrentPackageFamilyName)>(
		GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetCurrentPackageFamilyName"));
	wchar_t family[PACKAGE_FAMILY_NAME_MAX_LENGTH + 1];
	UINT32 length = static_cast<UINT32>(std::size(family));
	auto error = query ? query(&length, family) : APPMODEL_ERROR_NO_PACKAGE;
	if (error == APPMODEL_ERROR_NO_PACKAGE) return Executable();
	if (error) throw std::system_error(error, std::system_category(), "Query package identity");
	return PackagedHost(family, _wgetenv(L"LOCALAPPDATA"));
}

fs::path browser::PackagedHost(const wchar_t* family, const wchar_t* localAppData)
{
	if (localAppData && *localAppData)
	{
		auto aliases = fs::path(localAppData) / L"Microsoft" / L"WindowsApps";
		for (auto& alias : { aliases / family / L"gacpass.exe", aliases / L"gacpass.exe" })
		{
			// Aliases are reparse points that cannot be opened, so do not follow them as fs::exists does.
			if (GetFileAttributesW(alias.c_str()) != INVALID_FILE_ATTRIBUTES) return alias;
		}
	}
	return Executable();
}

bool browser::Registered()
{
	return Owns(Hosts[0]) || Owns(Hosts[1]);
}

void browser::RefreshRegistration()
{
	if (Registered()) Install();
}

void browser::ConnectBrowsers()
{
	Install();
	auto manifest = Manifest().wstring();
	try
	{
		for (auto key : Hosts)
		{
			auto error = RegSetKeyValueW(HKEY_CURRENT_USER, key, nullptr, REG_SZ, manifest.c_str(),
				static_cast<DWORD>((manifest.size() + 1) * sizeof(wchar_t)));
			if (error) throw std::system_error(error, std::system_category(), "Register browser");
		}
	}
	catch (...)
	{
		DisconnectBrowsers();
		throw;
	}
}

void browser::DisconnectBrowsers()
{
	for (auto key : Hosts)
	{
		if (!Owns(key)) continue;
		auto error = RegDeleteKeyW(HKEY_CURRENT_USER, key);
		if (error) throw std::system_error(error, std::system_category(), "Unregister browser");
	}
	fs::remove(Manifest());
	for (auto file : Files)
	{
		auto path = Folder() / file;
		fs::remove(path);
		for (auto dir = path.parent_path(); dir != Folder().parent_path() && fs::exists(dir) && fs::is_empty(dir); dir = dir.parent_path())
			fs::remove(dir);
	}
}

void browser::OpenFolder()
{
	if (reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", Folder().c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
		throw std::runtime_error("Cannot open extension folder.");
}
