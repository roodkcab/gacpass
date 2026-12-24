#pragma once
#include "Vault.h"
#include <set>

// 不一致之处只用旧 id 和字段名表示，不含内容
struct FieldRef
{
	RecordKind kind;
	int64_t legacyId;
	std::string field;
};

struct ImportReport
{
	size_t entries = 0;
	size_t references = 0;
	// 不是合法 UTF-8、按单字节字符导入的字段
	std::vector<FieldRef> invalidUtf8;
};

struct VerifyReport
{
	size_t legacyEntries = 0;
	size_t legacyReferences = 0;
	size_t vaultEntries = 0;
	size_t vaultReferences = 0;
	std::vector<FieldRef> differences;
};

// 只读打开旧库，用旧库的主密码新建保险库。usernames：旧 id -> 新用户名，原值进历史
ImportReport ImportLegacy(const std::filesystem::path& dir, const std::filesystem::path& legacyPath, const std::map<int64_t, std::string>& usernames);

// 用旧库的主密码解锁保险库，逐字段比对
VerifyReport VerifyLegacy(const std::filesystem::path& dir, const std::filesystem::path& legacyPath);
