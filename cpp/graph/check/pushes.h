// The pushed blocks of shaders/graph's kernels, as the kernels declare them (the shader tool checked each layout across
// SPIR-V and Metal); the C++ side of each is here, shared by the test kinds and graph-check's cost cases.
#pragma once
#include <cstddef>
#include <cstdint>

namespace palladion::graph::check {

struct OpPush {
  float p0[4], p1[4];
  std::uint32_t origin[2], extent[2];
  std::uint64_t input, output;
};
static_assert(sizeof(OpPush) == 64);
/// run_ops.slang's csMadStream_f32: the operands by address (the node's stream slot, p0 then p1).
struct StreamOpPush {
  std::uint64_t params;
  std::uint32_t origin[2], extent[2];
  std::uint64_t input, output;
};
static_assert(sizeof(StreamOpPush) == 40);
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
struct ShutterPush {
  std::uint32_t extent[2], step, count, phase[8];
  std::uint64_t input, output;
};
static_assert(sizeof(ShutterPush) == 64);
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
/// kinds.slang's csTagF: TagPush's layout, its field a float texture.
using TagFPush = TagPush;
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
struct GrainParams {
  float amount[4];
};
/// encodeover.slang's EffectEncodePush<P> (effect_encode.slang, grain_encode.slang): the encode's fields, the effect
/// node's seed, the effect's Params, the input's handle. Aligned to 16 (the Params' float4s) on both targets.
template <class P>
struct alignas(16) EffectEncodePush {
  std::uint64_t bytes;
  std::uint32_t width, first, count, seed, height, pad0;
  P params;
  std::uint64_t input;
};
static_assert(sizeof(EffectEncodePush<TintParams>) == 80);
static_assert(offsetof(EffectEncodePush<TintParams>, params) == 32 && offsetof(EffectEncodePush<TintParams>, input) == 64);
static_assert(sizeof(EffectEncodePush<GrainParams>) == 64);
static_assert(offsetof(EffectEncodePush<GrainParams>, input) == 48);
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
static_assert(sizeof(PackagePush<GrainParams>) == 64);
static_assert(sizeof(PackagePush<MaxFilterParams>) == 56);
static_assert(sizeof(PackagePush<TintParams>) - 32 - 16 <= 80, "the wrapper keeps 48 of the 128 bytes");

/// shaders/graph/cost.slang's csTintFromTexture: Tint's Params read from a texture (texel 0: gain, texel 1: bias).
struct TexParamsPush {
  std::uint32_t origin[2], extent[2];
  std::uint64_t params, input, output;
};
static_assert(sizeof(TexParamsPush) == 40);

/// shaders/graph/probe.slang's csProbe (the pin's evidence): four triples, one per component, and the words' address.
struct ProbePush {
  float a[4], b[4], c[4];
  std::uint64_t words;
  std::uint32_t pad[2];
};
static_assert(sizeof(ProbePush) == 64);

/// shaders/graph/store_probe.slang's csStoreProbe: the binary16 values (8), the 8-bit values (8), the cast pair's words'
/// address, and the two storage textures' handles.
struct StoreProbePush {
  float half[8], unorm[8];
  std::uint64_t pair;
  std::uint32_t pad[2];
  std::uint64_t out16, out8;
};
static_assert(sizeof(StoreProbePush) == 96);

/// unorm8_check.slang's csUnorm8: up to 24 inputs (6 float4s), the first input's index, the float4s in use, the words'
/// address (two words per input: its code, its value's bits).
struct Unorm8Push {
  float x[6][4];
  std::uint32_t first, count;
  std::uint64_t words;
};
static_assert(sizeof(Unorm8Push) == 112);

/// store_probe.slang's csLoadProbe: the words' address and the two textures' (sampled) handles.
struct LoadProbePush {
  std::uint64_t words;
  std::uint32_t pad[2];
  std::uint64_t in16, in8;
};
static_assert(sizeof(LoadProbePush) == 32);

/// store_probe.slang's fsFragProbe (vsFragProbe reads nothing pushed): the binary16 values (8), then the 8-bit values
/// (8), column 0's four then column 1's.
struct FragProbePush {
  float half[8], unorm[8];
};
static_assert(sizeof(FragProbePush) == 64);

}  // namespace palladion::graph::check
