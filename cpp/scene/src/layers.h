// Which of a frame's overlay draws show a picture that is kept (description.h PictureUse::kept): what stands still in the
// space of a node while that node, or one above it, moves. Such draws are drawn once, on cells of that space, and read in
// every frame of the move (docs/doperpowers/specs/2026-12-23-n5-kept-layers-design.md).
//
// A layer is a run of neighbouring draws, in paint order, of nodes that hold still for more than kReach frames about this
// one in the space of the same moving node, which is worth more to read than to draw again. The choice follows from the
// frame, and from what the package holds within kReach frames of it: whoever draws the frame, alone or in a video, makes the
// same one, and a change of the scene farther off changes no frame.
//
// Drawn in every frame as before: what is fixed to the frame or to a scene at rest; a draw whose shape depends on where it
// stands (a lattice, a curve sampled by its size or that a frame may cut to the view, one past K5.d's switch); a stroke
// whose width does not grow with its space; what lies off the plane of a space that leans out of the frame's; and a draw
// that blends otherwise than normally with what is below its layer.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include "groups.h"
#include "palladion/scene/pictures.h"
#include "program.h"
#include "still.h"

namespace palladion::scene::detail {

/// Per node, when it changes in the space of its parent (StillFinder::find of it alone), and when the size changes that it
/// gives to its own space. Made once for a scene, at the first frame that asks for layers.
struct LayerTimes {
  explicit LayerTimes(const OpenedScene::Impl& o);
  std::vector<StillTimes> links, sizes;
  std::vector<StillTimes> cards;  // when what each of Impl::card_roots shows changes, in its own space
};

/// The pictures of a layer: more than one where its draws lie deep, for whoever draws one keeps a bounded list a tile.
struct LayerPictures {
  struct Draw {
    float area = 0, work = 0;  // of its box, in units of its space; what its outline costs, in draws that cover a frame
  };
  std::vector<std::shared_ptr<const PictureContent>> contents;  // the lowest first
  std::vector<SoftPaint> paints;
  std::vector<Draw> draws;  // of all of them
};

/// Those made for a scene's frames lately, by what they are made from. Any thread.
class SharedLayers {
 public:
  using Key = std::vector<std::uint64_t>;
  std::shared_ptr<const LayerPictures> find(const Key& key);
  std::shared_ptr<const LayerPictures> put(const Key& key, std::shared_ptr<const LayerPictures> made);  // the one kept

 private:
  static constexpr std::size_t kMost = 1024;
  struct Hasher {
    std::size_t operator()(const Key& k) const;
  };
  struct Entry {
    std::shared_ptr<const LayerPictures> made;
    std::uint64_t used = 0;
  };
  std::mutex mutex_;
  std::unordered_map<Key, Entry, Hasher> kept_;
  std::uint64_t clock_ = 0;
};

/// The rule, for one worker's frames.
class LayerRule {
 public:
  static constexpr std::int64_t kReach = 12;     // frames that pay for the making
  static constexpr double kLeast = 2;            // of LayerPictures::Draw's work, that pays for a read
  static constexpr double kDeepest = 48;         // draws over one another in one picture, at the deepest place of it

  explicit LayerRule(const OpenedScene::Impl& o);

  /// The shutter of the frames to come: said before the first.
  void under(const eval::Shutter& shutter);
  std::size_t bytes() const;

  /// Card::still, of the k-th of Impl::card_roots.
  bool still_card(std::size_t k, std::int64_t frame);

  /// Draws [first, first + count) of a step are node's.
  struct Listed {
    std::uint32_t node = 0, first = 0, count = 0;
  };
  /// `step` with its layers in place of their draws; null where it has none. `sc`: the scene at the step's instant.
  /// `check`: a picture that was found is made again and compared.
  std::shared_ptr<const OverlayStep> layered(const std::shared_ptr<const OverlayStep>& step, std::span<const Listed> listed,
                                             const Scene& sc, std::int64_t frame, bool check);

 private:
  /// The frames about the one asked over which nothing changes, kept until a frame past them asks.
  struct Held {
    Stretch frames;
    std::int64_t asked = 0;  // of a stretch that is empty
    bool known = false;
  };
  const Stretch& about(const StillTimes& times, Held& held, std::int64_t frame);
  /// The space that the draws are still in, the lowest node above them that moves, and for how long; none: drawn.
  struct Standing {
    std::int32_t space = -1;
    Stretch frames;
  };
  Standing standing(const Listed& l, const OverlayStep& step, const Scene& sc, std::int64_t frame);
  Affine2d own_place(const Scene& sc, std::int32_t node) const;  // in its parent's space
  bool inside(std::int32_t node, std::uint32_t above) const;  // or that node
  eval::Mat4 relative(const Scene& sc, std::uint32_t node, std::uint32_t space) const;  // eval::kWorldFrame: the scene
  std::shared_ptr<const LayerPictures> pictures(std::span<const Listed> nodes, std::uint32_t space, const OverlayStep& step, const Scene& sc, std::int64_t frame) const;
  std::vector<DrawGroup> groups(const eval::GroupRuns& runs, const Scene& sc, std::int64_t frame) const;
  std::int32_t outermost(std::uint32_t node) const;  // of the groups it lies in, in Impl::grouped; -1: none

  const OpenedScene::Impl& o_;
  const EvalImpl& e_;
  const LayerTimes& times_;
  SharedLayers& shared_;
  eval::Shutter shutter_;
  std::vector<Held> links_, sizes_, cards_;
  // The runs of the step before, whose pictures need no search while they stay.
  struct Run {
    SharedLayers::Key key;
    std::shared_ptr<const LayerPictures> made;
  };
  std::vector<Run> last_, now_;
};

}  // namespace palladion::scene::detail
