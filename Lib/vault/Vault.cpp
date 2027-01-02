#include "Vault.h"
#include <algorithm>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <fcntl.h>
#include <regex>
#include <system_error>
#ifdef _WIN32
#include <io.h>
#include <sys/stat.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace
{
	constexpr const char* KeyFileName = "vault.json";
	constexpr const char* DatabaseFileName = "gacpass.db";
	constexpr int64_t DefaultAutoLockMinutes = 10;

	// 上限防止被改大的参数耗尽内存或长时间卡住
	constexpr uint32_t MinMemoryKiB = 256 * 1024, MaxMemoryKiB = 4 * 1024 * 1024;
	constexpr uint32_t MinIterations = 3, MaxIterations = 64;
	constexpr uint32_t MaxLanes = 64;

	std::string PathText(const fs::path& path)
	{
		auto bytes = path.u8string();
		return { bytes.begin(), bytes.end() };
	}

	[[noreturn]] void ThrowErrno(const std::string& what)
	{
		throw std::system_error(errno, std::generic_category(), what);
	}

	/***********************************************************************
	文件写入
	***********************************************************************/

	class File
	{
	public:
		File(const fs::path& path, int flags)
			: name(PathText(path))
#ifdef _WIN32
			, fd(_wopen(path.c_str(), flags | _O_BINARY | _O_NOINHERIT, _S_IREAD | _S_IWRITE))
#else
			, fd(open(path.c_str(), flags | O_CLOEXEC, 0600))
#endif
		{
			if (fd == -1) ThrowErrno("Cannot open " + name);
		}
		~File() { close(fd); }
		File(const File&) = delete;
		File& operator=(const File&) = delete;

		std::string ReadAll(size_t limit)
		{
			std::string content;
			char buffer[4096];
			while (true)
			{
				auto count = read(fd, buffer, sizeof(buffer));
				if (count < 0) ThrowErrno("Cannot read " + name);
				if (count == 0) return content;
				content.append(buffer, count);
				if (content.size() > limit) return content;
			}
		}

		void WriteAll(std::string_view content)
		{
			while (!content.empty())
			{
				auto count = write(fd, content.data(), content.size());
				if (count < 0) ThrowErrno("Cannot write " + name);
				content.remove_prefix(count);
			}
		}

		void Sync()
		{
#ifdef _WIN32
			if (_commit(fd) != 0) ThrowErrno("Cannot sync " + name);
#else
			if (fsync(fd) != 0) ThrowErrno("Cannot sync " + name);
#endif
		}

	private:
		std::string name;
		int fd;
	};

	void Publish(const fs::path& temporary, const fs::path& path)
	{
#ifdef _WIN32
		if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
			throw std::system_error(GetLastError(), std::system_category(), "Cannot publish " + PathText(path));
#else
		fs::rename(temporary, path);
		File(path.parent_path(), O_RDONLY | O_DIRECTORY).Sync();
#endif
	}

	// 中途断电也只会留下完整的旧文件或完整的新文件
	void ReplaceFile(const fs::path& path, const std::string& content)
	{
		auto temporary = path;
		temporary += ".new";
		{
			File file(temporary, O_WRONLY | O_CREAT | O_TRUNC);
			file.WriteAll(content);
			file.Sync();
		}
		Publish(temporary, path);
	}

	/***********************************************************************
	vault.json
	***********************************************************************/

	struct KeyFile
	{
		Argon2Params params;
		Salt salt;
		GcmNonce nonce;
		WrappedKey wrapped;

		// 参数和盐参与认证
		std::string Header() const
		{
			return "{\n"
				"  \"version\": 1,\n"
				"  \"kdf\": \"argon2id\",\n"
				"  \"memory_kib\": " + std::to_string(params.memoryKiB) + ",\n"
				"  \"iterations\": " + std::to_string(params.iterations) + ",\n"
				"  \"parallelism\": " + std::to_string(params.lanes) + ",\n"
				"  \"salt\": \"" + ToHex(salt) + "\",\n";
		}

		std::string Serialize() const
		{
			return Header() +
				"  \"nonce\": \"" + ToHex(nonce) + "\",\n"
				"  \"ciphertext\": \"" + ToHex(wrapped) + "\"\n"
				"}\n";
		}
	};

	template<size_t N>
	void ParseHex(const std::string& text, std::array<uint8_t, N>& output)
	{
		for (size_t i = 0; i < N; i++)
		{
			std::from_chars(&text[i * 2], &text[i * 2] + 2, output[i], 16);
		}
	}

	// 只接受 Serialize 产生的写法，任何多余或改动的字节都视为损坏
	KeyFile ParseKeyFile(const std::string& content)
	{
		static const std::regex pattern(
			"\\{\n"
			"  \"version\": 1,\n"
			"  \"kdf\": \"argon2id\",\n"
			"  \"memory_kib\": ([1-9][0-9]{0,8}),\n"
			"  \"iterations\": ([1-9][0-9]{0,8}),\n"
			"  \"parallelism\": ([1-9][0-9]{0,8}),\n"
			"  \"salt\": \"([0-9a-f]{32})\",\n"
			"  \"nonce\": \"([0-9a-f]{24})\",\n"
			"  \"ciphertext\": \"([0-9a-f]{96})\"\n"
			"\\}\n");
		std::smatch match;
		KeyFile file;
		if (std::regex_match(content, match, pattern))
		{
			file.params.memoryKiB = static_cast<uint32_t>(std::stoul(match[1]));
			file.params.iterations = static_cast<uint32_t>(std::stoul(match[2]));
			file.params.lanes = static_cast<uint32_t>(std::stoul(match[3]));
			ParseHex(match[4], file.salt);
			ParseHex(match[5], file.nonce);
			ParseHex(match[6], file.wrapped);
			if (file.params.memoryKiB >= MinMemoryKiB && file.params.memoryKiB <= MaxMemoryKiB
				&& file.params.iterations >= MinIterations && file.params.iterations <= MaxIterations
				&& file.params.lanes <= MaxLanes)
			{
				return file;
			}
		}
		throw VaultError(VaultError::Code::Corrupted, "vault.json is damaged or has been modified.");
	}

	KeyFile ReadKeyFile(const fs::path& dir)
	{
		if (!Vault::Exists(dir)) throw VaultError(VaultError::Code::NotFound, "There is no vault in " + PathText(dir) + ".");
		return ParseKeyFile(File(dir / KeyFileName, O_RDONLY).ReadAll(4096));
	}

	// 每次包裹都用新的盐和 nonce，因此包裹密钥不会重复
	KeyFile Wrap(const std::string& password, const Key256& dataKey)
	{
		if (password.empty()) throw VaultError(VaultError::Code::InvalidInput, "Password should not be empty.");
		KeyFile file;
		RandomBytes(file.salt.data(), file.salt.size());
		RandomBytes(file.nonce.data(), file.nonce.size());
		Key256 wrappingKey;
		DeriveKey(password, file.salt, file.params, wrappingKey);
		file.wrapped = WrapKey(wrappingKey, file.nonce, file.Header(), dataKey);
		return file;
	}

	void Unwrap(const KeyFile& file, const std::string& password, Key256& dataKey)
	{
		Key256 wrappingKey;
		DeriveKey(password, file.salt, file.params, wrappingKey);
		if (!UnwrapKey(wrappingKey, file.nonce, file.Header(), file.wrapped, dataKey))
		{
			throw VaultError(VaultError::Code::WrongPassword, "Wrong password.");
		}
	}

	/***********************************************************************
	编辑
	***********************************************************************/

	// 把用户的改动（base -> edited）套用到当前内容上
	Entry ApplyEdit(Entry current, const Entry& base, const Entry& edited)
	{
		auto find = [](auto& references, const std::string& id)
		{
			return std::find_if(references.begin(), references.end(), [&](const Reference& reference) { return reference.id == id; });
		};

		for (auto field : { &Entry::title, &Entry::username, &Entry::password, &Entry::googleKey })
		{
			if (edited.*field != base.*field) current.*field = edited.*field;
		}
		std::erase_if(current.references, [&](const Reference& reference)
		{
			return find(base.references, reference.id) != base.references.end() && find(edited.references, reference.id) == edited.references.end();
		});
		for (auto& reference : edited.references)
		{
			auto before = find(base.references, reference.id);
			if (before != base.references.end() && before->type == reference.type && before->content == reference.content) continue;
			auto now = find(current.references, reference.id);
			if (before == base.references.end() || now == current.references.end())
			{
				// 新增的，或者改动期间已在另一台设备上删除：作为新的关联网址保存
				current.references.push_back({ "", reference.type, reference.content });
				continue;
			}
			if (before->type != reference.type) now->type = reference.type;
			if (before->content != reference.content) now->content = reference.content;
		}
		return current;
	}
}

