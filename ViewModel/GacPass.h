#pragma once
#include "GacUI.h"
#include "bridge/BrowserStatus.h"
#include <cstdint>
#include <string>
#include <vector>

// 界面与 ViewModel 之间的接口
namespace gacpass
{
	template<typename T>
	class Interface : public virtual vl::reflection::IDescriptable, public vl::reflection::Description<T>
	{
	};

	using ObservableList = vl::reflection::description::IValueObservableList;

	class IReference : public Interface<IReference>
	{
	public:
		virtual vl::WString GetId() = 0;
		virtual vl::WString GetContent() = 0;
		virtual void SetContent(const vl::WString& value) = 0;
		virtual void Update(vl::Ptr<IReference> reference) = 0;
	};

	struct Tag;

	class ICode : public Interface<ICode>
	{
	public:
		virtual vl::WString GetId() = 0;
		// Draft membership only. An empty tag id requests creation on save.
		virtual void SetTagChanges(const std::vector<Tag>& before, const std::vector<Tag>& after) = 0;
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

	enum class SettingsResult { PasswordFailed, PasswordChanged, AutoLockFailed, AutoLockSaved };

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
		virtual SettingsResult GetResult() = 0;
		// 在后台派生密钥，结束时触发 MessageChanged
		virtual void ChangePassword() = 0;
		virtual void SaveAutoLock() = 0;
	};

	class ISyncDevice : public Interface<ISyncDevice>
	{
	public:
		virtual vl::WString GetName() = 0;
		virtual const std::string& GetDeviceId() const = 0;
		virtual vl::WString GetAddress() = 0;
		virtual vl::WString GetStatus() = 0;
		virtual bool IsConnected() = 0;
		virtual bool HasClockWarning() = 0;
		virtual vl::WString StatusText() = 0;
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
		virtual std::vector<std::string> GetAddresses() = 0;
		// 元素是 ISyncDevice
		virtual vl::Ptr<ObservableList> GetDevices() = 0;
		virtual vl::Ptr<ISyncDevice> GetSelectedDevice() = 0;
		virtual void SetSelectedDevice(vl::Ptr<ISyncDevice> value) = 0;
		virtual void RemoveDevice() = 0;
		virtual vl::WString GetPeerAddress() = 0;
		virtual void SetPeerAddress(const vl::WString& value) = 0;
		virtual void BeginDevicePairing(bool wait) = 0;
		virtual bool PortFailed() = 0;
		virtual void WaitForPairing() = 0;
		virtual void PairWithPeer() = 0;
		virtual void ConfirmPairing() = 0;
		virtual void CancelPairing() = 0;
		virtual bool GetPairing() = 0;
		virtual bool GetCanConfirm() = 0;
		virtual vl::WString GetPairingCode() = 0;
		virtual std::string PairedId() = 0;
		virtual bool HasPaired() = 0;
		virtual vl::WString ActionError() = 0;
		virtual vl::WString IssueText() = 0;
		virtual vl::WString PairingText() = 0;
		virtual vl::WString GetMessage() = 0;

		virtual const BrowserStatus& GetBrowserStatus() = 0;
		virtual void PairBrowser() = 0;
		virtual void ConfirmBrowser() = 0;
		virtual void CancelBrowser() = 0;
		virtual void RemoveBrowser(const std::string& id) = 0;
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
		vl::Event<void()> SearchChanged;
		vl::Event<void()> SelectedCodeChanged;
		vl::Event<void()> ErrorChanged;
		vl::Event<void()> SyncStatusChanged;

		// 符合搜索和标签筛选的条目，元素是 ICode
		virtual vl::Ptr<ObservableList> GetCodes() = 0;
		// 用空白分开的各个词要同时满足，不分大小写：#标签 在标签名里查找，#分组/标签 还要求标签在这个分组里，其余在名称、用户名、网址里查找
		virtual vl::WString GetSearch() = 0;
		virtual void SetSearch(const vl::WString& value) = 0;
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

	struct Tag
	{
		vl::WString id;
		vl::WString name;
		vl::WString label;			// 侧边栏以外显示的名称，和别的标签同名时带上分组
		vl::vint color = 0;			// 图标配色的序号，0 到 7
		vl::WString group;			// 空表示不分组
		vl::vint count = 0;			// 条目数
	};

