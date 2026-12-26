#include "palladion/render/rows/rows.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <stdexcept>
#include <variant>

#include "palladion/render/expr/columns.h"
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

ir::Hash Package::name(const eval::RowPlan::Value& f) {
  std::vector<std::uint8_t> bytes = eval::serialize(*f.graph);
  for (const std::uint32_t o : f.outputs)
    for (int k = 0; k < 4; ++k) bytes.push_back(std::uint8_t(o >> (8 * k)));
  return ir::blake3(bytes);
}

std::shared_ptr<const Package> Package::open(std::span<const std::shared_ptr<const eval::RowAsk>> asks) {
  auto p = std::make_shared<Package>();
  std::map<std::pair<const eval::SampledTable*, std::uint32_t>, std::shared_ptr<const std::vector<std::uint32_t>>> functions;
  for (const auto& ask : asks)
    for (const eval::RowPlan::Value& v : ask->plan.values) {
      if (v.of != Of::Formula) continue;
      p->levels_ = std::max(p->levels_, v.after + 1);
      auto [at, first] = p->kernels_.try_emplace(name(v));
      if (!first) continue;
      Kernel& k = at->second;
      auto l = expr::lower_rows(*v.graph, v.outputs, k.error);
      if (!l) {
        k.error = "engine.rows: " + k.error;
        continue;
      }
      k.operations = exprnodes::operations_of(*l);
      k.constants = expr::constant_words(*l), k.headers = std::uint32_t(l->constants.size());
      for (const expr::Column& c : l->columns) {
        auto& samples = functions[{c.table.get(), c.component}];
        if (!samples) samples = std::make_shared<const std::vector<std::uint32_t>>(expr::samples_of(c));
        k.functions.push_back(samples);
      }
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

const Package::Kernel* Package::find(const ir::Hash& graph) const {
  const auto found = kernels_.find(graph);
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

const eval::RowWork* FrameData::find(const ir::Hash& rows) const {
  const auto at = std::ranges::find_if(works, [&](const auto& w) { return w->hash == rows; });
  return at == works.end() ? nullptr : at->get();
}

}  // namespace palladion::render::rows
