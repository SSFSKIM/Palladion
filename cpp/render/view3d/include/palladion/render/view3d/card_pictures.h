// The cards of a frame whose content the 3D view reads as pictures (docs/doperpowers/specs/2026-12-23-c12-card-pictures-design.md):
// parts of kept layers (engine.layer2d), where each lies on the frame, and which of its tiles the frame can show.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "palladion/graph/today.h"
#include "palladion/render/coverage2d/drawn_cards.h"
#include "palladion/render/coverage2d/layer_view.h"
#include "palladion/render/loop/residency.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {

struct CardPictures {
  // Tiles of a part that the frame can show, counted from the part's first.
  struct Shown {
    std::uint32_t product = 0;              // among the frame's names
    std::uint32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    std::uint32_t across = 0;               // the part's tiles
    std::uint32_t x = 0, y = 0;             // its first tile, from the picture's first part's corner
  };
  // A line that a card with a shutter is cut along, where another's plane meets its own: by how much it is nearer than that
  // plane at a place of the picture (x, y, 1), at the shutter's start and at its end, straight on between bends. Of a piece
  // only what is nearer is there, or only what is not.
  struct Cut {
    std::array<double, 3> first{}, last{};
    bool nearer = true;
    std::vector<std::array<double, 3>> moments;  // where it bends, its line at each moment
  };
  struct Card {
    std::uint32_t card = 0;                 // in the scene
    std::shared_ptr<const coverage2d::LayerView> view;
    std::array<float, 4> plane{};           // a place in cells, from the first part's corner, on the plane: times the first two, plus the others
    bool leans = false;                     // at an angle to the picture: drawn for the frame through its plane's map, and `plane` has its
                                            // depth: what that gains by a pixel along x, along y, and its number at the picture's corner
    std::array<double, 6> pixels{};         // the same place to the frame's pixels
    float depth = 0;                        // everywhere on it, as `nearer` moves it
    bool drawn = false;                     // for this frame
    std::uint32_t table = 0;                // the first word of its place (LayerView::table) in `words`
    std::vector<Shown> shown;
    // For a frame with a shutter: a place in cells to the frame's pixels at each of kMoments moments, the k-th at
    // (k + 0.5) / kMoments of it; and its depth in each of engine.shutter's two views.
    std::array<std::array<double, 6>, 8> moments{};
    std::array<float, 2> depths{};
    // Of one that leans, in such a frame: at each moment a place in the frame's pixels to one in cells, by columns, of which
    // the third number divides the others; and its depth in each view, as `plane` has it.
    std::array<std::array<double, 9>, 8> bent{};
    std::array<std::array<double, 3>, 2> depth_at{};
    std::array<double, 4> sweep{1e9, 1e9, -1e9, -1e9};  // box of the whole shutter, before the views' lookup
    std::uint32_t behind = 0;               // and its plane's bit (Plane)
    std::vector<Cut> cuts;                  // one card may have several pieces, each with its place in the order
  };
  // What tells a view whether something lies before a card that leans or behind it: a bit for each plane that has some.
  // Planes that share one lie apart in the picture, each asked in the boxes of its cards, in the frame's pixels.
  struct Plane {
    std::uint32_t bit = 0;
    std::array<std::array<double, 3>, 2> depth{};
    std::array<double, 4> box{-1e9, -1e9, 1e9, 1e9};
  };
  static constexpr std::uint32_t kMoments = 8;
  // At most kMost: `upright` of them parallel to the picture, then those that lean. Where `ordered` the first are in the
  // order of depth at every pixel, the nearest first; else, as the others always, the last of the scene's comes first. Of
  // two at the same depth the later one is in front, either way.
  // With a shutter all are in one order, which holds in both views wherever two of them lie over one another (card_order.h).
  static constexpr std::size_t kMost = 32 * 32, kPlaneBits = 32;
  // One that stands in the scene's light, as shaders/view3d/sheet.slang has it: the light on it is asked at the corners of the
  // frame's tiles of kSheetTile, those over which its picture lies.
  struct Sheet {
    std::array<float, 3> normal{};
    float off = 0;                          // from the camera, along that
    std::uint32_t places = 0, tiles = 0;    // the numbers of its first corner and of its first tile
    std::uint32_t corner = 0, size = 0;     // in tiles, x | y << 16; no size: it isn't lit, or is not to be seen
    std::uint32_t across() const { return size & 0xffff; }
    std::uint32_t down() const { return size >> 16; }
  };
  static constexpr std::uint32_t kSheetTile = 8;
  std::vector<Sheet> sheets;                // of a frame that has some, one for each of `cards`
  // With a shutter the same at each of its moments (shaders/view3d/sheet_table.slang's SweptSheet and SheetThen). The pieces of one card
  // have the same numbers.
  struct Swept {
    std::uint32_t places = 0, tiles = 0, corner = 0, size = 0;
    std::uint32_t first = 0, table = 0, moments = 0, held = 0;  // kMoments, or 1 where the light on it is the same all along, or `held`: that of the shutter's middle
                                                                                // stands for it, where a frame has more sheets than room
    float back[3][4]{};
    std::uint32_t across() const { return size & 0xffff; }
    std::uint32_t down() const { return size >> 16; }
  };
  struct Then {
    float across[4]{}, down[4]{}, from[4]{}, eye[4]{}, turn[4]{}, cells[4]{}, bend[4]{};
  };
  std::vector<Swept> swept;                 // one for each of `cards`, in the place of `sheets`
  std::vector<Then> thens;
  std::array<std::array<float, 4>, kMoments> eyes{};  // as Then has them
  bool lit() const { return !sheets.empty() || !swept.empty(); }
  std::uint32_t sheet_places = 0, sheet_tiles = 0;  // of them all
  std::vector<Card> cards;
  std::vector<Plane> planes;                // with a shutter
  std::size_t upright = 0;
  bool ordered = true;
  bool shutter = false;                     // each at its moments; all else is as at the first view's
  std::vector<std::uint32_t> words;         // the places, one after another
  std::shared_ptr<const coverage2d::DrawnCards> drawn;  // those drawn for this frame alone, whose products follow the kept parts'; or null
  std::size_t products() const { return layers.names.size() + (drawn ? drawn->cards().size() : 0); }
  // Of the nodes that make them, as the frame's list of pictures has them: a kept part each, and one for all drawn cards of a sort.
  std::size_t makers() const { return layers.names.size() + (drawn ? drawn->makers().size() : 0); }
  // Where each lies, by its number. `at`: a maker's product.
  std::vector<std::uint64_t> addresses(const std::function<std::uint64_t(std::size_t maker)>& at) const;
  coverage2d::StepLayers layers;            // the names, in the order of the view's list of pictures
  std::vector<std::shared_ptr<const scene::PictureContent>> contents;  // that they are parts of
  std::uint64_t tiles = 0;                  // of all that is shown
  std::vector<bool> pictured;               // by the scene's cards
  // How much nearer each of the scene's cards is drawn, times its depth: just so much that of cards in one plane, or about
  // one, each is before those under it whatever a raster's rounding is.
  std::vector<double> nearer;
  bool has(std::uint32_t card) const { return pictured.at(card); }
};
// A place in the frame's pixels, counted by their middles from 0 on, to one in the cells of a card's picture at one of the shutter's
// moments: `turn` times it plus `from`; of a card that leans over `bend` times it and 1. moment_cards.slang's MomentCard.
struct CellsAt {
  float turn[4]{}, from[2]{}, bend[4]{};
};
CellsAt cells_at(const CardPictures::Card&, std::uint32_t moment);
// More than 32 distinct planes: extend the boxes of any that share a bit by the reach of the views' lookups.
void allow_lookup(CardPictures&, double pixels);
// Whether some card of the frame is none of `pictures`, which may be null: it is drawn from its paths.
inline bool cards_in_views(const scene::Scene3& s, const CardPictures* pictures) {
  return pictures ? std::ranges::find(pictures->pictured, false) != pictures->pictured.end() : !s.cards.empty();
}

