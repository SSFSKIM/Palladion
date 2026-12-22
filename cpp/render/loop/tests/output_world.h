// What the output kinds' tests share (output_test.cpp on the trace device, output_gpu_test.cpp on a GPU): a registry of
// today's kinds with the output kinds and a picture fixture in the composite's place, and the graph of one picture under
// any set of output roots.
#pragma once
#include <array>
#include <bit>
#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "output_reference.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/registry.h"
#include "palladion/graph/today.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/regions/composite.h"

namespace palladion::render::loop::test {

/// The composite's picture form as regions::register_composite registers it (output_test.cpp holds the two equal), for
/// a registry that puts a fixture in the composite's place.
inline graph::Form picture_form() {
  graph::Component colour;
  colour.name = "picture";
  colour.format = gpu::Format::RGBA32Float;
  colour.usage = gpu::kTexStorage | gpu::kTexSampled | gpu::kTexCopySrc;
  return {regions::kPicture, {colour}, "exact"};
}

/// Today's kinds, the engine's forms, the tuning fields and the picture's form; then `composite`, which registers an
/// implementation of engine.composite writing the picture form with its line; then the output kinds, each preferred,
/// unless `outputs` registers them otherwise.
inline void world(graph::Registry& r, const std::function<void(graph::Registry&)>& composite,
                  const std::function<void(graph::Registry&)>& outputs = {}) {
  graph::register_today_kinds(r);
  graph::register_engine_forms(r);
  graph::register_graph_tuning(r);
  std::string error;
  if (!r.add_form(picture_form(), &error)) throw std::logic_error(error);
  composite(r);
  if (outputs) outputs(r);
  else register_output_kinds(r);
}

/// One picture (engine.composite with no inputs, the background and the frame size its parameters) under an output root
/// for each kind of `kinds` (`each` of them), and the cache write on the RGBA8 node when asked: today's roots (graph::build_today's).
inline graph::BuildResult picture_graph(const graph::RegistrySnapshot& s, const std::set<graph::OutputKind>& kinds,
                                        std::uint32_t width, std::uint32_t height, bool cache_write = false,
                                        std::uint32_t each = 1) {
  graph::GraphBuilder b(s);
  const std::array<float, 2> size{float(width), float(height)};
  const graph::NodeRef comp =
      b.add("engine.composite", {graph::Value::f32s(std::array<float, 3>{0.f, 0.f, 0.f}), graph::Value::f32s(size)},
            {{graph::Input::absent()}, {graph::Input::absent()}});
  b.picture(comp);
  for (std::uint32_t i = 0; i < each; ++i) {  // equal nodes are one node, so each further root has a picture of its own
    const graph::NodeRef picture =
        i ? b.add("engine.composite", {graph::Value::f32s(std::array<float, 3>{0.f, 0.f, float(i)}), graph::Value::f32s(size)},
                  {{graph::Input::absent()}, {graph::Input::absent()}})
          : comp;
    for (graph::OutputKind k : kinds)
      b.root(graph::RootKind::Output, b.add(graph::output_kind_id(k), {}, {{graph::Input::of(picture)}}));
  }
  if (cache_write)
    b.root(graph::RootKind::CacheWrite,
           b.add(graph::output_kind_id(graph::OutputKind::Rgba8), {}, {{graph::Input::of(comp)}}));
  return b.build();
}

// ---- The NV12 rounding witnesses (the frame loop plan, M4's entry item "the NV12 conversion's rounding witnesses") ---
//
// The conversion reads the picture, not an RGBA8 texture, so S16 states which of the two choices survive: R'G'B' is
// normalized by division (code / 255, N3's unorm8Value), and each destination keeps the present converter's chroma
// addition order (the readback bytes csBuffer's (a + c) + (b + d), the planes csPlanes' row by row). Each witness
// separates the two choices of one by a code: (1) RGB8 (9, 198, 149) gives Y = 148 by division and 149 by the
// reciprocal; (2) the block (45, 116, 103), (166, 147, 28) / (165, 180, 171), (19, 220, 122) gives Cb = 109 summed by
// columns and 108 row by row.

// The smallest binary32 whose sRGB code is k: a display-linear value that writes code k exactly.
inline float linear_of_code(std::uint32_t k) {
  std::uint32_t lo = 0, hi = 0x3F800000u;
  while (lo < hi) {
    const std::uint32_t mid = lo + (hi - lo) / 2;
    if (reference::srgb_code(std::bit_cast<float>(mid)) >= k) hi = mid;
    else lo = mid + 1;
  }
  return std::bit_cast<float>(lo);
}

// A 4x2 picture: its left 2x2 block all witness (1)'s colour, its right block witness (2)'s, raster order.
inline reference::Picture witness_picture() {
  constexpr std::uint32_t kLuma[3] = {9, 198, 149};
  constexpr std::uint32_t kBlock[4][3] = {{45, 116, 103}, {166, 147, 28}, {165, 180, 171}, {19, 220, 122}};
  reference::Picture p;
  p.width = 4;
  p.height = 2;
  p.rgba.resize(4 * 4 * 2);
  for (std::uint32_t y = 0; y < 2; ++y)
    for (std::uint32_t x = 0; x < 4; ++x) {
      const std::uint32_t* rgb = x < 2 ? kLuma : kBlock[y * 2 + (x - 2)];
      float* t = &p.rgba[(y * 4 + x) * 4];
      for (int c = 0; c < 3; ++c) t[c] = linear_of_code(rgb[c]);
      t[3] = 1.0f;
    }
  return p;
}
// Where the witnesses read: the readback's luma of pixel (0, 0) and the Cb of the right block (the CbCr row starts at
// byte 8, two bytes a block); the planes' Cb of the right block.
inline constexpr std::size_t kWitnessLuma = 0, kWitnessNv12Cb = 8 + 2, kWitnessPlanesCb = 2;
inline constexpr std::uint8_t kWitnessY = 148, kWitnessCbColumns = 109, kWitnessCbRows = 108;

}  // namespace palladion::render::loop::test
