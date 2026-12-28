// Lowering ExprIR for the GPU (C1 FD4, FD11; contract Y7).
//
// The lowering table is K8's half of FD4's two tables: one row per ExprOp, keyed by the
// operation table's ids (palladion/eval/expr_ops.h), with the op's tape opcode and its
// SPIR-V and MSL forms. The emitters and the tape compiler read their per-op
// instruction from it; a test fails when an op of the operation table has no complete
// row here. Adding an op means adding its row in both tables.
//
// `lower` is the analysis both evaluators share: the live part of a graph, its scopes
// (the top level and one per run of a loop body: loops stay loops, never unrolled),
// which tangents of each value may be non-zero (so a zero tangent costs nothing), the
// leaf slots, the hoisted constants, and the structure key. Two graphs with one
// structure key differ only in their constants: a compiled kernel is keyed by it and
// reads its constants from a buffer, so a constant-only edit compiles nothing.
// Constants are hoisted per use, not per node: the graph hash-conses equal constants into
// one node, so an edit that makes a shared constant two (2u, 2v to 2u, 3v) or two equal
// ones one changes the graph's nodes but not the structure. (An edit that splits or merges
// a hash-consed subtree with operations in it, 2u used twice becoming 2u and 3u, is a
// structural edit.)
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/ir/hash.h"

namespace palladion::render::expr {

using eval::ExprOp;
using eval::kNone;

/// Domain parameters a pre-pass binds: Param 0 is u, Param 1 is v. A kernel of three is of a place in space, x, y and z, and
/// says where it goes (abi.h, kModePlaces).
inline constexpr std::uint32_t kMaxParams = 3;
/// What a value is differentiated by: u and v, or two ways across a point's normal.
inline constexpr std::uint32_t kMaxTangents = 2;

// ------------------------------------------------------------------ the lowering table

/// Tape opcodes (tape.h). Computational ops keep their ExprOp id; the rest are the
/// tape's own.
enum class TapeOp : std::uint8_t {
  Const = 0,       // dst = f32 bits in a
  Leaf = 1,        // dst = leaves[leafBase + a] (Time and Read)
  Param = 2,       // dst = parameter a, tangent a seeded with 1
  // 3 .. 33, 39 (Mod), 40 (Sampled) and 44 (Random): the ExprOp with that id, operands in registers a, b, c.
  // Sampled: its argument in register a, its column's header (columns.h) at word b of the tape.
  LoopIndex = 34,  // dst = float(counter[a])
  LoopBegin = 36,  // counter[b] = 0; if a (trip count) is 0, jump to c
  Mov = 60,        // dst = register a, every channel
  LoopEnd = 61,    // ++counter[a]; if counter[a] < c, jump to b
  Out = 62,        // output dst (0, 1, 2 = x, y, z) = register a
  None = 255,      // the op needs no instruction (its value is a register already held), or has no
                   // form in a surface's kernel (a CpuOnly row)
};

/// How an op appears in SPIR-V.
enum class SpirvForm : std::uint8_t {
  Leaf,       // a load or a bound value (constant buffer, leaf buffer, parameter, loop counter)
  Core,       // one core instruction, `spirv` its opcode
  Glsl,       // one GLSL.std.450 extended instruction, `spirv` its number
  Composite,  // a short sequence of instructions (the row's `note` says which)
  Control,    // structured control flow or a variable (loops)
  CpuOnly,    // no form in a surface's kernel: `lower` refuses a graph whose live part holds it (`note` says why)
};

struct LowerRow {
  ExprOp op;
  std::string_view name;   // the schema's enum name, as the operation table's row
  TapeOp tape;
  SpirvForm spirv_form;
  std::uint16_t spirv;     // Core: opcode; Glsl: extended instruction; otherwise 0
  std::string_view msl;    // the MSL operator or function, or the construct
  std::string_view note;   // what Composite and Control rows expand to
};

/// Every op, in id order: `lowering_table()[id].op == id`.
std::span<const LowerRow> lowering_table();
/// The row of an op id, or null when the id has none (the joined test's failure).
const LowerRow* find_lowering(std::uint32_t id);

// ------------------------------------------------------------------ the analysis

/// A scope: the top level, or one run of a loop body inside its enclosing scope.
struct Scope {
  std::uint32_t loop = kNone;    // the Loop node (graph index) whose body this is; kNone at the top
  std::uint32_t parent = kNone;  // the enclosing scope
  std::uint32_t depth = 0;       // loops enclosing the body (1 for a body at the top)
  std::vector<std::uint32_t> nodes;  // graph indices evaluated here, operands first (lightest_order)
  /// Per graph node: whether it is evaluated in this scope.
  std::vector<std::uint8_t> member;
  /// Per graph node evaluated here: tangent t may be non-zero where bit t is set.
  std::vector<std::uint8_t> tangents;
  /// Per Loop node evaluated here: the scope of its body.
  std::vector<std::uint32_t> body;
  /// For a body: per state, the tangents its value may carry (init or any update).
  std::vector<std::uint8_t> state_tangents;
};

/// What a Sampled node reads: one component of a table. It is data, as a constant is: surfaces that differ only in their
/// tables, in how many samples those have or in the component that they read share a kernel (columns.h has the words).
struct Column {
  std::shared_ptr<const eval::SampledTable> table;
  std::uint32_t component = 0;
  std::uint32_t domain = 0;  // the first column of the same table, whose samples lie at the same places
};

struct Lowered {
  eval::Graph graph;
  std::vector<std::uint32_t> outputs;      // x, y, z; of rows, as many as the column is wide
  std::uint32_t params = 1;                // 1 (curve), 2 (surface) or 3 (of a place); of rows none
  std::uint32_t tangents() const { return params < kMaxTangents ? params : kMaxTangents; }
  bool rows = false;                       // of the rows of a table (rows.h)
  std::uint32_t formed = 0;                // of a place, in as many forms as rows of a table say: how many values of a row it reads (abi.h)
  std::uint32_t arguments = 0;             // of a formula of a place, how many numbers it is a formula of; else 0
  std::vector<Scope> scopes;               // scopes[0] is the top level
  /// Per graph node: Time and Read nodes, their leaf slot (their order
  /// among the graph's leaf nodes, KernelGeometry.params' order); else kNone.
  std::vector<std::uint32_t> leaf_slot;
  std::uint32_t leaf_count = 0;
  /// Each use of a constant: its index in `constants`, by (consumer node, operand),
  /// operands a, b, c as 0, 1, 2 and args[j] as 3 + j; an output's as (kNone, output).
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::uint32_t> const_uses;
  std::vector<float> constants;            // f32 values per use (a Bool constant is 0 or 1)
  std::vector<Column> columns;             // one per live Sampled node, in node order
  std::vector<std::uint32_t> column_of;    // per graph node: a Sampled node's index in `columns`; else kNone
  std::vector<std::uint8_t> divided;       // per graph node: divided_again
  std::uint32_t max_depth = 0;             // deepest loop nesting
  std::uint32_t textures = 0;              // it reads those below, by their place in a step (eval::kFetch); no old pre-pass has any
  ir::Hash structure;                      // the structure key

