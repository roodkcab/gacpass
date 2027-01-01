#include "BrowserRequest.h"
#include "Totp.h"
#include "Utf8.h"
#include "bridge/HostMatch.h"
#include <algorithm>
#include <iostream>

using namespace vl;
using namespace vl::glr;
using namespace vl::glr::json;

namespace
{
	Ptr<JsonObject> ParseObject(const std::string& text)
	{
		auto decoded = FromUtf8(text);
		// 非法 UTF-8 转换后再转回来必然与原文不同
		if (ToUtf8(decoded) != text) throw std::runtime_error("The request is not valid UTF-8.");
		Parser parser;
		// 解析器默认跳过无法识别的字符
		parser.OnError.Add(Func<void(ErrorArgs&)>([](ErrorArgs& args) { args.throwError = true; }));
		try
		{
			if (auto object = JsonParse(decoded, parser).Cast<JsonObject>()) return object;
		}
		catch (const Error&)
		{
		}
		catch (const Exception&)
		{
		}
		throw std::runtime_error("The request is not a valid JSON object.");
	}

	std::string GetString(Ptr<JsonObject> object, const wchar_t* name)
	{
		for (auto field : object->fields)
		{
			if (field->name.value != name) continue;
			if (auto text = field->value.Cast<JsonString>()) return ToUtf8(text->content.value);
		}
		throw std::runtime_error("The request misses the string field " + ToUtf8(name) + ".");
	}

	void Add(Ptr<JsonObject> object, const wchar_t* name, Ptr<JsonNode> value)
	{
		auto field = Ptr(new JsonObjectField);
		field->name.value = name;
		field->value = value;
		object->fields.Add(field);
	}

	void Add(Ptr<JsonObject> object, const wchar_t* name, const std::string& value)
	{
		auto text = Ptr(new JsonString);
		text->content.value = FromUtf8(value);
		Add(object, name, text);
	}

	Ptr<JsonObject> Status(const char* status)
	{
		auto reply = Ptr(new JsonObject);
		Add(reply, L"status", status);
		return reply;
	}

	bool Matches(const Entry& entry, const std::string& host)
	{
		return std::ranges::any_of(entry.references, [&](const Reference& reference) { return HostMatches(reference.content, host); });
	}

	Ptr<JsonObject> List(Vault& vault, const std::string& host)
	{
		auto items = Ptr(new JsonArray);
		for (auto& entry : vault.List())
		{
			if (!Matches(entry, host)) continue;
			auto item = Ptr(new JsonObject);
			Add(item, L"id", entry.id);
			Add(item, L"title", entry.title);
			Add(item, L"username", entry.username);
			items->items.Add(item);
		}
		auto reply = Status("ok");
		Add(reply, L"entries", items);
		return reply;
	}

	Ptr<JsonObject> Get(Vault& vault, const std::string& host, const std::string& id, int64_t unixTime)
	{
		for (auto& entry : vault.List())
		{
			if (entry.id != id || !Matches(entry, host)) continue;
			auto reply = Status("ok");
			Add(reply, L"username", entry.username);
			Add(reply, L"password", entry.password);
			Add(reply, L"code", Totp(entry.googleKey, unixTime));
			return reply;
		}
		return Status("not_found");
	}

	Ptr<JsonObject> Handle(Session& session, const std::string& request, int64_t unixTime, std::string& browser)
	{
		// 同一轮 Poll 处理多条请求时也不能越过空闲期限
		if (!session.IsUnlocked() || session.IsIdle()) return Status("locked");
		auto object = ParseObject(request);
		auto command = GetString(object, L"cmd");
		if (command == "list" || command == "status")
		{
			auto reply = command == "status" ? Status("ok") : List(session.GetVault(), GetString(object, L"host"));
			for (auto field : object->fields)
			{
				if (field->name.value != L"browser") continue;
				if (auto name = field->value.Cast<JsonString>(); name && name->content.value.Length() <= 8)
					browser = ToUtf8(name->content.value);
				break;
			}
			return reply;
		}
		auto host = GetString(object, L"host");
		if (command == "get") return Get(session.GetVault(), host, GetString(object, L"id"), unixTime);
		throw std::runtime_error("The request has an unknown command.");
	}
}

std::string HandleBrowserRequest(Session& session, const std::string& request, int64_t unixTime, std::string& browser)
{
	Ptr<JsonObject> reply;
	try
	{
		reply = Handle(session, request, unixTime, browser);
	}
	catch (const std::exception& error)
	{
		std::cerr << "Browser request failed: " << error.what() << "\n";
		reply = Status("error");
	}
	return ToUtf8(JsonToString(reply));
}
