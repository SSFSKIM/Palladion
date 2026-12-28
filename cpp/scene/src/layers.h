// Which of a frame's overlay draws show a picture that is kept (description.h PictureUse::kept): what stands still in the
// space of a node while that node, or one above it, moves. Such draws are drawn once, on cells of that space, and read in
// every frame of the move (docs/doperpowers/specs/2026-12-23-n5-kept-layers-design.md).
//
// A layer is a run of neighbouring draws, in paint order, of nodes that hold still for more than kReach frames about this
// one in the space of the same moving node, which is worth more to read than to draw again. A node that moves by itself is
// one where it has a soft edge, a blurred picture or a form under lights. The choice follows from the
// frame, and from what the package holds within kReach frames of it: whoever draws the frame, alone or in a video, makes the
// same one, and a change of the scene farther off changes no frame.
//
// Drawn in every frame as before: what is fixed to the frame or to a scene at rest; a draw whose shape depends on where it
// stands (a lattice, a curve sampled by its size or that a frame may cut to the view, one past K5.d's switch); a stroke
// whose width does not grow with its space; what lies off the plane of a space that leans out of the frame's; and a draw
// that blends otherwise than normally with what is below its layer. But one draw, or a group, that lies in no other group
// and multiplies or screens is a layer of its own, whose draw does so (Found::blend).
//
// A group (groups.h) goes whole into a picture where all of it holds still. Where that is still in the group's own space,
// as the group moves or fades, its fade is no part of the picture but the opacity of the one draw. Of any other group what
// holds still is kept in it, where the group only cuts, masks and fades: its pictures are draws of that group.
//
// A layer that stands in the world (description.h SeenLayer) is one picture already, however it moves. It is kept where
// all that it shows holds still in its own space, the blurred drawings in it and what they are made of too,
// whenever it is blurred, smeared, or worth kLeastSeen reads; and
// a layer in the frame where the frame takes less with it (LayerRule::choose): one alone among draws where it is worth
// WorkerOptions::layer_least, and a lighter one where no draw is left beside it. All that are kept are worth that much too.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include "groups.h"
#include "palladion/eval/world_layers.h"
#include "palladion/scene/pictures.h"
#include "program.h"
#include "still.h"

namespace palladion::scene::detail {

/// Per node, when it changes in the space of its parent (StillFinder::find_link), and when the size changes that it
/// gives to its own space. Made once for a scene, at the first frame that asks for layers.
struct LayerTimes {
  explicit LayerTimes(const OpenedScene::Impl& o);
  std::vector<StillTimes> links, sizes;
  // Of a node that moves by itself, and whose paint may take long to draw, when what it draws changes in its own space.
  std::vector<std::int32_t> own_of;  // by node, in `own`; -1: none
  std::vector<StillTimes> own;
  std::vector<StillTimes> masks;  // by Impl::grouped, when it changes whether its mask is shown
  /// Of a layer in the world, by Impl::layers: what it shows in its own space, and the size of that space (StillFinder).
  struct World {
    StillTimes content, size;
  };
  std::vector<World> world;
};

/// The pictures of a layer: more than one where its draws lie deep, for whoever draws one keeps a bounded list a tile.
struct LayerPictures {
  /// What drawing it takes, in readings of a layer that covers the frame: for each part of a frame that `area` and `soft`,
  /// in units of its space, cover, and besides.
  struct Draw {
    float area = 0, each = 0;            // of its box
    float soft = 0, soft_each = 0;       // of the band that its outline's softness covers
    float work = 0;
    float blur = -1;                     // of a blurred picture: its wider side, in units of its space; 0: of one that is narrow at any size
  };
  std::vector<std::shared_ptr<const PictureContent>> contents;  // the lowest first
  std::vector<SoftPaint> paints;
  std::vector<Draw> draws;  // of all of them
  static double worth(std::span<const Draw> draws, double grown);  // `grown`: what a unit's square covers of the frame
  static double share(std::span<const Draw> draws, double grown);  // of the frame that they cover, at most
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

/// The frames about the one asked over which nothing changes, kept until a frame past them asks.
struct Held {
  Stretch frames;
  std::int64_t asked = 0, moves_to = 0;  // where it moves: in each of these frames
  const Stretch& about(const StillTimes& times, const eval::Shutter& shutter, std::int64_t frame);
  /// The first frame after the one asked of which something else may be told.
  std::int64_t until() const { return std::max(frames.end, moves_to); }
};

/// Which of a scene's cards show for long enough what they show that a picture of it is kept (Card::still).
class StillCards {
 public:
  explicit StillCards(const OpenedScene::Impl& o) : o_(o) {}
  /// The shutter of the frames to come: said before the first.
  void under(const eval::Shutter& shutter);
  bool still(std::size_t k, std::int64_t frame);  // of the k-th of Impl::card_roots
  std::size_t bytes() const { return sizeof *this + held_.capacity() * sizeof(Held); }

