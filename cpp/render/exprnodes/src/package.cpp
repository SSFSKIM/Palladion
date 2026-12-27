#include "palladion/render/exprnodes/package.h"

#include <bit>
#include <cmath>
#include <cstring>
#include <set>
#include <tuple>
#include <unordered_map>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/expr_ops.h"
#include "palladion/ir/schema.h"
#include "palladion/render/expr/columns.h"
#include "palladion/render/expr/tape.h"
#include "palladion/render/exprnodes/groups.h"

namespace palladion::render::exprnodes {

std::uint64_t sat_add(std::uint64_t a, std::uint64_t b) { return a > UINT64_MAX - b ? UINT64_MAX : a + b; }
std::uint64_t sat_mul(std::uint64_t a, std::uint64_t b) { return b && a > UINT64_MAX / b ? UINT64_MAX : a * b; }

std::uint64_t operations_of(const expr::Lowered& l) {
  // Per scope, how many times it runs a sample: its loop's trips times its parent's (a loop of 0 trips runs its body
  // never, so neither its nodes nor any loop inside it are charged; its entry is, in the parent).
  // A body runs its nodes, then replaces its states (one move each) and tests its counter, every trip, whatever its
  // nodes are: a loop whose update is loop-invariant has no nodes in its body and still runs its trips.
  std::vector<std::uint64_t> times(l.scopes.size(), 1);
  std::uint64_t n = 0;
  for (std::size_t s = 0; s < l.scopes.size(); ++s) {
    const expr::Scope& sc = l.scopes[s];
    std::uint64_t per = sc.nodes.size();
    for (std::uint32_t x : sc.nodes) {
      if (l.graph.nodes[x].op == eval::ExprOp::Sampled) per += 16;  // its place in the table, four samples and two mixes
      else if (l.graph.nodes[x].op == eval::kFetch) per += 8;       // a read, and most are of a texel read already
      if (l.graph.nodes[x].op == eval::ExprOp::Random) per += 24;   // three numbers made whole, and pcg3d
    }
    if (sc.loop != eval::kNone && sc.parent != eval::kNone) {
      times[s] = sat_mul(times[sc.parent], l.graph.nodes[sc.loop].index);
      per = sat_add(per, l.graph.nodes[sc.loop].args.size() / 2 + 1);  // the state moves and the loop's control
      n = sat_add(n, times[sc.parent]);                                // its entry, in the parent
    }
    n = sat_add(n, sat_mul(per, times[s]));
  }
  return std::max<std::uint64_t>(1, n);
}

namespace {

/// The instructions [a, b) of a tape run a sample, loops included: a LoopBegin of A trips runs its body and LoopEnd A
/// times (tape.h: LoopBegin {trips, slot, the instruction after LoopEnd}).
std::uint64_t tape_run(const std::vector<std::uint32_t>& w, std::uint32_t a, std::uint32_t b, unsigned depth) {
  std::uint64_t n = 0;
  for (std::uint32_t pc = a; pc < b;) {
    if (4ull * pc + 3 >= w.size() || depth > 64) return UINT64_MAX;  // malformed: charged as unbounded
    const std::uint32_t op = w[4 * pc] & 255u;
    if (op == std::uint32_t(expr::TapeOp::LoopBegin)) {
      const std::uint32_t trips = w[4 * pc + 1], after = w[4 * pc + 3];
      if (after <= pc + 1 || after > b) return UINT64_MAX;
      n = sat_add(n, 1);
      if (trips) n = sat_add(n, sat_mul(trips, sat_add(tape_run(w, pc + 1, after - 1, depth + 1), 1)));
      pc = after;
    } else {
      n = sat_add(n, 1);
      ++pc;
    }
  }
  return n;
}

/// A surface's folds. One whose place has no tape, for it holds more than 64 values at a time, is left out: it is lit as smooth across.
std::vector<Surface::Fold> folds_in(const eval::Graph& graph, std::span<const std::uint32_t> outputs) {
  std::vector<Surface::Fold> out;
  std::set<std::tuple<std::uint32_t, double, double, std::uint32_t>> met;  // a table's columns are read at one place
  for (const eval::Fold& f : eval::folds_of(graph, outputs)) {
    const eval::ExprNode& n = graph.nodes[f.node];
    const eval::SampledTable& t = *graph.tables.at(n.resource);
    if (!met.emplace(n.a, t.domain_min, t.domain_max, t.count()).second) continue;
    std::string error;
    const std::uint32_t place[3] = {n.a, n.a, n.a};
    const auto lowered = expr::lower(graph, place, 2, error);
    auto tape = lowered ? expr::compile_tape(*lowered, error) : std::nullopt;
    if (!tape) continue;
    expr::put_samples(tape->words, tape->headers(), *lowered);
    out.push_back({f.axis, std::move(tape->words), float(t.domain_min), float((t.count() - 1) / (t.domain_max - t.domain_min)), float(t.count() - 1)});
  }
  return out;
}

}  // namespace

std::uint64_t tape_operations(const std::vector<std::uint32_t>& words) {
  if (words.empty()) return 1;
  return std::max<std::uint64_t>(1, tape_run(words, 1, words[0] + 1, 0));
}

std::shared_ptr<const Package> Package::open(const ir::ResourceFn& resources, std::vector<SurfaceKey> keys) {
  auto p = std::make_shared<Package>();
  std::map<ir::Hash, std::shared_ptr<const eval::Graph>> graphs;
  std::map<ir::Hash, std::uint32_t> structures;
  eval::TablesByContent tables;
  std::map<std::pair<const eval::SampledTable*, std::uint32_t>, std::shared_ptr<const std::vector<std::uint32_t>>> columns;
  for (SurfaceKey& k : keys) {
    Surface s;
    if (p->index_.contains(k)) continue;
    s.key = std::move(k);
    auto g = graphs.find(s.key.kernel);
    if (g == graphs.end()) {
      const std::span<const std::uint8_t> bytes = resources ? resources(s.key.kernel) : std::span<const std::uint8_t>();
      std::shared_ptr<const eval::Graph> graph;
      if (!bytes.empty()) {
        if (auto read = eval::kernel_graph(bytes, resources.bytes(), tables)) graph = std::make_shared<const eval::Graph>(std::move(*read));
      }
      g = graphs.emplace(s.key.kernel, graph).first;
    }
    if (!g->second) {
      s.error = "engine.expr_surface: the kernel " + s.key.kernel.hex() + " is not an ExprGraph among the package's resources";
    } else if (s.key.outputs.size() != 3) {
      s.error = "engine.expr_surface: a surface names three outputs (x, y, z), not " + std::to_string(s.key.outputs.size());
    } else {
      std::string error;
      auto l = expr::lower(*g->second, s.key.outputs, s.key.params, error);
      if (!l) {
        s.error = "engine.expr_surface: " + error;
      } else {
        s.leaf_count = l->leaf_count;
        s.structure = l->structure;
        s.operations = operations_of(*l);
        s.slopes = expr::slopes_are_meant(*l);
        s.constants = expr::constant_words(*l), s.headers = std::uint32_t(l->constants.size());
        for (const expr::Column& c : l->columns) {
          auto& samples = columns[{c.table.get(), c.component}];
          if (!samples) samples = std::make_shared<const std::vector<std::uint32_t>>(expr::samples_of(c));
          s.columns.push_back(samples);
        }
        std::string terr;
        if (auto t = expr::compile_tape(*l, terr)) {
          s.tape_headers = t->headers();
          s.tape = std::move(t->words);
          s.tape_operations = tape_operations(s.tape);
        } else s.tape_error = "engine.expr_surface: " + terr;
        const auto [at, first] = structures.try_emplace(s.structure, std::uint32_t(structures.size()));
        if (first) p->structures_.push_back(s.structure);
        s.kernel = at->second;
        s.folds = folds_in(*g->second, s.key.outputs);
        s.lowered = std::make_shared<const expr::Lowered>(std::move(*l));
      }
    }
    p->index_[s.key] = p->surfaces_.size();
    p->surfaces_.push_back(std::move(s));
  }
  return p;
}

std::shared_ptr<const Package> Package::join(std::span<const std::shared_ptr<const Package>> packages) {
  auto out = std::make_shared<Package>();
  std::map<ir::Hash, std::uint32_t> structures;
  for (const auto& p : packages)
    for (const Surface& s : p->surfaces_) {
      if (!out->index_.try_emplace(s.key, out->surfaces_.size()).second) continue;
      Surface& mine = out->surfaces_.emplace_back(s);
      if (!s.lowered) continue;
      const auto [at, first] = structures.try_emplace(s.structure, std::uint32_t(structures.size()));
      if (first) out->structures_.push_back(s.structure);
      mine.kernel = at->second;
    }
  return out;
}

const Surface* Package::find(const ir::Hash& kernel, std::span<const std::uint32_t> outputs, std::uint32_t params) const {
  auto it = index_.find(Before::Parts{kernel, outputs, params});
  return it == index_.end() ? nullptr : &surfaces_[it->second];
}

Auxiliary::Auxiliary(std::span<const Surface* const> surfaces, bool tape, std::uint64_t from) : words(from), tape_(tape) {
  std::unordered_map<const Surface*, std::uint32_t> seen;
  for (const Surface* s : surfaces) {
    const auto [it, first] = seen.try_emplace(s, std::uint32_t(words));
    if (first) distinct_.emplace_back(s, words), words += own(*s).size();
    at.push_back(it->second);
  }
  for (const auto& [surface, place] : distinct_)
    for (const auto& column : surface->columns)
      if (samples_.try_emplace(column.get(), words).second) words += column->size();
}
void Auxiliary::write(std::byte* to) const {
  for (const auto& [surface, place] : distinct_) {
    if (const auto& aux = own(*surface); !aux.empty()) std::memcpy(to + 4 * place, aux.data(), 4 * aux.size());
    // Its headers count from its own first word, which every sample follows.
    const std::uint64_t headers = place + (tape_ ? surface->tape_headers : surface->headers);
    for (std::size_t k = 0; k < surface->columns.size(); ++k) {
      const std::uint32_t from = std::uint32_t(samples_.at(surface->columns[k].get()) - place);
      std::memcpy(to + 4 * (headers + expr::kColumnHeader * k), &from, 4);
    }
  }
  for (const auto& [samples, place] : samples_) std::memcpy(to + 4 * place, samples->data(), 4 * samples->size());
}

std::optional<std::array<float, 6>> about(const Package& package, const scene::Kernel& k, std::uint32_t step) {
  constexpr std::array kPlaces{0.f, .13f, .29f, .47f, .575f, .68f, .86f, 1.f};  // of each side of the domain; uneven, or a wave could be 0 at them all
  static_assert(kPlaces.size() * kPlaces.size() == expr::kTapePlaces);
  constexpr std::uint64_t kMost = 2000;  // instructions a place
  const Surface* s = package.find(k.kernel, k.outputs);
  if (!s || k.texture_count || s->tape.empty() || !s->columns.empty() || s->tape_operations > kMost || k.outputs.size() != 3) return std::nullopt;
  const std::uint32_t of = std::min(step, leaf_steps(k) - 1);
  if (k.params.size() < std::size_t(of + 1) * k.leaf_count) return std::nullopt;
  const auto leaves = std::span(k.params).subspan(std::size_t(of) * k.leaf_count, k.leaf_count);
  ir::Hash key;
  {
    std::vector<std::uint32_t> bits{std::uint32_t(s - package.surfaces_.data())};
    for (const float d : k.domain) bits.push_back(std::bit_cast<std::uint32_t>(d));
    for (const float l : leaves) bits.push_back(std::bit_cast<std::uint32_t>(l));
    key = ir::blake3({reinterpret_cast<const std::uint8_t*>(bits.data()), 4 * bits.size()});
    const std::lock_guard lock(package.asked_);
    if (const auto it = package.about_.find(key); it != package.about_.end()) return it->second;
  }
  const auto keep = [&](std::optional<std::array<float, 6>> box) {
    constexpr std::size_t kKept = 4096;
    const std::lock_guard lock(package.asked_);
    if (package.about_.size() >= kKept) package.about_.clear();
    return package.about_.insert_or_assign(key, box).first->second;
  };
  std::array<float, 6> box{INFINITY, INFINITY, INFINITY, -INFINITY, -INFINITY, -INFINITY};
  expr::TapePlaces u, v;
  for (std::size_t i = 0; i < u.size(); ++i)
    u[i] = std::lerp(k.domain[0], k.domain[1], kPlaces[i % kPlaces.size()]), v[i] = std::lerp(k.domain[2], k.domain[3], kPlaces[i / kPlaces.size()]);
  const auto at = expr::run_tape_over(s->tape, u, v, leaves);
  for (std::size_t a = 0; a < 3; ++a)
    for (const float p : at[a]) box[a] = std::min(box[a], p), box[3 + a] = std::max(box[3 + a], p);
  for (std::size_t a = 0; a < 3; ++a) {
    const float more = .25f * (box[3 + a] - box[a]);
    if (!std::isfinite(more) || more < 0) return keep(std::nullopt);
    box[a] -= more, box[3 + a] += more;
  }
  return keep(box);
}

void put_folds(std::vector<std::uint32_t>& to, const Surface* surface, const scene::Kernel& k, const StreamsLayout& l) {
  to.insert(to.end(), {l.folds, l.side_corners()});
  const std::uint32_t samples[2] = {k.u_samples, k.v_samples}, words[2] = {(k.u_samples + 31) / 32, (k.v_samples + 31) / 32};
  const std::size_t at = to.size();
  to.resize(at + std::size_t(l.steps) * (words[0] + words[1]), 0);
  if (!surface || surface->leaf_count != k.leaf_count || k.params.size() < std::size_t(l.steps) * k.leaf_count) return;  // node.cpp refuses it
  for (std::uint32_t step = 0; step < l.steps; ++step)
    for (const Surface::Fold& f : surface->folds) {
      const std::uint32_t n = samples[f.axis];
      const float a = k.domain[2 * f.axis], b = k.domain[2 * f.axis + 1];
      std::uint32_t* const bits = &to[at + std::size_t(step) * (words[0] + words[1]) + (f.axis ? words[0] : 0)];
      std::vector<float> places(n);
      for (std::uint32_t first = 0; first < n; first += std::uint32_t(expr::kTapePlaces)) {
        expr::TapePlaces own, other;
        other.fill(k.domain[2 - 2 * f.axis]);  // where along the other way is the same
        for (std::uint32_t i = 0; i < own.size(); ++i) own[i] = a + (b - a) * (float(std::min(first + i, n - 1)) / float(n - 1));  // as the evaluators have it
        const auto x = expr::run_tape_over(f.tape, f.axis ? other : own, f.axis ? own : other, std::span(k.params).subspan(std::size_t(step) * k.leaf_count, k.leaf_count))[0];
        for (std::uint32_t i = 0; i < own.size() && first + i < n; ++i) places[first + i] = (x[i] - f.from) * f.scale;
      }
      // A line lies on an entry where its place is that one's but for rounding, that of the place or of the parameter that it was
      // worked out from, which a place says nothing of (v - 1000). So a share of a cell is asked for, too, or of a stretch of
      // the table where that is less: too small to see, and a quarter of the way to where a side is evaluated.
      for (std::uint32_t i = 0; i < n; ++i) {
        const float place = places[i], entry = std::round(place);
        const float rounded = 0x1p-21f * (f.last + std::abs(place));
        const float cell = std::min(i ? std::abs(place - places[i - 1]) : INFINITY, i + 1 < n ? std::abs(places[i + 1] - place) : INFINITY);
        if (entry >= 0 && entry <= f.last && std::abs(place - entry) <= std::max(std::min(rounded, .25f), 0x1p-8f * std::min(cell, 1.f))) bits[i / 32] |= 1u << (i % 32);
      }
    }
}

std::vector<SurfaceKey> surfaces_of(std::span<const std::shared_ptr<const scene::FrameDescription>> frames) {
  std::vector<SurfaceKey> out;
  std::set<SurfaceKey> seen;
  for (const auto& d : frames) {
    if (!d || !d->scene3) continue;
    for (const auto& placed : d->scene3->runs) {
      if (!placed.run->formula && !placed.run->sampled) continue;
      for (const scene::Draw3& draw : placed.run->draws) {
        if (draw.shape && scene::bent(*draw.shape))
          if (SurfaceKey bend{draw.shape->bend.kernel, draw.shape->bend.outputs, 3}; seen.insert(bend).second) out.push_back(std::move(bend));
        if (draw.kind != scene::Draw3::Kind::Kernel) continue;
        const scene::Kernel& k = draw.kernel;
        if (std::uint64_t(k.u_samples) * k.v_samples == 0) continue;
        SurfaceKey key{k.kernel, k.outputs};
        if (seen.insert(key).second) out.push_back(std::move(key));
        if (!k.rest.empty())
          if (SurfaceKey rest{k.kernel, k.rest}; seen.insert(rest).second) out.push_back(std::move(rest));
        if (!numbered(draw)) continue;
        SurfaceKey number{k.kernel, std::vector<std::uint32_t>(3, draw.color_by->output)};
        if (seen.insert(number).second) out.push_back(std::move(number));
      }
    }
  }
  return out;
}

}  // namespace palladion::render::exprnodes
