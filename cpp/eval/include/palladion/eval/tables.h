// Tables of rows (package.fbs Table), and the grids that are tables of their places (SampledField): what a package may state
// of one, and what a row holds at an instant. This is the definition of a table's values, in 64 bits, for one row at a time: what a label or a camera that follows a row reads,
// and what the GPU's own mixing of every row is tested against.
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/expr_program.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// ColumnRead.component of the row itself, and of the author's number of it.
inline constexpr std::uint32_t kRowItself = 0xFFFFFFFEu, kRowNumber = 0xFFFFFFFFu;

/// Every Table node by what it says of itself, its columns and its samples (TABLE_INVALID). What the resources hold is
/// table_data_problem's, and what expressions read of it check_column_reads'.
bool check_tables(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);
/// Composition.column_reads, and the leaves that read them: that each reads a column there is, a Column a Table's and a Field
/// a SampledField's at as many places as it has axes, that a Column without a row stands in a formula of its own table, and
/// that no column is worked out from itself. `graph` is a valid one's.
bool check_column_reads(const schema::ScenePackage& package, const Graph& graph, ir::Diagnostics& diagnostics);
/// What is wrong with the resources of a table, the first thing found; empty for none.
std::string table_data_problem(const schema::Table& table, const PackageResources& resources);

/// Every SampledField node by what it says of itself (FIELD_INVALID), as check_tables does.
bool check_fields(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);
/// Whether one field's record is one that check_fields passes; its numbers are field_data_problem's.
bool field_well_formed(const schema::SampledField& field);
/// What is wrong with the resources of one, the first thing found; empty for none.
std::string field_data_problem(const schema::SampledField& field, const PackageResources& resources);
/// How many places its grid has: the product of its axes' counts.
std::uint32_t places(const schema::SampledField& field);

/// How one sample of a grid's column lies in a texture, for whoever reads it on a GPU (shaders/package/palladion/shader.slang
/// Grid): along one or two axes as it is, an axis longer than a texture in pieces beside the other; along three each plane of the third
/// after the last, `across` of them beside one another.
struct GridTexture {
  static constexpr std::uint32_t kMost = 16384;  // texels a side, on every device
  std::array<std::uint32_t, 3> count{1, 1, 1};
  std::uint32_t across = 1;
  std::uint32_t width = 1, height = 1;

  /// None where it is larger than a texture.
  static std::optional<GridTexture> of(const schema::SampledField& field);
  /// Of counts that one was found for.
  static GridTexture of(const std::array<std::uint32_t, 3>& count);
  std::array<std::uint32_t, 2> texel(std::uint32_t x, std::uint32_t y, std::uint32_t z) const {
    if (count[2] > 1) return {x + count[0] * (z % across), y + count[1] * (z / across)};
    return {x % kMost + count[0] * (y / kMost), y % kMost + count[1] * (x / kMost)};
  }
};

/// A float of 16 bits.
float half_value(std::uint16_t bits);

/// What a table and a grid have alike.
struct RowSource {
  std::uint32_t rows = 0;
  const schema::ResourceRef* numbers = nullptr;
  const flatbuffers::Vector<flatbuffers::Offset<schema::Column>>* columns = nullptr;
  const flatbuffers::Vector<flatbuffers::Offset<schema::TableSamples>>* samples = nullptr;
  std::int64_t step = 0;
};

/// The constants and samples of a table. It keeps views of the package's resources, which outlive it.
class RowTable {
 public:
  /// Of a table that passed check_tables and table_data_problem.
  RowTable(const schema::Table& table, const PackageResources& resources);
  /// Of a grid that passed check_fields and field_data_problem: a row is a place, the first axis' the fastest.
  RowTable(const schema::SampledField& field, const PackageResources& resources);

  /// Where a moment lies along the samples: at sample k, or on the way from k to the next, `share` of it.
  struct Moment {
    std::uint32_t k = 0;
    double share = 0;  // 0 at k itself, before the first sample and after the last
  };
  /// The moment `flicks` along the samples.
  Moment at(std::int64_t flicks) const;
  /// The one `s` seconds along them, to the nearest flick, so that a sample asked for by its time is itself.
  Moment after(double s) const;
  double seconds() const;  // from one sample to the next

  std::uint32_t rows() const { return rows_; }
  bool sampled(std::uint32_t column) const { return columns_[column].sampled != kNone; }
  /// Where one sample of a column that has every row lies in the package, or a constant column (`k` is not read).
  enum class Width : std::uint8_t { Half, Single, Double };
  struct Part {
    ir::Hash hash;               // of its values
    std::uint32_t resource = 0;  // a ColumnData
    std::uint64_t first = 0;     // its first number there
    Width width = Width::Single;
  };
  Part part(std::uint32_t column, std::uint32_t k) const;
  /// Whether all its values there are 0; of a sampled column.
  bool zero(std::uint32_t column, std::uint32_t k) const { return slice(columns_[column], k).zero; }
  std::uint32_t number(std::uint32_t row) const { return numbers_.empty() ? row : numbers_[row]; }
  bool there(std::uint32_t row, Moment m) const { return samples() == 0 || place(m.k, row) != kNone; }
  /// The values of a Constant or a Sampled column at a row that is there, as many as it is wide.
  void value(std::uint32_t column, std::uint32_t row, Moment m, std::span<double> out) const;

