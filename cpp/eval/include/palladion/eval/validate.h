// The build stage that validates a package's expressions and binding times
// (root I2; C1 FD3 step 2, FD4).
//
// - The scene's ExprGraph is checked against the operation table (expr_graph.h).
// - Every expression a field names is checked for its consumer: a scalar that does
//   not depend on a loop variable outside its loop, reading only the domain
//   parameters the consumer defines (a ParametricCurve's t, a ParametricSurface's u
//   and v, a rate function's progress, an ExprClip's clip-local time; none elsewhere).
// - Binding times are computed transitively, and every field marked `baked_sink` in
//   the schema rejects a value that depends on a RuntimeInput
//   (RUNTIME_INPUT_IN_BAKED_SINK): every ExprRef inside a table or union field's
//   value, or the node a field naming ExprGraph nodes directly holds (a
//   ParametricCurve coordinate). The walk is driven by the attribute through the
//   binary schema, so a sink added to the schema needs no code here.
#pragma once
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/ir/diagnostics.h"

namespace reflection {
struct Object;
struct Field;
}  // namespace reflection

namespace palladion::eval {

/// Adds PACKAGE_INVALID or RUNTIME_INPUT_IN_BAKED_SINK diagnostics; true when none.
bool validate_expressions(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// The narration clips (Composition.narrations, C1 K9): each names a blob in range whose role
/// is "narration", and a Leaf interval under Timing.root whose min, preferred and max are its
/// duration (> 0) rounded up to the frame grid. Adds PACKAGE_INVALID naming the clip; true when
/// none. That two clips do not overlap needs the solve: check_narration_overlap, after it.
bool check_narrations(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// Refuses two narration clips whose solved spans (`solved`, parallel to Timing.intervals, in
/// frames) overlap: mixing is not defined yet. NARRATION_OVERLAP names both and the frames.
bool check_narration_overlap(const schema::ScenePackage& package, std::span<const schema::SolvedInterval> solved,
                             ir::Diagnostics& diagnostics);

/// Which fields are baked sinks. The build's rule is the schema's `baked_sink`
/// attribute; a test passes another to show the walk honours whatever field the
/// rule names, a table-valued one or one naming ExprGraph nodes directly.
using SinkRule = std::function<bool(const reflection::Object& table, const reflection::Field& field)>;
bool validate_expressions(const schema::ScenePackage& package, ir::Diagnostics& diagnostics, const SinkRule& is_sink);

/// A baked sink holding expressions, as the walk found it.
struct BakedSink {
  std::string path;                    // e.g. "Composition.nodes[3].kind<FlexContainer>.gap"
  std::string field;                   // e.g. "FlexContainer.gap"
  std::vector<std::uint32_t> outputs;  // the ExprGraph nodes its value names
};

/// Every baked-sink field in the package whose value holds an ExprRef.
std::vector<BakedSink> baked_sinks(const schema::ScenePackage& package);

/// The fields that name ExprGraph nodes themselves, as "Table.field": ExprRef.outputs
/// and the node indices of ParametricCurve, ParametricSurface and Tween.rate. A
/// sink is one of these, or a table or union field holding ExprRefs.
std::vector<std::string> direct_expression_fields();

/// Every field of the schema marked `baked_sink`, as "Table.field".
std::vector<std::string> baked_sink_fields();

}  // namespace palladion::eval
