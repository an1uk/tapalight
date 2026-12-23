// Conversion between the UTF-16 of Windows and the UTF-8 of JSON, UDP and problem strings.
#pragma once
#include <string>
#include <string_view>

namespace tl {

// Never fails: an unpaired surrogate, which a Windows file name may hold, becomes U+FFFD.
std::string utf8(std::wstring_view text);

// Throws std::invalid_argument if the text is not valid UTF-8.
std::wstring wide(std::string_view text);

}  // namespace tl