// A single set for a still or a two-view shutter, otherwise one per sharp step. A null step
// leaves every card to its paths. Copies have the same numbers in every step, after the largest set.
struct CardFrames {
  std::vector<std::shared_ptr<const CardPictures>> steps;
  CardFrames() = default;
  CardFrames(std::nullptr_t) {}
  CardFrames(std::shared_ptr<const CardPictures> one) { if (one) steps.push_back(std::move(one)); }
  const CardPictures* at(std::uint32_t step) const { return steps.empty() ? nullptr : steps.at(steps.size() == 1 ? 0 : step).get(); }
  std::uint32_t chunks() const;
  std::vector<std::shared_ptr<const scene::PictureContent>> contents() const;
  void inputs(graph::TodayRoots&, std::vector<graph::Params>& kept, std::vector<graph::Params>& drawn) const;
};

// Those of the frame's cards that are of display-referred light, parallel to the picture or at any angle to it; and `lit`, of a
// frame with nothing in its air, those that stand in the scene's light, which are sheets then. Null: none.
// An upright card whose content stands still for long enough (scene::Card::still) is read from kept parts, one that changes
// is drawn for the frame, or left to its paths where the 2D function's front passes don't take it. `ordered`: false has
// each pixel put them in order by itself, as cards at an angle to one another need, for a test.
//
// `shutter`: for a frame that engine.shutter makes; without it, the sharp picture of `step`. That
// node lays what is drawn from paths, and transparent surfaces, as one sheet among the pictures, so a card between two of
// those, or that goes through one, is drawn from its paths too, unless it has none (only_as_picture; one in the light, whose paths take no shadow). `store` tells where
// the meshes are, and `about` where a surface given as a formula lies about at a step, in its own space, its least and then
// its greatest; without them they may be anywhere.
using FormulaBox = std::function<std::optional<std::array<float, 6>>(const scene::Kernel&, std::uint32_t step)>;
std::shared_ptr<const CardPictures> card_pictures(const scene::FrameDescription&, std::uint32_t width, std::uint32_t height,
                                                  const coverage2d::CpuResources&, const std::shared_ptr<coverage2d::LayerCells>&,
                                                  std::shared_ptr<coverage2d::bin::PathStore> = {}, std::shared_ptr<coverage2d::SoftStore> = {}, bool ordered = true,
                                                  bool shutter = false, loop::ResidentStore* store = nullptr, const FormulaBox& about = {}, std::uint32_t step = 0, bool lit = false);

CardFrames card_frames(const scene::FrameDescription&, std::uint32_t width, std::uint32_t height,
                       const coverage2d::CpuResources&, const std::shared_ptr<coverage2d::LayerCells>&,
                       std::shared_ptr<coverage2d::bin::PathStore>, std::shared_ptr<coverage2d::SoftStore>, bool ordered,
                       graph::Views, loop::ResidentStore*, const FormulaBox& about = {}, bool lit = false);

}  // namespace palladion::render::view3d
