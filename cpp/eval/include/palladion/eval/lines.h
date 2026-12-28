// Lines in space and points of light, whose points are the rows of a table (package.fbs Lines): what a package may state of
// them, and in which order what a row says is asked for.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/tables.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// The most rows that lines are drawn of, and a body of strands (Lines.strand).
inline constexpr std::uint32_t kMostLineRows = 1u << 20, kMostStrandRows = 1u << 22;
/// And of one strand: its rows are gone through one after the other.
inline constexpr std::uint32_t kMostRowsOfAStrand = 1u << 16;

/// What a row says of a line, by the column that a Lines names for it: those before Line at every step of a shutter, the
/// others at the frame's instant. The order of scene::Lines::Of, which reads them.
enum class LineValue : std::uint8_t { Place, Shown, Start, End, Line, Width, Color, Light, Along, Ground };
inline constexpr std::size_t kLineValues = 10;
inline constexpr bool line_value_moves(LineValue v) { return v < LineValue::Line; }
/// The columns, in that order, expr_graph.h's kNone for none.
std::array<std::uint32_t, kLineValues> line_columns(const schema::Lines& lines);

/// What is read of a Lines at the frame's instant, beside its paint step. The last three are strands'.
inline constexpr schema::PropertyId kLineLooks[] = {schema::PropertyId::StrokeColor, schema::PropertyId::StrokeOpacity, schema::PropertyId::StrokeWidth,
                                                    schema::PropertyId::Emission, schema::PropertyId::MotionBlur, schema::PropertyId::GlowColor,
                                                    schema::PropertyId::GlowSize, schema::PropertyId::GlowStrength, schema::PropertyId::BaseColor,
                                                    schema::PropertyId::Roughness, schema::PropertyId::Specular};
inline constexpr bool is_line_look(schema::PropertyId id) { return std::ranges::find(kLineLooks, id) != std::end(kLineLooks); }

/// Every Lines node: its table and its columns, and what its fields may be together (LINES_INVALID); and what is not drawn yet
/// (NOT_DRAWN_YET): shadows and the scene's light on what is no strand, and a column that is worked out by a sampled function.
/// `graph` is a valid one's whose column reads passed check_column_reads.
bool check_lines(const schema::ScenePackage& package, const Graph& graph, ir::Diagnostics& diagnostics);

/// What there is of `lines` at an instant, for its box: x, y and z of each point in the node's own space, of every line the
/// two ends of its part and the rows between them, as it is drawn (shaders/view3d/lines.slang). `start` and `end`: its TrimStart
/// and TrimEnd there.
void line_points(const schema::Lines& lines, const RowTables& rows, const RowTables::Instant& at, double start, double end, std::vector<double>& out);

}  // namespace palladion::eval
