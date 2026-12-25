#pragma once
#include "CodeBookViewModel.h"

class ViewModel : public vl::Object, public virtual gacpass::IViewModel
{
private:
	vl::Ptr<gacpass::IRegisterViewModel> registerViewModel;
	vl::Ptr<gacpass::ILoginViewModel> loginViewModel;
	vl::Ptr<TagViewModel> tagViewModel;		// 先于条目列表收到锁定和数据变化的通知
	vl::Ptr<CodeBookViewModel> codeBookViewModel;

public:
	ViewModel(vl::Ptr<Session> session, vl::Ptr<IClipboard> clipboard = vl::Ptr(new SystemClipboard));
	void RefreshGoogleCodes(int64_t unixTime);
	void CheckTime();

	vl::Ptr<gacpass::IRegisterViewModel> GetRegisterViewModel()override;
	vl::Ptr<gacpass::ILoginViewModel> GetLoginViewModel()override;
	vl::Ptr<gacpass::ICodeBookViewModel> GetCodeBookViewModel()override;
	vl::Ptr<gacpass::ITagViewModel> GetTagViewModel()override;
};
