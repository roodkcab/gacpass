#include "Vault.h"
#include <algorithm>

namespace
{
	// 对端时钟最多允许比本机快这么多
	constexpr int64_t MaxClockAheadMilliseconds = 24 * 60 * 60 * 1000;
	const char* Prefix(Vault::Scope scope) { return scope == Vault::Scope::Sync ? "sync_" : "browser_"; }
}

std::string Vault::GetDeviceId()
{
	return GetMeta("device_id");
}

VersionVector Vault::GetVersionVector()
{
	VersionVector result;
	auto query = db.Prepare(
		"SELECT device_id, max(hlc) FROM ("
		"SELECT device_id, hlc FROM fields UNION ALL SELECT device_id, hlc FROM history UNION ALL SELECT device_id, hlc FROM tombstones"
		") GROUP BY device_id");
	while (query.Step()) result[query.Text(0)] = query.Int(1);
	return result;
}

std::vector<Version> Vault::VersionsSince(const VersionVector& known)
{
	std::vector<Version> result;
	// 每台设备自己写的版本 HLC 递增，按 HLC 顺序发送，中断后对方的 VersionVector 仍然准确
	auto query = db.Prepare(
		"SELECT r.kind, v.record_id, v.name, v.value, v.hlc, v.device_id FROM ("
		"SELECT record_id, name, value, hlc, device_id FROM fields "
		"UNION ALL SELECT record_id, name, value, hlc, device_id FROM history "
		"UNION ALL SELECT record_id, '', '', hlc, device_id FROM tombstones"
		") v JOIN records r ON r.id = v.record_id ORDER BY v.hlc, v.device_id, v.record_id, v.name");
	while (query.Step())
	{
		auto device = known.find(query.Text(5));
		if (device != known.end() && query.Int(4) <= device->second) continue;
		result.push_back({ static_cast<RecordKind>(query.Int(0)), query.Text(1), query.Text(2), query.Text(3), query.Int(4), query.Text(5) });
	}
	return result;
}

MergeResult Vault::Merge(const std::vector<Version>& versions)
{
	MergeResult result;
	int64_t limit = (NowMilliseconds() + MaxClockAheadMilliseconds) << 16;
	int64_t latest = 0;
	int64_t changesBefore = GetChangeCount();

	Transaction transaction(db);
	auto addRecord = db.Prepare("INSERT INTO records (id, kind) VALUES (?, ?) ON CONFLICT (id) DO NOTHING");
	// 比当前值新：当前值进历史，再写入新值
	auto archive = db.Prepare(
		"INSERT INTO history (record_id, name, value, hlc, device_id) "
		"SELECT record_id, name, value, hlc, device_id FROM fields WHERE record_id = ?1 AND name = ?2 AND (hlc, device_id) < (?4, ?5) "
		"ON CONFLICT DO NOTHING");
	auto write = db.Prepare(
		"INSERT INTO fields (record_id, name, value, hlc, device_id) VALUES (?1, ?2, ?3, ?4, ?5) "
		"ON CONFLICT (record_id, name) DO UPDATE SET value = excluded.value, hlc = excluded.hlc, device_id = excluded.device_id "
		"WHERE (hlc, device_id) < (excluded.hlc, excluded.device_id)");
	// 比当前值旧：直接进历史
	auto addHistory = db.Prepare(
		"INSERT INTO history (record_id, name, value, hlc, device_id) "
		"SELECT ?1, ?2, ?3, ?4, ?5 FROM fields WHERE record_id = ?1 AND name = ?2 AND (hlc, device_id) > (?4, ?5) "
		"ON CONFLICT DO NOTHING");
	auto addTombstone = db.Prepare(
		"INSERT INTO tombstones (record_id, hlc, device_id) VALUES (?, ?, ?) "
		"ON CONFLICT (record_id) DO UPDATE SET hlc = excluded.hlc, device_id = excluded.device_id "
		"WHERE (hlc, device_id) < (excluded.hlc, excluded.device_id)");

	for (auto& version : versions)
	{
		if (version.hlc > limit)
		{
			result.rejected++;
			continue;
		}
		latest = std::max(latest, version.hlc);

		addRecord.Bind(1, version.recordId).Bind(2, static_cast<int64_t>(version.kind)).Run();
		auto kind = db.Prepare("SELECT kind FROM records WHERE id = ?");
		if (!kind.Bind(1, version.recordId).Step() || kind.Int(0) != static_cast<int64_t>(version.kind))
		{
			throw VaultError(VaultError::Code::InvalidInput, "A received record conflicts with a local one.");
		}

		if (version.name.empty())
		{
			addTombstone.Bind(1, version.recordId).Bind(2, version.hlc).Bind(3, version.deviceId).Run();
			continue;
		}
		archive.Bind(1, version.recordId).Bind(2, version.name).Bind(4, version.hlc).Bind(5, version.deviceId).Run();
		for (auto statement : { &write, &addHistory })
		{
			statement->Bind(1, version.recordId).Bind(2, version.name).Bind(3, version.value).Bind(4, version.hlc).Bind(5, version.deviceId).Run();
		}
	}
	result.changed = GetChangeCount() != changesBefore;
	// 之后本机的改动要排在已收到的版本后面
	if (latest > std::stoll(GetMeta("hlc"))) SetMeta("hlc", std::to_string(latest));
	transaction.Commit();
	return result;
}

int64_t Vault::GetChangeCount()
{
	return db.ChangeCount();
}

Vault::Settings Vault::GetLocalSettings(Scope scope)
{
	std::string prefix = Prefix(scope);
	Settings result;
	auto query = db.Prepare("SELECT name, value FROM meta WHERE substr(name, 1, length(?1)) = ?1");
	query.Bind(1, prefix);
	while (query.Step()) result[query.Text(0).substr(prefix.size())] = query.Text(1);
	return result;
}

void Vault::SetLocalSettings(Scope scope, const Settings& settings)
{
	Transaction transaction(db);
	for (auto& [name, value] : settings)
	{
		if (value.empty()) db.Prepare("DELETE FROM meta WHERE name = ?").Bind(1, Prefix(scope) + name).Run();
		else SetMeta(Prefix(scope) + name, value);
	}
	transaction.Commit();
}