/***********************************************************************
Vault：创建与解锁
***********************************************************************/

Vault::Vault(const fs::path& databasePath, Database::Mode mode, const Key256& key)
	: db(databasePath, mode, &key)
{
}

bool Vault::Exists(const fs::path& dir)
{
	return fs::exists(dir / KeyFileName);
}

std::unique_ptr<Vault> Vault::Create(const fs::path& dir, const std::string& password, const std::function<void(Vault&)>& fill)
{
	auto databasePath = dir / DatabaseFileName;
	if (Exists(dir)) throw VaultError(VaultError::Code::AlreadyExists, "A vault already exists in " + PathText(dir) + ".");
	// vault.json 可能只是被误删或误移走，数据库还有机会找回，不能覆盖
	if (fs::exists(databasePath)) throw VaultError(VaultError::Code::AlreadyExists, PathText(databasePath) + " exists but vault.json is missing.");

	Key256 dataKey;
	RandomBytes(dataKey.data(), dataKey.size());
	auto keyFile = Wrap(password, dataKey);

	// 先写临时文件，内容齐全后才改名；残留的临时文件没有对应的密钥，可以直接删
	auto temporary = databasePath;
	temporary += ".new";
	fs::remove(temporary);
	auto journal = temporary;
	journal += "-journal";
	fs::remove(journal);
	try
	{
		Vault vault(temporary, Database::Mode::Create, dataKey);
		Transaction transaction(vault.db);
		vault.CreateSchema();
		if (fill) fill(vault);
		vault.MigrateHostTypes();
		transaction.Commit();
	}
	catch (...)
	{
		fs::remove(temporary);
		throw;
	}
	Publish(temporary, databasePath);
	ReplaceFile(dir / KeyFileName, keyFile.Serialize());
	return std::unique_ptr<Vault>(new Vault(databasePath, Database::Mode::ReadWrite, dataKey));
}

