// Tables of rows (package.fbs Table), and the grids that are tables of their places (SampledField): what a package may state
// of one, and what a row holds at an instant. This is the definition of a table's values, in 64 bits, for one row at a time: what a label or a camera that follows a row reads,
// and what the GPU's own mixing of every row is tested against.
#pragma once
#include <array>
#include <bit>
#include <cstdint>
#include <functional>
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

namespace palladion::scene { struct FrameTexture; }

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

/// The smaller copies beside a grid's numbers in its texture, for who reads the mean over many places: in level l a number for
/// each 2^l x 2^l places, the mean of those that are there, up to one for them all. The levels follow one another below the
/// numbers, or to the right of them where the grid is higher than wide. shaders/package/palladion/shader.slang and
/// shaders/fields/held.slang have the same.
struct GridCopies {
  std::uint32_t levels = 0;             // 0: none, where the grid has three axes, is a single place, or has no room for them
  std::uint32_t width = 1, height = 1;  // the texture's then, the numbers and their copies

  static GridCopies of(const GridTexture& grid);
  /// Where level `l`, 1 or more, begins: along the side on which they follow one another, `n` places long.
  static std::uint32_t along(std::uint32_t n, std::uint32_t l) {
    const std::uint32_t whole = std::bit_ceil(n);  // of which level l, (n - 1 >> l) + 1 long, has whole >> l
    return whole - (2 * whole >> l);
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
  /// The same at every row, one after another: not a number where it is not there.
  void values(std::uint32_t column, Moment m, std::span<double> out) const;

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

  // What a GPU is given of it, in 32 bits: the constants, or a sample, of a column, and which rows a sample has.
  bool all_there(std::uint32_t k) const { return samples_ == 0 || entry(k).all; }
  bool ever_absent() const;  // a sample lacks a row
  std::span<const std::uint32_t> numbers() const { return numbers_; }  // empty: 0, 1, 2, ...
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
  std::int64_t last() const { return samples_ ? step_ * std::int64_t(samples_ - 1) : 0; }  // the last sample's flicks

 private:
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
  RowTable(const RowSource& source, const PackageResources& resources);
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

/// What decides the rows that a Copies, a Lines or a Cloud draws, beside the tables' own numbers: the expressions of every column that
/// it needs, of what a Copies' surfaces have by the row and of its tables' times, and those tables. Not `worn`: only where a Copies'
/// copies are, and which there are.
struct RowSources {
  std::vector<std::uint32_t> outputs;
  std::vector<std::uint32_t> tables;
  bool sampled = false;  // one of those columns is by samples
};
/// Without `looks`: of where the rows are, how large, which show and what each is, and of nothing that its surfaces have by the row.
RowSources row_sources(const schema::Composition& comp, const Graph& graph, std::uint32_t user, bool looks = true);

class GridField;
/// A column of a SampledField that the kernel reads at a place that differs from point to point or row to row, and one moment.
struct KernelField {
  std::uint32_t node = kNone, column = kNone;
  std::uint32_t moment = kNone;               // the output that is the moment, of a Sampled column
  std::uint32_t first = 0, textures = 1;      // of the kernel's: the first, as many or all of scene::kFieldTextures
  std::uint32_t share = kNone;                // which leaf is the share of the way between its two samples
  std::shared_ptr<const GridField> field;
};
inline constexpr std::uint32_t kShareLeaf = 0x40000000u;  // | the place in the kernel's fields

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
    ir::Hash name;                      // of the graph and the outputs, by which its kernel is found
    std::vector<std::uint32_t> leaves;  // a read of the composition, kNone for time, kAhead | an output of `ahead`, or kShareLeaf | a field
    static constexpr std::uint32_t kAhead = 1u << 31;
    std::shared_ptr<const Program> ahead;  // what one number says for every row, worked out on the CPU in 64 bits
    struct Fields {
      std::vector<KernelField> reads;
      std::shared_ptr<const Program> moments;  // seconds along the sampled fields, one moment for all rows
      std::uint32_t first = 0;                // texture of this formula in the step
    };
    std::shared_ptr<const Fields> fields;
    bool made = false;  // this value reads a shader-made field, itself or through another column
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
  std::uint32_t textures = 0;          // per step, in the order of values
  bool made = false;                   // a shader makes at least one
  std::string error;                   // where a field cannot be read by a kernel
  bool needs_card(std::uint32_t table, std::uint32_t column) const;
};

/// Where a copy stands and which child it is: values of a RowPlan, kNone for none.
struct Placing {
  std::uint32_t place = kNone, turn = kNone, size = kNone, shown = kNone, which = kNone;
  std::uint32_t itself = kNone;     // not a number where the row is not there; none: every row always is
  std::uint32_t children = 1;
  std::array<double, 3> origin{};   // what a stored place is counted from in 32 bits: a formula's from 0
  // When a stored column assigns a fixed child to each row: in each child's order, which rows those
  // are in the table. A row may still be hidden at any step. Empty for the identity or a changing choice.
  struct Selection {
    std::vector<std::uint32_t> rows;
    ir::Hash hash;
  };
  std::vector<Selection> selected;
};
/// What copies need worked out for every row of their table, the same all through the scene (package.fbs Copies).
struct RowAsk {
  RowPlan plan;
  std::uint32_t table = 0;
  /// Where a copy stands and which child it is. Without it what was wanted is kept as it is.
  using Placing = eval::Placing;
  std::optional<Placing> placing;
  /// Of what is kept as it is: which of the plan's `wanted` is a place counted from `origin`, kNone for none.
  std::uint32_t counted = kNone;
  std::array<double, 3> origin{};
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
  std::shared_ptr<const std::vector<scene::FrameTexture>> textures;  // likewise, kept by the writer; step() keys them by value
  bool finite = true;                       // every texture maker's inputs, before equal steps were folded
  ir::Hash hash;                            // of all that decides the result, and nothing else
  RowTable::Moment moment(std::uint32_t step, std::uint32_t table) const;
};

/// Which form each copy has, where what makes the forms of the things that are copied reads the copy's row (copies.h form_values_below):
/// copies whose rows say the same there have one form together, of each of the things. Form k is that of row `rows[k]`, and row r has form
/// `of_row[r]`; where both are empty, as where the numbers change with the time, form k is row k's.
struct RowForms {
  std::shared_ptr<const RowAsk> values;  // the columns that are read, in this order
  std::vector<std::uint32_t> columns;
  struct Use {
    std::uint32_t value = 0, component = 0;  // which of those wanted, and which of its numbers
    bool operator==(const Use&) const = default;
  };
  std::uint32_t count = 0;
  std::vector<std::uint32_t> rows, of_row;
  ir::Hash hash;  // of which form each row has
};

/// Every table of a package, with its columns' formulas. What a copied node has by the copy's row is one more column of the
/// table, after its own.
class RowTables {
 public:
  /// Of a package that passed the checks; `graph` is package_graph's. An error for one that has not.
  static std::optional<RowTables> open(const schema::ScenePackage& package, const Graph& graph, const PackageResources& resources,
                                       std::string& error);

