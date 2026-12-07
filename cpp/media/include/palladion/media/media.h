// Stub from K0; the owner (K7) replaces it.
#pragma once
#include <string_view>

namespace palladion::media {
// The module's name, so the stub library has a symbol its test can link against.
std::string_view module_name() noexcept;
}  // namespace palladion::media