 private:
  const OpenedScene::Impl& o_;
  eval::Shutter shutter_;
  std::vector<Held> held_;
};

/// The rule, for one worker's frames.
class LayerRule {
 public:
  static constexpr std::int64_t kReach = 12;     // frames that pay for the making
  static constexpr double kLeastSeen = 1.2;      // the same of a layer in the world, which is a picture and read whoever draws it
  static constexpr std::size_t kMostLaid = 2;    // groups about a layer that whoever draws the frame lays with it (coverage2d's kMostLaid)
  static constexpr double kDeepest = 48;         // draws over one another in one picture, at the deepest place of it

  /// `least`: WorkerOptions::layer_least. A third of it each are what a layer takes to read and its share of the making,
  /// what the passes take of a stretch of draws between two layers, whatever it holds, and what laying any layers takes.
  LayerRule(const OpenedScene::Impl& o, double least);

  /// The shutter of the frames to come: said before the first.
  void under(const eval::Shutter& shutter);
  /// Layers of which one has such a picture are none in the next frame (Worker::describe). Held until then.
  void draw(std::span<const Hash> contents) { drawn_ = contents; }
  std::size_t bytes() const;

  /// Draws [first, first + count) of a step are node's.
  struct Listed {
    std::uint32_t node = 0, first = 0, count = 0;
    bool apart = false;  // laid down as no walk of the tree places it: drawn
    std::uint16_t is = 0;  // what the runs ask of the draws, and their geometry (LayerRule::kind_of)
    bool operator==(const Listed&) const = default;
  };
  static std::uint16_t kind_of(std::span<const Draw2* const> draws);
  /// The same of what a resident node draws, the `k`-th of Impl::run_nodes, which is one for the whole scene. `draws`: all of them.
  std::uint16_t kind_of_resident(std::size_t k, std::span<const Draw2* const> draws);
  /// `step` with its layers in place of their draws; null where it has none. `sc`: the scene at the step's instant.
  /// `check`: a picture that was found is made again and compared.
  std::shared_ptr<const OverlayStep> layered(const std::shared_ptr<const OverlayStep>& step, std::span<const Listed> listed,
                                             const Scene& sc, std::int64_t frame, bool check);
  /// What the layer in the world `seen` of node `node` shows, `seen.content`, as pictures that are kept: one but where it
  /// lies deep; null where it is to be drawn for the frame. `laid`: FrameLayers::Picture's. `listed`: which of its nodes
  /// wrote which draws.
  std::shared_ptr<const OverlayStep> kept_content(std::uint32_t node, const eval::LayerMap& laid, const SeenLayer& seen,
                                                  std::span<const Listed> listed, const Scene& sc, std::int64_t frame, bool check);

