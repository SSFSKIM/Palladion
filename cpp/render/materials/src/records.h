// What the passes that run the authors' shaders of surfaces (materials.cpp, asked.cpp) hand them: the records that
// shaders/graph/palladion/graph/material_points.slang has, and a frame's looks and values.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

#include "palladion/gpu/gpu.h"
#include "palladion/ir/package_generated.h"
#include "palladion/render/materials/materials.h"
#include "palladion/render/view3d/surfaces.h"

namespace palladion::render::materials {
using U = std::uint32_t;
using Bytes = std::uint64_t;
namespace S = schema;

struct View {
  float origin[3], perspective, ahead[3], exposure, across[3];
  float high = 0;
  float down[3], steps = 1;
  float scene[3];
  U asked = 0;
  U heads = 0, copies = 0, through = 0, none = 0;
  U lists = 0, room = 0, listed = 0, stride = 0;
};
static_assert(sizeof(View) == 112);
struct Look {
  float own[3][4]{};  // its last column the surface's own colour
  U values = 0, code = 0, lamps = ~0u;  // the places of the lamps that a painted one names, in the frame's, eight bits each
  U cut = 0;                               // kCut, kInsideGiven
};
static_assert(sizeof(Look) == 64);
struct Run {
  U first, count;
};
struct Inside {  // rows: from a place in the view's space to the one in the space of the body that a cut face belongs to
  float own[3][4];
};
struct Slab {
  U x = 64, y = 0, z = 1, runs = 0;
};
// cpp/shaderc/src/wrapper.cpp's, for painted_surface.v3, and for surface_material.v2.
struct ShadePush {
  Bytes points, runs, looks, view, rest, slab, first;
};
struct FoundPush {
  Bytes points, runs, looks, view, rest, slab, shaded, draws, surfaces, moved, k, s, more, first;
};
static_assert(sizeof(FoundPush) <= gpu::kPushBytes);
constexpr U kRunPoints = 64, kReadsUv = 1, kReadsUv2 = 2, kReadsColor = 4, kReadsValue = 8, kPainted = 1u << 31, kLampsFrom = 8;
constexpr U kPacked = 1u << 30;  // of a Run's count
/// The words of a point as writeMaterialPoint writes it.
constexpr U point_words(U reads) { return 13 + (reads & kReadsUv ? 5 : 0) + (reads & kReadsUv2 ? 4 : 0) + (reads & kReadsColor ? 2 : 0) + (reads & kReadsValue ? 1 : 0); }

/// What a frame's surfaces wear; throws std::invalid_argument where the context has none.
const FrameData& data_of(const void* frame);
const S::BakedShader& row_of(const FrameData&, U code);
/// What a point takes, as cpp/render/package's cost has it, finding it and storing what comes of it with it: some hundreds of operations. And why one is too much.
constexpr Bytes kPointOperations = 500;
Bytes point_ps(const FrameData&, U code, gpu::DeviceClass);
std::string too_dear(const FrameData&, U code);

/// Where a frame's looks lie, in bytes from `to`: for each draw 1 + its look; for each look whose code it wears, the lamps that it names (0: not
/// asked for), its ImageHead, of a cut face its Inside, and its Look; and the calls' values, not behind 4 GB of the looks.
struct LooksAt {
  Bytes draws, codes, lamps, heads, insides, looks, values;
};
/// Of the shutter's step `k`.
void put_looks(const FrameData&, U k, const LooksAt& at, std::byte* to);
/// The view that they are seen in, without what found_points.slang reads.
View view_of(const FrameData&, const view3d::SurfaceCamera&);

}  // namespace palladion::render::materials
