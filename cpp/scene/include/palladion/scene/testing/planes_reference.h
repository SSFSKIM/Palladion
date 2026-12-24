// The picture of a frame's layers in the world by brute force, some of them on planes: the definition itself
// (docs/doperpowers/specs/2026-12-24-c4-leaning-layers-design.md, "The picture"), a sum over places in the pixel, places of
// the lens and instants of the shutter. Small and slow, for tests to hold a pass against.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <vector>

#include "palladion/scene/description.h"

namespace palladion::scene {

/// A layer's drawing at a place of its content: its sRGB-encoded colour and alpha, not multiplied, by the layer's entity.
using LayerDrawing = std::function<std::array<double, 4>(std::uint32_t entity, double x, double y)>;

struct PlanesReference {
  std::uint32_t width = 64, height = 36;
  std::uint32_t across = 4;  // places in a pixel, each way
  std::uint32_t lens = 64;   // places of the lens
};
/// Linear light in rows from the top, over the view's background. The flat drawings are not in it.
std::vector<std::array<double, 3>> planes_reference(const FrameDescription& frame, const LayerDrawing& drawing, const PlanesReference& settings);

}  // namespace palladion::scene
