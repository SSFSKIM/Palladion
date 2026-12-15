// N3's test kinds (`t.*`), for its own tests only (the plan's D19): they are no engine pass and ship in no library.
#pragma once
#include <cstdint>

#include "palladion/graph/registry.h"

namespace palladion::graph::test {

/// The frame's grid of view 0, with or without the 3D view's sample pattern.
Raster frame_raster(bool samples = false, std::uint32_t den = 1);
ProductType display(std::uint32_t den = 1);  // DisplayLinear / PerPixel / None
ProductType data();                          // Data / PerPixel / None, at the frame's grid
PortDecl port(std::string name, const ProductType& t);
ParamDecl f32(std::string name, std::uint8_t count = 1);
ParamDecl u32(std::string name);

/// Registers, beside today's kinds (today.h):
///   t.field     stage 1: a data field at the frame's grid (`seed`).
///   t.fill      stage 6: a flat picture at the frame's grid scaled by 1/`den`.
///   t.blur      stage 6: `in`, `radius`; absent at radius 0 (its identity), reach 3·radius, ids kept.
///   t.grade     stage 6: `in` and a data `field`, `gain`.
///   t.temporal  stage 6: `in`, and `prev` and `next` read at other frames; `strength`.
///   t.encode    stage 7: an output encode, declaring the frame cache's layout (a cache write roots it).
void register_test_kinds(Registry& r);

}  // namespace palladion::graph::test
