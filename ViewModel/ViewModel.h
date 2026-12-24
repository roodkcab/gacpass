#pragma once
#include "CodeBookViewModel.h"

class ViewModel : public vl::Object, public virtual gacpass::IViewModel
{
private:
	vl::Ptr<gacpass::IRegisterViewModel> registerViewModel;
	vl::Ptr<gacpass::ILoginViewModel> loginViewModel;
	vl::Ptr<CodeBookViewModel> codeBookViewModel;

public:
	ViewModel(vl::Ptr<Session> session);
	void RefreshGoogleCodes(int64_t unixTime);

	vl::Ptr<gacpass::IRegisterViewModel> GetRegisterViewModel()override;
	vl::Ptr<gacpass::ILoginViewModel> GetLoginViewModel()override;
	vl::Ptr<gacpass::ICodeBookViewModel> GetCodeBookViewModel()override;
};
