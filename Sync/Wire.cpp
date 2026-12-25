#include "Wire.h"
#include <algorithm>
#include <charconv>
#include <optional>

namespace
{
	constexpr uint32_t ProtocolVersion = 2;
	constexpr size_t MaxFieldNameSize = 40;	// tag: 加 UUID

	bool IsUuid(std::string_view text)
	{
		if (text.size() != 36) return false;
		for (size_t i = 0; i < text.size(); i++)
		{
			bool dash = i == 8 || i == 13 || i == 18 || i == 23;
			if (dash ? text[i] != '-' : !(text[i] >= '0' && text[i] <= '9') && !(text[i] >= 'a' && text[i] <= 'f')) return false;
		}
		return true;
	}

	std::optional<int64_t> ParseInteger(const std::string& text)
	{
		int64_t value = 0;
		auto end = text.data() + text.size();
		auto parsed = std::from_chars(text.data(), end, value);
		if (parsed.ec != std::errc() || parsed.ptr != end) return {};
		return value;
	}

	class Writer
	{
	public:
		void Number(uint64_t value, int bytes)
		{
			for (int i = bytes - 1; i >= 0; i--) result += static_cast<char>(value >> (i * 8));
		}
		void Text(std::string_view value)
		{
			Number(value.size(), 4);
			result += value;
		}
		std::string result;
	};

	// 长度和条数在使用前都检查，任何不合规都抛出 ProtocolError
	class Reader
	{
	public:
		explicit Reader(std::string_view _data) : data(_data) {}

		uint64_t Number(int bytes)
		{
			uint64_t value = 0;
			for (char byte : Take(bytes)) value = value << 8 | static_cast<uint8_t>(byte);
			return value;
		}
		uint32_t Count(uint32_t limit)
		{
			auto count = static_cast<uint32_t>(Number(4));
			if (count > limit) throw ProtocolError("Received too many items.");
			return count;
		}
		std::string Text(size_t limit)
		{
			auto size = Number(4);
			if (size > limit) throw ProtocolError("Received a field that is too long.");
			return std::string(Take(size));
		}
		std::string Uuid()
		{
			auto text = Text(36);
			if (!IsUuid(text)) throw ProtocolError("Received an invalid id.");
			return text;
		}
		int64_t Hlc()
		{
			auto hlc = static_cast<int64_t>(Number(8));
			if (hlc <= 0) throw ProtocolError("Received an invalid time.");
			return hlc;
		}
		void Finish()
		{
			if (!data.empty()) throw ProtocolError("Received unexpected data.");
		}

	private:
		std::string_view Take(size_t size)
		{
			if (size > data.size()) throw ProtocolError("Received an incomplete message.");
			auto result = data.substr(0, size);
			data.remove_prefix(size);
			return result;
		}
		std::string_view data;
	};

	bool IsValidField(const Version& version)
	{
		auto& name = version.name;
		auto& value = version.value;
		if (name.empty()) return value.empty();
		switch (version.kind)
		{
		case RecordKind::Entry:
			if (name.starts_with(TagFieldPrefix)) return IsUuid(std::string_view(name).substr(TagFieldPrefix.size())) && (value.empty() || value == "1");
			return name == "title" || name == "username" || name == "password" || name == "google_key";
		case RecordKind::Reference:
			if (name == "type") return ParseInteger(value).has_value();
			return name == "entry" || name == "content";
		case RecordKind::Tag:
			if (name == "color")
			{
				auto color = ParseInteger(value);
				return color && *color >= 0 && *color < TagColorCount;
			}
			if (name == "group") return value.empty() || IsUuid(value);
			[[fallthrough]];
		case RecordKind::Group:
			if (name == "position") return ParseInteger(value).has_value();
			return name == "name";
		}
		return false;
	}

	void CheckField(const Version& version)
	{
		if (!IsValidField(version)) throw ProtocolError("Received an invalid field.");
	}
}

std::string EncodeHello(const Hello& hello)
{
	Writer writer;
	writer.Number(ProtocolVersion, 4);
	writer.Text(hello.deviceId);
	writer.Number(hello.known.size(), 4);
	for (auto& [deviceId, hlc] : hello.known)
	{
		writer.Text(deviceId);
		writer.Number(hlc, 8);
	}
	return writer.result;
}

Hello DecodeHello(std::string_view body)
{
	Reader reader(body);
	if (reader.Number(4) != ProtocolVersion) throw ProtocolError("The other device runs an incompatible version of GacPass.");
	Hello hello;
	hello.deviceId = reader.Uuid();
	for (auto count = reader.Count(MaxKnownDevices); count > 0; count--)
	{
		auto deviceId = reader.Uuid();
		hello.known[deviceId] = reader.Hlc();
	}
	reader.Finish();
	return hello;
}

std::vector<std::string> EncodeVersions(const std::vector<Version>& versions)
{
	std::vector<std::string> messages;
	std::string items;
	uint32_t count = 0;
	auto flush = [&]
	{
		if (count == 0) return;
		Writer message;
		message.Number(count, 4);
		messages.push_back(message.result + items);
		items.clear();
		count = 0;
	};

	for (size_t i = 0; i < versions.size();)
	{
		Writer group;
		uint32_t groupCount = 0;
		size_t first = i;
		for (; i < versions.size() && versions[i].hlc == versions[first].hlc && versions[i].deviceId == versions[first].deviceId; i++)
		{
			auto& version = versions[i];
			group.Number(static_cast<uint64_t>(version.kind), 1);
			group.Text(version.recordId);
			group.Text(version.name);
			group.Number(version.hlc, 8);
			group.Text(version.deviceId);
			group.Text(version.value);
			groupCount++;
		}
		// 写入时每个值不超过 MaxValueSize，一个时间戳最多 4 个字段，正常数据不会走到这里
		if (4 + group.result.size() > MaxSyncMessageSize || groupCount > MaxVersionsPerMessage) throw ProtocolError("An entry is too large to sync.");
		if (4 + items.size() + group.result.size() > MaxSyncMessageSize || count + groupCount > MaxVersionsPerMessage) flush();
		items += group.result;
		count += groupCount;
	}
	flush();
	return messages;
}

std::vector<Version> DecodeVersions(std::string_view body)
{
	Reader reader(body);
	std::vector<Version> versions;
	for (auto count = reader.Count(MaxVersionsPerMessage); count > 0; count--)
	{
		Version version;
		auto kind = reader.Number(1);
		if (kind < 1 || kind > 4) throw ProtocolError("Received an unknown kind of record.");
		version.kind = static_cast<RecordKind>(kind);
		version.recordId = reader.Uuid();
		version.name = reader.Text(MaxFieldNameSize);
		version.hlc = reader.Hlc();
		version.deviceId = reader.Uuid();
		version.value = reader.Text(MaxValueSize);
		CheckField(version);
		versions.push_back(std::move(version));
	}
	reader.Finish();
	return versions;
}

std::string EncodePairConfirm(const PairConfirm& confirm)
{
	Writer writer;
	writer.Text(confirm.deviceId);
	writer.Text(confirm.name);
	return writer.result;
}

PairConfirm DecodePairConfirm(std::string_view body)
{
	Reader reader(body);
	PairConfirm confirm;
	confirm.deviceId = reader.Uuid();
	confirm.name = reader.Text(MaxDeviceNameSize);
	reader.Finish();
	return confirm;
}
