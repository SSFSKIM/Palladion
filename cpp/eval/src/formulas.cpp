#include "formulas.h"

#include <algorithm>
#include <map>
#include <tuple>
#include <utility>

namespace palladion::eval {

using P = S::PropertyId;

const Program* Formulas::program_of(std::uint32_t s) const {
  const EvalStep& step = e_.order[s];
  const NodePrep& p = e_.nodes[step.node];
  if (step.kind == EvalStep::Kind::Geometry) return p.expr_path.per_instant ? p.expr_path.program.get() : nullptr;
  if (step.kind != EvalStep::Kind::Property || step.property == P::Geometry) return nullptr;
  const std::size_t k = std::size_t(step.property);
  if (p.track[k] >= 0 || p.morph) return nullptr;  // a morph's style may be its bake's (base_value_of)
  return p.base[k].rows ? nullptr : p.base[k].program.get();  // one that reads rows of tables takes them itself (RowTables::evaluate)
}

Formulas::Formulas(const SceneEvaluator::Impl& e, std::span<const EvaluatedNode> base, std::span<const std::uint64_t> part)
    : e_(e), base_(base), part_(part.begin(), part.end()) {
  const std::size_t steps = e.order.size();
  place_.resize(steps);
  prelude_place_.assign(e.nodes.size(), -1);
  source_.assign(e.read_entries.size(), kNone);
  wired_.assign(steps, 0);
  in_domain_.assign(std::max<std::size_t>(e.domains.size(), 1), 0);
  if (!e.masked.empty() || part_.size() != steps) return;  // a node without its bake: NaN, by run_step's rule

  // Which step gives each property a read takes.
  std::map<std::pair<std::uint32_t, P>, std::uint32_t> gives;
  for (const auto& r : e.read_entries)
    if (r.channel == S::ReadChannel::Property) gives[{r.node, r.property}] = kNone;
  for (std::uint32_t s = 0; s < steps; ++s)
    if (e.order[s].kind == EvalStep::Kind::Property)
      if (const auto it = gives.find({e.order[s].node, e.order[s].property}); it != gives.end()) it->second = s;
  for (std::size_t r = 0; r < source_.size(); ++r)
    if (const auto& x = e.read_entries[r]; x.channel == S::ReadChannel::Property) source_[r] = gives[{x.node, x.property}];

  // What takes something of a node with time of its own, itself or through what it waits for. The scene sees such a node
  // at the times it shows of it, and a domain at others: so a step of the scene's that has the flag has one value for the
  // scene and another for a node with time of its own, and that it varies, or not, says nothing there.
  std::vector<char> by_own_time(steps, 0);
  if (!e.domains.empty() && e.clip_graph && !e.clip_graph->steps().waits.empty()) {
    const ReadGraph& graph = e.clip_graph->steps();
    std::vector<char> at(graph.order.size(), 0);  // by position: a step waits for earlier ones alone
    for (std::size_t q = 0; q < at.size(); ++q) {
      at[q] = e.domain_of[graph.order[q].node] != 0 ||
              std::ranges::any_of(graph.waits[q], [&](std::uint32_t w) { return at[w] != 0; });
      if (e.order_of[q] >= 0) by_own_time[std::size_t(e.order_of[q])] = at[q];
    }
  }

  // A step whose values follow time and properties alone, through whatever it reads (`simple`): steps
  // are in the order of evaluation, so what one reads is settled before it. A formula's read of a
  // formula is a wire; of another simple step (a clip's), an input of the program, given by running
  // that step at each instant.
  std::vector<char> simple(steps, 0);
  std::map<std::vector<std::uint32_t>, std::uint32_t> sets;  // sorted reads taken as inputs, kNone for time
  std::vector<std::vector<std::uint32_t>> set_of(steps);     // per formula
  std::map<std::tuple<std::uint32_t, std::uint64_t, std::uint32_t>, std::uint32_t> group_of;
  const auto domain = [&](std::uint32_t node) { return e.domains.empty() ? 0 : e.domain_of[node]; };
  std::vector<std::uint32_t> inputs;
  for (std::uint32_t s = 0; s < steps; ++s) {
    if (!part_[s]) continue;
    const EvalStep& step = e.order[s];
    if (step.kind != EvalStep::Kind::Property && step.kind != EvalStep::Kind::Geometry) continue;
    const std::uint32_t d = domain(step.node);
    bool all = true;
    for (std::uint32_t r : step.reads) {
      const auto& x = e.read_entries[r];
      if (x.channel != S::ReadChannel::Property) all = false;
      else if (source_[r] == kNone) continue;
      // `part` 0 of a node with time of its own: not at the times the scene shows of it, which are all that the scene
      // sees. A reader with another time may see it at one more.
      else if (const std::uint32_t c = domain(x.node); c != d && c != 0) all = all && d == 0 && !part_[source_[r]];
      else if (c != d && by_own_time[source_[r]]) all = false;
      else if (part_[source_[r]] && !simple[source_[r]]) all = false;
    }
    if (!all) continue;
    if (step.kind == EvalStep::Kind::Property)
      simple[s] = step.property != P::Geometry && !e.nodes[step.node].morph;
    const Program* p = program_of(s);
    if (!p) continue;
    inputs.clear();
    for (const Program::Node& n : p->nodes_) {
      if (n.op == ExprOp::Time) inputs.push_back(kNone);
      if (n.op != ExprOp::Read) continue;
      const std::uint32_t from = source_[n.index];
      if (from == kNone || !part_[from]) continue;  // a constant
      if (wired_[from]) inputs.insert(inputs.end(), set_of[from].begin(), set_of[from].end());
      else inputs.push_back(n.index);
    }
    std::sort(inputs.begin(), inputs.end());
    inputs.erase(std::unique(inputs.begin(), inputs.end()), inputs.end());
    // A rotation is made a unit quaternion after its value (run_step), so its reader takes it as an input.
    wired_[s] = step.kind == EvalStep::Kind::Property && step.property != P::Rotation;
    set_of[s] = inputs;
    const std::uint32_t set = sets.try_emplace(inputs, std::uint32_t(sets.size())).first->second;
    const auto [at, fresh] = group_of.try_emplace({d, part_[s], set}, std::uint32_t(groups_.size()));
    if (fresh) {
      groups_.push_back(std::make_unique<Group>());
      Group& g = *groups_.back();
      g.domain = d;
      ++in_domain_[d];
      for (std::uint32_t r : inputs)
        if (r != kNone) g.inputs.push_back(r);
    }
    Group& g = *groups_[at->second];
    place_[s] = {at->second, std::uint32_t(g.steps.size())};
    g.steps.push_back(s);
  }

  // The steps each group's inputs are read from, and what those read, dependencies first.
  std::vector<std::uint32_t> stack;
  for (const auto& g : groups_) {
    std::vector<std::uint32_t>& out = g->prelude;
    for (std::uint32_t r : g->inputs) stack.push_back(source_[r]);
    while (!stack.empty()) {
      const std::uint32_t s = stack.back();
      stack.pop_back();
      if (std::find(out.begin(), out.end(), s) != out.end()) continue;
      out.push_back(s);
      for (std::uint32_t r : e.order[s].reads)
        if (source_[r] != kNone && part_[source_[r]]) stack.push_back(source_[r]);
    }
    std::sort(out.begin(), out.end());
    for (std::uint32_t s : out)
      if (std::int32_t& at = prelude_place_[e.order[s].node]; at < 0) {
        at = std::int32_t(prelude_nodes_.size());
        prelude_nodes_.push_back(e.order[s].node);
      }
    prelude_steps_.insert(prelude_steps_.end(), out.begin(), out.end());
  }
  std::sort(prelude_steps_.begin(), prelude_steps_.end());
  prelude_steps_.erase(std::unique(prelude_steps_.begin(), prelude_steps_.end()), prelude_steps_.end());
  for (const auto& g : groups_)
    for (std::uint32_t& s : g->prelude)
      s = std::uint32_t(std::lower_bound(prelude_steps_.begin(), prelude_steps_.end(), s) - prelude_steps_.begin());
}

struct Formulas::Resolve final : FormulaProgram::Resolver {
  using Leaf = FormulaProgram::Leaf;
  const Formulas& f;
  const Group& g;
  Resolve(const Formulas& formulas, const Group& group) : f(formulas), g(group) {}
  Leaf time() override { return {Leaf::Kind::Input, 0, 0, nullptr, 0}; }
  Leaf read(std::uint32_t r) override {
    const auto& x = f.e_.read_entries[r];
    const std::uint32_t from = f.source_[r];
    if (from == kNone || !f.part_[from])
      return {Leaf::Kind::Constant, 0, f.base_[x.node].properties[std::size_t(x.property)][x.component], nullptr, 0};
    if (f.wired_[from]) {
      const Program* p = f.program_of(from);
      // A component the step does not write keeps the node's own.
      if (x.component >= p->output_count())
        return {Leaf::Kind::Constant, 0, f.base_[x.node].properties[std::size_t(x.property)][x.component], nullptr, 0};
      return {Leaf::Kind::Wire, 0, 0, p, x.component};
    }
    const auto at = std::lower_bound(g.inputs.begin(), g.inputs.end(), r);
    return {Leaf::Kind::Input, std::uint32_t(at - g.inputs.begin()) + 1, 0, nullptr, 0};
  }
};

void Formulas::make(const Group& g) const {
  std::call_once(g.once, [&] {
    FormulaProgram::Writer w(e_.graph.nodes.size());
    Resolve leaves(*this, g);
    std::uint32_t next = 0;
    g.formula.reserve(g.steps.size());
    for (std::uint32_t s : g.steps) g.formula.push_back(w.add(*program_of(s), leaves) ? next++ : kNone);
    g.program = w.make(g.inputs.size() + 1);
    g.made.store(true, std::memory_order_release);
  });
}

Formulas::Counts Formulas::counts() const {
  Counts c;
  for (const auto& g : groups_) {
    make(*g);
    ++c.groups;
    c.formulas += g->steps.size();
    c.ops += g->program.op_count();
    c.runs += g->program.run_count();
    c.bytes += g->program.bytes();
    for (std::uint32_t f : g->formula) c.refused += f == kNone;
    for (std::uint32_t s : g->steps) c.nodes += program_of(s)->nodes_.size();
  }
  return c;
}

// ------------------------------------------------------------------ the table

void FormulaTable::use(std::shared_ptr<const Formulas> f) {
  if (f == f_) return;
  f_ = std::move(f);
  windows_.clear();
  values_.clear();
  preludes_.clear();
  if (!f_) return;
  values_.resize(f_->groups_.size());
  windows_.resize(f_->in_domain_.size());
}

void FormulaTable::expect(std::uint32_t d, std::span<const std::int64_t> times) {
  windows_[d].expected.assign(times.begin(), times.end());
}

/// Makes domain `d`'s window hold `t`: the instants expected from it on, or it alone.
void FormulaTable::place_window(std::uint32_t d, std::int64_t t) {
  Window& w = windows_[d];
  if (w.lane < w.at.size() && w.at[w.lane] == t) return;
  if (const auto it = std::find(w.at.begin(), w.at.end(), t); it != w.at.end()) {
    w.lane = std::uint32_t(it - w.at.begin());
    return;
  }
  const auto from = std::find(w.expected.begin(), w.expected.end(), t);
  // Programs change where the film moves on to another scene: what one holds that no instant has asked for a
  // while goes (its paths, above all), so a table is as large as what a stretch of the film needs.
  if (w.turn % 8 == 0)
    for (std::size_t g = 0; g < values_.size(); ++g)
      if (Values& v = values_[g]; !v.at.empty() && f_->groups_[g]->domain == d && v.turn + 8 < w.turn) v = Values{};
  w.at.clear();
  for (auto it = from; it != w.expected.end() && w.at.size() < kLanes; ++it) w.at.push_back(*it);
  if (w.at.empty()) w.at.push_back(t);
  w.lane = 0;
  ++w.turn;
  w.id = ++last_;
}

bool FormulaTable::find(std::uint32_t s, std::int64_t t, Found& out) {
  if (!f_) return false;
  const Formulas::Place at = f_->place_[s];
  if (at.group == Formulas::kNone) return false;
  const Formulas::Group& g = *f_->groups_[at.group];
  place_window(g.domain, t);
  const Window& w = windows_[g.domain];
  Values& v = values_[at.group];
  if (v.window != w.id) {
    if (v.left == w.id) return false;
    if (w.at.size() == 1 && !g.made.load(std::memory_order_acquire) &&
        g.alone.fetch_add(1, std::memory_order_relaxed) < Formulas::kAlone) {
      v.left = w.id;
      return false;
    }
    f_->make(g);
    evaluate(g, w, v);
    v.window = w.id, v.turn = w.turn;
  }
  out = {&v, &w, g.formula[at.at]};
  return out.formula != Formulas::kNone;
}

void FormulaTable::evaluate(const Formulas::Group& g, const Window& w, Values& v) {
  const Formulas& f = *f_;
  const SceneEvaluator::Impl& e = f.e_;
  const bool wide = w.at.size() > 1;
  const std::size_t W = w.lanes();
  inputs_.resize((g.inputs.size() + 1) * W);
  if (preludes_.size() < w.at.size()) preludes_.resize(w.at.size());
  for (std::size_t l = 0; l < W; ++l) {
    const std::size_t from = l < w.at.size() ? l : 0;  // a lane no instant fills repeats the first
    if (from != l) {
      for (std::size_t i = 0; i <= g.inputs.size(); ++i) inputs_[i * W + l] = inputs_[i * W];
      continue;
    }
    const std::int64_t t = w.at[l];
    inputs_[l] = FrameGrid::seconds(t);
    if (g.inputs.empty()) continue;
    auto& held = preludes_[l];
    if (!held) {
      held = std::make_unique<Prelude>();
      EvaluatedScene& scene = held->scene;
      scene.nodes.reserve(f.prelude_nodes_.size());
      for (std::uint32_t i : f.prelude_nodes_) scene.nodes.push_back(f.base_[i]);
      scene.reads.assign(e.read_entries.size(), 0.0);
      scene.has_read.assign(e.read_entries.size(), 0);
      held->ran.assign(f.prelude_steps_.size(), 0);
      held->view = std::make_unique<StepScene>(scene, f.base_, f.prelude_place_);
    }
    Prelude& p = *held;
    if (p.window != w.id) {
      p.window = w.id;
      p.scene.time = t;
      p.scene.in_frame.clear();
      std::fill(p.scene.has_read.begin(), p.scene.has_read.end(), 0);
    }
    for (std::uint32_t k : g.prelude) {
      if (p.ran[k] == w.id) continue;
      p.ran[k] = w.id;
      e.run_step_at(*p.view, f.prelude_steps_[k], t, {}, nullptr);
    }
    for (std::size_t i = 0; i < g.inputs.size(); ++i) {
      const auto& x = e.read_entries[g.inputs[i]];
      inputs_[(i + 1) * W + l] = p.view->node(x.node).properties[std::size_t(x.property)][x.component];
    }
  }

  const FormulaProgram& program = g.program;
  if (v.at.empty()) {
    v.at.resize(program.formulas());
    std::uint32_t rows = 0;
    std::size_t longest = 0;
    for (std::size_t k = 0; k < g.steps.size(); ++k) {
      const std::uint32_t at = g.formula[k];
      if (at == Formulas::kNone) continue;
      v.at[at] = rows;
      const bool is_path = e.order[g.steps[k]].kind == EvalStep::Kind::Geometry;
      rows += is_path ? 4 : std::uint32_t(program.outputs(at));
      if (is_path) longest = std::max(longest, program.outputs(at));
    }
    v.rows.take(std::size_t(rows) * kLanes);
    v.paths.resize(program.formulas() * kLanes);
    if (nowhere_.size() < longest) nowhere_.resize(longest);
  }
  double* points[kLanes];
  std::uint32_t k = 0;  // a formula's step: programs keep their order, and leave a refused one out
  program.run(wide, inputs_.data(), g.inputs.size() + 1, scratch_, [&](std::uint32_t formula) {
    while (g.formula[k] != formula) ++k;
    const EvalStep& step = e.order[g.steps[k]];
    FormulaProgram::Out out;
    out.rows = v.rows.get() + std::size_t(v.at[formula]) * kLanes;
    if (step.kind != EvalStep::Kind::Geometry) return out;
    out.box = out.rows;
    const ExprPathPrep& prep = e.nodes[step.node].expr_path;
    for (std::size_t l = 0; l < W; ++l) {
      if (l >= w.at.size()) {
        points[l] = nowhere_.data();
        continue;
      }
      // Written over where nobody else holds it (a scene's node, a memo): its allocations are kept.
      std::shared_ptr<EvaluatedPath>& path = v.paths[path_at(w, formula, l)];
      if (!path || path.use_count() != 1) {
        path = std::make_shared<EvaluatedPath>();
        path->verbs = prep.verbs;
        path->pieces = prep.pieces;
        path->widths = prep.widths;
        path->points.resize(prep.points.size());
      }
      points[l] = path->points.data();
    }
    out.points = points;
    return out;
  });
}

bool FormulaTable::property(std::uint32_t s, std::int64_t t, Vec4& out) {
  Found x;
  if (!find(s, t, x)) return false;
  const std::size_t W = x.window->lanes();
  const double* rows = x.values->rows.get() + std::size_t(x.values->at[x.formula]) * kLanes + x.window->lane;
  const std::uint32_t components = property_info(f_->e_.order[s].property)->components;
  for (std::uint32_t j = 0; j < components; ++j) out[j] = rows[j * W];
  return true;
}

bool FormulaTable::holds_path(std::uint32_t s, std::int64_t t) {
  Found x;
  return find(s, t, x);
}

const std::shared_ptr<EvaluatedPath>* FormulaTable::path(std::uint32_t s, std::int64_t t, Bounds& box) {
  Found x;
  if (!find(s, t, x)) return nullptr;
  const std::size_t W = x.window->lanes();
  const double* rows = x.values->rows.get() + std::size_t(x.values->at[x.formula]) * kLanes + x.window->lane;
  box = Bounds{};
  if (rows[0] <= rows[2 * W]) {  // some point drawn
    box.min = {rows[0], rows[W], 0};
    box.max = {rows[2 * W], rows[3 * W], 0};
  }
  return &x.values->paths[path_at(*x.window, x.formula, x.window->lane)];
}

std::size_t FormulaTable::bytes() const {
  std::size_t out = scratch_.bytes() + nowhere_.capacity() * sizeof(double) + inputs_.capacity() * sizeof(double);
  for (const Values& v : values_) {
    out += v.rows.bytes() + v.at.capacity() * sizeof(std::uint32_t) + v.paths.capacity() * sizeof(v.paths[0]);
    for (const auto& p : v.paths)
      if (p) out += sizeof(EvaluatedPath) + p->verbs.capacity() + p->points.capacity() * sizeof(double);
  }
  for (const auto& p : preludes_)
    if (p)
      out += p->scene.nodes.capacity() * sizeof(EvaluatedNode) + p->scene.reads.capacity() * sizeof(double) +
             p->scene.has_read.capacity() + p->ran.capacity() * sizeof(std::uint64_t);
  return out;
}

}  // namespace palladion::eval