  struct Numbers {  // a ColumnData's
    const float* f = nullptr;
    const double* d = nullptr;
    const std::uint16_t* h = nullptr;
    std::uint32_t resource = 0;
    double operator[](std::size_t i) const { return f ? double(f[i]) : d ? d[i] : double(half_value(h[i])); }
  };
  std::uint32_t samples() const { return samples_; }
  /// The numbers of sample k of a column that has every row, or of a constant one: each row's after another.
  Numbers sample(std::uint32_t column, std::uint32_t k) const;

  /// What decides the values of such a column at a moment, and nothing else: the constants, or the values of the samples it
  /// lies between and its share of the way. An edit of one sample changes the keys beside it alone, and where nothing
  /// is mixed the way does not count. Two columns with one key hold equal values. Where rows come or go between two samples
  /// the way counts even if no row that stays changes: more than is needed, never less.
  ir::Hash key(std::uint32_t column, Moment m) const;
  /// The same of which rows there are.
  ir::Hash rows_key(Moment m) const;
  ir::Hash numbers_key() const { return numbers_key_; }

 private:
  struct Column {
    schema::ColumnKind kind;
    std::uint32_t width, rate;
    std::uint32_t sampled = kNone;  // its place among the sampled ones
    Numbers constant;
    ir::Hash constant_key;
  };
  struct Entry {  // a TableSamples
    std::uint32_t first = 0;               // its first sample
    bool all = true;                       // every row is there
    std::span<const std::uint32_t> list;   // else those that are
    ir::Hash rows_key;
    std::vector<Numbers> values;  // by sampled column
  };
  /// One sample of a sampled column: the hash of its values, and whether all are 0. Worked out when first asked.
  struct Slice {
    ir::Hash hash;
    bool zero = false;
  };
  RowTable(const RowSource& source, const PackageResources& resources);
  const Entry& entry(std::uint32_t k) const;
  /// Where row `row` stands in sample k, or kNone.
  std::uint32_t place(std::uint32_t k, std::uint32_t row) const;
  Slice slice(const Column& c, std::uint32_t k) const;

  std::uint32_t rows_ = 0, samples_ = 0;
  std::int64_t step_ = 0;
  std::span<const std::uint32_t> numbers_;
  ir::Hash numbers_key_;
  std::vector<Column> columns_;
  std::vector<Entry> entries_;
  struct Kept {
    std::mutex lock;
    std::map<std::pair<std::uint32_t, std::uint32_t>, Slice> slices;  // by sampled column and sample
  };
  std::unique_ptr<Kept> kept_ = std::make_unique<Kept>();
};

/// Every table of a package, with its columns' formulas.
class RowTables {
 public:
  /// Of a package that passed the checks; `graph` is package_graph's. An error for one that has not.
  static std::optional<RowTables> open(const schema::ScenePackage& package, const Graph& graph, const PackageResources& resources,
                                       std::string& error);

  /// An instant of the scene: its time, and the value of every read there (Point::reads).
  struct Instant {
    std::int64_t flicks = 0;
    std::span<const double> reads;
  };

  const RowTable* table(std::uint32_t node) const;
  /// Where the instant lies along the table's samples.
  RowTable::Moment moment(std::uint32_t node, const Instant& at) const;
  /// The values of any column at a row, as many as it is wide; false where there is no such row or it is not there.
  bool value(std::uint32_t node, std::uint32_t column, std::uint32_t row, const Instant& at, std::span<double> out) const;
  /// What decides the values of a column at every row, a formula's by its graph, its time where it has it, and what it reads.
  ir::Hash key(std::uint32_t node, std::uint32_t column, const Instant& at) const;
  /// What decides which rows are there.
  ir::Hash rows_key(std::uint32_t node, const Instant& at) const;

 private:
  struct Leaf {
    enum class Kind : std::uint8_t { Time, Read, Column, Table } kind;
    std::uint32_t index = 0;  // Read, Column: the composition's
    ir::Hash hash;            // Table: a sampled function's
  };
  struct Formula {
    std::shared_ptr<const Program> program;
    ir::Hash graph;  // of its own part, whatever else the scene holds
    std::vector<Leaf> leaves;
    bool numbers = false;  // it reads the author's number of the row
  };
  struct Held {
    std::unique_ptr<RowTable> rows;
    std::vector<std::optional<Formula>> formulas;  // by column
    std::vector<schema::ColumnKind> kinds;
    std::vector<std::uint32_t> widths;
    std::shared_ptr<const Program> along;  // sample_time's
  };
  struct Values;   // what a formula's Column leaves read
  struct Working;  // of one instant: what was worked out for it already, since several leaves lead to one column
  bool value(std::uint32_t node, std::uint32_t column, std::uint32_t row, Working& w, std::span<double> out) const;
  ir::Hash key(std::uint32_t node, std::uint32_t column, Working& w) const;

  std::map<std::uint32_t, Held> tables_;
  std::vector<schema::ColumnReadT> reads_;
};

}  // namespace palladion::eval
