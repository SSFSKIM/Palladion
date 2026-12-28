// When what a list of nodes draws stays as it is, seen from the space of a node above them (the plan's D23). A picture of
// it, made once, then serves every frame of such a stretch, wherever its space goes meanwhile: an in-world card's content,
// or a run of overlay draws that stand still among others.
#pragma once
#include <cstdint>
#include <span>
#include <vector>

#include "program.h"

namespace palladion::scene::detail {

/// Frames [first, end).
struct Stretch {
  std::int64_t first = 0, end = 0;
  std::int64_t length() const { return end - first; }
  bool operator==(const Stretch&) const = default;
};
/// What a content that changes in the frame itself is told.
inline Stretch moving(std::int64_t frame, const eval::Shutter& shutter) { return shutter.steps > 1 ? Stretch{frame, frame} : Stretch{frame, frame + 1}; }

/// When what each of a scene's cards (Impl::card_roots) shows changes, in the card's own space.
std::vector<class StillTimes> card_times(const OpenedScene::Impl& o);

/// When one content changes: its own times, whoever asks.
class StillTimes {
 public:
  /// The frames around `frame`, itself among them, over which nothing of the content changes from the opening of the
  /// first to the last shutter step of the last; at most `reach` frames to either side, so what the package holds farther
  /// off has no part in the answer. Empty where the content changes between the steps of `frame` itself.
  ///
  /// Every frame of a still stretch is told one of `reach` + 1 frames or more, or none is: a choice made by
  /// length() > reach is the same over the whole of it.
  ///
  /// `moves_to`, where the content changes in the frame itself: set to the first frame after it that may be told otherwise.
  Stretch about(std::int64_t frame, const eval::Shutter& shutter, std::int64_t reach, std::int64_t* moves_to = nullptr) const;
  bool never_changes() const { return changes_.empty(); }
  /// In order of time and disjoint (Varies::Change says what one is).
  std::span<const TimeChange> changes() const { return changes_; }

 private:
  friend class StillFinder;
  StillTimes(const eval::FrameGrid& grid) : grid_(grid) {}
  eval::FrameGrid grid_;
  std::vector<TimeChange> changes_;
};

/// Finds them, by following what each draw is computed from down to what varies by itself. One thread's; the analysis it
/// reads is the opened scene's, after index_presence, and must outlive it.
class StillFinder {
 public:
  StillFinder(const EvalImpl& e, const Varies& varies);

  /// `nodes`: whose draws the content is, each its own and not its subtree's, those of its groups' clips and masks among
  /// them. `space`: the node the content is drawn in the
  /// space of, above them all or one of them (eval::kWorldFrame: the scene's). Where `space` stands and what is above it
  /// counts as no change, but where something of the content is computed from it (a read of a place in the scene, a curve
  /// sampled by its scale there). What does count, of a node and of every one from it up to below `space`: its place, its
  /// place in the paint order, its group's fading, whether its group's mask is shown; of the draws, their shape, paint, width and visibility, and the
  /// opacity, stroke scale and visibility they inherit, `space`'s and what is above it included. A node changes nothing
  /// while it is hidden.
  ///
  /// It is the content as it lies in the space's coordinates (Place::Direct and Place::InView). A draw that K5.d's switch
  /// writes re-based (Place::Own) is cut to what the frame shows of it, so it is not one picture for several frames.
  ///
  /// `scaled`: a node whose StrokeScale is no change either, for whoever scales the strokes himself with what it gives
  /// (the view group's, which its overlay step's header has).
  StillTimes find(std::span<const std::uint32_t> nodes, std::uint32_t space, std::uint32_t scaled = eval::kWorldFrame);
  /// The same of all that a card in the world holds, in `card`'s own space, with what fades and masks the card as one.
  StillTimes find_card(std::span<const std::uint32_t> nodes, std::uint32_t card);
  /// The same of node `node` alone in the space of its parent, but for what fades a group around it as one
  /// (NodePrep::fades), which is that group's.
  StillTimes find_link(std::uint32_t node, std::uint32_t scaled);
  /// The same of the picture of a layer in the world, which is all that node `layer` holds, in its own space
  /// (description.h SeenLayer::content): how the layer stands, fades and shines, and what is above it, are no part of it,
  /// but its StrokeScale is. `nodes`: whatever draws in it.
  StillTimes find_layer(std::span<const std::uint32_t> nodes, std::uint32_t layer);
  /// When the size changes that the places of a layer's node and of those above it, up to below the view group, give to its
  /// space, or what those above it give to a stroke.
  StillTimes size_of_layer(std::uint32_t layer);
  /// When the place in the scene changes that a layer on a plane has, or the plane itself: by its nodes' places and by those of what
  /// it lies on, whichever of its entries is in force.
  StillTimes stand_of_layer(std::uint32_t layer);
  /// When it changes whether a group's mask is shown.
  StillTimes find_mask(std::uint32_t node);
  /// When the size changes that the node's own place gives to what is under it: its Scale, or where a layout places it, its place.
  StillTimes size(std::uint32_t node);

 private:
  void take(std::uint32_t slot);
  void take_step(std::uint32_t step);  // of Impl::order
  /// What places a node and what it inherits to be painted by, from it up: a step under the view group need have no slot
  /// of its own though the group moves (D19), so the nodes over it are walked and not its parent's step. `scene`: up to
  /// the root, else to below the space.
  void take_place(std::uint32_t node, bool scene);
  void take_paint(std::uint32_t node, bool own = false);  // `own`: without what fades a group around it as one
  void take_size(std::uint32_t node);
  StillTimes found(std::span<const std::uint32_t> nodes);
  void gather(std::span<const std::uint32_t> nodes);  // their changes into out_
  void add_mask(std::uint32_t node, bool fades);      // find_mask's, after what out_ has; `fades`: and when its own fading changes
  template <class Of>
  void take_of(std::uint32_t node, Of&& of);  // the node's steps that `of` picks
  void take_properties(std::uint32_t node, std::span<const S::PropertyId> ids);
  void follow(std::uint32_t slot);
  void changes_of(std::span<const std::uint32_t> nodes, const Varies::Frames* present);
  void walk();         // from the slots taken to what they are computed from: their changes into found_
  StillTimes joined();  // out_

  const EvalImpl& e_;
  const Varies& v_;
  std::uint32_t space_ = eval::kWorldFrame, scaled_ = eval::kWorldFrame;
  bool alone_ = false;  // space_ is a layer's node, and what is above its space is no part of the content
  bool link_ = false;   // find_link's
  std::vector<std::uint32_t> of_node_, at_node_;  // node n's slots are of_node_[at_node_[n], at_node_[n + 1])
  std::vector<std::uint32_t> seen_;               // per slot, the last search that took it
  std::uint32_t search_ = 0;
  std::vector<std::uint32_t> stack_;
  ChangesByTime found_;  // the scene's alone, once walked
  std::vector<TimeChange> out_;
  std::vector<std::uint32_t> placed_;
  bool always_ = false;
  // Following is seldom more than a few steps a draw. Once this many are followed or their changes too many to keep, as
  // where a thousand contents read one long history, whatever is asked is taken to change at every instant.
  std::size_t visits_ = 0, kept_ = 0;
};

}  // namespace palladion::scene::detail
