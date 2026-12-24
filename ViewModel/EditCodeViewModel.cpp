#include "EditCodeViewModel.h"
#include "Code.h"
#include "PasswordGenerator.h"
#include "Utf8.h"
#include <algorithm>

using namespace vl;

EditCodeViewModel::EditCodeViewModel(Ptr<Session> _session)
	: session(_session)
	, code(Ptr(new Code))
{
	stateChangedHandler = session->StateChanged.Add([this] { Closing(); });
}

EditCodeViewModel::~EditCodeViewModel()
{
	session->StateChanged.Remove(stateChangedHandler);
}

Ptr<gacpass::ICode> EditCodeViewModel::GetCode()
{
	return code;
}

WString EditCodeViewModel::GeneratePassword(vint length, vint special)
{
	return FromUtf8(::GeneratePassword(static_cast<int>(std::clamp(length, MinLength, MaxLength)), static_cast<int>(std::clamp(special, vint(0), MaxSpecial))));
}

vint EditCodeViewModel::GetStrength(vint length, vint special)
{
	return static_cast<vint>(PasswordBits(static_cast<int>(length), static_cast<int>(special)));
}
