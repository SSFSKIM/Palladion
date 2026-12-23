// engine.mix: a picture made of two finished ones, or of one and a colour, for the passages between a film's shots
// (docs/doperpowers/specs/2026-12-22-film-of-shots-design.md, "Passages between shots"; `mix/1`). It stands where the
// composite does, so every output kind reads it as it reads any picture, and a frame without a passage has no such node.
//
//   both pictures are encoded with sRGB's curve, carried on above white and mirrored below 0; a + (b - a) * w; decoded.
//
// In floats, with nothing limited or rounded: that is the output kind's. A port with no picture has the colour. Its ports
// read whole pictures (graph::PortDecl::other_contexts), so one that several frames show is drawn once.
#pragma once
#include <array>
#include <cstdint>

#include "palladion/gpu/device_class.h"
#include "palladion/graph/exec.h"
#include "palladion/graph/registry.h"

namespace palladion::render::loop {

inline constexpr char kMix[] = "engine.mix";
inline constexpr char kMixImplementation[] = "loop.mix";

/// Its parameters: the second picture's weight, `weight` / `of`, and the colour, sRGB-encoded. Equal weights give equal
/// parameters. Throws std::invalid_argument unless 0 < weight <= of.
graph::Params mix_params(std::uint32_t weight, std::uint32_t of, const std::array<float, 3>& colour);

/// The kind and its implementation on both classes. On a registry with register_today_kinds and the picture's form
/// (regions::register_composite).
void register_mix(graph::Registry& r);

/// Its one pass's declared Cost, by the texel; cut by rows.
graph::Cost mix_cost(gpu::DeviceClass c);

namespace abi {
/// shaders/loop/mix.slang's push; mix.cpp asserts it against the shader tool's.
struct alignas(16) Mix {
  float colour[4];
  std::uint32_t width, height, row0, rows, reads, pad;
  std::uint64_t first, second, picture;
};
inline constexpr std::uint32_t kMixGroup[2] = {8, 8};
}  // namespace abi

}  // namespace palladion::render::loop
