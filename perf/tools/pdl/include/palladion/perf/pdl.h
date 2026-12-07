// Tier 0's reader of PDL v1, the replayable 2D display lists of the Wave-0 workloads and S1's
// fixtures (tests/reference/PDL-FORMAT.md): a file becomes, per frame and render scale, Tier
// 0's display list (C1 K5, execution decisions). It is the renderer's own reader; the
// reference harness keeps another, so neither judges itself.
//
// It refuses what Tier 0 does not render in C1, naming it: a draw with a gradient paint, a layer
// with a filter or a clip, and a layer that is not the identity (opacity 1 at every frame),
// since in C1 Tier 0 renders exactly one isolation group, the overlay itself.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "palladion/curve/path.h"
#include "palladion/render/tier0/display_list.h"

namespace palladion::perf::pdl {

struct DrawNode {
  uint32_t node = 0;  // its index among the file's nodes
  uint32_t path = 0, paint = 0, group = 0;
  render::tier0::FillRule rule = render::tier0::FillRule::NonZero;
  curve::Affine local;
  float opacity = 1;
};

struct Group {
  curve::Affine m;
  float opacity = 1;
};

struct File {
  float width = 0, height = 0, fps = 0;  // canvas in units
  uint32_t frame_count = 0, n_groups = 0;
  std::array<uint8_t, 4> background{0, 0, 0, 255};  // sRGB-encoded, opaque
  std::vector<curve::Path> paths;
  std::vector<std::array<uint8_t, 4>> solid;  // per paint: its colour (straight alpha); gradients are refused when drawn
  std::vector<DrawNode> draws;                // in paint order
  std::vector<Group> groups;                  // frame-major: groups[frame * n_groups + g]
  size_t layers = 0;                          // identity layers (accepted and ignored)
};

// Throws std::runtime_error for a malformed file or one that uses what Tier 0 refuses.
File parse(std::span<const uint8_t> bytes);
File read(const std::string& path);

// The frame size at a render scale (pixels per unit), as the reference computes it. Throws
// std::runtime_error for a scale that is not positive and finite or a side outside
// 1..kMaxFramePixels (Tier 0's limit).
inline constexpr int kMaxFramePixels = 1 << 16;
int frame_width(const File& f, float scale);
int frame_height(const File& f, float scale);

// One frame at a render scale: device transform S(scale) * G[frame][group] * local, colour
// premultiplied with draw and group opacity folded in, entity = node index + 1. The draws
// borrow `f`'s paths.
render::tier0::DisplayList frame(const File& f, uint32_t frame, float scale);

// The opaque background, premultiplied (alpha 1).
std::array<float, 4> background(const File& f);

}  // namespace palladion::perf::pdl
