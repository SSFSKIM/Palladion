#include "palladion/render/rows/rows.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <variant>

#include "palladion/render/exprnodes/package.h"

namespace palladion::render::rows {

using eval::kNone;
using Of = eval::RowPlan::Value::Of;

Layout layout_of(const eval::RowWork& w) {
  Layout l;
  const eval::RowPlan& plan = w.ask->plan;
  l.steps = w.steps;
  l.rows = w.tables->table(w.ask->table)->rows();
  const std::uint64_t each = std::uint64_t(l.steps) * l.rows;
  if (w.ask->placing) {
    l.which = each * kMatrixWords;
    l.words = l.which + each;
    return l;
  }
  for (const std::uint32_t v : plan.wanted) {
    l.kept.push_back(l.words);
    l.words += each * plan.values[v].width;
  }
  return l;
}

std::vector<std::shared_ptr<const eval::RowWork>> works_of(const scene::Scene3& s) {
  auto out = copies_works_of(s);
  for (const scene::Lines& l : s.lines)
    for (const auto& w : {l.places, l.looks, l.copied ? l.copied->places : nullptr})
      if (w && std::ranges::none_of(out, [&](const auto& x) { return x->hash == w->hash; })) out.push_back(w);
  return out;
}
std::vector<std::shared_ptr<const eval::RowWork>> copies_works_of(const scene::Scene3& s) {
  std::vector<std::shared_ptr<const eval::RowWork>> out;
  for (const auto& placed : s.runs) {
    if (!placed.run->copied) continue;
    for (const scene::Draw3& d : placed.run->draws)
      for (const auto& w : {d.copied ? d.copied->places : nullptr, d.copied ? d.copied->looks : nullptr})
        if (w && std::ranges::none_of(out, [&](const auto& x) { return x->hash == w->hash; })) out.push_back(w);
  }
  return out;
}

std::shared_ptr<const Package> Package::open(std::span<const std::shared_ptr<const eval::RowAsk>> asks) {
  auto p = std::make_shared<Package>();
  for (const auto& ask : asks)
    for (const eval::RowPlan::Value& v : ask->plan.values) {
      if (v.of != Of::Formula) continue;
      p->levels_ = std::max(p->levels_, v.after + 1);
      auto [at, first] = p->kernels_.try_emplace(v.name);
      if (!first) continue;
      Kernel& k = at->second;
      auto l = expr::lower_rows(*v.graph, v.outputs, k.error);
      if (!l) {
        k.error = "engine.rows: " + k.error;
        continue;
      }
      k.operations = exprnodes::operations_of(*l);
      k.lowered = std::make_shared<const expr::Lowered>(std::move(*l));
      const auto [place, made] = p->places_.try_emplace(k.lowered->structure, std::uint32_t(p->structures_.size()));
      if (made) p->structures_.push_back(k.lowered);
      k.structure = place->second;
    }
  return p;
}

std::shared_ptr<const Package> Package::join(std::span<const std::shared_ptr<const Package>> packages) {
  auto out = std::make_shared<Package>();
  for (const auto& p : packages) {
    if (!p) continue;
    out->levels_ = std::max(out->levels_, p->levels_);
    for (const auto& [name, kernel] : p->kernels_) {
      Kernel k = kernel;
      if (k.lowered) {
        const auto [place, made] = out->places_.try_emplace(k.lowered->structure, std::uint32_t(out->structures_.size()));
        if (made) out->structures_.push_back(k.lowered);
        k.structure = place->second;
      }
      out->kernels_.try_emplace(name, std::move(k));
    }
  }
  return out;
}

const Package::Kernel* Package::find(const ir::Hash& formula) const {
  const auto found = kernels_.find(formula);
  return found == kernels_.end() ? nullptr : &found->second;
}

// ---- What is kept on the device --------------------------------------------------------------------------------------

namespace {

/// What a content is of: a sample of a column, which rows a sample has, or a table's numbers.
struct Source {
  std::shared_ptr<const eval::RowTables> tables;
  const eval::RowTable* table = nullptr;
  enum class What : std::uint8_t { Part, Places, Numbers } what = What::Part;
  std::uint32_t column = 0, k = 0;
};

struct Loader final : loop::ResidentLoader {
  std::map<ir::Hash, Source> sources;
  std::shared_ptr<const void> owner;

