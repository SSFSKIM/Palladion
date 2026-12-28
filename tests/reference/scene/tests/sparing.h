// Whether these tests run under a sanitizer, where they walk each way once and judge no figures (sparing_main.cpp).
#pragma once

namespace palladion::reference::scene {
#ifdef PLD_SANITIZED
inline constexpr bool kSanitized = true;
#else
inline constexpr bool kSanitized = false;
#endif
/// So many steps of a sum that a test makes itself, or few.
constexpr int steps(int n) { return kSanitized && n > 8 ? 8 : n; }
}  // namespace palladion::reference::scene
