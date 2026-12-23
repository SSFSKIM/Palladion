// The draws that read a path that is not complete (scene.h EvaluatedPath), and what is said of
// them. A curve its sampling did not resolve is drawn as near as it came, and the frame says so
// (PLOT_APPROXIMATE), as it says of one that has no point at all (PLOT_EMPTY); for another reason
// the frame is refused. Every producer of a frame, and what runs over many of them, says it through this file.
#pragma once
#include <cstdint>
#include <limits>
#include <map>
#include <span>
#include <string_view>
#include <vector>

#include "palladion/eval/scene.h"

namespace palladion::eval {

/// A draw of node `node` at a shutter step's `time` (Flicks), whose path is not complete.
struct IncompleteDraw {
  std::uint32_t node = 0;
  std::int64_t time = 0;
  EvaluatedPath::Refusal why = EvaluatedPath::Refusal::Unresolved;
  bool drawn = false;  // EvaluatedPath::drawable
  EvaluatedPath::Loose loose;

  static IncompleteDraw of(std::uint32_t node, std::int64_t time, const EvaluatedPath& path) {
    return {node, time, path.refusal, path.drawable(), path.loose};
  }
  bool operator==(const IncompleteDraw&) const = default;
};

/// The curves that frames drew unresolved, gathered over frames in any order.
class LooseCurves {
 public:
  void add(std::int64_t frame, std::uint32_t node, const EvaluatedPath::Loose& loose);
  /// The same `loose` curves as frame `from` has, at frame `to`: one that shows what the other does.
  void add_as(std::int64_t to, std::int64_t from);
  void add(const LooseCurves& other);
  bool empty() const { return curves_.empty(); }

  /// For each curve, in node order, over the frames of [first, end): one PLOT_EMPTY for those at which it has
  /// no point, and one PLOT_APPROXIMATE for those at which it was not resolved: between which parameters,
  /// how far it may be from what is drawn, and the runs of frames. `note`, for curves that are not
  /// drawn but whose boxes are read, ends the latter.
  void report(const schema::Composition& composition, const FrameGrid& grid, ir::Diagnostics& diagnostics,
              std::int64_t first, std::int64_t end, std::string_view note = {}) const;
  /// Over every frame.
  void report(const schema::Composition& composition, const FrameGrid& grid, ir::Diagnostics& diagnostics,
              std::string_view note = {}) const {
    report(composition, grid, diagnostics, 0, std::numeric_limits<std::int64_t>::max(), note);
  }

 private:
  std::map<std::uint32_t, std::map<std::int64_t, EvaluatedPath::Loose>> curves_;  // by node, then frame
};

/// What a frame says of its incomplete draws, in the order given: for each that refuses it, its
/// diagnostic (path_refusal), and then nothing more; else its curves drawn unresolved, into `into`
/// where given, reported otherwise. Whether the frame stands.
bool settle_incomplete(std::span<const IncompleteDraw> draws, std::int64_t frame, const schema::Composition& composition,
                       const FrameGrid& grid, ir::Diagnostics& diagnostics, LooseCurves* into = nullptr);

}  // namespace palladion::eval
