#pragma once
#include "TwoFactor.h"
#include "GacUI.h"

KeyResult ReadQr(vl::presentation::INativeImage* image, std::string& key);
