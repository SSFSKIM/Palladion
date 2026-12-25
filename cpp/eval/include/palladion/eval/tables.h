// Tables of rows (package.fbs Table): what a package may state of one, and what a row holds at an instant. This is the
// definition of a table's values, in 64 bits, for one row at a time: what a label or a camera that follows a row reads,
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
#include <utility>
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
/// Composition.column_reads, and the Column leaves of columns' formulas: that each reads a column there is, that one without
/// a row stands in a formula of its own table, and that no column is worked out from itself. `graph` is a valid one's.
bool check_column_reads(const schema::ScenePackage& package, const Graph& graph, ir::Diagnostics& diagnostics);
/// What is wrong with the resources of a table, the first thing found; empty for none.
std::string table_data_problem(const schema::Table& table, const PackageResources& resources);

/// The constants and samples of a table. It keeps views of the package's resources, which outlive it.
class RowTable {
 public:
  /// Of a table that passed check_tables and table_data_problem.
  RowTable(const schema::Table& table, const PackageResources& resources);

  /// Where a moment lies along the samples: at sample k, or on the way from k to the next, `share` of it.
  struct Moment {
    std::uint32_t k = 0;
    double share = 0;  // 0 at k itself, before the first sample and after the last
  };
  /// The moment `flicks` along the samples.
  Moment at(std::int64_t flicks) const;

  std::uint32_t rows() const { return rows_; }
  std::uint32_t samples() const { return samples_; }
  std::uint32_t number(std::uint32_t row) const { return numbers_.empty() ? row : numbers_[row]; }
  bool there(std::uint32_t row, Moment m) const { return samples() == 0 || place(m.k, row) != kNone; }
  /// The values of a Constant or a Sampled column at a row that is there, as many as it is wide.
  void value(std::uint32_t column, std::uint32_t row, Moment m, std::span<double> out) const;

  /// What decides the values of such a column at a moment, and nothing else: the constants, or the values of the samples it
  /// lies between and its share of the way. An edit of one sample changes the keys beside it alone, and where nothing
  /// is mixed the way does not count. Two columns with one key hold equal values. Where rows come or go between two samples
  /// the way counts even if no row that stays changes: more than is needed, never less.
  ir::Hash key(std::uint32_t column, Moment m) const;
  /// The same of which rows there are.
  ir::Hash rows_key(Moment m) const;
  ir::Hash numbers_key() const { return numbers_key_; }

  // What a GPU is given of it, in 32 bits: the constants, or a sample, of a column, and which rows a sample has.
  bool all_there(std::uint32_t k) const { return samples_ == 0 || entry(k).all; }
  bool ever_absent() const;  // a sample lacks a row
  std::span<const std::uint32_t> numbers() const { return numbers_; }  // empty: 0, 1, 2, ...
  bool sampled(std::uint32_t column) const { return columns_[column].sampled != kNone; }
  std::uint32_t rate(std::uint32_t column) const { return columns_[column].rate; }
  /// Where a Place column's values are counted from in 32 bits: the middle of all that it ever holds, to the nearest 64;
  /// 0 for any other's.
  const std::array<double, 3>& origin(std::uint32_t column) const { return columns_[column].origin; }
  /// The values of a sample of a column, or of its constants, less its origin, a row that is there after another.
  /// A constant column's one part is that of any `k`.
  std::size_t part_size(std::uint32_t column, std::uint32_t k) const;  // how many numbers
  void part(std::uint32_t column, std::uint32_t k, std::span<float> out) const;
  ir::Hash part_key(std::uint32_t column, std::uint32_t k) const;
  /// Of a sample that lacks rows, where each stands in it: for every 32 rows their bits and how many are there before them.
  std::size_t places_size() const { return 2 * ((std::size_t(rows_) + 31) / 32); }
  void places(std::uint32_t k, std::span<std::uint32_t> out) const;
  ir::Hash places_key(std::uint32_t k) const { return entry(k).places_key; }
  double seconds() const;  // from one sample to the next
  std::int64_t last() const { return samples_ ? step_ * std::int64_t(samples_ - 1) : 0; }  // the last sample's flicks

