#include "row_columns.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

#include "palladion/eval/scene.h"

namespace palladion::eval {

using Of = RowPlan::Value::Of;

std::shared_ptr<const RowColumns> RowColumns::make(std::shared_ptr<const RowTables> tables, const Graph& graph,
                                                   std::span<const std::pair<std::uint32_t, std::uint32_t>> wanted, std::uint32_t itself,
                                                   std::string& error) {
  auto out = std::make_shared<RowColumns>();
  out->tables_ = std::move(tables);
  out->plan_ = out->tables_->plan(wanted, itself);
  out->formulas_.resize(out->plan_.values.size());
  if (!out->plan_.wanted.empty()) out->rows_ = out->plan_.values[out->plan_.wanted[0]].rows;
  for (std::uint32_t v = 0; v < out->plan_.values.size(); ++v)
    if (out->plan_.values[v].of == Of::Formula && !out->compile(v, graph, error)) return nullptr;
  return out;
}

namespace {

/// Gives each leaf that a program reads an input: the time, or a read that stands for one of `leaves`.
template <class Input>
struct Leaves final : FormulaProgram::Resolver {
  std::span<const Input> all;  // by the read's index
  std::vector<Input>& inputs;
  std::map<std::uint32_t, std::uint32_t> known;
  Leaves(std::span<const Input> of, std::vector<Input>& to) : all(of), inputs(to) {}
  FormulaProgram::Leaf input(std::uint32_t at, const Input& what) {
    const auto [found, added] = known.emplace(at, std::uint32_t(inputs.size()));
    if (added) inputs.push_back(what);
    return {FormulaProgram::Leaf::Kind::Input, found->second, 0, nullptr, 0};
  }
  FormulaProgram::Leaf time() override { return input(0xFFFFFFFFu, {}); }
  FormulaProgram::Leaf read(std::uint32_t index) override { return input(index, all[index]); }
};

}  // namespace

bool RowColumns::compile(std::uint32_t value, const Graph& graph, std::string& error) {
  const RowPlan::Value& v = plan_.values[value];
  const auto& leaves = tables_->tables_.at(v.table).formulas[v.column]->leaves;
  Formula& f = formulas_[value];
  // The formula with every leaf but the time a read, whose index is a place in `inputs`, and the functions that it samples by
  // the names they have in `graph`. A value of another row is found between two stages: the first works out which.
  Graph g = *v.graph;
  g.tables = graph.tables, g.fields = graph.fields;
  std::string why;
  const std::vector<NodeFacts> facts = validate(*v.graph, why);
  std::vector<Input> inputs;
  const auto as_read = [&](ExprNode& n, const Input& what) {
    n.op = ExprOp::Read, n.index = std::uint32_t(inputs.size()), n.a = kNone;
    inputs.push_back(what);
  };
  std::vector<std::uint32_t> depth(g.nodes.size(), 0);
  std::vector<std::pair<std::uint32_t, std::uint32_t>> asks;  // the depth of a value of another row, and the node of that row
  std::vector<std::uint32_t> nodes;                           // by the same: the leaf that it becomes
  bool in_loop = false;
  std::uint32_t deepest = 0;
  for (std::uint32_t i = 0; i < g.nodes.size(); ++i) {
    ExprNode& n = g.nodes[i];
    for (const std::uint32_t o : n.operands()) depth[i] = std::max(depth[i], depth[o]);
    switch (n.op) {
      case ExprOp::Param: as_read(n, {Input::Of::Row, 0, 0}); break;
      case ExprOp::Time: f.time = true; break;
      case ExprOp::Read: {
        const auto [kind, r, _] = leaves[n.index];
        const bool ahead = kind == RowTables::Leaf::Kind::Ahead;
        as_read(n, {ahead ? Input::Of::Ahead : Input::Of::Read, r, 0});
        if (!ahead) f.reads.push_back(r);
        break;
      }
      case ExprOp::Sampled: n.resource = tables_->tables_.at(v.table).formulas[v.column]->functions[n.resource]; break;
      case ExprOp::Field: n.index = leaves[n.index].index; break;
      case ExprOp::Column: {
        const RowPlan::Value::Use u = v.uses[n.index];
        if (n.a == kNone) {
          as_read(n, {Input::Of::Beside, u.value, u.component});
          break;
        }
        in_loop = in_loop || facts.empty() || facts[n.a].free;
        deepest = std::max(deepest, ++depth[i]);
        asks.push_back({depth[i], n.a}), nodes.push_back(i);
        n.b = u.value, n.c = u.component;  // until its place among the finds is known, below
        break;
      }
      default: break;
    }
  }
  std::sort(f.reads.begin(), f.reads.end());
  f.reads.erase(std::unique(f.reads.begin(), f.reads.end()), f.reads.end());
  if (in_loop) return true;  // which row it asks for is known within a loop alone
  std::vector<std::vector<std::uint32_t>> outputs(deepest + 1);
  std::vector<std::uint32_t> first(deepest + 1, 0);
  for (std::uint32_t d = 1; d <= deepest; ++d) {
    first[d - 1] = std::uint32_t(f.finds.size());
    for (std::size_t k = 0; k < asks.size(); ++k) {
      if (asks[k].first != d) continue;
      ExprNode& n = g.nodes[nodes[k]];
      const Find find{n.b, n.c};
      n.b = n.c = kNone;
      as_read(n, {Input::Of::Found, std::uint32_t(f.finds.size()), 0});
      f.finds.push_back(find);
      outputs[d - 1].push_back(asks[k].second);
    }
  }
  outputs[deepest].assign(v.outputs.begin(), v.outputs.end());
  for (std::uint32_t s = 0; s <= deepest; ++s) {
    Stage& stage = f.stages.emplace_back();
    auto program = Program::compile(g, outputs[s], 0, error);
    if (!program) return false;
    stage.program = std::make_shared<const Program>(std::move(*program));
    stage.outputs = std::uint32_t(outputs[s].size()), stage.finds = first[s];
    FormulaProgram::Writer w(g.nodes.size());
    Leaves<Input> resolve(inputs, stage.inputs);
    if (!w.add(*stage.program, resolve)) {  // longer than a program is written out
      f.stages.clear();
      return true;
    }
    stage.lanes = w.make(stage.inputs.size());
  }
  return true;
}

std::size_t RowColumns::by_row() const {
  std::size_t out = 0;
  for (std::uint32_t v = 0; v < formulas_.size(); ++v) out += plan_.values[v].of == Of::Formula && formulas_[v].stages.empty();
  return out;
}

void RowColumns::at(const RowTables::Instant& at, Kept& kept) const {
  if (kept.whose != this) kept = {}, kept.whose = this, kept.values.resize(plan_.values.size());
  for (std::uint32_t v = 0; v < plan_.values.size(); ++v) work(v, at, kept);
}

void RowColumns::work(std::uint32_t value, const RowTables::Instant& at, Kept& kept) const {
  const RowPlan::Value& v = plan_.values[value];
  const Formula& f = formulas_[value];
  Kept::Value& to = kept.values[value];
  const RowTable& rows = *tables_->table(v.table);
  // What it is made of: as before, it is as before.
  kept.now.clear(), kept.turns.clear();
  const bool absent = rows.ever_absent(), sampled = v.of == Of::Stored && rows.sampled(v.column);
  RowTable::Moment m{};
  if (absent || sampled) {
    m = tables_->moment(v.table, at);
    kept.now.push_back(m.k);
    if (sampled) kept.now.push_back(m.share);
  }
  if (f.time) kept.now.push_back(double(at.flicks));
  for (const std::uint32_t r : f.reads) kept.now.push_back(at.reads[r]);
  if (v.ahead) {
    kept.ahead.resize(v.ahead->output_count());
    v.ahead->evaluate(Point{.time = FrameGrid::seconds(at.flicks), .reads = at.reads}, kept.ahead);
    kept.now.insert(kept.now.end(), kept.ahead.begin(), kept.ahead.end());
  }
  for (const RowPlan::Value::Use& u : v.uses) kept.turns.push_back(kept.values[u.value].turn);
  const bool same = to.from.size() == kept.now.size() && (kept.now.empty() || std::memcmp(to.from.data(), kept.now.data(), kept.now.size() * sizeof(double)) == 0);
  if (to.turn && same && to.of == kept.turns) return;
  to.turn = ++kept.turn, to.from = kept.now, to.of = kept.turns;
  to.values.resize(std::size_t(v.rows) * v.width);
  double* const out = to.values.data();
  switch (v.of) {
    case Of::Row:
      for (std::uint32_t r = 0; r < v.rows; ++r) out[r] = r;
      break;
    case Of::Number:
      for (std::uint32_t r = 0; r < v.rows; ++r) out[r] = rows.number(r);
      break;
    case Of::Stored: rows.values(v.column, m, to.values); return;  // and which rows are there
    case Of::Formula: {
      if (f.stages.empty()) return tables_->values(v.table, v.column, at, to.values);
      if (kept.found.size() < f.finds.size()) kept.found.resize(f.finds.size());
      for (std::size_t s = 0; s + 1 < f.stages.size(); ++s) {
        const Stage& stage = f.stages[s];
        std::vector<double>& asked = kept.out;
        asked.resize(std::size_t(v.rows) * stage.outputs);
        run(stage, at, v.rows, stage.outputs, kept, asked.data());
        for (std::uint32_t k = 0; k < stage.outputs; ++k) {
          const Find& find = f.finds[stage.finds + k];
          const std::vector<double>& from = kept.values[find.value].values;
          const std::uint32_t width = plan_.values[find.value].width, count = plan_.values[find.value].rows;
          std::vector<double>& found = kept.found[stage.finds + k];
          found.resize(v.rows);
          for (std::uint32_t r = 0; r < v.rows; ++r) {
            const double near = std::floor(asked[std::size_t(r) * stage.outputs + k] + 0.5);  // the row nearest
            found[r] = near >= 0 && near < double(count) ? from[std::size_t(near) * width + find.component] : NAN;
          }
        }
      }
      run(f.stages.back(), at, v.rows, v.width, kept, out);
      if (v.kind == schema::ColumnKind::Turn)
        for (std::uint32_t r = 0; r < v.rows; ++r) {
          double* q = out + 4 * std::size_t(r);
          const double l = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
          for (int j = 0; j < 4; ++j) q[j] /= l;
        }
      break;
    }
  }
  if (absent)
    for (std::uint32_t r = 0; r < v.rows; ++r)
      if (!rows.there(r, m)) std::fill_n(out + std::size_t(r) * v.width, v.width, NAN);
}

void RowColumns::run(const Stage& stage, const RowTables::Instant& at, std::uint32_t rows, std::uint32_t width, Kept& kept, double* out) const {
  constexpr std::size_t W = lanes::kLanes;
  const std::size_t inputs = stage.inputs.size();
  kept.in.resize(inputs * W + W);  // the values, and room for one more where there is none
  double* const in = kept.in.data();
  double lane[W * 64];
  std::vector<double> large;
  double* to = lane;
  if (width > 64) large.resize(W * width), to = large.data();
  struct Row {
    std::size_t at;
    const double* from;  // null: the row's own number
    std::size_t stride;
  };
  std::vector<Row> moving;
  for (std::size_t i = 0; i < inputs; ++i) {
    const Input& x = stage.inputs[i];
    switch (x.of) {
      case Input::Of::Time: std::fill_n(in + i * W, W, FrameGrid::seconds(at.flicks)); break;
      case Input::Of::Read: std::fill_n(in + i * W, W, at.reads[x.index]); break;
      case Input::Of::Ahead: std::fill_n(in + i * W, W, kept.ahead[x.index]); break;
      case Input::Of::Row: moving.push_back({i * W, nullptr, 1}); break;
      case Input::Of::Beside: moving.push_back({i * W, kept.values[x.index].values.data() + x.component, plan_.values[x.index].width}); break;
      case Input::Of::Found: moving.push_back({i * W, kept.found[x.index].data(), 1}); break;
    }
  }
  for (std::uint32_t r = 0; r < rows; r += W) {
    const std::size_t here = std::min<std::size_t>(W, rows - r);
    for (const Row& x : moving)
      for (std::size_t l = 0; l < W; ++l) {  // past the last row, that one again
        const std::size_t row = r + std::min(l, here - 1);
        in[x.at + l] = x.from ? x.from[row * x.stride] : double(row);
      }
    stage.lanes.run(true, in, inputs, kept.scratch, [&](std::size_t) { return FormulaProgram::Out{to, nullptr, nullptr}; });
    for (std::size_t j = 0; j < width; ++j)
      for (std::size_t l = 0; l < here; ++l) out[(r + l) * width + j] = to[j * W + l];
  }
}

}  // namespace palladion::eval
