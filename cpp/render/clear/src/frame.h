// What the kernels of clear solids read of a frame (shaders/view3d/clear_solids.slang), for the nodes that run them.
#pragma once
#include <cstdint>
#include <span>
#include <vector>

#include "../../view3d/src/id_step.h"
#include "../../view3d/src/lit_step.h"
#include "palladion/render/clear/clear.h"
#include "palladion/render/regions/context.h"

namespace palladion::render::clear {
using U = std::uint32_t;
using A = std::uint64_t;

inline constexpr A kBody = 48;  // bytes of a Body
struct ClearFrame {
  U lit, lamps, lights, sky, shaped, things;
  U casts[2];
  U of, solids, count, faces, places;
  float least, least_there, shared;
  U more, all, listed, missed, room, moment;
  float near;
  U pixels;
  U pairs, paired;
  U between;
  float straight, large, even;
  U filters, glints;
  U casting[2];
  U cells, parts;
  float behind[3];
  U picture;
};
static_assert(sizeof(ClearFrame) == 160);
struct Solid {
  U draw, triangles;
  float ior, depth;
  U rank;
  float middle[3], by[3];
  U round;  // the solid with whose rays from a lamp its own light goes, by which it is: itself, or the one that it stands in
};
static_assert(sizeof(Solid) == 48);
struct Pair {
  float middle[3], radius;
  U which, lamp;
  float share;
  U pad;
};
static_assert(sizeof(Pair) == 32);

const regions::FrameContext& context(const void* frame);
const Solids& solids_of(const void* frame);

/// Where what follows a ClearFrame begins, in bytes.
struct Places {
  std::size_t of = 0, solids = 0, things = 0, bytes = 0;
};
Places places(const view3d::FrameData&, const Solids&);
/// The pairs of a lamp and a solid in its light at a step, whose number `most_pairs` bounds.
/// `round`: Solid::round of each.
std::vector<Pair> pairs_of(const void* frame, U step, std::vector<U>* round = nullptr);
std::size_t most_pairs(const view3d::FrameData&, const Solids&);
/// Fills in what `f` has of the frame, puts that after it, and it at `to`.
void put_frame(const void* frame, ClearFrame f, U step, U light, U width, std::byte* to);
/// engine.clear's implementation of a quality; or, with the check library's kernels (shaders/view3d/clear_exact.slang) and `passes` of `faces` ways each, what is
/// measured against (tests/also.cpp).
struct ExactKernels {
  std::shared_ptr<const gpu::ShaderModule> plain, plain_images, dull, dull_images;
  U passes = 0;
};
graph::Implementation clear_implementation(const ClearQuality&, const ExactKernels& = {});
/// After register_clear's own kind (thrown.cpp).
void register_thrown(graph::Registry&, bool quick);
void register_hidden(graph::Registry&);  // view3d::kHidden

}  // namespace palladion::render::clear