	struct TagGroup
	{
		vl::WString id;
		vl::WString name;
		vl::vint count = 0;			// 有组内任一标签的条目数
		bool collapsed = false;		// 只记在这台设备上
	};

	// 最多一项有值，都没有表示全部
	struct TagFilter
	{
		std::vector<vl::WString> tags;		// 同时满足
		vl::WString group;					// 有组内任一标签
		bool untagged = false;
	};

	class ITagViewModel : public Interface<ITagViewModel>
	{
	public:
		// 标签、分组、筛选、条目数、撤销，任何一项可能变了
		vl::Event<void()> Changed;
		vl::Event<void()> ErrorChanged;

		// 按侧边栏的顺序。下一次 Changed 后引用的内容会变
		virtual const std::vector<Tag>& GetTags() = 0;
		virtual const std::vector<TagGroup>& GetGroups() = 0;
		virtual vl::vint GetTotalCount() = 0;
		virtual vl::vint GetUntaggedCount() = 0;
		virtual std::vector<Tag> GetCodeTags(vl::Ptr<ICode> code) = 0;

		virtual const TagFilter& GetFilter() = 0;
		virtual void ShowAll() = 0;
		// 以下三个再调用一次就取消，换成别的条件时原来的失效
		virtual void ShowUntagged() = 0;
		// combine 表示保留已选的标签，同时满足
		virtual void ShowTag(const vl::WString& id, bool combine) = 0;
		virtual void ShowGroup(const vl::WString& id) = 0;

		// 输入标签名时的候选，不含条目已有的；code 为空表示批量加标签
		virtual std::vector<Tag> Suggest(const vl::WString& text, vl::Ptr<ICode> code) = 0;
		// 所有分组里都没有这个名称
		virtual Tag DraftTag(const vl::WString& text, const std::vector<Tag>& pending) = 0;
		virtual bool IsNewName(const vl::WString& text) = 0;
		// 这个分组里有没有同名的标签，group 为空表示不分组的那些
		virtual bool HasTag(const vl::WString& name, const vl::WString& group) = 0;
		// 颜色自动选。这个分组里已有同名标签时返回它的 id，没建成时返回空
		virtual vl::WString AddTag(const vl::WString& name, const vl::WString& group) = 0;
		// 改成同一分组里别的标签的名称就是合并过去，可以撤销
		virtual void RenameTag(const vl::WString& id, const vl::WString& name) = 0;
		virtual void SetTagColor(const vl::WString& id, vl::vint color) = 0;
		// before 是同一分组里的标签，排到它前面；为空则排在最后。换到已有同名标签的分组就是合并过去，可以撤销
		virtual void MoveTag(const vl::WString& id, const vl::WString& group, const vl::WString& before) = 0;
		virtual void RemoveTag(const vl::WString& id) = 0;
		// 给一个条目加或去掉标签，立即生效
		virtual void SetTagged(vl::Ptr<ICode> code, const vl::WString& id, bool tagged) = 0;
		// 给一批条目加标签，可以撤销
		virtual void TagCodes(const std::vector<vl::Ptr<ICode>>& codes, const vl::WString& id) = 0;

		virtual vl::WString AddGroup(const vl::WString& name) = 0;
		virtual void RenameGroup(const vl::WString& id, const vl::WString& name) = 0;
		virtual void MoveGroup(const vl::WString& id, bool up) = 0;
		virtual void SetCollapsed(const vl::WString& id, bool collapsed) = 0;
		// 解散，标签还在
		virtual void RemoveGroup(const vl::WString& id) = 0;

		// 可以撤销的操作先不写库，过了撤销时间、锁定、退出、或又改了标签和分组时才写。没有可撤销的操作时为空
		virtual vl::WString GetUndoMessage() = 0;
		virtual void Undo() = 0;
		virtual vl::WString GetError() = 0;
	};

	class IViewModel : public Interface<IViewModel>
	{
	public:
		virtual vl::Ptr<IRegisterViewModel> GetRegisterViewModel() = 0;
		virtual vl::Ptr<ILoginViewModel> GetLoginViewModel() = 0;
		virtual vl::Ptr<ICodeBookViewModel> GetCodeBookViewModel() = 0;
		virtual vl::Ptr<ITagViewModel> GetTagViewModel() = 0;
	};
}