std::unique_ptr<Vault> Vault::Unlock(const fs::path& dir, const std::string& password)
{
	auto keyFile = ReadKeyFile(dir);
	Key256 dataKey;
	Unwrap(keyFile, password, dataKey);
	std::unique_ptr<Vault> vault;
	try
	{
		vault.reset(new Vault(dir / DatabaseFileName, Database::Mode::ReadWrite, dataKey));
		vault->VerifyAllPages();
	}
	catch (const SqliteError& error)
	{
		throw VaultError(VaultError::Code::Corrupted, "gacpass.db is missing, damaged or has been modified (" + std::string(error.what()) + ").");
	}
	vault->MigrateHostTypes();
	return vault;
}

void Vault::ChangePassword(const fs::path& dir, const std::string& oldPassword, const std::string& newPassword)
{
	Key256 dataKey;
	Unwrap(ReadKeyFile(dir), oldPassword, dataKey);
	ReplaceFile(dir / KeyFileName, Wrap(newPassword, dataKey).Serialize());
}

// 读出包括空闲页在内的每一页，由 SQLCipher 校验各页的 HMAC
void Vault::VerifyAllPages()
{
	auto pages = db.Prepare("SELECT sum(length(data)) = (SELECT page_count * page_size FROM pragma_page_count, pragma_page_size) FROM sqlite_dbpage");
	if (!pages.Step() || pages.Int(0) != 1) throw SqliteError("incomplete database");
	if (GetMeta("schema") != "1") throw SqliteError("unsupported schema");
}

/***********************************************************************
Vault：数据
***********************************************************************/

