// Every string the W-3d scene renders, in glyph-build order (shared by w3d_gen and slug_selftest).
#pragma once
#include <array>
#include <string_view>

namespace scene {
inline constexpr std::string_view kTitle = "W-3d  Tier-1 prototype";
inline constexpr std::array<std::string_view, 9> kLabels = {
    "z = sin x cos y", "torus", "z = x² − y²", "Möbius band", "paraboloid", "x", "y", "z", "P(t)",
};
}  // namespace scene
