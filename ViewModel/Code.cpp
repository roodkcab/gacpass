#include "Code.h"
#include "Totp.h"
#include "Utf8.h"
#include <ctime>

using namespace vl;
using namespace vl::collections;
using namespace vl::reflection::description;

/***********************************************************************
CodeReference
***********************************************************************/

CodeReference::CodeReference(const Reference& reference)
	: id(FromUtf8(reference.id))
	, type(static_cast<gacpass::HostType>(reference.type))
	, content(FromUtf8(reference.content))
{
}

Reference CodeReference::ToReference()
{
	return { ToUtf8(id), static_cast<int64_t>(type), ToUtf8(content) };
}

WString CodeReference::GetId()
{
	return id;
}

gacpass::HostType CodeReference::GetType()
{
	return type;
}

void CodeReference::SetType(gacpass::HostType value)
{
	type = value;
}

WString CodeReference::GetContent()
{
	return content;
}

void CodeReference::SetContent(const WString& value)
{
	content = value;
}

void CodeReference::Update(Ptr<gacpass::IReference> reference)
{
	id = reference->GetId();
	type = reference->GetType();
	content = reference->GetContent();
}

/***********************************************************************
Code
***********************************************************************/

Code::Code(const Entry& entry)
	: id(FromUtf8(entry.id))
	, title(FromUtf8(entry.title))
	, username(FromUtf8(entry.username))
	, password(FromUtf8(entry.password))
	, googleKey(FromUtf8(entry.googleKey))
	, base(entry)
{
	for (auto& reference : entry.references) references.Add(Ptr(new CodeReference(reference)));
}

Entry Code::ToEntry()
{
	Entry entry{ ToUtf8(id), ToUtf8(title), ToUtf8(username), ToUtf8(password), ToUtf8(googleKey), {} };
	for (auto reference : references) entry.references.push_back(reference.Cast<CodeReference>()->ToReference());
	return entry;
}

WString Code::GetId()
{
	return id;
}

WString Code::GetTitle()
{
	return title;
}

void Code::SetTitle(const WString& value)
{
	title = value;
}

WString Code::GetUsername()
{
	return username;
}

void Code::SetUsername(const WString& value)
{
	username = value;
}

WString Code::GetPassword()
{
	return password;
}

void Code::SetPassword(const WString& value)
{
	password = value;
}

WString Code::GetHidePassword()
{
	return L"***";
}

WString Code::GetGoogleKey()
{
	return googleKey;
}

void Code::SetGoogleKey(const WString& value)
{
	googleKey = value;
}

WString Code::GetGoogleCode()
{
	return FromUtf8(Totp(ToUtf8(googleKey), time(nullptr)));
}

Ptr<IValueObservableList> Code::GetReferences()
{
	return GetValueCollectionFromCollection<IValueObservableList, IValueObservableList, ValueObservableListWrapper>(&references);
}

void Code::Update(Ptr<gacpass::ICode> code)
{
	id = code->GetId();
	title = code->GetTitle();
	username = code->GetUsername();
	password = code->GetPassword();
	googleKey = code->GetGoogleKey();

	references.Clear();
	for (auto reference : GetLazyList<Ptr<gacpass::IReference>>(code->GetReferences()))
	{
		auto copy = Ptr(new CodeReference);
		copy->Update(reference);
		references.Add(copy);
	}
	base = ToEntry();
}

void Code::AddReference()
{
	references.Add(Ptr(new CodeReference));
}

void Code::RemoveReference(Ptr<gacpass::IReference> reference)
{
	references.Remove(reference.Obj());
}
