#include "palladion/eval/bake.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <map>
#include <string>
#include <thread>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/expr_program.h"
#include "palladion/eval/properties.h"
#include "palladion/eval/time.h"

namespace palladion::eval {

namespace {

namespace S = palladion::schema;

constexpr std::uint32_t kMaxSubsteps = 256;

struct Failure {
  std::uint32_t track, clip;
  std::string message;
};

/// Evaluates the values one track's bakes read. One per track, on one thread.
class TrackBaker {
 public:
  TrackBaker(const S::ScenePackage& pkg, const Graph& graph, std::span<const S::SolvedInterval> solved,
             const std::map<std::uint32_t, std::int32_t>& preds,
             std::uint32_t track)
      : pkg_(pkg), graph_(graph), solved_(solved), preds_(preds), t_(track),
        tr_(*pkg.composition()->tracks()->Get(track)), grid_(pkg.frame_rate()->num(), pkg.frame_rate()->den()),
        dims_(property_info(tr_.property())->components) {}

  /// Bakes every Spring of the track, in clip order.
  void run(std::vector<Bake>& out, std::vector<Failure>& failures) {
    for (std::uint32_t c = 0; c < tr_.clips()->size(); ++c) {
      if (tr_.clips()->Get(c)->content_type() != S::ClipContent::Spring) continue;
      if (!end_value(std::int32_t(c))) break;
    }
    for (auto& [c, bake] : bakes_) out.push_back({t_, c, std::move(bake)});
    for (auto& f : failures_) failures.push_back(std::move(f));
  }

 private:
  using Vec = std::vector<double>;

  const S::Clip& clip(std::uint32_t c) const { return *tr_.clips()->Get(c); }
  std::int64_t start_flicks(std::uint32_t c) const { return grid_.frame_start(solved_[clip(c).interval()].start()); }
  std::int64_t end_flicks(std::uint32_t c) const { return grid_.frame_start(solved_[clip(c).interval()].end()); }

  Vec evaluate(std::span<const std::uint32_t> outputs, std::int64_t at, std::span<const double> params) const {
    std::string error;
    const auto program = Program::compile(graph_, outputs, std::uint32_t(params.size()), error);
    Vec out(outputs.size());
    program->evaluate(Point{FrameGrid::seconds(at), params}, out);
    return out;
  }
  Vec value(S::Value type, const void* v, std::int64_t at) const {
    if (type == S::Value::Constant) {
      const auto* values = static_cast<const S::Constant*>(v)->values();
      return Vec(values->begin(), values->end());
    }
    const auto* o = static_cast<const S::ExprRef*>(v)->outputs();
    const std::vector<std::uint32_t> outputs(o->begin(), o->end());
    return evaluate(outputs, at, {});
  }
  /// The property's base value at `at` (Flicks).
  Vec base(std::int64_t at) const {
    const S::Node& n = *pkg_.composition()->nodes()->Get(tr_.node());
    if (n.properties())
      for (const S::Property* p : *n.properties())
        if (p->id() == tr_.property()) return value(p->value_type(), p->value(), at);
    const PropertyInfo* info = property_info(tr_.property());
    return Vec(info->unset.begin(), info->unset.begin() + info->components);
  }
  /// The current value a clip starts from: its predecessor's end value, or the base value.
  std::optional<Vec> current(std::uint32_t c) {
    const std::int32_t p = preds_.at(c);
    if (p < 0) return base(start_flicks(c));
    return end_value(p);
  }

