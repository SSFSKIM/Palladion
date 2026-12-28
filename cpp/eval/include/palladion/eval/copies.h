// Who uses a table's rows (package.fbs): Copies of nodes, one for each, and Clouds, a ball of mist for each. What a package may state of
// them.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// The most rows that copies are drawn of: as many as one step of a stored result holds (render/expr/abi.h).
inline constexpr std::uint32_t kMostCopies = 1u << 22;

/// The most balls that a cloud is made of.
inline constexpr std::uint32_t kMostPuffs = 1u << 16;
/// The columns that a cloud names, in CloudOf's order, kNone for none.
inline constexpr std::size_t kCloudColumns = 12;
std::array<std::uint32_t, kCloudColumns> cloud_columns(const schema::CloudOf& cloud);

/// The same of 2D nodes, whose every copy is a draw of its own in the frame's description.
inline constexpr std::uint32_t kMostFlatCopies = 1u << 18;

/// The same of what is painted onto surfaces, whose every row is a mark of its own there.
inline constexpr std::uint32_t kMostMarks = 1u << 16;

/// By node: whether it is a Copies of SurfaceMarks alone, whose rows say where each lies on what stands elsewhere. Its rows are
/// worked out on the processor too.
std::vector<char> mark_copies(const schema::Composition& comp);

/// By node: whether it is a Copies of 2D nodes, one without a Surface below it. Its rows are worked out on the processor,
/// each copy's draws written one after another at the Copies' own place in the paint order.
std::vector<char> flat_copies(const schema::Composition& comp);

/// The properties that each copy may have its own of, of a node of this kind.
bool own_of_each_copy(schema::NodeKind kind, schema::PropertyId id);

/// What copies have their own of in the material that Shader node `shader` gives them: its ShaderValue nodes whose ShaderElement is
/// of the row, ascending.
std::vector<std::uint32_t> values_of_the_row(const schema::Composition& composition, const Graph& graph, std::uint32_t shader);

/// Every Copies node: its columns, what is below it, and the values below it that are each copy's own, those of its surfaces'
/// shaders among them (COPIES_INVALID, NOT_DRAWN_YET); and every Cloud's columns (DENSITY_INVALID). `graph` is a valid one's whose
/// column reads passed check_column_reads. `over`: of each node the Copies above it, and of a shader's value that is of the row
/// one whose surfaces wear it; -1 for none.
bool check_copies(const schema::ScenePackage& package, const Graph& graph, ir::Diagnostics& diagnostics, std::vector<std::int32_t>& over);

/// Whether what `outputs` reach has a Column leaf without a row, which is of the row that is worked out.
bool of_the_row(const Graph& graph, std::span<const std::uint32_t> outputs);
/// The values of tables by which each copy of a surface has a form of its own: of what its bend reads each Column node that no other is
/// above, where one is of the row; that names its row by a number of the copy's own is one too. In the order that they are met in,
/// which nothing but the graph decides. None: all copies have one form.
std::vector<std::uint32_t> form_values(const Graph& graph, const schema::Surface& surface);
/// Those of all surfaces below a Copies, each once: together they say which form a copy has, the same number for each of the surfaces.
std::vector<std::uint32_t> form_values_below(const schema::Composition& comp, const Graph& graph, std::uint32_t copies);
/// The most of them that one surface has.
inline constexpr std::uint32_t kMostFormValues = 64;

/// The column reads that `outputs` reach (Composition.column_reads), each once.
std::vector<std::uint32_t> column_reads_of(const Graph& graph, std::span<const std::uint32_t> outputs);

}  // namespace palladion::eval
