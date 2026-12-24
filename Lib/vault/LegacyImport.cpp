#include "LegacyImport.h"

namespace
{
	struct LegacyReference
	{
		int64_t id;
		int64_t codeId;
		int64_t type;
		std::string content;
	};

	struct LegacyCode
	{
		int64_t id;
		std::string title;
		std::string username;
		std::string password;
		std::string googleKey;
	};

	// 字段保持旧库里的原始字节
	struct LegacyData
	{
		std::string key;
		std::vector<LegacyCode> codes;
		std::vector<LegacyReference> references;
	};

	LegacyData ReadLegacy(const std::filesystem::path& path)
	{
		try
		{
			Database db(path, Database::Mode::ReadOnly);
			LegacyData data;
			// 用同一个读事务，保证几张表是同一时刻的内容
			Transaction snapshot(db);
			{
				auto keys = db.Prepare("SELECT DISTINCT key FROM account");
				if (!keys.Step()) throw VaultError(VaultError::Code::InvalidInput, "The old database has no master password.");
				data.key = keys.Text(0);
				if (keys.Step()) throw VaultError(VaultError::Code::InvalidInput, "The old database has more than one master password.");
			}
			auto codes = db.Prepare("SELECT id, title, username, password, google_key FROM codes ORDER BY id");
			while (codes.Step())
			{
				data.codes.push_back({ codes.Int(0), codes.Text(1), codes.Text(2), codes.Text(3), codes.Text(4) });
			}
			auto references = db.Prepare("SELECT id, code_id, type, content FROM \"references\" ORDER BY id");
			while (references.Step())
			{
				data.references.push_back({ references.Int(0), references.Int(1), references.Int(2), references.Text(3) });
			}
			return data;
		}
		catch (const SqliteError& error)
		{
			throw VaultError(VaultError::Code::InvalidInput, "Cannot read the old database (" + std::string(error.what()) + ").");
		}
	}

	bool IsValidUtf8(const std::string& bytes)
	{
		for (size_t i = 0; i < bytes.size();)
		{
			auto at = [&](size_t offset) { return i + offset < bytes.size() ? static_cast<uint8_t>(bytes[i + offset]) : 0; };
			uint8_t lead = at(0);
			size_t length = lead < 0x80 ? 1 : lead >= 0xC2 && lead < 0xE0 ? 2 : lead >= 0xE0 && lead < 0xF0 ? 3 : lead >= 0xF0 && lead < 0xF5 ? 4 : 0;
			if (length == 0) return false;
			for (size_t j = 1; j < length; j++)
			{
				if ((at(j) & 0xC0) != 0x80) return false;
			}
			// 过长编码、代理区、超出 U+10FFFF
			if (lead == 0xE0 && at(1) < 0xA0) return false;
			if (lead == 0xED && at(1) > 0x9F) return false;
			if (lead == 0xF0 && at(1) < 0x90) return false;
			if (lead == 0xF4 && at(1) > 0x8F) return false;
			i += length;
		}
		return true;
	}

	// 旧程序把每个字符截成低 8 位存储，所以非法 UTF-8 的字节就是 U+0000..U+00FF 的字符，逐字节转换不丢信息
	std::string Decode(const std::string& bytes)
	{
		if (IsValidUtf8(bytes)) return bytes;
		std::string text;
		for (uint8_t byte : bytes)
		{
			if (byte < 0x80)
			{
				text += static_cast<char>(byte);
			}
			else
			{
				text += static_cast<char>(0xC0 | byte >> 6);
				text += static_cast<char>(0x80 | (byte & 0x3F));
			}
		}
		return text;
	}
}