  /// A clip's end value (bakes a Spring on the way); nothing after a failure.
  std::optional<Vec> end_value(std::int32_t c) {
    if (auto it = ends_.find(c); it != ends_.end()) return it->second;
    const S::Clip& cl = clip(std::uint32_t(c));
    const std::int64_t at = end_flicks(std::uint32_t(c));
    std::optional<Vec> out;
    switch (cl.content_type()) {
      case S::ClipContent::Tween: {
        const S::Tween& tw = *cl.content_as_Tween();
        const std::optional<Vec> from =
            tw.from_type() == S::Value::FromCurrent ? current(std::uint32_t(c)) : value(tw.from_type(), tw.from(), at);
        if (!from) return std::nullopt;
        const Vec to = value(tw.to_type(), tw.to(), at);
        double r = 1.0;
        if (tw.rate() != kNone) {
          const std::uint32_t rate[1] = {tw.rate()};
          const double one[1] = {1.0};
          r = evaluate(rate, at, one)[0];
        }
        out = Vec(dims_);
        tween_value(tr_.property(), *from, to, r, *out);
        break;
      }
      case S::ClipContent::ExprClip: {
        const auto* o = cl.content_as_ExprClip()->value()->outputs();
        const std::vector<std::uint32_t> outputs(o->begin(), o->end());
        const double local[1] = {FrameGrid::seconds(at - start_flicks(std::uint32_t(c)))};
        out = evaluate(outputs, at, local);
        break;
      }
      case S::ClipContent::ProgressClip: {  // at progress 1, from the current value (C3 AD7)
        const std::optional<Vec> from = current(std::uint32_t(c));
        if (!from) return std::nullopt;
        const auto* o = cl.content_as_ProgressClip()->value()->outputs();
        const std::vector<std::uint32_t> outputs(o->begin(), o->end());
        Vec params{1.0};  // progress 1, the current value, the clip's length in seconds (C3 AD13)
        params.insert(params.end(), from->begin(), from->end());
        params.push_back(FrameGrid::seconds(at - start_flicks(std::uint32_t(c))));
        out = evaluate(outputs, at, params);
        break;
      }
      case S::ClipContent::Spring: out = bake(std::uint32_t(c)); break;
      default: break;
    }
    if (out) ends_[c] = *out;
    return out;
  }

