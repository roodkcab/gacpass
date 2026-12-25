#pragma once
#include "ClipboardGuard.h"
#include "Session.h"
#include "TagViewModel.h"
#include <optional>

class CodeBookViewModel : public vl::Object, public virtual gacpass::ICodeBookViewModel
{
private:
	struct Removal
	{
		std::string id;
		int64_t since;
	};

	vl::Ptr<Session> session;
	vl::Ptr<TagViewModel> tags;
	ClipboardGuard clipboard;
	std::vector<Entry> entries;		// 库里的全部条目
	vl::collections::ObservableList<vl::Ptr<gacpass::ICode>> codes;
	vl::Ptr<gacpass::ICode> selectedCode;
	vl::WString search;
	Filter filter;
	std::optional<Removal> removal;	// 等待撤销的删除
	vl::WString error;
	int64_t totpStep = 0;

	// 重新读取条目，再更新列表
	void LoadEntries();
	// words 是小写的搜索词
	bool IsVisible(const Entry& entry, const std::vector<vl::WString>& words);
	// 按搜索、分类和标签更新列表，留下的条目还是原来的对象
	void UpdateCodes();
	void SelectId(const vl::WString& id);
	void ClearSearch();
	void CommitRemoval();
	// 执行并把异常显示在界面上
	void Run(const std::function<void()>& action);

public:
	static constexpr int64_t UndoSeconds = 6;

	CodeBookViewModel(vl::Ptr<Session> _session, vl::Ptr<IClipboard> _clipboard, vl::Ptr<TagViewModel> _tags);
	// 由定时器调用，验证码换新时刷新列表
	void RefreshGoogleCodes(int64_t unixTime);
	// 由定时器调用，到时间就真正删除、清空剪贴板
	void CheckTime();

	vl::Ptr<vl::reflection::description::IValueObservableList> GetCodes()override;
	vl::vint GetCount(Filter type)override;
	vl::Ptr<gacpass::ICode> GetSelectedCode()override;
	void SetSelectedCode(vl::Ptr<gacpass::ICode> value)override;
	vl::WString GetSearch()override;
	void SetSearch(const vl::WString& value)override;
	Filter GetFilter()override;
	void SetFilter(Filter value)override;
	std::vector<gacpass::Change> GetHistory(vl::Ptr<gacpass::ICode> code)override;
	vl::WString GetError()override;
	vl::WString GetSyncStatus()override;
	vl::Ptr<gacpass::IEditCodeViewModel> CreateEditCodeViewModel()override;
	vl::Ptr<gacpass::ISettingsViewModel> CreateSettingsViewModel()override;
	vl::Ptr<gacpass::ISyncViewModel> CreateSyncViewModel()override;
	void Lock()override;
	void AddCode(vl::Ptr<gacpass::ICode> code)override;
	void UpdateCode(vl::Ptr<gacpass::ICode> code)override;
	void RemoveCode(vl::Ptr<gacpass::ICode> code)override;
	void UndoRemove()override;
	bool Copy(const vl::WString& text)override;
};
