#pragma once
#include "Session.h"

class EditCodeViewModel : public vl::Object, public virtual gacpass::IEditCodeViewModel
{
private:
	vl::Ptr<Session> session;
	vl::Ptr<vl::EventHandler> stateChangedHandler;
	vl::Ptr<gacpass::ICode> code;
	vl::Ptr<gacpass::IReference> selectedReference;

public:
	EditCodeViewModel(vl::Ptr<Session> _session);
	~EditCodeViewModel();
	vl::Ptr<gacpass::IReference> GetSelectedReference()override;
	void SetSelectedReference(vl::Ptr<gacpass::IReference> value)override;
	vl::Ptr<gacpass::ICode> GetCode()override;
	vl::WString GeneratePassword(vl::vint length, vl::vint specialCharLength)override;
};
