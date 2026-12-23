// The pictures of cards that change in every frame, drawn for the one frame that shows them, together: engine.cards2d
// draws each on a ground of its own by the front passes of engine.overlay2d, all of them in one run of those passes, and
// packs them as engine.layer2d does (layer_layout.h). So that they need no more cells than the picture has pixels, a cell
// is a pixel of the frame, and a reader takes the one at its place (coverage2d_layer.slang). The product's form is
// kLayerForm: one card's words after another's.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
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
  struct Laid {
    std::vector<Input> cards;
    uint64_t bytes = 0;
    std::string error;
  };
  DrawnCards(std::vector<DrawnCard> cards, CpuResources resources, std::shared_ptr<bin::PathStore> paths, std::shared_ptr<SoftStore> soft)
      : cards_(std::move(cards)), resources_(std::move(resources)), paths_(std::move(paths)), soft_(std::move(soft)) {}
  const std::vector<DrawnCard>& cards() const { return cards_; }
  graph::Params params() const;  // the node's: a hash of all that it draws, and kCardsRoom
  const Laid& laid() const;      // laid out for the passes when first asked. Any thread
 private:
  std::vector<DrawnCard> cards_;
  CpuResources resources_;
  std::shared_ptr<bin::PathStore> paths_;
  std::shared_ptr<SoftStore> soft_;
  mutable std::once_flag once_;
  mutable Laid laid_;
};

void register_cards2d(graph::Registry& r, const Options& options = {});

}  // namespace palladion::render::coverage2d
