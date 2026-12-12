// The record writer (C12 N1, the plan's D2a): one of N1's three mirrors. It restates Realizer of
// cpp/eval/src/frame_snapshot.cpp (file-local there) field for field, writing records
// (description.h) where Realizer writes snapshot tables: the draws, a lattice's draws, cards,
// Tier-1 draws, lights, the view, the collapse rules and the curves read unresolved. A frame's
// description from it, turned back into snapshot bytes (bridge.h to_snapshot), is the
// snapshot's bytes; the self-check (D4) and `pld-scene verify` compare them.
#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

#include "program.h"

namespace palladion::scene::detail {

class Writer {
 public:
  /// `scenes`: the frame's evaluated shutter steps (one when the frame holds), each written
  /// into only by Impl::relative's framed products; `times`: every shutter step's instant.
  /// `published`: the opened scene is shared, so its resident scene, which a worker of a package
  /// where nothing varies passes as its one scene, is never written (D6): a write would abort.
  Writer(const OpenedScene::Impl& o, std::span<EvaluatedScene* const> scenes, std::span<const std::int64_t> times,
         bool published);

  /// The frame's sections, or null with `unresolved()` set when a draw reads a curve that is not
  /// resolved. `pin` is held by the description (the opened scene).
  std::shared_ptr<FrameDescription> run(std::shared_ptr<const void> pin);
  /// The curves a draw of run() read while they were incomplete: (node, Flicks), in the order the
  /// snapshot names them.
  const std::vector<std::pair<std::uint32_t, std::int64_t>>& unresolved() const { return unresolved_; }
  std::uint64_t records_made() const { return records_made_; }

  /// Node i's overlay draws in `sc` (Realizer::draws with the overlay's arguments).
  void overlay_draws(EvaluatedScene& sc, std::uint32_t i, std::vector<Draw2>& out);
  /// The overlay of one scene in paint order: resident records by reference, the others written
  /// into a block of its own.
  std::shared_ptr<const OverlayStep> overlay_step(EvaluatedScene& sc);

 private:
  const eval::NodePrep& prep(std::uint32_t i) const { return e_.nodes[i]; }
  /// Node i of a scene the writer reads: the one accessor of every node it reads (worker.cpp has
  /// the other), so that a scene holding only the nodes that can vary is a change here alone.
  static const EvaluatedNode& node(const EvaluatedScene& sc, std::uint32_t i) { return sc.nodes[i]; }
  eval::Mat4 relative(const eval::Mat4& m) const;
  std::vector<Mat4> per_step(std::uint32_t node) const;
  template <class Emit>
  void paint(const EvaluatedScene& sc, std::span<const std::uint32_t> siblings, Emit&& emit) const;
  std::shared_ptr<const eval::EvaluatedPath> drawn_once(const EvaluatedNode& n, std::uint32_t i);
  std::optional<GeometryRef> geometry(const EvaluatedNode& n, std::uint32_t i);
  void lattice(const EvaluatedNode& n, std::uint32_t i, std::vector<Draw2>& out, EvaluatedScene* scene);
  void draws(const EvaluatedNode& n, std::uint32_t i, std::int64_t time, const eval::Mat4& transform,
             std::vector<Draw2>& out, EvaluatedScene* scene);
  /// Impl::relative of node i to the view group in `sc`, which keeps its products in sc.in_frame:
  /// the writer's one write into a scene.
  const eval::Mat4& to_view_group(EvaluatedScene& sc, std::uint32_t i);
  std::shared_ptr<const Scene3> tier1();
  std::optional<Draw3> draw3d(std::uint32_t i);
  std::optional<Card> card(std::uint32_t root);
  std::shared_ptr<const View> view(bool tier1_empty) const;
  std::vector<std::shared_ptr<const OverlayStep>> overlay();

  const OpenedScene::Impl& o_;
  const EvalImpl& e_;
  std::span<EvaluatedScene* const> scenes_;
  std::span<const std::int64_t> times_;
  bool published_ = false;
  std::array<double, 3> origin_{};
  std::vector<std::uint32_t> inline_;  // of e_.ops_on_resources, those some step draws cut: ascending
  std::vector<std::pair<std::uint32_t, std::int64_t>> unresolved_;
  std::uint64_t records_made_ = 0;
  struct Cut {  // drawn_once: a clipped curve's last cut in this frame, and what it was cut from
    const eval::EvaluatedPath* source = nullptr;
    eval::Mat4 world{};
    eval::Bounds local_bounds;
    std::array<double, 2> half{};
    std::shared_ptr<const eval::EvaluatedPath> drawn;
  };
  std::unordered_map<std::uint32_t, Cut> cuts_;
};

}  // namespace palladion::scene::detail
