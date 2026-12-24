#pragma once
#include "GacUI.h"
#include <cstdint>
#include <string>
#include <vector>

// 界面与 ViewModel 之间的接口
namespace gacpass
{
	enum class HostType : vl::vint
	{
		Website = 0,
		Server = 1,
		Database = 2,
	};

	template<typename T>
	class Interface : public virtual vl::reflection::IDescriptable, public vl::reflection::Description<T>
	{
	};

	using ObservableList = vl::reflection::description::IValueObservableList;

	class IReference : public Interface<IReference>
	{
	public:
		virtual vl::WString GetId() = 0;
		virtual HostType GetType() = 0;
		virtual void SetType(HostType value) = 0;
		virtual vl::WString GetContent() = 0;
		virtual void SetContent(const vl::WString& value) = 0;
		virtual void Update(vl::Ptr<IReference> reference) = 0;
	};

	class ICode : public Interface<ICode>
	{
	public:
		virtual vl::WString GetId() = 0;
		virtual vl::WString GetTitle() = 0;
		virtual void SetTitle(const vl::WString& value) = 0;
		virtual vl::WString GetUsername() = 0;
		virtual void SetUsername(const vl::WString& value) = 0;
		virtual vl::WString GetPassword() = 0;
		virtual void SetPassword(const vl::WString& value) = 0;
		virtual vl::WString GetGoogleKey() = 0;
		virtual void SetGoogleKey(const vl::WString& value) = 0;
		virtual vl::WString GetGoogleCode() = 0;
		// 元素是 IReference
		virtual vl::Ptr<ObservableList> GetReferences() = 0;
		virtual void Update(vl::Ptr<ICode> code) = 0;
		virtual void AddReference() = 0;
		virtual void RemoveReference(vl::Ptr<IReference> reference) = 0;
	};

	class IRegisterViewModel : public Interface<IRegisterViewModel>
	{
	public:
		vl::Event<void()> PasswordErrorChanged;
		vl::Event<void()> ConfirmPasswordErrorChanged;
		vl::Event<void()> MainPasswordSetChanged;
		vl::Event<void()> ErrorChanged;

		virtual vl::WString GetPassword() = 0;
		virtual void SetPassword(const vl::WString& value) = 0;
		virtual vl::WString GetPasswordError() = 0;
		virtual vl::WString GetConfirmPassword() = 0;
		virtual void SetConfirmPassword(const vl::WString& value) = 0;
		virtual vl::WString GetConfirmPasswordError() = 0;
		virtual bool GetMainPasswordSet() = 0;
		virtual vl::WString GetError() = 0;
		// 在后台派生密钥，结束时触发 ErrorChanged
		virtual void Register() = 0;
	};

	class ILoginViewModel : public Interface<ILoginViewModel>
	{
	public:
		vl::Event<void()> LoggedInChanged;
		vl::Event<void()> ErrorChanged;

		virtual vl::WString GetPassword() = 0;
		virtual void SetPassword(const vl::WString& value) = 0;
		virtual bool GetLoggedIn() = 0;
		virtual vl::WString GetError() = 0;
		// 在后台派生密钥，结束时触发 ErrorChanged，成功时先触发 LoggedInChanged
		virtual void Login() = 0;
	};

	class IEditCodeViewModel : public Interface<IEditCodeViewModel>
	{
	public:
		static constexpr vl::vint MinLength = 8, MaxLength = 40, MaxSpecial = 8;

		// 锁定后内容作废，要关掉页面
		vl::Event<void()> Closing;

		virtual vl::Ptr<ICode> GetCode() = 0;
		// 超出范围的长度和符号数按最接近的允许值处理
		virtual vl::WString GeneratePassword(vl::vint length, vl::vint special) = 0;
		// 这样生成的密码相当于多少位随机数
		virtual vl::vint GetStrength(vl::vint length, vl::vint special) = 0;
	};

	class ISettingsViewModel : public Interface<ISettingsViewModel>
	{
	public:
		vl::Event<void()> Closing;
		vl::Event<void()> MessageChanged;

		virtual vl::WString GetCurrentPassword() = 0;
		virtual void SetCurrentPassword(const vl::WString& value) = 0;
		virtual vl::WString GetNewPassword() = 0;
		virtual void SetNewPassword(const vl::WString& value) = 0;
		virtual vl::WString GetConfirmPassword() = 0;
		virtual void SetConfirmPassword(const vl::WString& value) = 0;
		virtual vl::WString GetAutoLockMinutes() = 0;
		virtual void SetAutoLockMinutes(const vl::WString& value) = 0;
		virtual vl::WString GetMessage() = 0;
		// 在后台派生密钥，结束时触发 MessageChanged
		virtual void ChangePassword() = 0;
		virtual void SaveAutoLock() = 0;
	};

