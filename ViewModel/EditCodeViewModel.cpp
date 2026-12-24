#include "EditCodeViewModel.h"
#include "Code.h"
#include "PasswordGenerator.h"
#include "Utf8.h"

using namespace vl;

EditCodeViewModel::EditCodeViewModel(Ptr<Session> _session)
	: session(_session)
	, code(Ptr(new Code))
{
	stateChangedHandler = session->StateChanged.Add([this] { Closing(); });
	code->SetPassword(GeneratePassword(10, 0));
}

EditCodeViewModel::~EditCodeViewModel()
{
	session->StateChanged.Remove(stateChangedHandler);
}

Ptr<gacpass::IReference> EditCodeViewModel::GetSelectedReference()
{
	return selectedReference;
}

void EditCodeViewModel::SetSelectedReference(Ptr<gacpass::IReference> value)
{
	if (selectedReference != value)
	{
		selectedReference = value;
		SelectedReferenceChanged();
	}
}

Ptr<gacpass::ICode> EditCodeViewModel::GetCode()
{
	return code;
}

WString EditCodeViewModel::GeneratePassword(vint length, vint specialCharLength)
{
	return FromUtf8(::GeneratePassword(static_cast<int>(length), static_cast<int>(specialCharLength)));
}
