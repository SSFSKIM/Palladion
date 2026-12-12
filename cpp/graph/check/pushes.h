// The pushed blocks of shaders/graph's kernels, as the kernels declare them (the shader tool checked each layout across
// SPIR-V and Metal); the C++ side of each is here, shared by the test kinds and graph-check's cost cases.
#pragma once
#include <cstdint>

namespace palladion::graph::check {

struct OpPush {
  float p0[4], p1[4];
  std::uint32_t origin[2], extent[2];
  std::uint64_t input, output;
};
static_assert(sizeof(OpPush) == 64);
struct FusedPush {
  float p[6][4];
  std::uint32_t origin[2], extent[2];
  std::uint64_t input, output;
};
static_assert(sizeof(FusedPush) == 128);
struct SourcePush {
  std::uint32_t origin[2], extent[2], seed, pad;
  std::uint64_t output;
};
static_assert(sizeof(SourcePush) == 32);
struct ShapesPush {
  std::uint64_t ids;
  std::uint32_t extent[2], seed, cell, hasIds, pad;
  std::uint64_t output;
};
static_assert(sizeof(ShapesPush) == 40);
struct BlurPush {
  std::uint64_t idsIn, idsOut;
  std::uint32_t extent[2];
  std::int32_t radius;
  std::uint32_t hasIds;
  std::uint64_t input, output;
};
static_assert(sizeof(BlurPush) == 48);
struct WarpPush {
  std::uint64_t idsIn, idsOut;
  float k[4];
  std::uint32_t extent[2], hasIds, pad;
  std::uint64_t input, output;
};
static_assert(sizeof(WarpPush) == 64);
struct TagPush {
  std::uint32_t extent[2], hasField, pad;
  std::uint64_t input, field, output;
};
static_assert(sizeof(TagPush) == 40);
struct FieldPush {
  std::uint32_t extent[2], seed, pad;
  std::uint64_t output;
};
static_assert(sizeof(FieldPush) == 24);
struct RecordsPush {
  std::uint64_t bytes;
  std::uint32_t width, first, count, pad;
  std::uint64_t input, output;
};
static_assert(sizeof(RecordsPush) == 40);
struct TintParams {
  float gain[4], bias[4];
};
struct EffectEncodePush {
  std::uint64_t bytes;
  std::uint32_t width, first, count, pad0, pad1, pad2;
  TintParams params;
  std::uint64_t input;
  std::uint64_t pad3 = 0;  // the block is aligned to 16 (TintParams' float4s) and rounded to 80 on both targets
};
static_assert(sizeof(EffectEncodePush) == 80);
/// palladion/graph/package.slang's PackagePush<P, Out>: the wrapper's 32 plain bytes, Params, the two handles.
template <class P>
struct PackagePush {
  std::uint32_t origin[2], extent[2], size[2], seed, reach;
  P params;
  std::uint64_t output, input;
};
struct HashTexelParams {
  std::uint32_t salt, mask;
};
struct MaxFilterParams {
  std::int32_t radius;
  std::uint32_t pad;
};
static_assert(sizeof(PackagePush<HashTexelParams>) == 56);
static_assert(sizeof(PackagePush<TintParams>) == 80);
static_assert(sizeof(PackagePush<MaxFilterParams>) == 56);
static_assert(sizeof(PackagePush<TintParams>) - 32 - 16 <= 80, "the wrapper keeps 48 of the 128 bytes");

/// shaders/graph/cost.slang's csTintFromTexture: Tint's Params read from a texture (texel 0: gain, texel 1: bias).
struct TexParamsPush {
  std::uint32_t origin[2], extent[2];
  std::uint64_t params, input, output;
};
static_assert(sizeof(TexParamsPush) == 40);

}  // namespace palladion::graph::check
