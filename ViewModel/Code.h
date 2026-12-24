#pragma once
#include "GacPass.h"
#include "vault/Vault.h"

class CodeReference : public vl::Object, public virtual gacpass::IReference
{
private:
	vl::WString id;
	gacpass::HostType type = gacpass::HostType::Website;
	vl::WString content;

public:
	CodeReference() = default;
	CodeReference(const Reference& reference);
	Reference ToReference();

	vl::WString GetId()override;
	gacpass::HostType GetType()override;
	void SetType(gacpass::HostType value)override;
	vl::WString GetContent()override;
	void SetContent(const vl::WString& value)override;
	void Update(vl::Ptr<gacpass::IReference> reference)override;
};

class Code : public vl::Object, public virtual gacpass::ICode
{
private:
	vl::WString id;
	vl::WString title;
	vl::WString username;
	vl::WString password;
	vl::WString googleKey;
	vl::collections::ObservableList<vl::Ptr<gacpass::IReference>> references;
	Entry base;

public:
	Code() = default;
	Code(const Entry& entry);
	Entry ToEntry();
	// 上次载入或 Update 时的内容，用来分辨用户改了哪些部分
	const Entry& GetBase() const { return base; }

	vl::WString GetId()override;
	vl::WString GetTitle()override;
	void SetTitle(const vl::WString& value)override;
	vl::WString GetUsername()override;
	void SetUsername(const vl::WString& value)override;
	vl::WString GetPassword()override;
	void SetPassword(const vl::WString& value)override;
	vl::WString GetHidePassword()override;
	vl::WString GetGoogleKey()override;
	void SetGoogleKey(const vl::WString& value)override;
	vl::WString GetGoogleCode()override;
	vl::Ptr<vl::reflection::description::IValueObservableList> GetReferences()override;

	void Update(vl::Ptr<gacpass::ICode> code)override;
	void AddReference()override;
	void RemoveReference(vl::Ptr<gacpass::IReference> reference)override;
};
