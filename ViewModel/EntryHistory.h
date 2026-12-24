#pragma once
#include "GacPass.h"
#include "vault/Vault.h"

// 从全部版本里整理出一个条目的修改历史，从新到旧。versions 按 HLC 从小到大
std::vector<gacpass::Change> EntryHistory(const std::vector<Version>& versions, const std::string& entryId, const std::string& deviceId);
