#include "Platform.h"
#include "vault/Crypto.h"
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <cstdlib>
#include <memory>
#include <system_error>

namespace fs = std::filesystem;

namespace
{
	[[noreturn]] void Fail(const char* operation, DWORD error = GetLastError())
	{
		throw std::system_error(error, std::system_category(), operation);
	}

	// Use the token user, even when an elevated process creates files owned by Administrators.
	auto PrivateDescriptor()
	{
		alignas(TOKEN_USER) BYTE buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
		DWORD size;
		if (!GetTokenInformation(GetCurrentProcessToken(), TokenUser, buffer, sizeof(buffer), &size)) Fail("GetTokenInformation");
		LPWSTR sid;
		if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer)->User.Sid, &sid)) Fail("ConvertSidToStringSid");
		std::unique_ptr<wchar_t, decltype(&LocalFree)> user(sid, LocalFree);
		std::wstring sddl = L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;";
		sddl += user.get();
		sddl += L")";
		PSECURITY_DESCRIPTOR descriptor;
		if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &descriptor, nullptr)) Fail("Create private ACL");
		return std::unique_ptr<void, decltype(&LocalFree)>(descriptor, LocalFree);
	}
}

fs::path DataDir()
{
	if (auto custom = _wgetenv(L"GACPASS_HOME"); custom && *custom) return custom;
	if (auto local = _wgetenv(L"LOCALAPPDATA"); local && *local) return fs::path(local) / L"GacPass";
	throw std::runtime_error("Cannot determine the local application data directory.");
}

fs::path PrepareDataDir()
{
	auto dir = DataDir();
	if (dir.has_parent_path()) fs::create_directories(dir.parent_path());
	auto descriptor = PrivateDescriptor();
	SECURITY_ATTRIBUTES attributes{ sizeof(attributes), descriptor.get(), FALSE };
	if (!CreateDirectoryW(dir.c_str(), &attributes))
	{
		if (GetLastError() != ERROR_ALREADY_EXISTS) Fail("CreateDirectory");
		if (!fs::is_directory(dir)) throw std::runtime_error("The vault path is not a directory.");
		PACL acl;
		BOOL present, defaulted;
		if (!GetSecurityDescriptorDacl(descriptor.get(), &present, &acl, &defaulted)) Fail("GetSecurityDescriptorDacl");
		// Browser identities are checked on their open handle. Never silently repair an exposed key.
		auto restrictAccess = [acl](const fs::path& path)
		{
			DWORD error = SetNamedSecurityInfoW(path.wstring().data(), SE_FILE_OBJECT,
				DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, nullptr, nullptr, acl, nullptr);
			if (error != ERROR_SUCCESS) Fail("Restrict vault access", error);
		};
		restrictAccess(dir);
		for (auto& item : fs::directory_iterator(dir))
		{
			if (!item.is_regular_file() || item.is_symlink()) continue;
			auto name = item.path().filename().wstring();
			if (name.size() == 40 && name.starts_with(L"browser-")
				&& name.find_first_not_of(L"0123456789abcdef", 8) == name.npos) continue;
			restrictAccess(item.path());
		}
	}
	return dir;
}

InstanceLock::InstanceLock(const fs::path& dataDir)
{
	handle = CreateFileW((dataDir / L"lock").c_str(), GENERIC_READ | GENERIC_WRITE, 0,
		nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	acquired = handle != INVALID_HANDLE_VALUE;
	if (!acquired && GetLastError() != ERROR_SHARING_VIOLATION) Fail("Cannot open lock");
}

InstanceLock::~InstanceLock()
{
	if (acquired) CloseHandle(handle);
}

int64_t MonotonicSeconds()
{
	// Includes sleep and hibernation: https://learn.microsoft.com/windows/win32/sysinfo/interrupt-time
	return GetTickCount64() / 1000;
}

std::string ReadBrowserIdentity(const fs::path& file)
{
	auto handle = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
		FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
	if (handle == INVALID_HANDLE_VALUE)
	{
		if (GetLastError() == ERROR_FILE_NOT_FOUND) return {};
		Fail("Open browser identity");
	}
	std::unique_ptr<void, decltype(&CloseHandle)> close(handle, CloseHandle);
	BY_HANDLE_FILE_INFORMATION info{};
	if (!GetFileInformationByHandle(handle, &info)) Fail("Inspect browser identity");
	if ((info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || info.nNumberOfLinks != 1 ||
		info.nFileSizeHigh || info.nFileSizeLow <= 64 || info.nFileSizeLow > 65536)
		throw std::runtime_error("Invalid browser identity file.");

	PSID owner;
	PACL acl;
	PSECURITY_DESCRIPTOR security;
	auto error = GetSecurityInfo(handle, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
		&owner, nullptr, &acl, nullptr, &security);
	if (error) Fail("Inspect browser permissions", error);
	std::unique_ptr<void, decltype(&LocalFree)> release(security, LocalFree);
	auto expected = PrivateDescriptor();
	PACL allowed;
	BOOL present, defaulted;
	if (!GetSecurityDescriptorDacl(expected.get(), &present, &allowed, &defaulted)) Fail("GetSecurityDescriptorDacl");
	auto valid = [&]
	{
		if (!acl || acl->AceCount != allowed->AceCount) return false;
		bool trustedOwner = false;
		for (DWORD i = 0; i < allowed->AceCount; ++i)
		{
			void* entry;
			if (!GetAce(allowed, i, &entry)) return false;
			auto sid = &static_cast<ACCESS_ALLOWED_ACE*>(entry)->SidStart;
			if (EqualSid(owner, sid)) trustedOwner = true;
			bool found = false;
			for (DWORD j = 0; j < acl->AceCount; ++j)
			{
				if (!GetAce(acl, j, &entry)) return false;
				auto ace = static_cast<ACCESS_ALLOWED_ACE*>(entry);
				if (ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE && !(ace->Header.AceFlags & INHERIT_ONLY_ACE)
					&& ace->Mask == FILE_ALL_ACCESS && EqualSid(sid, &ace->SidStart)) found = true;
			}
			if (!found) return false;
		}
		return trustedOwner;
	};
	if (!valid()) throw std::runtime_error("Invalid browser identity permissions.");
	std::string data(info.nFileSizeLow, '\0');
	DWORD count;
	if (!ReadFile(handle, data.data(), info.nFileSizeLow, &count, nullptr) || count != info.nFileSizeLow)
		throw std::runtime_error("Cannot read browser identity.");
	return data;
}

void WritePrivateFile(const fs::path& file, const std::string& data)
{
	auto descriptor = PrivateDescriptor();
	SECURITY_ATTRIBUTES attributes{ sizeof(attributes), descriptor.get(), FALSE };
	auto temp = file;
	temp += "." + NewUuid();
	auto handle = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, &attributes, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (handle == INVALID_HANDLE_VALUE) Fail("Create private file");
	DWORD count;
	bool written = WriteFile(handle, data.data(), static_cast<DWORD>(data.size()), &count, nullptr)
		&& count == data.size() && FlushFileBuffers(handle);
	if (CloseHandle(handle) && written && MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return;
	auto error = GetLastError();
	fs::remove(temp);
	Fail("Save private file", error);
}
