#include "Platform.h"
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

	fs::path DataDir()
	{
		if (auto custom = _wgetenv(L"GACPASS_HOME"); custom && *custom) return custom;
		if (auto local = _wgetenv(L"LOCALAPPDATA"); local && *local) return fs::path(local) / L"GacPass";
		throw std::runtime_error("Cannot determine the local application data directory.");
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
		// Also replace explicit or protected ACLs on files copied into an existing vault.
		auto restrictAccess = [acl](const fs::path& path)
		{
			DWORD error = SetNamedSecurityInfoW(path.wstring().data(), SE_FILE_OBJECT,
				DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, nullptr, nullptr, acl, nullptr);
			if (error != ERROR_SUCCESS) Fail("Restrict vault access", error);
		};
		restrictAccess(dir);
		for (auto& item : fs::directory_iterator(dir))
			if (item.is_regular_file() && !item.is_symlink()) restrictAccess(item.path());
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