ImportReport ImportLegacy(const std::filesystem::path& dir, const std::filesystem::path& legacyPath, const std::map<int64_t, std::string>& usernames)
{
	auto legacy = ReadLegacy(legacyPath);
	std::set<int64_t> ids;
	for (auto& code : legacy.codes) ids.insert(code.id);
	for (auto& [id, username] : usernames)
	{
		if (!ids.contains(id)) throw VaultError(VaultError::Code::InvalidInput, "--set-username: the old database has no id " + std::to_string(id) + ".");
	}

	ImportReport report;
	auto decode = [&](RecordKind kind, int64_t id, const char* field, const std::string& bytes)
	{
		if (!IsValidUtf8(bytes)) report.invalidUtf8.push_back({ kind, id, field });
		return Decode(bytes);
	};

	Vault::Create(dir, Decode(legacy.key), [&](Vault& vault)
	{
		std::map<int64_t, std::string> entryIds;
		for (auto& code : legacy.codes)
		{
			Entry entry;
			entry.title = decode(RecordKind::Entry, code.id, "title", code.title);
			entry.username = decode(RecordKind::Entry, code.id, "username", code.username);
			entry.password = decode(RecordKind::Entry, code.id, "password", code.password);
			entry.googleKey = decode(RecordKind::Entry, code.id, "google_key", code.googleKey);
			vault.Save(entry);
			vault.AddLegacyId(RecordKind::Entry, code.id, entry.id);
			entryIds[code.id] = entry.id;

			// 先按原值保存再改，原值就会进历史
			if (auto username = usernames.find(code.id); username != usernames.end())
			{
				entry.username = username->second;
				vault.Save(entry);
			}
			report.entries++;
		}
		for (auto& legacyReference : legacy.references)
		{
			Reference reference;
			reference.type = legacyReference.type;
			reference.content = decode(RecordKind::Reference, legacyReference.id, "content", legacyReference.content);
			auto owner = entryIds.find(legacyReference.codeId);
			vault.SaveReference(owner == entryIds.end() ? "" : owner->second, reference);
			vault.AddLegacyId(RecordKind::Reference, legacyReference.id, reference.id);
			report.references++;
		}
	});
	return report;
}

VerifyReport VerifyLegacy(const std::filesystem::path& dir, const std::filesystem::path& legacyPath)
{
	auto legacy = ReadLegacy(legacyPath);
	auto vault = Vault::Unlock(dir, Decode(legacy.key));
	auto legacyIds = vault->GetLegacyMap();
	std::map<std::string, Entry> entries;
	for (auto& entry : vault->List()) entries[entry.id] = std::move(entry);
	std::map<std::string, std::pair<std::string, Reference>> references;
	for (auto& [entryId, reference] : vault->ListReferences()) references[reference.id] = { entryId, reference };

	VerifyReport report{ legacy.codes.size(), legacy.references.size(), entries.size(), references.size(), {} };
	auto compare = [&](RecordKind kind, int64_t id, const char* field, const std::string& actual, const std::string& expected)
	{
		if (actual != expected) report.differences.push_back({ kind, id, field });
	};
	for (auto& code : legacy.codes)
	{
		auto entry = entries.find(legacyIds[{ RecordKind::Entry, code.id }]);
		if (entry == entries.end())
		{
			report.differences.push_back({ RecordKind::Entry, code.id, "(missing)" });
			continue;
		}
		compare(RecordKind::Entry, code.id, "title", entry->second.title, Decode(code.title));
		compare(RecordKind::Entry, code.id, "username", entry->second.username, Decode(code.username));
		compare(RecordKind::Entry, code.id, "password", entry->second.password, Decode(code.password));
		compare(RecordKind::Entry, code.id, "google_key", entry->second.googleKey, Decode(code.googleKey));
	}
	for (auto& legacyReference : legacy.references)
	{
		auto reference = references.find(legacyIds[{ RecordKind::Reference, legacyReference.id }]);
		if (reference == references.end())
		{
			report.differences.push_back({ RecordKind::Reference, legacyReference.id, "(missing)" });
			continue;
		}
		auto& [entryId, content] = reference->second;
		auto owner = legacyIds.find({ RecordKind::Entry, legacyReference.codeId });
		compare(RecordKind::Reference, legacyReference.id, "code_id", entryId, owner == legacyIds.end() ? "" : owner->second);
		compare(RecordKind::Reference, legacyReference.id, "type", std::to_string(content.type), std::to_string(legacyReference.type));
		compare(RecordKind::Reference, legacyReference.id, "content", content.content, Decode(legacyReference.content));
	}
	return report;
}