  loop::ResidentLayout measure(const ir::Hash& content) const override {
    const Source& s = sources.at(content);
    loop::ResidentLayout out;
    out.bytes = 4 * std::uint64_t(s.what == Source::What::Part     ? s.table->part_size(s.column, s.k)
                                  : s.what == Source::What::Places ? s.table->places_size()
                                                                   : s.table->numbers().size());
    out.bytes = std::max<std::uint64_t>(out.bytes, 4);  // a sample in which no row is there
    return out;
  }
  void write(const ir::Hash& content, const loop::ResidentLayout& layout, std::span<std::byte> to) const override {
    const Source& s = sources.at(content);
    const auto words = [&]<class T>(T) { return std::vector<T>(layout.bytes / 4); };
    if (s.what == Source::What::Numbers) return void(std::memcpy(to.data(), s.table->numbers().data(), to.size()));
    if (s.what == Source::What::Places) {
      auto w = words(std::uint32_t());
      s.table->places(s.k, w);
      return void(std::memcpy(to.data(), w.data(), to.size()));
    }
    auto w = words(float());
    s.table->part(s.column, s.k, std::span(w).first(s.table->part_size(s.column, s.k)));
    std::memcpy(to.data(), w.data(), to.size());
  }
  std::string name(const ir::Hash& content) const override { return "a table's values " + content.hex(); }
};

}  // namespace

Residents::Residents(std::span<const std::shared_ptr<const eval::RowWork>> works, std::shared_ptr<const void> owner) {
  auto loader = std::make_shared<Loader>();
  loader->owner = std::move(owner);
  loop::ResidentRequest request;
  request.layout = "rows.words", request.version = 1;
  const auto need = [&](const ir::Hash& content, Source source) {
    if (!index_.try_emplace(content, request.contents.size()).second) return;
    request.contents.push_back(content);
    loader->sources.emplace(content, std::move(source));
  };
  for (const auto& w : works)
    for (const eval::RowPlan::Value& v : w->ask->plan.values) {
      if (v.of == Of::Formula) continue;
      const eval::RowTable& t = *w->tables->table(v.table);
      if (v.of == Of::Number) need(t.numbers_key(), {w->tables, &t, Source::What::Numbers});
      for (std::uint32_t s = 0; s < w->steps; ++s) {
        const eval::RowTable::Moment m = w->moment(s, v.table);
        const bool mixed = v.of == Of::Stored && t.sampled(v.column) && m.share > 0 && v.kind != schema::ColumnKind::Whole;
        for (const std::uint32_t k : {m.k, m.k + 1}) {
          if (k != m.k && !mixed) continue;
          if (!t.all_there(k)) need(t.places_key(k), {w->tables, &t, Source::What::Places, 0, k});
          if (v.of != Of::Stored) continue;
          need(t.part_key(v.column, k), {w->tables, &t, Source::What::Part, v.column, k});
          if (const std::uint32_t rate = t.rate(v.column); mixed && rate != kNone)
            need(t.part_key(rate, k), {w->tables, &t, Source::What::Part, rate, k});
        }
      }
    }
  request.loader = std::move(loader);
  if (!request.contents.empty()) requests_.push_back(std::move(request));
}

std::size_t Residents::count() const { return index_.size(); }
void Residents::found(std::shared_ptr<const loop::ResidentSet> set, std::size_t first) { set_ = std::move(set), first_ = first; }
std::uint32_t Residents::part(const eval::RowTable& t, std::uint32_t column, std::uint32_t k) const { return at(t.part_key(column, k)); }
std::uint32_t Residents::places(const eval::RowTable& t, std::uint32_t k) const { return at(t.places_key(k)); }
std::uint32_t Residents::numbers(const eval::RowTable& t) const { return at(t.numbers_key()); }

// ---- On the processor ------------------------------------------------------------------------------------------------

Stands::Stands(std::shared_ptr<const eval::RowWork> work) : work_(std::move(work)) {
  if (!work_->ask->placing) throw std::invalid_argument("rows: values that place no copies");
  const auto& values = work_->ask->plan.values;
  std::size_t leaves = 0;
  for (std::uint32_t v = 0; v < values.size(); ++v) {
    leaves_.push_back(leaves), leaves += values[v].leaves.size();
    if (values[v].of != Of::Formula) continue;
    eval::Graph graph = *values[v].graph;
    std::uint32_t reads = 0;
    for (eval::ExprNode& n : graph.nodes)
      if (n.op == eval::ExprOp::Time || n.op == eval::ExprOp::Read) n.op = eval::ExprOp::Read, n.index = reads++;
    std::string error;
    auto program = eval::Program::compile(graph, values[v].outputs, 1, error);
    if (!program) throw std::invalid_argument("rows: " + error);
    programs_.emplace(v, std::move(*program));
  }
}

bool Stands::value(std::uint32_t v, std::uint32_t step, std::uint32_t row, std::span<double> out, Known& known) const {
  const eval::RowPlan::Value& x = work_->ask->plan.values[v];
  const eval::RowTable& t = *work_->tables->table(x.table);
  const eval::RowTable::Moment m = work_->moment(step, x.table);
  if (row >= t.rows() || !t.there(row, m)) return false;
  if (x.of == Of::Row) return out[0] = row, true;
  if (x.of == Of::Number) return out[0] = t.number(row), true;
  if (x.of == Of::Stored) return t.value(x.column, row, m, out), true;
  if (const auto it = known.find({v, row}); it != known.end()) return std::ranges::copy(it->second, out.begin()), true;
  struct Beside final : eval::ColumnValues {
    const Stands& of;
    const eval::RowPlan::Value& x;
    std::uint32_t step, row;
    Known& known;
    Beside(const Stands& of, const eval::RowPlan::Value& x, std::uint32_t step, std::uint32_t row, Known& known) : of(of), x(x), step(step), row(row), known(known) {}
    double value(std::uint32_t index, const double* named) const override {
      const eval::RowPlan::Value::Use& use = x.uses[index];
      const double at = named ? std::floor(*named + .5) : row;
      std::array<double, 16> got;
      const std::uint32_t width = of.work_->ask->plan.values[use.value].width;
      if (!(at >= 0 && at < 4294967296.) || width > got.size() || !of.value(use.value, step, std::uint32_t(at), std::span(got).first(width), known)) return NAN;
      return got[use.component];
    }
  };
  const std::size_t all = work_->leaves.size() / std::max(work_->steps, 1u);
  const auto from = work_->leaves.begin() + std::ptrdiff_t(step * all + leaves_[v]);
  const std::vector<double> reads(from, from + std::ptrdiff_t(x.leaves.size()));
  const double params[1] = {double(row)};
  const Beside columns(*this, x, step, row, known);
  programs_.at(v).evaluate(eval::Point{.time = 0, .params = params, .reads = reads, .columns = &columns}, out);
  if (x.kind == schema::ColumnKind::Turn && out.size() == 4) {
    const double length = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2] + out[3] * out[3]);
    for (double& q : out) q /= length;
  }
  known.emplace(std::pair{v, row}, std::vector(out.begin(), out.end()));
  return true;
}

