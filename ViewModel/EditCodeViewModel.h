#pragma once
#include "Session.h"

class EditCodeViewModel : public vl::Object, public virtual gacpass::IEditCodeViewModel
{
private:
	vl::Ptr<Session> session;
	vl::Ptr<vl::EventHandler> stateChangedHandler;
	vl::Ptr<gacpass::ICode> code;

public:
	EditCodeViewModel(vl::Ptr<Session> _session);
	~EditCodeViewModel();
	vl::Ptr<gacpass::ICode> GetCode()override;
	vl::WString GeneratePassword(vl::vint length, vl::vint special)override;
	vl::vint GetStrength(vl::vint length, vl::vint special)override;
};
