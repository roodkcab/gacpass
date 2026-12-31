#pragma once
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <memory>
#include <set>

inline void CheckPrivateAcl(const std::filesystem::path& path)
{
	PACL acl;
	PSECURITY_DESCRIPTOR descriptor;
	CHECK_EQ(GetNamedSecurityInfoW(path.wstring().data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
		nullptr, nullptr, &acl, nullptr, &descriptor), ERROR_SUCCESS);
	std::unique_ptr<void, decltype(&LocalFree)> release(descriptor, LocalFree);
	CHECK_EQ(acl != nullptr, true);
	CHECK_EQ(acl->AceCount, 3);
	auto sidText = [](PSID sid)
	{
		LPWSTR text;
		CHECK_EQ(ConvertSidToStringSidW(sid, &text), TRUE);
		std::unique_ptr<wchar_t, decltype(&LocalFree)> owner(text, LocalFree);
		return std::wstring(text);
	};
	alignas(TOKEN_USER) BYTE token[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
	DWORD size;
	CHECK_EQ(GetTokenInformation(GetCurrentProcessToken(), TokenUser, token, sizeof(token), &size), TRUE);
	std::set<std::wstring> expected{ L"S-1-5-18", L"S-1-5-32-544", sidText(reinterpret_cast<TOKEN_USER*>(token)->User.Sid) };
	for (DWORD i = 0; i < acl->AceCount; i++)
	{
		void* entry;
		CHECK_EQ(GetAce(acl, i, &entry), TRUE);
		auto ace = static_cast<ACCESS_ALLOWED_ACE*>(entry);
		CHECK_EQ(ace->Header.AceType, ACCESS_ALLOWED_ACE_TYPE);
		CHECK_EQ(ace->Header.AceFlags & INHERIT_ONLY_ACE, 0);
		CHECK_EQ(ace->Mask, FILE_ALL_ACCESS);
		CHECK_EQ(expected.erase(sidText(&ace->SidStart)), 1u);
	}
}