  /// The scope a value is read from inside `scope`: its own if evaluated there, else the top.
  std::uint32_t home(std::uint32_t scope, std::uint32_t node) const {
    return scopes[scope].member[node] ? scope : 0;
  }
  std::uint8_t tangents_of(std::uint32_t scope, std::uint32_t node) const {
    return scopes[home(scope, node)].tangents[node];
  }
};

/// Lowers what `outputs` (three graph nodes, the position x, y, z) reach, with `params`
/// domain parameters (1 to 3). Fails, naming the node, on an invalid graph, an output
/// that is not F64 or depends on a loop variable outside its loop, a Param at or
/// above `params`, or a Sampled node whose table is not bound or has more than 2^24 samples.
/// A graph of three may have Column leaves without a row (Lowered::formed); a tape of such a one is refused.
std::optional<Lowered> lower(const eval::Graph& graph, std::span<const std::uint32_t> outputs, std::uint32_t params,
                             std::string& error);

/// The nodes of a scope in an order in which few of their values are held at once: `lower` leaves every scope in it unless the
/// tape would need more registers so, and the kernels and the tape work a formula out in one order. The graph's own has all of one output before the next, and what both
/// read is held meanwhile: of a sum of a hundred waves six hundred numbers, where a card has 255 registers and the tape 64. It
/// is the graph's own order where none that is tried holds less, and depends on nothing but the graph. Every operation of a
/// scope is pure, whatever its place, so a formula's values are the same in any order.
std::vector<std::uint32_t> lightest_order(const Lowered& lowered, std::uint32_t scope);
/// How many numbers a scope's nodes hold at once at most, in the order that they are in, tangents counted.
std::uint64_t held_at_once(const Lowered& lowered, std::uint32_t scope);

/// Per graph node: whether what its value is off by may be made visible again, by a quotient, a power, a logarithm or an arctangent
/// of two. There a sine, a tangent and a sinh, and the slopes of a cosine and a cosh, are worked out to their last digits near 0,
/// where a card's own are 0 or have lost them: `sin(r) / r` has a hole at a ripple's middle otherwise. That costs a sea of waves
/// a twentieth of its frame, and what a card is off by is far below anything that a plain sum shows, so elsewhere the card's own
/// stands. It goes by what a structure says alone, since surfaces of one structure share a kernel: that a divisor is a constant
/// counts, and which one doesn't, so every power may be a negative one.
std::vector<std::uint8_t> divided_again(const Lowered& lowered);

/// Whether its derivatives say more of the shape that is meant than the normals at a grid's corners. Not where it reads
/// samples along the surface (Sampled, at a place that u or v changes): between two of them it goes straight, and its slope is
/// that line's or a blend of the samples' own. One that reads them at a time alone is as any other. Nor where it reads a field
/// from point to point, which is such a grid too, whose textures the evaluator of its points alone is given.
bool slopes_are_meant(const Lowered& lowered);

/// Lowers a column that is worked out for every row (eval/tables.h RowPlan): 1 to 4 outputs, Param 0 the row, and Column
/// leaves by the index of a value used (rows.h Use).
std::optional<Lowered> lower_rows(const eval::Graph& graph, std::span<const std::uint32_t> outputs, std::string& error);

/// Lowers a formula of a place, which a package's shader asks where it likes (package.fbs ShaderFormula): 1 to 4 outputs of `arguments`
/// numbers, which are its Params, without slopes. All that it knows is there, so Time, Read, Sampled, Column and Field leaves are refused.
std::optional<Lowered> lower_place(const eval::Graph& graph, std::span<const std::uint32_t> outputs, std::uint32_t arguments, std::string& error);

}  // namespace palladion::render::expr
