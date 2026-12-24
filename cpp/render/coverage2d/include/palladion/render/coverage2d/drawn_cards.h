// The pictures of cards that change in every frame, drawn for the one frame that shows them, together: engine.cards2d
// draws each on a ground of its own by the front passes of engine.overlay2d, all of them in one run of those passes, and
// packs them as engine.layer2d does (layer_layout.h). So that they need no more cells than the picture has pixels, a cell
// is a pixel of the frame, and a reader takes the one at its place (coverage2d_layer.slang). The product's form is
// kLayerForm: one card's words after another's.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "palladion/graph/registry.h"
#include "palladion/render/coverage2d/bin.h"
#include "palladion/render/coverage2d/layer_view.h"
#include "palladion/render/coverage2d/node.h"
#include "palladion/render/coverage2d/soft.h"

namespace palladion::render::coverage2d {

inline constexpr char kCardsKind[] = "engine.cards2d";
// Its parameter that the plan reads: how many cards each pass has dispatches for at most, a power of two.
inline constexpr char kCardsRoom[] = "room";

struct DrawnCard {
  std::shared_ptr<const scene::PictureContent> content;
  std::array<double, 6> to{};  // its space, y up, to the frame's pixels
  LayerPlace place;            // counted in the frame's own tiles of 16 x 16 pixels
};
// Where a content of this box shows in a frame of the size. Of no tiles: nowhere.
LayerPlace drawn_place(const std::array<double, 4>& box, const std::array<double, 6>& to, int width, int height);

class DrawnCards {
 public:
  struct Input {
    bin::Upload upload;
    uint64_t first = 0;  // of its words in the product, in bytes
    uint32_t words = 0;  // after its tiles'
  };
  // What the front passes draw a card from; its upload holds why where they don't take it.
  static Input lay(const DrawnCard&, const CpuResources&, bin::PathStore* = nullptr, SoftStore* = nullptr);
  DrawnCards(std::vector<DrawnCard> cards, std::vector<Input> laid);  // of cards that they take
  const std::vector<DrawnCard>& cards() const { return cards_; }
  const std::vector<Input>& laid() const { return laid_; }
  uint64_t bytes() const { return bytes_; }
  graph::Params params() const;  // the node's: a hash of all that it draws, and kCardsRoom
 private:
  std::vector<DrawnCard> cards_;
  std::vector<Input> laid_;
  uint64_t bytes_ = 0;
};

void register_cards2d(graph::Registry& r, const Options& options = {});

}  // namespace palladion::render::coverage2d