 private:
  struct Numbers {  // a ColumnData's
    const float* f = nullptr;
    const double* d = nullptr;
    double operator[](std::size_t i) const { return f ? double(f[i]) : d[i]; }
  };
  struct Column {
    schema::ColumnKind kind;
    std::uint32_t width, rate;
    std::uint32_t sampled = kNone;  // its place among the sampled ones
    Numbers constant;
    ir::Hash constant_key;
    std::array<double, 3> origin{};
  };
  struct Entry {  // a TableSamples
    std::uint32_t first = 0;               // its first sample
    bool all = true;                       // every row is there
    std::span<const std::uint32_t> list;   // else those that are
    ir::Hash rows_key, places_key;         // of the list; and of what places() makes of it
    std::vector<Numbers> values;  // by sampled column
  };
  /// One sample of a sampled column: the hash of its values, and whether all are 0. Worked out when first asked.
  struct Slice {
    ir::Hash hash;
    bool zero = false;
  };
  const Entry& entry(std::uint32_t k) const;
  std::uint32_t present(const Entry& e) const { return e.all ? rows_ : std::uint32_t(e.list.size()); }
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

/// What decides the rows that a Copies or a Lines draws, beside the tables' own numbers: the expressions of every column that
/// it needs, of what a Copies' surfaces have by the row and of its tables' times, and those tables.
struct RowSources {
  std::vector<std::uint32_t> outputs;
  std::vector<std::uint32_t> tables;
};
RowSources row_sources(const schema::Composition& comp, const Graph& graph, std::uint32_t node);

/// What has to be worked out for every row, and in which order, so that some columns have values: for who works out all
/// rows at once, on a GPU.
struct RowPlan {
  struct Value {
    enum class Of : std::uint8_t {
      Row,      // the row itself, where it is there
      Number,   // the author's number of it
      Stored,   // a Constant or a Sampled column
      Formula,
    } of = Of::Row;
    std::uint32_t table = 0, column = 0;  // the column of Stored and Formula
    std::uint32_t rows = 0, width = 1;
    schema::ColumnKind kind = schema::ColumnKind::Whole;
    // Of a formula: its graph, whose Param 0 is the row, whose Time and Read leaves are `leaves` in their order, and whose
    // Column leaves name one of `uses`, a component of an earlier value.
    std::shared_ptr<const Graph> graph;
    std::vector<std::uint32_t> outputs;
    std::vector<std::uint32_t> leaves;  // a read of the composition, or kNone for time
    struct Use {
      std::uint32_t value = 0, component = 0;
      bool operator==(const Use&) const = default;
    };
    std::vector<Use> uses;
    std::uint32_t itself = kNone;  // the value that is not a number where the row is not there; none: every row always is
    std::uint32_t after = 0;       // how many formulas stand before it, one behind the other
  };
  std::vector<Value> values;           // each after what it uses
  std::vector<std::uint32_t> wanted;   // by what was asked for
};

/// Where a copy stands and which child it is: values of a RowPlan, kNone for none.
struct Placing {
  std::uint32_t place = kNone, turn = kNone, size = kNone, shown = kNone, which = kNone;
  std::uint32_t itself = kNone;     // not a number where the row is not there; none: every row always is
  std::uint32_t children = 1;
  std::array<double, 3> origin{};   // what a stored place is counted from in 32 bits: a formula's from 0
};
/// What copies need worked out for every row of their table, the same all through the scene (package.fbs Copies).
struct RowAsk {
  RowPlan plan;
  std::uint32_t table = 0;
  /// Where a copy stands and which child it is. Without it what was wanted is kept as it is.
  using Placing = eval::Placing;
  std::optional<Placing> placing;
};
class RowTables;
/// What a frame asks of it.
struct RowWork {
  std::shared_ptr<const RowAsk> ask;
  std::shared_ptr<const RowTables> tables;
  std::uint32_t steps = 1;                  // of the shutter; 1 where nothing changes within it
  std::vector<std::uint32_t> of;            // the tables that the plan's values are of
  std::vector<RowTable::Moment> moments;    // step after step, where each of them lies
  std::vector<float> leaves;                // step after step, the leaves of the plan's formulas in their order
  ir::Hash hash;                            // of all that decides the result, and nothing else
  RowTable::Moment moment(std::uint32_t step, std::uint32_t table) const;
};

/// Every table of a package, with its columns' formulas. What a copied surface has by the copy's row is one more column of
/// the table, after its own.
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

  /// The column that holds a property of a copied surface that each copy has its own of, of its Copies' table; kNone where it
  /// is one for all.
  std::uint32_t own(std::uint32_t node, schema::PropertyId property) const;
  /// `wanted`: tables and columns.
  /// `itself`: beside those, the row itself of this table (Of::Row), the last wanted.
  RowPlan plan(std::span<const std::pair<std::uint32_t, std::uint32_t>> wanted, std::uint32_t itself = kNone) const;
  /// What a Copies needs for its places, `children` of its children being content; and to keep some columns of a table.
  RowAsk placing(const schema::Copies& copies, std::uint32_t children) const;
  RowAsk keeping(std::uint32_t table, std::span<const std::uint32_t> columns) const;
  /// `ask` at the instants of a shutter's steps.
  static RowWork work(std::shared_ptr<const RowTables> tables, std::shared_ptr<const RowAsk> ask, std::span<const Instant> steps);
  schema::ColumnKind kind(std::uint32_t node, std::uint32_t column) const { return tables_.at(node).kinds[column]; }
  std::uint32_t width(std::uint32_t node, std::uint32_t column) const { return tables_.at(node).widths[column]; }

 private:
  friend class RowWorking;
  struct Leaf {
    enum class Kind : std::uint8_t { Time, Read, Column, Table } kind;
    std::uint32_t index = 0;  // Read, Column: the composition's
    ir::Hash hash;            // Table: a sampled function's
  };
  struct Formula {
    std::shared_ptr<const Program> program;
    ir::Hash graph;  // of its own part, whatever else the scene holds
    std::shared_ptr<const Graph> part;  // it: the index of a leaf is its place in `leaves`
    std::vector<std::uint32_t> outputs;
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
  std::map<std::pair<std::uint32_t, schema::PropertyId>, std::uint32_t> own_;
};

/// RowTables::work step by step, for who has a step's reads only while it stands at that step. One step at least.
class RowWorking {
 public:
  RowWorking(std::shared_ptr<const RowTables> tables, std::shared_ptr<const RowAsk> ask);
  void step(const RowTables::Instant& at);
  RowWork done();  // once

 private:
  RowWork made_;
  std::vector<ir::Hash> keys_;
};

}  // namespace palladion::eval
