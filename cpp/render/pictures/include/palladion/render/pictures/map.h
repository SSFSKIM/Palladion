// engine.map: a picture that the frame's own graph makes, a view above all (docs/doperpowers/specs/2026-12-25-views.md), as a
// texture with its smaller copies, which whatever samples a resident picture (pictures.h) samples as well: a surface seen from
// the side or from far away. Each texel of a copy is the mean of what it covers, as there.
//
// It is a table to its readers (graph::Structure::Records): read whole and by place, of an extent of its own, stored by its
// hash, so that a picture that stands still is made and reduced once. Its handle exists only while a frame is recorded; a
// reader's CPU work writes it into its records then (graph::Fragment::late, CpuContext::handles).
#pragma once
#include <cstdint>

#include "palladion/gpu/device_class.h"
#include "palladion/graph/exec.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/registry.h"

namespace palladion::render::pictures {

inline constexpr char kMap[] = "engine.map", kMapForm[] = "map.v1";

/// Adds the map of `picture`, which is `width` by `height`. `encoded`: its texels are the numbers 0 to 1 that sRGB encodes the
/// light to, for whoever reads numbers and not colours of it; else display-linear light, which ends at white.
graph::NodeRef add_map(graph::GraphBuilder&, graph::Input picture, std::uint32_t width, std::uint32_t height, bool encoded);

/// Declares the form alone, for whoever reads one: once in a registry, whoever is first.
void ensure_map_form(graph::Registry&);
/// The kind and its implementation on both classes. After the output kinds are (graph::register_today_kinds).
void register_map(graph::Registry&);

namespace abi {
/// shaders/pictures/map.slang's push; map.cpp asserts it against the shader tool's.
struct alignas(16) Map {
  std::uint32_t width, height, row0, rows, level, encoded, from_width, from_height;
  std::uint64_t from, to, texels, pad;
};
inline constexpr std::uint32_t kMapGroup = 8;
}  // namespace abi

}  // namespace palladion::render::pictures
