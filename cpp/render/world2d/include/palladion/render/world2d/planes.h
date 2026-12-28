// The layers on planes of a frame (scene::CardLayer; docs/doperpowers/specs/2026-12-24-c4-leaning-layers-design.md) as its
// passes read them. All that lies in one plane is one picture: each layer is drawn through its plane's map on the frame's
// pixels (coverage2d's engine.cards2d), and engine.planes2d lays them on one another as light, from the back. engine.world2d
// then lays each picture where its plane passes between the layers that face the camera, which may be another place at every
// pixel (scene/planes.h, order_along and lay_down).
//
// What stands still on a plane is drawn once, as seen from a place near the eye's (keys.h), and that picture is one of the sheets
// that engine.planes2d lays (docs/doperpowers/specs/2026-12-28-c4-kept-planes-design.md).
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <span>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/render/coverage2d/drawn_cards.h"
#include "palladion/render/coverage2d/layer_view.h"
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
  std::vector<std::uint32_t> sheets;   // world_layout.h
  std::vector<std::uint32_t> keys;     // KEY_WORDS and the parts of each sheet that is kept, behind the sheets
  std::vector<ir::Hash> reads;         // the parts, KeptPart::name, once each
  bool cards = false;                  // whether any sheet is drawn for the frame
  std::uint32_t levels = 0;            // how often it is halved for the lens
  /// Where the lens blurs it, the picture that the frame reads is another (engine.lens2d.plane), of these of the frame's tiles.
  bool blurred = false;
  std::array<std::int32_t, 2> shown_first{};
  std::array<std::uint32_t, 2> shown_tiles{};
  std::uint32_t count() const { return std::uint32_t(sheets.size() / SHEET_WORDS); }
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

/// A part of what a key's eye sees of neighbours on one plane that stand still: their light, and what it covers or, where one
/// of them multiplies, what comes through of each colour. Its product has a PlanePicture's form, and any frame may read it.
class KeptPart final : public coverage2d::LaterCards {
 public:
  struct Drawing {
    scene::PictureContent content;
    coverage2d::PlaneMap map;  // to the part's cells
    schema::BlendMode blend = schema::BlendMode::Normal;
  };
  KeptPart(const ir::Hash& name, const std::array<std::int32_t, 2>& first, const std::array<std::uint32_t, 2>& tiles, bool coloured, std::vector<Drawing> drawings);
  const ir::Hash& name() const { return shape_.name; }
  const std::array<std::int32_t, 2>& first() const { return shape_.first; }  // its first tile in the key's picture
  const PlanePicture& shape() const { return shape_; }                       // without its sheets
  std::uint64_t bytes() const { return 4 * shape_.words(); }
  /// Laid out by the first that asks, which is where it is made.
  const PlanePicture& picture(const coverage2d::CpuResources&) const;
  const coverage2d::DrawnCards& cards(const coverage2d::CpuResources&) const override;

 private:
  void lay(const coverage2d::CpuResources&) const;
  PlanePicture shape_;
  std::vector<Drawing> drawings_;
  mutable std::once_flag once_;
  mutable PlanePicture picture_;
  mutable std::shared_ptr<const coverage2d::DrawnCards> cards_;
};

struct FramePlanes {
  std::vector<PlanePicture> pictures;  // by their numbers; none of one that shows nothing
  std::shared_ptr<coverage2d::DrawnCards> cards;  // of what is drawn for the frame; null: nothing is
  std::vector<std::shared_ptr<const KeptPart>> kept;  // that they read, once each
  std::uint64_t bytes = 0;                            // of those
};
/// Throws std::invalid_argument for a content that is not drawn on a plane yet. `boxes`: of the contents, by whoever keeps them.
/// `most`: bytes that kept parts may take; where they would take more, the largest are drawn for the frame.
FramePlanes frame_planes(const scene::FrameDescription& frame, int width, int height, const coverage2d::CpuResources& resources,
                         coverage2d::LayerCells& boxes, std::uint64_t most, coverage2d::bin::PathStore* paths = nullptr,
                         coverage2d::SoftStore* soft = nullptr);

/// How many of the frame's world layers, counted from the back, are behind a plane that is `far` everywhere (order_along).
std::uint32_t slot_of(const scene::FrameDescription& frame, double far, std::uint32_t number);

}  // namespace palladion::render::world2d
