// A package built from a composed 2D scene through K1's build stages, for the delegate's tests:
// a white square that slides for six frames, holds for six, then fades for four. Built with K1's
// C++ package helper (cpp/eval/tests/scene_build.h, read-only here).
#pragma once
#include "scene_build.h"

namespace palladion::render::delegate::test {

namespace S = palladion::schema;
namespace et = palladion::eval::test;

inline std::vector<std::uint8_t> skeleton_package() {
  et::Package p;
  const std::uint32_t sq = p.path(0, et::unit_square());
  p.base(sq, S::PropertyId::FillColor, et::constant({0.2, 0.6, 1.0}));
  p.base(sq, S::PropertyId::FillOpacity, et::constant({1.0}));
  p.base(sq, S::PropertyId::Scale, et::constant({0.5, 0.5, 1.0}));
  const std::uint32_t slide = p.frames(6, "slide");
  const std::uint32_t hold = p.frames(6, "hold");
  const std::uint32_t fade = p.frames(4, "fade");
  p.t().root = p.seq({slide, hold, fade});
  p.tween(sq, S::PropertyId::Translation, slide, et::constant({-3, 0, 0}), et::constant({3, 0, 0}));
  p.tween(sq, S::PropertyId::Opacity, fade, et::constant({1}), et::constant({0.25}));
  ir::Diagnostics d;
  std::optional<ir::BuiltPackage> built = ir::build_package(p.wire(), d);
  if (!built) throw std::runtime_error("the skeleton package does not build: " + et::messages(d));
  return std::move(built->file);
}

}  // namespace palladion::render::delegate::test