  /// An instant of the scene: its time, the value of every read there (Point::reads), and of each table, in the order of
  /// `nodes`, the seconds along its samples: its node's SampleTime. Without those each is at the scene's time.
  struct Instant {
    std::int64_t flicks = 0;
    std::span<const double> reads;
    std::span<const double> along;
    double trial = -1;  // only for trying material shaders: where in [0, 1] to sample a made field's stated range
  };

  /// The tables' nodes, ascending.
  const std::vector<std::uint32_t>& nodes() const { return nodes_; }

  const RowTable* table(std::uint32_t node) const;
  /// Where the instant lies along the table's samples.
  RowTable::Moment moment(std::uint32_t node, const Instant& at) const;
  /// The values of any column at a row, as many as it is wide; false where there is no such row or it is not there.
  bool value(std::uint32_t node, std::uint32_t column, std::uint32_t row, const Instant& at, std::span<double> out) const;
  /// The same at every row, one after another, worked out a row at a time: not a number where it is not there.
  void values(std::uint32_t node, std::uint32_t column, const Instant& at, std::span<double> out) const;
  /// take(row, values) of every row that is there: of these columns, one after another.
  void each(std::uint32_t node, std::span<const std::uint32_t> columns, const Instant& at, const std::function<void(std::uint32_t, std::span<const double>)>& take) const;
  /// The values of a program that reads rows it names, whoever's it is.
  void evaluate(const Program& program, const Instant& at, std::span<double> out) const;
  /// What decides the values of a column at every row, a formula's by its graph, its time where it has it, and what it reads.
  ir::Hash key(std::uint32_t node, std::uint32_t column, const Instant& at) const;
  /// What decides which rows are there.
  ir::Hash rows_key(std::uint32_t node, const Instant& at) const;