void Vault::CreateSchema()
{
	db.Execute(R"(
		CREATE TABLE meta (
			name TEXT PRIMARY KEY,
			value TEXT NOT NULL
		) WITHOUT ROWID;

		-- 条目、关联网址、标签、分组共用，id 是 UUID
		CREATE TABLE records (
			id TEXT PRIMARY KEY,
			kind INTEGER NOT NULL
		) WITHOUT ROWID;

		-- hlc：高位是毫秒时间，低 16 位是计数器
		CREATE TABLE fields (
			record_id TEXT NOT NULL REFERENCES records(id),
			name TEXT NOT NULL,
			value TEXT NOT NULL,
			hlc INTEGER NOT NULL,
			device_id TEXT NOT NULL,
			PRIMARY KEY (record_id, name)
		) WITHOUT ROWID;

		CREATE TABLE history (
			record_id TEXT NOT NULL REFERENCES records(id),
			name TEXT NOT NULL,
			value TEXT NOT NULL,
			hlc INTEGER NOT NULL,
			device_id TEXT NOT NULL,
			PRIMARY KEY (record_id, name, hlc, device_id)
		) WITHOUT ROWID;

		CREATE TABLE tombstones (
			record_id TEXT PRIMARY KEY REFERENCES records(id),
			hlc INTEGER NOT NULL,
			device_id TEXT NOT NULL
		) WITHOUT ROWID;

		CREATE TABLE legacy_ids (
			kind INTEGER NOT NULL,
			legacy_id INTEGER NOT NULL,
			record_id TEXT NOT NULL REFERENCES records(id),
			PRIMARY KEY (kind, legacy_id)
		) WITHOUT ROWID;

		CREATE VIEW live_entries AS
			SELECT r.id AS id, title.value AS title, username.value AS username, password.value AS password, google_key.value AS google_key
			FROM records r
			JOIN fields title ON title.record_id = r.id AND title.name = 'title'
			JOIN fields username ON username.record_id = r.id AND username.name = 'username'
			JOIN fields password ON password.record_id = r.id AND password.name = 'password'
			JOIN fields google_key ON google_key.record_id = r.id AND google_key.name = 'google_key'
			WHERE r.kind = 1 AND r.id NOT IN (SELECT record_id FROM tombstones);

		CREATE VIEW live_references AS
			SELECT r.id AS id, entry.value AS entry_id, type.value AS type, content.value AS content, entry.hlc AS created
			FROM records r
			JOIN fields entry ON entry.record_id = r.id AND entry.name = 'entry'
			JOIN fields type ON type.record_id = r.id AND type.name = 'type'
			JOIN fields content ON content.record_id = r.id AND content.name = 'content'
			WHERE r.kind = 2 AND r.id NOT IN (SELECT record_id FROM tombstones);
	)");
	SetMeta("schema", "1");
	SetMeta("device_id", NewUuid());
	SetMeta("hlc", "0");
	SetMeta("auto_lock_minutes", std::to_string(DefaultAutoLockMinutes));
}

std::string Vault::GetMeta(const std::string& name)
{
	auto query = db.Prepare("SELECT value FROM meta WHERE name = ?");
	if (!query.Bind(1, name).Step()) throw SqliteError("missing meta " + name);
	return query.Text(0);
}

void Vault::SetMeta(const std::string& name, const std::string& value)
{
	db.Prepare("INSERT INTO meta (name, value) VALUES (?, ?) ON CONFLICT (name) DO UPDATE SET value = excluded.value")
		.Bind(1, name).Bind(2, value).Run();
}

