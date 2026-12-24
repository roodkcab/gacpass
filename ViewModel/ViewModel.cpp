#include "ViewModel.h"
#include "LoginViewModel.h"
#include "RegisterViewModel.h"

using namespace vl;

ViewModel::ViewModel(Ptr<Session> session, Ptr<IClipboard> clipboard)
	: registerViewModel(Ptr(new RegisterViewModel(session)))
	, loginViewModel(Ptr(new LoginViewModel(session)))
	, codeBookViewModel(Ptr(new CodeBookViewModel(session, clipboard)))
{
}

void ViewModel::RefreshGoogleCodes(int64_t unixTime)
{
	codeBookViewModel->RefreshGoogleCodes(unixTime);
}

void ViewModel::CheckTime()
{
	codeBookViewModel->CheckTime();
}

Ptr<gacpass::IRegisterViewModel> ViewModel::GetRegisterViewModel()
{
	return registerViewModel;
}

Ptr<gacpass::ILoginViewModel> ViewModel::GetLoginViewModel()
{
	return loginViewModel;
}

Ptr<gacpass::ICodeBookViewModel> ViewModel::GetCodeBookViewModel()
{
	return codeBookViewModel;
}
