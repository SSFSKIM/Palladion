// A package built from a composed 2D scene through K1's build stages, for the delegate's tests:
// a white square that slides for six frames, holds for six, then fades for four. Built with K1's
// C++ package helper (cpp/eval/tests/scene_build.h, read-only here). With `lead`, a wait of that
// many frames comes first, in which the square stands where the slide starts: the same beats,
// shifted by whole frames (G6). `frame` replaces et::Package's 16:9 frame (in units).
#pragma once
#include <array>
#include <optional>

#include "scene_build.h"

namespace palladion::render::delegate::test {

namespace S = palladion::schema;
namespace et = palladion::eval::test;

inline std::vector<std::uint8_t> skeleton_package(std::uint32_t lead = 0,
                                                  std::optional<std::array<double, 2>> frame = {}) {
  et::Package p;
  if (frame) p.pkg->composition->frame_size = std::make_unique<S::Vec2>((*frame)[0], (*frame)[1]);
  const std::uint32_t sq = p.path(0, et::unit_square());
  p.base(sq, S::PropertyId::FillColor, et::constant({0.2, 0.6, 1.0}));
  p.base(sq, S::PropertyId::FillOpacity, et::constant({1.0}));
  p.base(sq, S::PropertyId::Scale, et::constant({0.5, 0.5, 1.0}));
  p.base(sq, S::PropertyId::Translation, et::constant({-3, 0, 0}));
  std::vector<std::uint32_t> beats;
  if (lead) beats.push_back(p.frames(lead, "lead"));
  const std::uint32_t slide = p.frames(6, "slide");
  const std::uint32_t hold = p.frames(6, "hold");
  const std::uint32_t fade = p.frames(4, "fade");
  beats.insert(beats.end(), {slide, hold, fade});
  p.t().root = p.seq(beats);
  p.tween(sq, S::PropertyId::Translation, slide, et::constant({-3, 0, 0}), et::constant({3, 0, 0}));
  p.tween(sq, S::PropertyId::Opacity, fade, et::constant({1}), et::constant({0.25}));
  ir::Diagnostics d;
  std::optional<ir::BuiltPackage> built = ir::build_package(p.wire(), d);
  if (!built) throw std::runtime_error("the skeleton package does not build: " + et::messages(d));
  return std::move(built->file);
}

}  // namespace palladion::render::delegate::test