int64_t Vault::NowMilliseconds()
{
	using namespace std::chrono;
	return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

// 系统时间倒退时仍保证比之前发出和收到的都大
Vault::Stamp Vault::NextStamp()
{
	int64_t hlc = std::max(NowMilliseconds() << 16, static_cast<int64_t>(std::stoll(GetMeta("hlc"))) + 1);
	SetMeta("hlc", std::to_string(hlc));
	return { hlc, GetMeta("device_id") };
}

void Vault::SaveFields(std::string& recordId, RecordKind kind, const std::vector<std::pair<const char*, std::string>>& fields, const std::string& newId)
{
	for (auto& [name, value] : fields)
	{
		if (value.size() > MaxValueSize) throw VaultError(VaultError::Code::InvalidInput, "The " + std::string(name) + " is too long.");
	}
	auto stamp = NextStamp();
	if (recordId.empty())
	{
		recordId = newId.empty() ? NewUuid() : newId;
		db.Prepare("INSERT INTO records (id, kind) VALUES (?, ?)").Bind(1, recordId).Bind(2, static_cast<int64_t>(kind)).Run();
	}
	auto archive = db.Prepare(
		"INSERT INTO history (record_id, name, value, hlc, device_id) "
		"SELECT record_id, name, value, hlc, device_id FROM fields WHERE record_id = ? AND name = ? AND value <> ?");
	auto write = db.Prepare(
		"INSERT INTO fields (record_id, name, value, hlc, device_id) VALUES (?, ?, ?, ?, ?) "
		"ON CONFLICT (record_id, name) DO UPDATE SET value = excluded.value, hlc = excluded.hlc, device_id = excluded.device_id "
		"WHERE value <> excluded.value");
	for (auto& [name, value] : fields)
	{
		archive.Bind(1, recordId).Bind(2, name).Bind(3, value).Run();
		write.Bind(1, recordId).Bind(2, name).Bind(3, value).Bind(4, stamp.hlc).Bind(5, stamp.deviceId).Run();
	}
}

void Vault::AddTombstone(const std::string& recordId)
{
	auto stamp = NextStamp();
	db.Prepare("INSERT INTO tombstones (record_id, hlc, device_id) VALUES (?, ?, ?)")
		.Bind(1, recordId).Bind(2, stamp.hlc).Bind(3, stamp.deviceId).Run();
}

std::vector<std::string> Vault::ReferenceIds(const std::string& entryId)
{
	std::vector<std::string> ids;
	auto query = db.Prepare("SELECT id FROM live_references WHERE entry_id = ?");
	query.Bind(1, entryId);
	while (query.Step()) ids.push_back(query.Text(0));
	return ids;
}

std::vector<Entry> Vault::List(const std::string& website)
{
	std::vector<Entry> entries;
	std::map<std::string, size_t> indices;
	auto query = db.Prepare(
		"SELECT id, title, username, password, google_key FROM live_entries "
		"WHERE ?1 = '' OR id IN (SELECT entry_id FROM live_references WHERE content LIKE '%' || ?1 || '%') "
		"ORDER BY title, id");
	query.Bind(1, website);
	while (query.Step())
	{
		indices[query.Text(0)] = entries.size();
		entries.push_back({ query.Text(0), query.Text(1), query.Text(2), query.Text(3), query.Text(4), {} });
	}
	for (auto& [entryId, reference] : ListReferences())
	{
		auto index = indices.find(entryId);
		if (index != indices.end()) entries[index->second].references.push_back(std::move(reference));
	}
	return entries;
}

std::vector<std::pair<std::string, Reference>> Vault::ListReferences()
{
	std::vector<std::pair<std::string, Reference>> result;
	auto query = db.Prepare("SELECT entry_id, id, type, content FROM live_references ORDER BY created, id");
	while (query.Step())
	{
		result.push_back({ query.Text(0), { query.Text(1), query.Int(2), query.Text(3) } });
	}
	return result;
}

void Vault::Save(Entry& entry, const Entry* base, const EntryChanges& changes)
{
	// 出错回滚时调用方的对象也保持原样
	Entry saved = entry;
	Transaction transaction(db);
	if (base)
	{
		auto entries = List();
		auto current = std::find_if(entries.begin(), entries.end(), [&](const Entry& candidate) { return candidate.id == entry.id; });
		if (current == entries.end()) throw VaultError(VaultError::Code::NotFound, "This entry has been deleted on another device.");
		saved = ApplyEdit(std::move(*current), *base, entry);
	}
	auto removed = saved.id.empty() ? std::vector<std::string>{} : ReferenceIds(saved.id);
	SaveFields(saved.id, RecordKind::Entry, {
		{ "title", saved.title },
		{ "username", saved.username },
		{ "password", saved.password },
		{ "google_key", saved.googleKey },
	}, changes.newId);
	for (auto& tag : changes.add)
	{
		auto id = tag.id.empty() ? AddTag(tag.name, tag.color, "") : tag.id;
		SetTagged({ saved.id }, id, true);
	}
	for (auto& id : changes.remove) SetTagged({ saved.id }, id, false);
	for (auto& reference : saved.references)
	{
		std::erase(removed, reference.id);
		SaveReference(saved.id, reference);
	}
	for (auto& id : removed) AddTombstone(id);
	transaction.Commit();
	entry = std::move(saved);
}

void Vault::SaveReference(const std::string& entryId, Reference& reference)
{
	Transaction transaction(db);
	SaveFields(reference.id, RecordKind::Reference, {
		{ "entry", entryId },
		{ "type", std::to_string(reference.type) },
		{ "content", reference.content },
	});
	transaction.Commit();
}

void Vault::Remove(const std::string& entryId)
{
	Transaction transaction(db);
	for (auto& id : ReferenceIds(entryId)) AddTombstone(id);
	AddTombstone(entryId);
	transaction.Commit();
}

int64_t Vault::GetAutoLockMinutes()
{
	return std::stoll(GetMeta("auto_lock_minutes"));
}

void Vault::SetAutoLockMinutes(int64_t minutes)
{
	if (minutes < 1 || minutes > 24 * 60) throw VaultError(VaultError::Code::InvalidInput, "Auto lock should be between 1 and 1440 minutes.");
	SetMeta("auto_lock_minutes", std::to_string(minutes));
}

/***********************************************************************
Vault：旧库导入
***********************************************************************/

void Vault::AddLegacyId(RecordKind kind, int64_t legacyId, const std::string& recordId)
{
	db.Prepare("INSERT INTO legacy_ids (kind, legacy_id, record_id) VALUES (?, ?, ?)")
		.Bind(1, static_cast<int64_t>(kind)).Bind(2, legacyId).Bind(3, recordId).Run();
}

Vault::LegacyMap Vault::GetLegacyMap()
{
	LegacyMap result;
	auto query = db.Prepare("SELECT kind, legacy_id, record_id FROM legacy_ids");
	while (query.Step())
	{
		result[{ static_cast<RecordKind>(query.Int(0)), query.Int(1) }] = query.Text(2);
	}
	return result;
}