  /// The column that holds a property of a copied node that each copy has its own of, or the ShaderElement of a value of a
  /// copied surface's shader, of its Copies' table; kNone where it is one for all.
  std::uint32_t own(std::uint32_t node, schema::PropertyId property) const;
  /// The column that has, for each row of `table`, what a value that a copy's form reads (copies.h form_values) is there, and which of
  /// its numbers it is: the column that it names, or one more after the table's own, as of a property.
  std::pair<std::uint32_t, std::uint32_t> read_as(std::uint32_t table, std::uint32_t graph_node) const;
  /// The forms that the copies for the rows of `table` have by these values, nodes of the graph.
  RowForms forms(std::uint32_t table, std::span<const std::uint32_t> values) const;
  /// What each of some of those values is of it.
  std::vector<RowForms::Use> uses(const RowForms& forms, std::uint32_t table, std::span<const std::uint32_t> values) const;
  /// `wanted`: tables and columns.
  /// `itself`: beside those, the row itself of this table (Of::Row), the last wanted.
  RowPlan plan(std::span<const std::pair<std::uint32_t, std::uint32_t>> wanted, std::uint32_t itself = kNone, bool kernel = false) const;
  /// What a Copies needs for its places, `children` of its children being content; and to keep some columns of a table.
  RowAsk placing(const schema::Copies& copies, std::uint32_t children) const;
  /// `place`: which of `columns` is a place to be counted from its table's origin (RowTable::origin), a formula's from 0.
  RowAsk keeping(std::uint32_t table, std::span<const std::uint32_t> columns, std::uint32_t place = kNone) const;
  /// `ask` at the instants of a shutter's steps.
  static RowWork work(std::shared_ptr<const RowTables> tables, std::shared_ptr<const RowAsk> ask, std::span<const Instant> steps);
  bool stored(std::uint32_t node, std::uint32_t column) const { return !tables_.at(node).formulas[column]; }  // constants or samples
  schema::ColumnKind kind(std::uint32_t node, std::uint32_t column) const { return tables_.at(node).kinds[column]; }
  std::uint32_t width(std::uint32_t node, std::uint32_t column) const { return tables_.at(node).widths[column]; }

 private:
  friend class RowWorking;
  friend class RowColumns;  // cpp/eval/src/row_columns.h
  struct Leaf {
    enum class Kind : std::uint8_t { Time, Read, Column, Table, Ahead } kind;
    std::uint32_t index = 0;  // Read, Column: the composition's; Table: the graph's own name of it; Ahead: the output of `ahead`
    ir::Hash hash;            // Table: a sampled function's
  };
  struct Formula {
    std::shared_ptr<const Program> program;
    ir::Hash graph;  // of its own part, whatever else the scene holds
    std::vector<std::uint32_t> functions;  // the package's resource of each of `part`'s contents, its sampled functions
    std::shared_ptr<const Graph> part;  // it: the index of a leaf is its place in `leaves`
    std::vector<std::uint32_t> outputs;
    std::vector<Leaf> leaves;
    std::shared_ptr<const Program> ahead;  // of the moment alone, its leaves of Kind::Ahead (scales.h without_scales)
    bool numbers = false;  // it reads the author's number of the row
  };
  struct Held {
    std::unique_ptr<RowTable> rows;
    std::vector<std::optional<Formula>> formulas;  // by column
    std::vector<schema::ColumnKind> kinds;
    std::vector<std::uint32_t> widths;
    std::uint32_t nth = 0;  // among `nodes`
  };
  struct Values;   // what a formula's Column leaves read
  struct Working;  // of one instant: what was worked out for it already, since several leaves lead to one column
  bool value(std::uint32_t node, std::uint32_t column, std::uint32_t row, Working& w, std::span<double> out) const;
  ir::Hash key(std::uint32_t node, std::uint32_t column, Working& w) const;

  std::map<std::uint32_t, Held> tables_;
  std::vector<std::uint32_t> nodes_;
  std::vector<schema::ColumnReadT> reads_;
  std::map<std::uint32_t, std::shared_ptr<const FieldReading>> fields_;
  std::map<std::pair<std::uint32_t, schema::PropertyId>, std::uint32_t> own_;
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::pair<std::uint32_t, std::uint32_t>> read_;  // by table and node of the graph
};
/// The instant at which a node's rows are asked for, `along` the node's own (EvaluatedNode::along), none where no sample is in them.
inline RowTables::Instant rows_at(std::int64_t flicks, std::span<const double> reads, const std::shared_ptr<const std::vector<double>>& along) {
  return {flicks, reads, along ? std::span<const double>(*along) : std::span<const double>{}};
}

/// RowTables::work step by step, for who has a step's reads only while it stands at that step. One step at least.
class RowWorking {
 public:
  RowWorking(std::shared_ptr<const RowTables> tables, std::shared_ptr<const RowAsk> ask);
  bool reads_fields() const { return made_.ask->plan.textures != 0; }
  /// `bind` appends a field's textures to the frame and returns their hash.
  void step(const RowTables::Instant& at, const std::function<ir::Hash(const KernelField&, RowTable::Moment)>& bind = {});
  RowWork done();  // once

 private:
  RowWork made_;
  std::vector<ir::Hash> keys_;
};

}  // namespace palladion::eval
