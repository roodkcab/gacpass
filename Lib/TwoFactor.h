#pragma once
#include <string>
#include <string_view>

constexpr int MaxKeyInput = 8192;
enum class KeyResult { Ready, NotFound, Unsupported };

// A QR payload must be a provisioning URI. Leave key untouched on failure.
KeyResult ParseKey(std::string_view text, bool fromQr, std::string& key);
bool IsPreviewKey(std::string_view text);