  /// Bakes a Spring; returns its end value.
  std::optional<Vec> bake(std::uint32_t c) {
    const std::optional<Vec> x0 = current(c);
    if (!x0) return std::nullopt;
    const S::Spring& sp = *clip(c).content_as_Spring();
    const double k = sp.stiffness(), damping = sp.damping(), m = sp.mass();
    const std::int64_t t0 = start_flicks(c), length = end_flicks(c) - t0;
    const std::int64_t steps = (length + kBakeStepFlicks - 1) / kBakeStepFlicks;
    const double h = FrameGrid::seconds(kBakeStepFlicks);
    const double rate = std::max(std::sqrt(k / m), damping / m);
    std::uint32_t n = 1;
    while (n < kMaxSubsteps && h / n * rate > 1.0) n *= 2;
    if (!(h / n * rate <= 1.0)) {
      failures_.push_back({t_, c, "the Spring (stiffness " + std::to_string(k) + ", damping " + std::to_string(damping) +
                                      ", mass " + std::to_string(m) +
                                      ") is too stiff to bake at 240 Hz with 256 substeps; soften it or raise its mass"});
      return std::nullopt;
    }
    const double hs = h / n;

    // The target at absolute time: a constant, or its expression at `seconds`, read
    // no later than the clip's end. The last step overruns the end when the span is
    // not a whole number of steps; its target holds the end's value there, so no
    // value outside the solved span is read (and the bake stays a pure function of
    // the span, whatever the thread count).
    const double end_seconds = FrameGrid::seconds(t0 + length);
    std::optional<Program> target_program;
    Vec target_constant;
    if (sp.target_type() == S::Value::Constant) {
      const auto* values = sp.target_as_Constant()->values();
      target_constant.assign(values->begin(), values->end());
    } else {
      const auto* o = sp.target_as_ExprRef()->outputs();
      const std::vector<std::uint32_t> outputs(o->begin(), o->end());
      std::string error;
      target_program = Program::compile(graph_, outputs, 0, error);
    }
    auto target = [&](double seconds, Vec& out) {
      if (!target_program) {
        out = target_constant;
        return;
      }
      target_program->evaluate(Point{std::min(seconds, end_seconds), {}}, out);
    };

    Vec x = *x0, v(dims_, 0.0), values, derivatives;
    values.reserve(std::size_t(steps + 1) * dims_);
    derivatives.reserve(std::size_t(steps + 1) * dims_);
    auto record = [&]() {
      values.insert(values.end(), x.begin(), x.end());
      derivatives.insert(derivatives.end(), v.begin(), v.end());
    };
    auto accel = [&](double xi, double vi, double ti) { return ((k * (ti - xi)) - (damping * vi)) / m; };
    record();
    Vec ta(dims_), tb(dims_), tc(dims_);
    for (std::int64_t s = 0; s < steps; ++s) {
      const double base_seconds = FrameGrid::seconds(t0 + s * kBakeStepFlicks);
      target(base_seconds, ta);
      for (std::uint32_t j = 0; j < n; ++j) {
        const double t = base_seconds + (hs * j);
        target(t + (hs * 0.5), tb);
        target(t + hs, tc);
        for (std::uint32_t i = 0; i < dims_; ++i) {
          const double k1x = v[i], k1v = accel(x[i], v[i], ta[i]);
          const double k2x = v[i] + ((hs * 0.5) * k1v), k2v = accel(x[i] + ((hs * 0.5) * k1x), k2x, tb[i]);
          const double k3x = v[i] + ((hs * 0.5) * k2v), k3v = accel(x[i] + ((hs * 0.5) * k2x), k3x, tb[i]);
          const double k4x = v[i] + (hs * k3v), k4v = accel(x[i] + (hs * k3x), k4x, tc[i]);
          x[i] = x[i] + ((hs / 6.0) * (((k1x + (2.0 * k2x)) + (2.0 * k3x)) + k4x));
          v[i] = v[i] + ((hs / 6.0) * (((k1v + (2.0 * k2v)) + (2.0 * k3v)) + k4v));
        }
        std::swap(ta, tc);
      }
      record();
    }
    // Values and derivatives alike: an acceleration can overflow while positions stay
    // finite, and the Hermite interpolant reads both.
    for (const Vec* samples : {&values, &derivatives})
      for (double value : *samples)
        if (!std::isfinite(value)) {
          failures_.push_back({t_, c, "the Spring's bake is not finite: its target, its start value or its motion "
                                      "overflows a double"});
          return std::nullopt;
        }

    flatbuffers::FlatBufferBuilder fbb(1024 + 16 * values.size());
    fbb.ForceDefaults(true);
    const auto vo = fbb.CreateVector(values), dv = fbb.CreateVector(derivatives);
    fbb.Finish(S::CreateBakedTrackData(fbb, kBakeStepFlicks, dims_, vo, dv));
    std::vector<std::uint8_t> bytes(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
    Vec end(dims_);
    sample_baked(*flatbuffers::GetRoot<S::BakedTrackData>(bytes.data()), length, end);
    bakes_[c] = std::move(bytes);
    return end;
  }

  const S::ScenePackage& pkg_;
  const Graph& graph_;
  std::span<const S::SolvedInterval> solved_;
  const std::map<std::uint32_t, std::int32_t>& preds_;
  std::uint32_t t_;
  const S::Track& tr_;
  FrameGrid grid_;
  std::uint32_t dims_;
  std::map<std::int32_t, Vec> ends_;
  std::map<std::uint32_t, std::vector<std::uint8_t>> bakes_;
  std::vector<Failure> failures_;
};

}  // namespace

void sample_baked(const schema::BakedTrackData& data, std::int64_t local, std::span<double> out) {
  const std::uint32_t dims = data.dims();
  const auto* values = data.values();
  const auto* derivs = data.derivatives();
  const std::int64_t samples = std::int64_t(values->size() / dims);
  const std::int64_t step = data.step();
  local = std::clamp<std::int64_t>(local, 0, (samples - 1) * step);
  const std::int64_t i = std::min(local / step, std::max<std::int64_t>(samples - 2, 0));
  if (samples == 1) {
    for (std::uint32_t j = 0; j < dims; ++j) out[j] = values->Get(j);
    return;
  }
  const double u = double(local - i * step) / double(step), h = FrameGrid::seconds(step);
  const double u2 = u * u, u3 = u2 * u;
  const double h00 = ((2.0 * u3) - (3.0 * u2)) + 1.0, h10 = (u3 - (2.0 * u2)) + u, h01 = (-2.0 * u3) + (3.0 * u2),
               h11 = u3 - u2;
  for (std::uint32_t j = 0; j < dims; ++j) {
    const std::size_t a = std::size_t(i) * dims + j, b = a + dims;
    out[j] = (((h00 * values->Get(a)) + ((h10 * h) * derivs->Get(a))) + (h01 * values->Get(b))) +
             ((h11 * h) * derivs->Get(b));
  }
}

void sample_step(const schema::BakedTrackData& data, schema::PropertyId property, std::int64_t local,
                 std::span<double> out, bool hold) {
  if (data.first() != 0 || (data.jumps() && data.jumps()->size())) {
    local = std::max<std::int64_t>(local - data.first() * data.step(), 0);
    if (const auto* jumps = data.jumps(); jumps && !hold)
      hold = std::binary_search(jumps->begin(), jumps->end(), std::uint32_t(std::min<std::int64_t>(local / data.step(), 0xFFFFFFFF)));
  }
  sample_step(std::span<const double>(data.values()->data(), data.values()->size()), data.dims(), data.step(),
              property, local, out, hold);
}

bool step_copies(const schema::StepClip& clip, schema::PropertyId property) {
  const PropertyInfo* info = property_info(property);
  return clip.sample_mode() == schema::SampleMode::Hold || (info && info->discrete);
}

void sample_step(std::span<const double> values, std::uint32_t dims, std::int64_t step, schema::PropertyId property,
                 std::int64_t local, std::span<double> out, bool hold) {
  const std::int64_t samples = std::int64_t(values.size() / dims);
  local = std::clamp<std::int64_t>(local, 0, (samples - 1) * step);
  const std::int64_t i = local / step, r = local - i * step;
  const std::size_t a = std::size_t(i) * dims;
  const PropertyInfo* info = property_info(property);
  if (r == 0 || hold || (info && info->discrete)) {
    for (std::uint32_t j = 0; j < dims; ++j) out[j] = values[a + j];
    return;
  }
  std::array<double, 4> from{}, to{};
  for (std::uint32_t j = 0; j < dims; ++j) {
    from[j] = values[a + j];
    to[j] = values[a + dims + j];
  }
  tween_value(property, std::span<const double>(from.data(), dims), std::span<const double>(to.data(), dims),
              double(r) / double(step), out.first(dims));
}

std::optional<std::vector<Bake>> bake_stateful(const schema::ScenePackage& package, const PackageResources& resources,
                                               std::span<const schema::SolvedInterval> solved,
                                               std::span<const Predecessor> predecessors, unsigned threads,
                                               ir::Diagnostics& diagnostics) {
  std::vector<Bake> out;
  const auto* comp = package.composition();
  if (!comp || !comp->tracks()) return out;
  // The tracks with a Spring, and each one's resolved predecessors.
  std::map<std::uint32_t, std::map<std::uint32_t, std::int32_t>> preds;
  for (const Predecessor& p : predecessors) preds[p.track][p.clip] = p.predecessor;
  std::vector<std::uint32_t> work;
  for (std::uint32_t t = 0; t < comp->tracks()->size(); ++t) {
    const auto* clips = comp->tracks()->Get(t)->clips();
    if (clips && std::any_of(clips->begin(), clips->end(),
                             [](const S::Clip* c) { return c->content_type() == S::ClipContent::Spring; }))
      work.push_back(t);
  }
  if (work.empty()) return out;

  const Graph graph = package_graph(package, resources);
  // A Sampled node left unbound (its table not valid) would fail a program the bake
  // relies on: refused here, so the bake never runs without its tables.
  for (std::uint32_t i = 0; i < graph.nodes.size(); ++i)
    if (const ExprNode& e = graph.nodes[i];
        e.op == ExprOp::Sampled && (!graph.tables.count(e.resource) || e.index >= graph.tables.at(e.resource)->dims)) {
      diagnostics.add(ir::code("PACKAGE_INVALID"), "expression node " + std::to_string(i) +
                                                       " (Sampled) is not bound to a valid sampled function");
      return std::nullopt;
    }
  std::vector<std::vector<Bake>> results(work.size());
  std::vector<std::vector<Failure>> failures(work.size());
  for (std::uint32_t t : work) preds[t];  // every worked track has an entry, so workers only read the map
  std::atomic<std::size_t> next{0};
  auto worker = [&]() {
    for (std::size_t i; (i = next.fetch_add(1)) < work.size();)
      TrackBaker(package, graph, solved, preds.at(work[i]), work[i]).run(results[i], failures[i]);
  };
  const unsigned count =
      std::max(1u, std::min<unsigned>(threads ? threads : std::thread::hardware_concurrency(), unsigned(work.size())));
  std::vector<std::thread> pool;
  for (unsigned k = 1; k < count; ++k) pool.emplace_back(worker);
  worker();
  for (std::thread& th : pool) th.join();

  bool ok = true;
  for (std::size_t i = 0; i < work.size(); ++i) {
    for (const Failure& f : failures[i]) {
      ok = false;
      ir::Diagnostic& d = diagnostics.add(ir::code("PACKAGE_INVALID"), f.message);
      const S::Track& tr = *comp->tracks()->Get(f.track);
      if (comp->nodes() && tr.node() < comp->nodes()->size()) d.node_id = comp->nodes()->Get(tr.node())->id();
      if (const auto* p = tr.clips()->Get(f.clip)->provenance()) {
        if (p->file()) d.file = p->file()->str();
        d.line = p->line();
      }
    }
    for (Bake& b : results[i]) out.push_back(std::move(b));
  }
  if (!ok) return std::nullopt;
  return out;
}

}  // namespace palladion::eval
