// What an item of a flex or grid container is to the layout stage (layout.cpp): the box it
// takes, measured from the package before the solve. The rule is stated in layout.cpp's
// header comment.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/ir/build.h"
#include "palladion/ir/diagnostics.h"

namespace palladion::daemon::jobs::layout {

/// An item's box in frame units (the request's em), and where its local origin sits from the
/// box's top-left corner (x right, y down). `baseline` is the distance below the top
/// of the first baseline, if any. It coincides with `oy` for unmodified typesetting, but
/// glyphs may move the baseline away from the origin. A box without one aligns by its
/// bottom edge. `text`: a Text (an Equation never wraps). `scale`: its own positive
/// uniform typesetting scale, 0 where it cannot be set at that scale.
struct Extent {
  double w = 0, h = 0, ox = 0, oy = 0;
  std::optional<double> baseline;
  bool text = false;
  double scale = 0;
};

/// LAYOUT_UNSUPPORTED naming node `i` by its type name, index, id and provenance.
ir::Diagnostic& at_node(ir::Diagnostics& d, const schema::ScenePackage& pkg, std::uint32_t i, std::string message);

/// "Path[probe] (node 2, scene.py:12)": node `i` by its type name, key, index and provenance.
std::string named(const schema::ScenePackage& pkg, std::uint32_t i);

/// The read of another node (a Read leaf, C3 AD6) that `outputs` reach in `graph`, the lowest by
/// index, as a refusal names it ("the value of Tracker[t] (node 2, scene.py:12)"); nothing where
/// they reach none. The stage evaluates its lengths and rates with no scene to read (a bake does
/// not evaluate reads yet, C3 V1 M4), so each such value is refused by name before it is evaluated.
std::optional<std::string> read_reached(const schema::ScenePackage& pkg, const eval::Graph& graph,
                                        std::span<const std::uint32_t> outputs);

/// Measures items of one package. `graph` gives the package's expression graph, built once by
/// the caller (the layout stage); it is asked for only when a measured base value is an expression.
class Items {
 public:
  Items(ir::PackageBuild& build, std::function<const eval::Graph&()> graph);

  /// The box of item `node`, a child of a container that is not itself a container; nothing,
  /// with LAYOUT_UNSUPPORTED added, for what is not an item, and for an item that is or holds the
  /// 2D camera's view group (Composition.view_group), whose measure would take in the camera.
  std::optional<Extent> measure(std::uint32_t node, ir::Diagnostics& d);

  /// The box of text item `node` set at `width` by `height` + `depth` (frame units, its first
  /// baseline `height` below its top), under its measured linear part, with no baseline: the
  /// extent of a turned, stretched or mirrored text set again at its stated width. Nothing, with
  /// LAYOUT_UNSUPPORTED added, where measure() would refuse its linear part.
  std::optional<Extent> measure_set(std::uint32_t node, double width, double height, double depth, ir::Diagnostics& d);

  /// The positive uniform scale of a nested container's whole 3x3 constant linear part (1 for
  /// the identity); nothing, with LAYOUT_UNSUPPORTED added, under anything else.
  std::optional<double> container_scale(std::uint32_t node, ir::Diagnostics& d);

 private:
  struct Affine;  // a 3x4 transform, rows of (linear | translation)
  struct Bounds;
  std::array<double, 4> base(std::uint32_t node, schema::PropertyId id, ir::Diagnostics& d);
  Affine transform(std::uint32_t node, bool translation, ir::Diagnostics& d);
  static std::optional<double> uniform_scale(const Affine& a);
  static std::optional<double> uniform_scale3(const Affine& a);
  static Extent sized(const Affine& m, double width, double height, double depth);
  Affine glyph_transform(const schema::TypesetResult& t, std::uint32_t glyph, ir::Diagnostics& d);
  bool placed(const schema::TypesetResult& t, const Affine& m, Bounds& b, ir::Diagnostics& d,
              std::optional<double>* baseline = nullptr);
  bool contribute(std::uint32_t item, std::uint32_t node, const Affine& to_item, Bounds& b, ir::Diagnostics& d);
  const schema::PathData* path_data(std::uint32_t node, ir::Diagnostics& d);

  ir::PackageBuild& build_;
  const schema::ScenePackage& pkg_;
  std::function<const eval::Graph&()> graph_;
  std::vector<std::vector<std::uint32_t>> children_;
  std::vector<char> holds_view_;  // the view group and its ancestors (Composition.view_group)
  std::vector<const schema::TypesetResult*> typeset_;
  std::optional<std::vector<eval::NodeFacts>> facts_;  // binding times, asked for once
  std::function<std::optional<std::vector<double>>(std::span<const std::uint32_t>)> constant_;
  bool refused_ = false;  // a base value was refused during the current measure
};

}  // namespace palladion::daemon::jobs::layout
