// The layers on planes of a frame (scene::CardLayer; docs/doperpowers/specs/2026-12-24-c4-leaning-layers-design.md) as its
// passes read them. All that lies in one plane is one picture: each layer is drawn through its plane's map on the frame's
// pixels (coverage2d's engine.cards2d), and engine.planes2d lays them on one another as light, from the back. engine.world2d
// then lays each picture where its plane passes between the layers that face the camera, which may be another place at every
// pixel (scene/planes.h, order_along and lay_down).
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/render/coverage2d/drawn_cards.h"
#include "palladion/render/world2d/light.h"
#include "palladion/render/world2d/world_layout.h"
#include "palladion/scene/description.h"

namespace palladion::render::world2d {

struct PlanePicture {
  ir::Hash name;                       // of all that it is made of
  std::array<std::int32_t, 2> first{};  // its first tile, from the frame's
  std::array<std::uint32_t, 2> tiles{};
  std::array<double, 3> far{};         // 1 / z by a pixel along x and along y, and at pixel (0, 0)'s middle
  std::array<double, 3> disc{};        // px, in the same way: the signed radius of the lens's disc (scene::PlaneSeen::blur),
  double widest = 0;                   // held to this
  std::uint32_t number = 0;            // CardLayer::ground. What slides over its plane, and what lies on that, has a picture of
                                       // its own, laid after the lens: it is taken as if it were blurred by itself
  std::uint32_t leans = 0;             // where that is 0: the rank of the upright layer whose picture this is (SeenLayer::leans)
  bool smeared = false;                // it moves while the shutter is open:
  std::array<std::array<double, 9>, 2> ways{};  // PLANE_BACK and PLANE_ON, by rows,
  std::array<double, 3> gains{};                // and what `far` gains
  bool coloured = false;               // PLANE_IS_COLOURED
  bool lit = false;                    // some of its sheets are
  std::vector<std::uint32_t> sheets;   // world_layout.h
  std::uint32_t levels = 0;            // how often it is halved for the lens
  /// Where the lens blurs it, the picture that the frame reads is another (engine.lens2d.plane), of these of the frame's tiles.
  bool blurred = false;
  std::array<std::int32_t, 2> shown_first{};
  std::array<std::uint32_t, 2> shown_tiles{};
  std::uint32_t sheet_count = 0;       // and behind them the records of the light on those that are lit, LIGHT_WORDS each
  std::uint32_t count() const { return sheet_count; }
  static std::uint64_t cells(const std::array<std::uint32_t, 2>& tiles, std::uint32_t levels) {
    std::uint64_t n = 0;
    for (std::uint32_t k = 0; k <= levels; ++k) n += (std::uint64_t(tiles[0]) * 16 >> k) * (std::uint64_t(tiles[1]) * 16 >> k);
    return n;
  }
  std::uint64_t words_of(const std::array<std::uint32_t, 2>& t, std::uint32_t halved) const {
    return ((std::uint64_t(t[0]) * t[1] + 3) & ~std::uint64_t(3)) + (coloured ? 4 : 2) * cells(t, halved);
  }
  std::uint64_t words() const { return words_of(tiles, levels); }
  std::uint64_t shown_words() const { return words_of(shown_tiles, 0); }
};
struct FramePlanes {
  std::vector<PlanePicture> pictures;  // by their numbers; none of one that shows nothing
  std::shared_ptr<const coverage2d::DrawnCards> cards;
};
/// Throws std::invalid_argument for a content that is not drawn on a plane yet.
FramePlanes frame_planes(const scene::FrameDescription& frame, int width, int height, const coverage2d::CpuResources& resources,
                         coverage2d::bin::PathStore* paths = nullptr, coverage2d::SoftStore* soft = nullptr,
                         LightMaker* lamps = nullptr);

/// How many of the frame's world layers, counted from the back, are behind a plane that is `far` everywhere (order_along).
std::uint32_t slot_of(const scene::FrameDescription& frame, double far, std::uint32_t number);

}  // namespace palladion::render::world2d