// What shaders/rows/rows.slang's rowsPlace makes of the same.
std::optional<Stands::Copy> Stands::at(std::uint32_t step, std::uint32_t row) const {
  const eval::RowAsk::Placing& p = *work_->ask->placing;
  step = std::min(step, work_->steps - 1);
  Known known;
  double itself = 0;
  if (p.itself != kNone && !value(p.itself, step, row, {&itself, 1}, known)) return std::nullopt;
  std::array<double, 3> place{}, size{1, 1, 1};
  std::array<double, 4> q{0, 0, 0, 1};
  double shown = 1, which = 0;
  const auto width = [&](std::uint32_t v) { return work_->ask->plan.values[v].width; };
  if (p.shown != kNone && (!value(p.shown, step, row, {&shown, 1}, known) || !std::isfinite(shown) || shown == 0)) return std::nullopt;
  if (p.which != kNone && !value(p.which, step, row, {&which, 1}, known)) return std::nullopt;
  which = std::floor(which + .5);
  if (!(which >= 0 && which < p.children)) return std::nullopt;
  if (p.place != kNone && !value(p.place, step, row, place, known)) return std::nullopt;
  if (p.turn != kNone && !value(p.turn, step, row, q, known)) return std::nullopt;
  if (p.size != kNone) {
    if (!value(p.size, step, row, std::span(size).first(width(p.size)), known)) return std::nullopt;
    if (width(p.size) == 1) size[1] = size[2] = size[0];
  }
  for (std::size_t k = 0; k < 3; ++k) place[k] -= p.origin[k];
  const auto [x, y, z, w] = q;
  Copy out{{(1 - 2 * (y * y + z * z)) * size[0], 2 * (x * y - z * w) * size[1], 2 * (x * z + y * w) * size[2], place[0],
            2 * (x * y + z * w) * size[0], (1 - 2 * (x * x + z * z)) * size[1], 2 * (y * z - x * w) * size[2], place[1],
            2 * (x * z - y * w) * size[0], 2 * (y * z + x * w) * size[1], (1 - 2 * (x * x + y * y)) * size[2], place[2]},
           std::uint32_t(which)};
  if (std::ranges::any_of(out.matrix, [](double v) { return !std::isfinite(v); })) return std::nullopt;
  return out;
}

const eval::RowWork* FrameData::find(const ir::Hash& rows) const {
  const auto at = std::ranges::find_if(works, [&](const auto& w) { return w->hash == rows; });
  return at == works.end() ? nullptr : at->get();
}

}  // namespace palladion::render::rows
