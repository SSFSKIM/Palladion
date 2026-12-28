// The pictures of cards that change in every frame, drawn for the one frame that shows them, together: engine.cards2d
// draws each on a ground of its own by the front passes of engine.overlay2d, all of them in one run of those passes, and
// packs them as engine.layer2d does (layer_layout.h). So that they need no more cells than the picture has pixels, a cell
// is a pixel of the frame, and a reader takes the one at its place (coverage2d_layer.slang). The product's form is
// kLayerForm: one card's words after another's. Those with groups or paints are a node of their own, as their passes are.
#pragma once
#include <array>
#include <bit>
#include <cstdint>
#include <memory>
#include <mutex>
#include <span>
#include <unordered_set>
#include <vector>

#include "palladion/graph/registry.h"
#include "palladion/render/coverage2d/bin.h"
#include "palladion/render/coverage2d/layer_view.h"
#include "palladion/render/coverage2d/node.h"
#include "palladion/render/coverage2d/plane_draw.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/render/loop/residency.h"

namespace palladion::render::coverage2d {

inline constexpr char kCardsKind[] = "engine.cards2d";
// Its parameter that the plan reads: how many cards each pass has dispatches for at most, a power of two.
inline constexpr char kCardsRoom[] = "room";

struct DrawnCard {
  std::shared_ptr<const scene::PictureContent> content;
  std::array<double, 6> to{};  // its space, y up, to the frame's pixels
  LayerPlace place;            // counted in the frame's own tiles of 16 x 16 pixels
  // A drawing on a plane: its means over a pixel are of light. `content` is then laid on the pixels already, but for its
  // rows near the horizon, each strip of which is a drawing of its own, whose tiles are all drawn and none kept.
  bool light = false;
  PlaneStrips strips;
  struct Strip {
    std::shared_ptr<const scene::PictureContent> content;
    LayerPlace place;
  };
  std::vector<Strip> rows;
};
// Of a drawing seen through `map` in a frame of the size; of no tiles where it shows nothing. Nullopt: as plane_drawing.
std::optional<DrawnCard> plane_card(const scene::PictureContent&, const PlaneMap& map, int width, int height, const CpuResources&);
// Where a content of this box shows in a frame of the size. Of no tiles: nowhere.
LayerPlace drawn_place(const std::array<double, 4>& box, const std::array<double, 6>& to, int width, int height);

// The names of the pictures that the cards of the frame described last were painted by. The frames of a job share one.
class PicturesSeen {
 public:
  // Whether each was there, or is a drawing, which others may show too. They are the last from here on.
  std::vector<bool> again(const std::vector<std::shared_ptr<const PictureWords>>& now);

 private:
  std::mutex mutex_;
  std::unordered_set<ir::Hash, NameHash> last_;
};

class DrawnCards {
 public:
  struct Input {
    bin::Upload upload;
    std::vector<bin::Upload> rows;  // of the strips, which fold where it does
    uint32_t maker = 0;
    uint64_t first = 0;  // of its words in the maker's product, in bytes
    uint32_t words = 0;  // after its tiles'
  };
  // A node: the cards of one sort.
  struct Maker {
    std::vector<uint32_t> cards;
    bool folds = false;
    uint64_t bytes = 0;
    uint32_t drawings = 0;  // with the strips
    ir::Hash hash;          // of all that it draws
    graph::Params params() const;  // the hash, and kCardsRoom
  };
  // What the front passes draw a card from; its upload holds why where they don't take it, or a strip of it.
  // `folds`: it goes through the passes for groups and paints though it has none, to be in one node with others that do.
  static Input lay(const DrawnCard&, const CpuResources&, bin::PathStore* = nullptr, SoftStore* = nullptr, bool folds = false);
  static bool folds(const scene::PictureContent&);  // whether it has groups or paints
  DrawnCards(std::vector<DrawnCard> cards, std::vector<Input> laid);  // of cards that they take
  const std::vector<DrawnCard>& cards() const { return cards_; }
  const std::vector<Input>& laid() const { return laid_; }
  const std::vector<Maker>& makers() const { return makers_; }
  const Maker* find(const ir::Hash& hash) const;
  std::vector<graph::Params> params() const;  // by maker
  // Lets a frame's cards read from the device's resident memory, in at most `room` bytes of it, the drawings that paint them
  // and what else the frame before had too. There each is written once. One that is new, or finds no room, goes with the
  // frame, as all do without this; the pixels are the same. Before any of their nodes is prepared.
  static void keep_pictures(std::span<const std::shared_ptr<DrawnCards>> of_frame, loop::ResidentStore&, PicturesSeen&, uint64_t room);
  const std::shared_ptr<const loop::ResidentSet>& residents() const { return residents_; }  // of all the frame's; null: none

 private:
  void each_table(auto&& visit);
  std::vector<DrawnCard> cards_;
  std::vector<Input> laid_;
  std::vector<Maker> makers_;
  std::shared_ptr<const loop::ResidentSet> residents_;
};

// Cards for a node of whose product others may be stored: laid out only where that node is made, and once.
class LaterCards {
 public:
  LaterCards(const ir::Hash& hash, uint32_t drawings) : hash_(hash), drawings_(drawings) {}
  virtual ~LaterCards() = default;
  virtual const DrawnCards& cards(const CpuResources&) const = 0;  // one maker's
  const ir::Hash& hash() const { return hash_; }
  graph::Params params() const;  // of the engine.cards2d that draws them

 private:
  ir::Hash hash_;      // of all that they follow from
  uint32_t drawings_;  // with the strips, at most
};
// The most strips that a drawing on a plane has.
inline constexpr uint32_t kMostStrips = std::countr_zero(kMostCells);  // each has twice the cells of the one before it

void register_cards2d(graph::Registry& r, const Options& options = {});

}  // namespace palladion::render::coverage2d
