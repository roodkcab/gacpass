#pragma once
#include "Session.h"
#include <functional>

class CodeBookViewModel : public vl::Object, public virtual gacpass::ICodeBookViewModel
{
private:
	vl::Ptr<Session> session;
	vl::collections::ObservableList<vl::Ptr<gacpass::ICode>> codes;
	vl::Ptr<gacpass::ICode> selectedCode;
	vl::WString website;
	vl::WString error;
	int64_t totpStep = 0;

	void LoadCodes();
	// 同步改动后更新列表，条目增减之外不影响当前选中项
	void ReloadCodes();
	// 执行并把异常显示在界面上
	void Run(const std::function<void()>& action);

public:
	CodeBookViewModel(vl::Ptr<Session> _session);
	// 由定时器调用，验证码换新时刷新列表
	void RefreshGoogleCodes(int64_t unixTime);

	vl::Ptr<vl::reflection::description::IValueObservableList> GetCodes()override;
	vl::Ptr<gacpass::ICode> GetSelectedCode()override;
	void SetSelectedCode(vl::Ptr<gacpass::ICode> value)override;
	vl::WString GetSearch()override;
	void SetSearch(const vl::WString& value)override;
	vl::WString GetError()override;
	vl::WString GetSyncStatus()override;
	vl::Ptr<gacpass::IEditCodeViewModel> CreateEditCodeViewModel()override;
	vl::Ptr<gacpass::ISettingsViewModel> CreateSettingsViewModel()override;
	vl::Ptr<gacpass::ISyncViewModel> CreateSyncViewModel()override;
	void Lock()override;
	void AddCode(vl::Ptr<gacpass::ICode> code)override;
	void UpdateCode(vl::Ptr<gacpass::ICode> code)override;
	void RemoveCode(vl::Ptr<gacpass::ICode> code)override;
	void OnItemLeftButtonDoubleClick(vl::presentation::compositions::GuiItemMouseEventArgs* arguments)override;
};
