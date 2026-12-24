// The cards of a frame whose content the 3D view reads as pictures (docs/doperpowers/specs/2026-12-23-c12-card-pictures-design.md):
// parts of kept layers (engine.layer2d), where each lies in a view of the frame, and which of its tiles the view can show.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "palladion/render/coverage2d/drawn_cards.h"
#include "palladion/render/coverage2d/layer_view.h"
#include "palladion/render/regions/context.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {

struct CardPictures {
  // Tiles of a part that a view can show, counted from the part's first.
  struct Shown {
    std::uint32_t product = 0;              // among the frame's names
    std::uint32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    std::uint32_t across = 0;               // the part's tiles
    std::uint32_t x = 0, y = 0;             // its first tile, from the picture's first part's corner
  };
  struct Card {
    std::uint32_t card = 0;                 // in the scene
    std::shared_ptr<const coverage2d::LayerView> view;
    std::array<float, 4> plane{};           // a place in cells, from the first part's corner, on the plane: times the first two, plus the others
    std::array<double, 6> pixels{};         // the same place to the view's pixels
    float depth = 0;                        // everywhere on it, moved by `nearer`
    bool drawn = false;                     // for this frame
    std::uint32_t table = 0;                // the first word of its place (LayerView::table) in `words`
    std::vector<Shown> shown;
  };
  // What one view reads: of a frame that stands still the frame itself; of the two that engine.shutter looks its picture up
  // in, each at its own step. At most kMost cards. Where `ordered` they are in the order of depth at every pixel, the nearest
  // first; else the last of the scene's comes first. Of two at the same depth the later one is in front, either way.
  struct View {
    std::vector<Card> cards;
    std::vector<std::uint32_t> words;       // the places, one after another
    std::uint64_t tiles = 0;                // of all that is shown
  };
  static constexpr std::size_t kMost = 32 * 32;
  std::vector<View> views;                  // with the same cards
  std::uint32_t margin = 0;                 // px round the frame on each side that all places above begin with
  bool ordered = true;
  std::shared_ptr<const coverage2d::DrawnCards> drawn;  // those drawn for this frame alone, whose products follow the kept parts'; or null
  std::size_t products() const { return layers.names.size() + (drawn ? drawn->cards().size() : 0); }
  coverage2d::StepLayers layers;            // the names, in the order of the view's list of pictures
  std::vector<std::shared_ptr<const scene::PictureContent>> contents;  // that they are parts of
  std::vector<bool> pictured;               // by the scene's cards
  std::vector<regions::Box> boxes;          // of their contents, where pictured
  // By view: how much nearer each of the scene's cards is drawn, times its depth: just so much that of cards in one plane, or about
  // one, each is before those under it whatever a raster's rounding is.
  std::vector<std::vector<double>> nearer;
  std::vector<std::uint32_t> steps;         // the views'
  bool has(std::uint32_t card) const { return pictured.at(card); }
};

// Those of the frame's cards that lie parallel to the picture and are of display-referred light, for a view at each of
// `steps`. Null: none. A card whose content stands still for long enough (scene::Card::still) is read from kept parts, one
// that changes is drawn for the frame, or left to its paths where the 2D function's front passes don't take it. That is
// drawn once, where the first view has it, and the second reads it there. `margin`: a whole number of tiles.
// `ordered`: false has each pixel put them in order by itself, as cards at an angle to one another need, for a test.
std::shared_ptr<const CardPictures> card_pictures(const scene::FrameDescription&, std::uint32_t width, std::uint32_t height,
                                                  const coverage2d::CpuResources&, const std::shared_ptr<coverage2d::LayerCells>&,
                                                  std::shared_ptr<coverage2d::bin::PathStore> = {}, std::shared_ptr<coverage2d::SoftStore> = {}, bool ordered = true,
                                                  std::span<const std::uint32_t> steps = {}, std::uint32_t margin = 0);

}  // namespace palladion::render::view3d