 private:
  const Stretch& about(const StillTimes& times, Held& held, std::int64_t frame) { return held.about(times, shutter_, frame); }
  /// The space that the draws are still in, the lowest node above them that moves, and for how long; none: drawn.
  struct Standing {
    std::int32_t space = -1;
    Stretch frames;
  };
  /// Whether the node, or one above it, stands beside another in the paint order of this instant (Node.order_by).
  bool beside(std::uint32_t node, const Scene& sc) const;
  Standing standing(const Listed& l, const OverlayStep& step, const Scene& sc, std::int64_t frame);
  /// What many draws have in common, once for an instant (`instant_`): the same from node `m` up; and for how long the
  /// strokes of a space keep their widths, empty where they don't.
  struct Above {
    std::uint64_t instant = 0;
    Standing at;
    bool whole = true;  // else what lies below decides where the walk ends
  };
  struct Widens {
    std::uint64_t instant = 0;
    Stretch frames;
  };
  /// A run of draws that may be a layer: whole groups, and draws in none, of those that group `around` holds.
  struct Found {
    std::size_t first, end;  // in the list
    Standing at;
    std::int32_t around;  // in Impl::grouped; -1: the frame
    std::int32_t whole;   // the one group that it is, where that is its space, or -1: what fades it is the draw's
    schema::BlendMode blend = schema::BlendMode::Normal;  // the draw's, and no part of the picture
    std::vector<LayerPictures::Draw> draws;         // what they take, from the first frame that asks
    std::shared_ptr<const LayerPictures> pictures;  // made for the first that may read them
    double grown = 0, worth = 0, share = 0;         // LayerPictures::worth and share, and of which size
  };
  /// What the list is made of, in paint order: runs that may be layers; draws that are none; and a group that isn't whole,
  /// from where it starts to where it ends, with a step for its clip and one for its mask.
  struct Step {
    enum Kind : std::uint8_t { Run, Drawn, Matte, Start, End } kind;
    std::int32_t group = -1;  // a start's, in Impl::grouped
  };
  /// The runs of the list asked last, and while what they follow from: most frames ask of the same draws, and few of what is
  /// above those change whether it moves. A frame past `frames`, or in which one of `moving` no longer moves, finds them anew.
  struct Memo {
    bool known = false;
    std::vector<Listed> listed;
    Stretch frames;
    std::vector<std::pair<const StillTimes*, Held*>> moving;
    Stretch moves;  // frames in which each of `moving` does
    struct Widened {
      std::uint32_t space;
      bool in_view;
      Stretch frames;
    };
    std::vector<Widened> widened;
    std::vector<Found> runs;
    std::vector<Step> steps;
  };
  const Stretch& noted(const StillTimes& times, Held& held, std::int64_t frame);  // about(), for the memo that is being made
  bool all_move(std::int64_t frame);  // memo_.moving
  bool holds(std::span<const Listed> all, const OverlayStep& step, const Scene& sc, std::int64_t frame);  // memo_, whose list is `all` from here on
  void find_runs(std::span<const Listed> all, const OverlayStep& step, const Scene& sc, std::int64_t frame);
  /// Of draws [first, last) of the list, all that group `around` holds.
  void find_among(std::span<const Listed> all, std::size_t first, std::size_t last, std::int32_t around, const OverlayStep& step, std::int64_t frame);
  /// Which of the runs are kept (`keep_`), so that the frame takes least: reading what is kept, drawing what isn't, and what
  /// each stretch of draws between two that are kept takes besides (run_costs), whatever it holds. Of the steps from `at` on, to the end
  /// of the group they are in; what they take. `run`: the next run, that is moved on as well.
  /// `deep`: how many groups they lie in.
  double choose(std::size_t& at, std::size_t& run, const Scene& sc, std::int64_t frame, std::size_t deep);
  const Above& above(std::int32_t m, std::int64_t frame);
  const Stretch& widens(std::uint32_t space, bool in_view, const OverlayStep& step, const Scene& sc, std::int64_t frame);
  Affine2d own_place(const Scene& sc, std::int32_t node) const;  // in its parent's space
  bool inside(std::int32_t node, std::uint32_t above) const;  // or that node
  eval::Mat4 relative(const Scene& sc, std::uint32_t node, std::uint32_t space) const;  // eval::kWorldFrame: the scene
  /// How the draws of a list become a picture's: a stroke's width is what the frame would show, over `size`.
  struct Widths {
    bool in_view = false;  // it is Draw2::width_in_view
    double size = 1;
  };
  /// What a node draws covers this of the space that `m` takes its own to, a blurred picture by what it is of.
  std::array<double, 4> covered(std::uint32_t node, const Affine2d& m, const Scene& sc, double grown) const;
  /// `alone`: `nodes` are all of the layer in the world `space`, whose own groups alone count.
  struct Laid {
    std::vector<Affine2d> places;                // by node, in the layer's space
    std::vector<std::array<double, 4>> boxes;    // and by draw
    std::vector<LayerPictures::Draw> draws;
  };
  /// Whose groups a picture has: those below group `around`, and where it is of one node, `source`, that one without its
  /// fade and its blend. `alone`: of a layer in the world, whose own groups alone count. `blend`: Found's.
  struct Of {
    std::int32_t around = -1, source = -1;
    bool alone = false;
    schema::BlendMode blend = schema::BlendMode::Normal;
  };
  Laid lay(std::span<const Listed> nodes, std::uint32_t space, Widths widths, const OverlayStep& step, const Scene& sc, bool alone) const;
  std::shared_ptr<const LayerPictures> pictures(std::span<const Listed> nodes, std::uint32_t space, Widths widths, const OverlayStep& step, const Scene& sc, std::int64_t frame, Of of) const;
  /// Those that are held for `key`, else made (LayerRule::pictures's arguments).
  std::shared_ptr<const LayerPictures> made_for(const SharedLayers::Key& key, std::span<const Listed> nodes, std::uint32_t space, Widths widths, const OverlayStep& step, const Scene& sc, std::int64_t frame, Of of, bool check);
  /// Whether any of them, or a group below `stop` that holds one, blends with what is below it otherwise than normally.
  bool blends(std::span<const Listed> nodes, const OverlayStep& step, std::int32_t stop) const;
  /// How the draw of a picture of them blends that is no more than they are: by the mode of the one draw that they are, or of
  /// the group `top` that they are all of, where it multiplies or screens; else normally.
  schema::BlendMode shades(std::span<const Listed> nodes, const OverlayStep& step, std::int32_t top) const;
  /// Whether any of them, or such a group, adds its light to what lies below.
  bool adds(std::span<const Listed> nodes, const OverlayStep& step, std::int32_t stop) const;
  /// What a group does in this frame: nothing, so that it is none; no more than to cut, mask and fade, so that a layer in it
  /// is laid as one in none is (LayerStack); or more, and a layer in it would be binned with the draws about it, which takes
  /// longer than most layers do to draw.
  enum class Does { Nothing, Lays, Blends };
  Does does(std::int32_t group, const Scene& sc, std::int64_t frame) const;
  /// `alone`: the node whose content holds them, -1 for the frame's.
  std::vector<DrawGroup> groups(const eval::GroupRuns& runs, const Scene& sc, std::int64_t frame, std::int32_t alone = -1) const;
  /// Of the groups it lies in, in Impl::grouped, below `stop`; -1: none.
  std::int32_t outermost(std::uint32_t node, std::int32_t stop = -1) const;
  /// The innermost group that is no part of the picture of layer `node`: one above it, or itself where only its fade makes
  /// it one.
  std::int32_t outside(std::uint32_t node) const;