	class ISyncDevice : public Interface<ISyncDevice>
	{
	public:
		virtual vl::WString GetName() = 0;
		virtual vl::WString GetAddress() = 0;
		virtual vl::WString GetStatus() = 0;
	};

	class ISyncViewModel : public Interface<ISyncViewModel>
	{
	public:
		vl::Event<void()> Closing;
		vl::Event<void()> Changed;

		virtual bool GetEnabled() = 0;
		virtual void SetEnabled(bool value) = 0;
		virtual vl::WString GetPort() = 0;
		virtual void SetPort(const vl::WString& value) = 0;
		virtual void SavePort() = 0;
		virtual vl::WString GetAddresses() = 0;
		// 元素是 ISyncDevice
		virtual vl::Ptr<ObservableList> GetDevices() = 0;
		virtual vl::Ptr<ISyncDevice> GetSelectedDevice() = 0;
		virtual void SetSelectedDevice(vl::Ptr<ISyncDevice> value) = 0;
		virtual void RemoveDevice() = 0;
		virtual vl::WString GetPeerAddress() = 0;
		virtual void SetPeerAddress(const vl::WString& value) = 0;
		virtual void WaitForPairing() = 0;
		virtual void PairWithPeer() = 0;
		virtual void ConfirmPairing() = 0;
		virtual void CancelPairing() = 0;
		virtual bool GetPairing() = 0;
		virtual bool GetCanConfirm() = 0;
		virtual vl::WString GetPairingCode() = 0;
		virtual vl::WString GetMessage() = 0;
	};

	// 条目的一次修改，只写改了什么，不含任何内容
	struct Change
	{
		int64_t time = 0;		// Unix 毫秒
		std::string text;
		bool local = false;		// 是不是在这台电脑上改的
	};

	class ICodeBookViewModel : public Interface<ICodeBookViewModel>
	{
	public:
		using Filter = vl::Nullable<HostType>;		// 空表示全部

		vl::Event<void()> SearchChanged;
		vl::Event<void()> SelectedCodeChanged;
		vl::Event<void()> ErrorChanged;
		vl::Event<void()> SyncStatusChanged;

		// 符合搜索和分类的条目，元素是 ICode
		virtual vl::Ptr<ObservableList> GetCodes() = 0;
		virtual vl::vint GetCount(Filter type) = 0;
		// 在名称、用户名、网址里查找，不分大小写
		virtual vl::WString GetSearch() = 0;
		virtual void SetSearch(const vl::WString& value) = 0;
		virtual Filter GetFilter() = 0;
		virtual void SetFilter(Filter value) = 0;
		// 选中项不在列表里时自动改选第一项
		virtual vl::Ptr<ICode> GetSelectedCode() = 0;
		virtual void SetSelectedCode(vl::Ptr<ICode> value) = 0;
		// 从新到旧
		virtual std::vector<Change> GetHistory(vl::Ptr<ICode> code) = 0;
		virtual vl::WString GetError() = 0;
		virtual vl::WString GetSyncStatus() = 0;

		virtual vl::Ptr<IEditCodeViewModel> CreateEditCodeViewModel() = 0;
		virtual vl::Ptr<ISettingsViewModel> CreateSettingsViewModel() = 0;
		virtual vl::Ptr<ISyncViewModel> CreateSyncViewModel() = 0;
		virtual void Lock() = 0;

		virtual void AddCode(vl::Ptr<ICode> code) = 0;
		virtual void UpdateCode(vl::Ptr<ICode> code) = 0;
		// 先从列表里隐藏，过了撤销时间、锁定或退出时才写库
		virtual void RemoveCode(vl::Ptr<ICode> code) = 0;
		virtual void UndoRemove() = 0;
		// 复制到剪贴板，过一会儿自动清空
		virtual bool Copy(const vl::WString& text) = 0;
	};

	class IViewModel : public Interface<IViewModel>
	{
	public:
		virtual vl::Ptr<IRegisterViewModel> GetRegisterViewModel() = 0;
		virtual vl::Ptr<ILoginViewModel> GetLoginViewModel() = 0;
		virtual vl::Ptr<ICodeBookViewModel> GetCodeBookViewModel() = 0;
	};
}
