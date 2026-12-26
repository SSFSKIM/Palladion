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

/// The properties of a Surface that each copy may have its own of.
bool own_of_each_copy(schema::PropertyId id);

/// Every Copies node: its columns, what is below it, and the values below it that are each copy's own (COPIES_INVALID,
/// NOT_DRAWN_YET); and every Cloud's columns (DENSITY_INVALID). `graph` is a valid one's whose column reads passed check_column_reads. `over`: of each node the Copies
/// above it, -1 for none.
bool check_copies(const schema::ScenePackage& package, const Graph& graph, ir::Diagnostics& diagnostics, std::vector<std::int32_t>& over);

/// Whether what `outputs` reach has a Column leaf without a row, which is of the row that is worked out.
bool of_the_row(const Graph& graph, std::span<const std::uint32_t> outputs);

/// The column reads that `outputs` reach (Composition.column_reads), each once.
std::vector<std::uint32_t> column_reads_of(const Graph& graph, std::span<const std::uint32_t> outputs);

}  // namespace palladion::eval