  const OpenedScene::Impl& o_;
  const EvalImpl& e_;
  const LayerTimes& times() { return times_ ? *times_ : (o_.make_layers(), *(times_ = o_.layer_times_made.get())); }
  const LayerTimes* times_ = nullptr;
  double least_;
  double run_costs() const { return least_ * 2 / 3; }  // a run of draws, its passes alone, where a layer has to be worth `least_`
  eval::Shutter shutter_;
  std::span<const Hash> drawn_;
  std::vector<Held> links_, sizes_, masks_, owns_;
  std::uint64_t instant_ = 0;
  std::vector<Above> above_;
  std::vector<Widens> widens_;
  Memo memo_;
  std::vector<char> keep_;        // by run
  std::vector<std::size_t> many_;  // likewise: how many pictures it is, as far as this frame has asked
  std::vector<Standing> stands_;  // of the list that find_runs has
  std::vector<std::uint16_t> resident_kinds_;  // kind_of_resident's, one above each; 0: not asked yet
  std::vector<std::array<Held, 2>> world_;  // by LayerTimes::world: content, size
  // The runs of the step before, whose pictures need no search while they stay.
  struct Run {
    SharedLayers::Key key;
    std::shared_ptr<const LayerPictures> made;
  };
  std::vector<Run> last_, now_;
};

}  // namespace palladion::scene::detail
