// What a frame's layers in the world show (scene/description.h FrameDescription::world), drawn plainly: the judge of the
// passes that draw them, and of any other renderer. It shares nothing with those passes but the CPU's 2D function, which
// gives a layer's picture its exact cover. Slow, and meant to be read (docs/doperpowers/specs/
// 2026-12-24-c4-world-layers-engine-design.md; the frame's instants in 2026-12-24-2d-picture-definition.md).
//
// At one instant a layer is its content laid down by its map: a pixel holds a colour and an alpha, blended in encoded
// values as any overlay is. Its light is the colour decoded, times the layer's brightness; its alpha is times the layer's
// opacity; where something in it adds light, what a colour has beyond its alpha is that light. Where the lens blurs it, that is
// said of cells finer than a pixel, and each point of the picture is the mean over a disc around it; a disc of 0.7 to 1.4 pixels
// across is mixed with the sharp picture. The layers then lie on one another as light: from the front, each adds its own through what those
// before it let through, and the background is behind them all.
//
// Over an open shutter that whole picture is made at each of many instants and averaged, so what a layer hides at an instant
// it hides then: two that move are not averaged apart. A layer's map goes along the parabola through its three; one that has a
// single map holds still.
#pragma once
#include <array>
#include <vector>

#include "palladion/render/coverage2d/cpu.h"

namespace palladion::render::coverage2d {

struct WorldReference {
  int instants = 64;  // the middles of equal parts of the shutter
  int cells = 4;      // to a pixel each way, that a blurred layer is drawn on
  int threads = 0;    // 0: the machine's
};
struct WorldPicture {
  int width = 0, height = 0;
  std::vector<std::array<double, 3>> light;  // display-linear, opaque, by rows from the top; it stops at no white
  const std::array<double, 3>& at(int x, int y) const { return light[std::size_t(y) * std::size_t(width) + std::size_t(x)]; }
};
/// The world of `frame` on its background: what the frame's overlay then lies on. Throws std::invalid_argument for a
/// content that has a brightness on a gradient or a picture, or inside one, which the 2D function does not draw yet.
WorldPicture draw_world(const scene::FrameDescription& frame, int width, int height, const CpuResources& resources = {},
                        const WorldReference& how = {});

/// How much of a disc of diameter `across` around the origin lies in x0 < x < x1, y0 < y < y1: its area there.
double disc_area(double across, double x0, double x1, double y0, double y1);

}  // namespace palladion::render::coverage2d
