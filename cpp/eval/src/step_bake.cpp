#include "palladion/eval/step_bake.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <tuple>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/properties.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/time.h"
#include "palladion/eval/trail.h"
#include "own_time.h"
#include "scene_impl.h"
#include "step_stage_impl.h"

namespace palladion::eval {

namespace {

namespace S = palladion::schema;

std::atomic<bool> groups_reversed{false};

using namespace step_stage;  // the shared helpers (step_stage_impl.h)

/// A step clip as the loop runs it.
struct Run {
  const StepClipPlan* plan = nullptr;
  const TrackEval* track = nullptr;
  const ClipEval* clip = nullptr;
  std::uint32_t dims = 0;
  std::vector<std::uint32_t> live, captured;  // its step's reads (ClipGraph::Clip)
  Vec4 prev{}, out{};
  bool refused = false;  // STEP_NOT_FINITE reported: its first bad frame only
  std::vector<double> taken;  // at the frame in hand: what it reads, `live` and then `captured`; and what its step is given
  double params[7] = {};
  std::int32_t joint = -1;  // of the Joints
};

/// Clips whose steps are one long loop between them, a chain that lies on something: worked out together once a frame, where
/// they are given the same and find the same at every read.
struct Joint {
  std::vector<std::size_t> runs;
  Program program;
  std::vector<double> out;
  std::int64_t frame = std::numeric_limits<std::int64_t>::min();
  bool same = false;  // at `frame`
};

/// Those of the runs, and in each its Joint. Never of clips whose step reads its own sample before.
std::vector<Joint> joints_of(const SceneEvaluator::Impl& e, std::vector<Run>& runs) {
  std::vector<Joint> out;
  std::map<std::tuple<std::uint32_t, std::uint32_t, std::int64_t, std::int64_t, std::uint32_t>, std::vector<std::vector<std::size_t>>> of;
  for (std::size_t i = 0; i < runs.size(); ++i) {
    const Run& r = runs[i];
    if (!r.clip->expr || r.clip->expr->reads_param(1, 1 + r.dims)) continue;
    auto& groups = of[{e.domains.empty() ? 0u : e.domain_of[r.plan->node], r.plan->order, r.plan->f0, r.plan->f1, r.dims}];
    const auto g = std::ranges::find_if(groups, [&](const auto& x) { return runs[x[0]].clip->expr->shares_loop(*r.clip->expr); });
    if (g != groups.end()) g->push_back(i);
    else if (r.clip->expr->shares_loop(*r.clip->expr)) groups.push_back({i});
  }
  for (const auto& [_, groups] : of)
    for (const std::vector<std::size_t>& g : groups) {
      if (g.size() < 2) continue;
      std::vector<const Program*> programs;
      for (const std::size_t i : g) programs.push_back(runs[i].clip->expr.get()), runs[i].joint = std::int32_t(out.size());
      Joint& j = out.emplace_back(Joint{g, Program::joined(programs), {}});
      j.out.resize(j.program.output_count());
    }
  return out;
}

/// The runs in the order their loops go: one loop, but where nodes with time of their own are stepped (own_time.h). A step
/// clip runs along its own node's time, so what another domain reads of it can be any of its samples, a later frame's
/// among them. So each domain's clips run whole before those of a domain that can reach them at another time, and only
/// domains that can reach one another go frame by frame together. Each batch: places in `runs`, ascending.
std::vector<std::vector<std::size_t>> batches_of(const SceneEvaluator::Impl& e, std::span<const Run> runs) {
  std::vector<std::vector<std::size_t>> out;
  if (e.domains.empty()) {
    out.emplace_back();
    for (std::size_t i = 0; i < runs.size(); ++i) out[0].push_back(i);
    return out;
  }
  std::map<std::uint32_t, std::vector<std::size_t>> of;  // by domain
  for (std::size_t i = 0; i < runs.size(); ++i) of[e.domain_of[runs[i].plan->node]].push_back(i);
  std::vector<std::uint32_t> domains;
  for (const auto& [d, _] : of) domains.push_back(d);
  const std::size_t n = domains.size();
  std::vector<std::vector<char>> reach(n, std::vector<char>(n, 0));
  // What a run can take at any time: all that its reads wait for, whatever is in force, and what clips take once.
  const ClipGraph& graph = *e.clip_graph;
  // A package that reads nothing has no order of waiting to walk (StepOrder): there no domain can reach another.
  for (std::size_t a = 0; a < n && !graph.steps().position.empty(); ++a) {
    std::vector<char> seen(graph.steps().order.size(), 0);
    std::vector<std::uint32_t> stack;
    const auto take = [&](const std::vector<std::uint32_t>& reads) {
      for (const std::uint32_t r : reads)
        stack.insert(stack.end(), graph.steps().read_steps[r].begin(), graph.steps().read_steps[r].end());
    };
    for (const std::size_t i : of[domains[a]]) {
      take(runs[i].live), take(runs[i].captured);
      stack.push_back(graph.steps().position[step_index(runs[i].plan->node, EvalStep::Kind::Property, runs[i].plan->property)]);
    }
    while (!stack.empty()) {
      const std::uint32_t q = stack.back();
      stack.pop_back();
      if (seen[q]) continue;
      seen[q] = 1;
      const EvalStep& step = graph.steps().order[q];
      stack.insert(stack.end(), graph.steps().waits[q].begin(), graph.steps().waits[q].end());
      for (std::uint32_t d = e.domain_of[step.node]; d != 0; d = e.domains[d].parent)  // and what says at which time it is
        take(e.domains[d].shown_reads), take(e.domains[d].own_reads);
      const std::int32_t t = step.kind == EvalStep::Kind::Property ? graph.track_of(step.node, step.property)
                             : step.kind == EvalStep::Kind::Geometry ? graph.track_of(step.node, S::PropertyId::Geometry) : -1;
      if (t < 0) continue;
      for (const ClipGraph::Clip& c : graph.tracks()[std::size_t(t)].clips) {
        take(c.captured);
        if (c.kind != S::ClipContent::StepClip) continue;
        const auto b = std::lower_bound(domains.begin(), domains.end(), e.domain_of[step.node]);
        if (b != domains.end() && *b == e.domain_of[step.node]) reach[a][std::size_t(b - domains.begin())] = 1;
      }
    }
  }
  for (std::size_t k = 0; k < n; ++k)
    for (std::size_t a = 0; a < n; ++a)
      if (reach[a][k])
        for (std::size_t b = 0; b < n; ++b) reach[a][b] |= reach[k][b];
  std::vector<char> done(n, 0);
  for (std::size_t left = n; left > 0;)
    for (std::size_t a = 0; a < n; ++a) {
      if (done[a]) continue;
      const auto together = [&](std::size_t b) { return b == a || (reach[a][b] && reach[b][a]); };
      bool ready = true;
      for (std::size_t b = 0; b < n; ++b) ready = ready && (done[b] || !reach[a][b] || together(b));
      if (!ready) continue;
      std::vector<std::size_t>& batch = out.emplace_back();
      for (std::size_t b = 0; b < n; ++b)
        if (!done[b] && together(b)) {
          batch.insert(batch.end(), of[domains[b]].begin(), of[domains[b]].end());
          done[b] = 1, --left;
        }
      std::sort(batch.begin(), batch.end());
    }
  return out;
}

}  // namespace

void set_step_groups_reversed(bool on) { groups_reversed.store(on, std::memory_order_relaxed); }

std::vector<StepClipPlan> plan_steps(const S::ScenePackage& pkg) {
  std::vector<StepClipPlan> out;
  const S::Composition* comp = pkg.composition();
  const auto* tracks = comp ? comp->tracks() : nullptr;
  const auto* solved = pkg.baked() ? pkg.baked()->solved() : nullptr;
  if (!tracks) return out;
  for (std::uint32_t t = 0; t < tracks->size(); ++t) {
    const S::Track& tr = *tracks->Get(t);
    for (std::uint32_t c = 0; tr.clips() && c < tr.clips()->size(); ++c) {
      const S::Clip& cl = *tr.clips()->Get(c);
      const S::StepClip* st = cl.content_as_StepClip();
      if (!st || st->source() != S::StepSource::Traced) continue;
      StepClipPlan p{t, c, tr.node(), tr.property(), st->order()};
      if (solved && cl.interval() < solved->size()) {
        p.f0 = solved->Get(cl.interval())->start();
        p.f1 = solved->Get(cl.interval())->end();
      }
      out.push_back(p);
    }
  }
  std::sort(out.begin(), out.end(), [](const StepClipPlan& a, const StepClipPlan& b) {
    return std::tuple(a.order, a.track, a.clip) < std::tuple(b.order, b.track, b.clip);
  });
  return out;
}

std::optional<std::vector<Bake>> run_step_bakes(const SceneEvaluator& evaluator, std::span<const StepClipPlan> plan,
                                                ir::Diagnostics& d, StepBakeStats* stats) {
  using Leave = ClipGraph::Leave;
  const SceneEvaluator::Impl& e = impl_of(evaluator);
  const S::Composition& comp = *e.pkg->composition();
  std::vector<Bake> rows;
  if (plan.empty()) return rows;
  if (!e.step_stage || !e.clip_graph) {
    d.add(ir::code("BUILD_INTERNAL"), "step bake: the evaluator was not created for the step stage");
    return std::nullopt;
  }
  const ClipGraph& graph = *e.clip_graph;
  const std::int64_t F = e.grid.frame_start(1);
  std::uint64_t steps_run = 0;

  std::vector<Run> runs;
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::uint32_t> order;  // (track, clip) -> StepClip.order
  for (const StepClipPlan& p : plan) {
    Run r;
    r.plan = &p;
    r.track = &e.tracks[p.track];
    r.clip = &r.track->clips[p.clip];
    r.dims = r.track->components;
    if (r.clip->store < 0) {
      d.add(ir::code("BUILD_INTERNAL"), "step bake: track " + std::to_string(p.track) + ", clip " +
                                            std::to_string(p.clip) + " has a bake already or no samples to write");
      return std::nullopt;
    }
    const ClipGraph::Clip& gc = graph.clip(p.track, p.clip);
    r.live = gc.step_live;
    r.captured = gc.captured;
    order[{p.track, p.clip}] = p.order;
    runs.push_back(std::move(r));
  }
  std::vector<Joint> joints = joints_of(e, runs);

  // Every clip's start and end, frames: W(r, k) is the same at every frame strictly between two.
  std::vector<std::int64_t> bounds;
  for (const ClipGraph::Track& tr : graph.tracks())
    for (const ClipGraph::Clip& c : tr.clips) bounds.insert(bounds.end(), {c.start, c.end});
  std::sort(bounds.begin(), bounds.end());
  bounds.erase(std::unique(bounds.begin(), bounds.end()), bounds.end());
  // An interval of frames between bounds, or -1 for a bound itself.
  auto interval_of = [&](std::int64_t f) -> std::int64_t {
    const auto it = std::lower_bound(bounds.begin(), bounds.end(), f);
    return it != bounds.end() && *it == f ? -1 : std::int64_t(it - bounds.begin());
  };

  // The defect of row 10 (C3 AD13, BUILD_INTERNAL): a read reached a sample not yet written.
  auto defect = [&](const Run& reader, std::int64_t k) {
    if (!e.step_defect.set) return false;
    const auto& x = e.step_defect;
    const TrackEval& tr = e.tracks[x.track];
    if (!e.domains.empty()) {
      at_clip(d, ir::code("BAKE_INPUT_UNAVAILABLE"), comp, *reader.plan,
              subject(comp, reader.plan->node, reader.plan->property) + ", stepped frame by frame, needs at its frame " +
                  std::to_string(k) + " a later one of " + node_name(comp, tr.node) + "." + property_name(tr.property) +
                  ", which is stepped along with it: a time of its own that runs ahead leads from the one to the other")
          .time_start = e.grid.frame_start(k);
      return true;
    }
    const auto o = order.find({x.track, x.clip});
    std::int64_t frame = k;  // the frame of the sample read
    for (const Run& r : runs)
      if (r.plan->track == x.track && r.plan->clip == x.clip) frame = r.plan->f0 + x.sample;
    ir::Diagnostic& diag = at_clip(
        d, ir::code("BUILD_INTERNAL"), comp, *reader.plan,
        subject(comp, reader.plan->node, reader.plan->property) + ": the step bake read " + node_name(comp, tr.node) +
            "." + property_name(tr.property) + " at frame " + std::to_string(frame) + " before the StepClip at " +
            written_at(comp, x.track, x.clip) + " (order " +
            (o == order.end() ? std::string("?") : std::to_string(o->second)) +
            ") had written it: a defect of the engine, not of the scene.");
    diag.time_start = e.grid.frame_start(frame);
    return true;
  };

  // As the run's domain sees it at its own time: S3 at frame k, S3 at frame k - 1, and S1 at frame k.
  struct States {
    StateScene scenes[3];
    StateScene *cur = &scenes[0], *prev = &scenes[1], *left = &scenes[2];
  };
  std::map<std::uint32_t, States> states;
  const auto domain_of = [&](const Run& r) { return e.domains.empty() ? 0u : e.domain_of[r.plan->node]; };
  std::map<std::tuple<std::uint32_t, std::uint32_t, std::int64_t, bool>, std::shared_ptr<const ClipGraph::Walk>> walks;
  std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t, std::int64_t>, bool> taken_now;  // (domain, order, read, interval)
  std::vector<std::pair<std::uint32_t, std::uint32_t>> reached;

  // Read r's value in state `st` at frame f: the steps it waits for run there first.
  auto take = [&](StateScene& st, std::int64_t f, bool left_limit, std::uint32_t r, const Run& reader) {
    const Leave leave = left_limit ? Leave{f, true, false, false} : Leave{f, false, false, true};
    const Memo memo{Memo::Kind::End, reader.plan->track, reader.plan->clip};
    std::shared_ptr<const ClipGraph::Walk> w;
    const std::int64_t iv = interval_of(f);
    if (iv >= 0) {
      auto& slot = walks[{domain_of(reader), r, iv, left_limit}];
      if (!slot) slot = graph.walk_of({r}, leave, memo);
      w = slot;
    } else {
      w = graph.walk_of({r}, leave, memo);
    }
    const std::int64_t t = e.grid.frame_start(f);
    const Activation activation = left_limit ? Activation{t, nullptr, true} : Activation{};
    if (w)
      for (std::uint32_t pos : *w->steps) {
        const std::int32_t s = e.order_of[pos];
        if (s < 0 || st.done[std::size_t(s)]) continue;
        st.done[std::size_t(s)] = 1;
        st.ran.push_back(std::uint32_t(s));
        e.run_step(*st.scene, std::size_t(s), t, activation);
        ++steps_run;
      }
    const std::uint32_t one[1] = {r};
    e.take_reads(one, *st.scene, activation);
    return st.scene->reads[r];
  };

  // Whether run `i` can find a sample at another time than its own by its read `r`: one of a node in another domain, or one
  // that says such a node's time.
  std::map<std::pair<std::size_t, std::uint32_t>, bool> elsewhere;
  const auto by_other_times = [&](std::size_t i, std::uint32_t r) {
    if (e.domains.empty()) return false;
    const auto [at, fresh] = elsewhere.try_emplace({i, r}, false);
    if (!fresh) return at->second;
    const std::uint32_t own = domain_of(runs[i]);
    std::vector<char> seen(graph.steps().order.size(), 0);
    std::vector<std::uint32_t> stack;
    const auto take = [&](std::uint32_t read) {
      stack.insert(stack.end(), graph.steps().read_steps[read].begin(), graph.steps().read_steps[read].end());
    };
    take(r);
    bool other = false, sample = false;
    while (!stack.empty()) {
      const std::uint32_t q = stack.back();
      stack.pop_back();
      if (seen[q]) continue;
      seen[q] = 1;
      const EvalStep& step = graph.steps().order[q];
      stack.insert(stack.end(), graph.steps().waits[q].begin(), graph.steps().waits[q].end());
      for (std::uint32_t d = e.domain_of[step.node]; !TimeDomains::holds(e, d, own); d = e.domains[d].parent) {
        other = true;
        std::ranges::for_each(e.domains[d].shown_reads, take), std::ranges::for_each(e.domains[d].own_reads, take);
      }
      if (step.kind != EvalStep::Kind::Property) continue;
      if (const std::int32_t t = graph.track_of(step.node, step.property); t >= 0)
        for (const ClipEval& c : e.tracks[std::size_t(t)].clips) sample = sample || c.store >= 0;
    }
    return at->second = other && sample;
  };
  // Whether all that read `r` may take at instant `at` of domain `from`'s time is written: the samples at the times where
  // it finds them, and those by which such a time goes. `own`: `from` is the reader's and `at` its frame, where the order
  // of the steps has said it of what stands in it.
  std::set<std::tuple<std::uint32_t, std::int64_t, std::int64_t, bool, std::uint32_t>> asked;
  DomainViews views(e);
  const std::function<bool(std::uint32_t, const DomainState&, std::uint32_t, bool)> written =
      [&](std::uint32_t from, const DomainState& at, std::uint32_t r, bool own) {
        if (!asked.insert({from, at.time, at.before, at.steps, r}).second) return true;  // answered on the way here
        std::vector<char> seen(graph.steps().order.size(), 0);
        std::vector<std::uint32_t> stack(graph.steps().read_steps[r].begin(), graph.steps().read_steps[r].end());
        while (!stack.empty()) {
          const std::uint32_t q = stack.back();
          stack.pop_back();
          if (seen[q]) continue;
          seen[q] = 1;
          const EvalStep& step = graph.steps().order[q];
          const std::uint32_t d2 = e.domain_of[step.node];
          const DomainState there = d2 == from ? at : e.carried(at, from, d2, views);
          if (!there.known) return false;  // it is said by a sample that isn't written
          if (step.kind == EvalStep::Kind::Property && !(own && d2 == from))
            if (const std::int32_t t = graph.track_of(step.node, step.property); t >= 0)
              for (const ClipEval& c : e.tracks[std::size_t(t)].clips) {
                if (c.store < 0 || there.time <= c.start) continue;
                const auto& samples = e.step_samples[std::size_t(c.store)].values;
                const std::int64_t dims = e.tracks[std::size_t(t)].components, local = std::min(there.time, c.end) - c.start;
                if ((local + (c.copies ? 0 : F - 1)) / F >= std::int64_t(samples.size()) / dims) return false;
              }
          if (d2 == from) {
            stack.insert(stack.end(), graph.steps().waits[q].begin(), graph.steps().waits[q].end());
          } else {
            for (const std::uint32_t r2 : step.reads)
              if (!written(d2, there, r2, false)) return false;
            for (const std::uint32_t w : graph.steps().waits[q])  // besides what it reads: of itself and of its parent
              if (const std::uint32_t m = graph.steps().order[w].node;
                  m == step.node || std::int32_t(m) == e.nodes[step.node].parent)
                stack.push_back(w);
          }
        }
        return true;
      };
  views.has = [&](std::uint32_t d, const DomainState& at, std::uint32_t r) { return written(d, at, r, false); };

  std::vector<double> reads(e.read_entries.size(), 0.0);
  // What a read takes before a clip's end goes by the frame, the order and the domain alone (Leave::self): it is taken once
  // for all the clips that ask. `asked_in`: the asking it was found in.
  struct Found {
    std::uint64_t asked_in = 0;
    double value = 0;
  };
  std::vector<Found> found(reads.size());
  std::uint64_t asking = 0;
  std::vector<std::size_t> group;
  bool refused = false;
  const bool reversed = groups_reversed.load(std::memory_order_relaxed);
  for (const std::vector<std::size_t>& batch : batches_of(e, runs)) {
  std::int64_t first = std::numeric_limits<std::int64_t>::max(), last = std::numeric_limits<std::int64_t>::min();
  for (const std::size_t i : batch) {
    first = std::min(first, runs[i].plan->f0 + 1);
    last = std::max(last, runs[i].plan->f1);
  }
  for (std::int64_t k = first; k <= last; ++k) {
    // The clips advancing at k; none, the next frame where one does.
    std::int64_t next = std::numeric_limits<std::int64_t>::max();
    bool any = false;
    for (const std::size_t i : batch) {
      const Run& r = runs[i];
      if (r.plan->f0 < k && k <= r.plan->f1) any = true;
      if (r.plan->f0 + 1 > k) next = std::min(next, r.plan->f0 + 1);
    }
    if (!any) {
      if (next == std::numeric_limits<std::int64_t>::max()) break;
      k = next - 1;
      continue;
    }
    views.clear();  // of the frames before
    for (const std::size_t i : batch) states[domain_of(runs[i])];
    for (auto& [domain, st] : states) {
      if (st.cur->frame == k - 1) std::swap(st.cur, st.prev);
      st.cur->reset(e, k, domain);
    }
    for (std::size_t g = 0; g < batch.size();) {
      std::size_t h = g;
      while (h < batch.size() && runs[batch[h]].plan->order == runs[batch[g]].plan->order) ++h;
      group.clear();
      for (std::size_t x = g; x < h; ++x)
        if (const std::size_t i = batch[x]; runs[i].plan->f0 < k && k <= runs[i].plan->f1) group.push_back(i);
      if (reversed) std::reverse(group.begin(), group.end());
      std::uint32_t asks = 0;  // the domain that did last
      ++asking;
      for (std::size_t i : group) {
        Run& run = runs[i];
        const StepClipPlan& p = *run.plan;
        const std::uint32_t domain = domain_of(run);
        if (domain != asks) asks = domain, ++asking;
        auto& [scenes, cur, prev, left] = states.at(domain);
        const std::int64_t j = k - p.f0, n = p.f1 - p.f0;
        if (j == 1) {
          run.prev = e.start_of(*run.track, *run.clip);
          if (defect(run, k)) return std::nullopt;
        }
        if (!run.captured.empty()) {
          const ClipMemo& memo = e.captures_of(*run.track, *run.clip);
          if (defect(run, k)) return std::nullopt;
          for (std::size_t q = 0; q < run.captured.size(); ++q) reads[run.captured[q]] = memo.captured[q];
        }
        for (std::uint32_t r : run.live) {
          // W(r, k) by reach, in the state the read is taken in at k (S1 at the clip's end).
          const bool at_end = j == n;
          const auto& mis = e.step_misread;
          const bool amiss = mis.on && mis.track == p.track && mis.clip == p.clip && mis.frame == k && mis.read == r;
          if (!at_end && !amiss && found[r].asked_in == asking) {
            reads[r] = found[r].value;
            continue;
          }
          const std::int64_t iv = at_end ? -1 : interval_of(k);
          bool now;
          if (auto it = taken_now.find({domain, p.order, r, iv}); iv >= 0 && it != taken_now.end()) {
            now = it->second;
          } else {
            reached.clear();
            graph.steps_reached({r}, at_end ? Leave{k, true, false, false} : Leave{k, false, false, true},
                                Memo{Memo::Kind::End, p.track, p.clip}, reached);
            now = std::all_of(reached.begin(), reached.end(), [&](const auto& x) { return order.at(x) < p.order; });
            if (iv >= 0) taken_now[{domain, p.order, r, iv}] = now;
          }
          if (amiss) now = !now;
          // What stands at a time of its own is reached at that time, whichever is stepped first: at this frame where
          // its samples there are written, else as the frame before shows it.
          if (now && by_other_times(i, r)) {
            const std::int64_t t = e.grid.frame_start(k);
            asked.clear();
            now = written(domain, state_of(t, at_end ? Activation{t, nullptr, true} : Activation{}), r, true);
          }
          if (now && at_end) {
            if (left->frame != k) left->reset(e, k, domain, Activation{e.grid.frame_start(k), nullptr, true});
            reads[r] = take(*left, k, true, r, run);
          } else if (now) {
            reads[r] = take(*cur, k, false, r, run);
          } else {
            if (prev->frame != k - 1) prev->reset(e, k - 1, domain);
            reads[r] = take(*prev, k - 1, false, r, run);
          }
          if (!at_end && !amiss) found[r] = {asking, reads[r]};
          if (defect(run, k)) return std::nullopt;
        }
        // Progress, the previous sample, elapsed seconds and the frame period (package.fbs StepClip).
        const std::int64_t local = e.grid.frame_start(k) - run.clip->start;
        run.params[0] = double(local) / double(run.clip->end - run.clip->start);
        for (std::uint32_t c = 0; c < run.dims; ++c) run.params[1 + c] = run.prev[c];
        run.params[1 + run.dims] = FrameGrid::seconds(local);
        run.params[2 + run.dims] = FrameGrid::seconds(F);
        run.taken.clear();
        for (const std::uint32_t r : run.live) run.taken.push_back(reads[r]);
        for (const std::uint32_t r : run.captured) run.taken.push_back(reads[r]);
      }
      // What each of the group becomes: of all it took.
      const double seconds = FrameGrid::seconds(e.grid.frame_start(k));
      const auto give = [&](const Run& run) {
        for (std::size_t q = 0; q < run.live.size(); ++q) reads[run.live[q]] = run.taken[q];
        for (std::size_t q = 0; q < run.captured.size(); ++q) reads[run.captured[q]] = run.taken[run.live.size() + q];
      };
      const auto together = [&](Joint& x) {
        if (x.frame == k) return x.same;
        x.frame = k, x.same = true;
        for (const std::size_t i : x.runs) give(runs[i]);
        const auto same = [](double a, double b) { return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b); };
        for (const std::size_t i : x.runs) {
          const Run& run = runs[i];
          for (std::size_t q = 0; q < run.live.size(); ++q) x.same = x.same && same(reads[run.live[q]], run.taken[q]);
          for (std::size_t q = 0; q < run.captured.size(); ++q) x.same = x.same && same(reads[run.captured[q]], run.taken[run.live.size() + q]);
        }
        if (x.same) x.program.evaluate(Point{seconds, std::span<const double>(runs[x.runs[0]].params, 3 + runs[x.runs[0]].dims), reads}, std::span<double>(x.out));
        return x.same;
      };
      for (std::size_t i : group) {
        Run& run = runs[i];
        const StepClipPlan& p = *run.plan;
        const std::int64_t j = k - p.f0, n = p.f1 - p.f0;
        if (run.joint >= 0 && together(joints[std::size_t(run.joint)])) {
          const Joint& x = joints[std::size_t(run.joint)];
          const std::size_t at = std::size_t(std::ranges::find(x.runs, i) - x.runs.begin());
          std::copy_n(x.out.begin() + std::ptrdiff_t(at * run.dims), run.dims, run.out.begin());
        } else {
          give(run);
          run.clip->expr->evaluate(Point{seconds, std::span<const double>(run.params, 3 + run.dims), reads},
                                   std::span<double>(run.out.data(), run.dims));
        }
        if (run.refused) continue;
        // Refusal 2: a value that is not finite, or a change a mix per component overflows on.
        const bool mixed = !run.clip->copies && p.property != S::PropertyId::Rotation;  // held: never mixed
        for (std::uint32_t c = 0; c < run.dims && !run.refused; ++c) {
          const double v = run.out[c], before = run.prev[c];
          if (std::isfinite(v) && (!mixed || std::isfinite(v - before))) continue;
          run.refused = refused = true;
          ir::Diagnostic& diag = at_clip(
              d, ir::code("STEP_NOT_FINITE"), comp, p,
              subject(comp, p.node, p.property) + ": the StepClip at " + written_at(comp, p.track, p.clip) + " [" +
                  std::to_string(p.f0) + ", " + std::to_string(p.f1) + ") is not finite at frame " +
                  std::to_string(k) + " (step " + std::to_string(j) + " of " + std::to_string(n) + "): component " +
                  std::to_string(c) + " is " + number(v) + "; the value before it was " + number(before) +
                  (std::isfinite(v) ? ", and the change between them overflows." : "."));
          diag.time_start = e.grid.frame_start(k);
        }
      }
      // The group's samples for frame k, written together.
      for (std::size_t i : group) {
        Run& run = runs[i];
        auto& values = e.step_samples[std::size_t(run.clip->store)].values;
        if (values.empty()) values.insert(values.end(), run.prev.begin(), run.prev.begin() + run.dims);
        values.insert(values.end(), run.out.begin(), run.out.begin() + run.dims);
        run.prev = run.out;
      }
      g = h;
    }
    // A refusal ends the loop with its frame. Every clip refused in that frame keeps its own
    // diagnostic, a later order's clip that read the refused value among them; nothing after
    // the frame is stepped.
    if (refused) break;
  }
  states.clear();
  if (refused) break;
  }
  if (stats) stats->steps_run += steps_run;
  if (refused) return std::nullopt;

  for (const Run& run : runs) {
    const auto& values = e.step_samples[std::size_t(run.clip->store)].values;
    if (values.size() != std::size_t(run.plan->f1 - run.plan->f0 + 1) * run.dims) {
      at_clip(d, ir::code("BUILD_INTERNAL"), comp, *run.plan,
              subject(comp, run.plan->node, run.plan->property) + ": the step bake wrote " +
                  std::to_string(values.size() / run.dims) + " samples of the StepClip at " +
                  written_at(comp, run.plan->track, run.plan->clip) + ", not " +
                  std::to_string(run.plan->f1 - run.plan->f0 + 1) + ": a defect of the engine, not of the scene.");
      return std::nullopt;
    }
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    const std::vector<double> none;
    fbb.Finish(S::CreateBakedTrackDataDirect(fbb, F, run.dims, &values, &none));
    rows.push_back({run.plan->track, run.plan->clip,
                    std::vector<std::uint8_t>(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize())});
  }
  std::sort(rows.begin(), rows.end(),
            [](const Bake& a, const Bake& b) { return std::pair(a.track, a.clip) < std::pair(b.track, b.clip); });
  return rows;
}

/// Refuses a step that asks how a layer is seen which is laid out later than the step begins, where that layout follows a
/// step clip too (ClipGraph::later_layout).
static bool layouts_before_steps(const SceneEvaluator& evaluator, ir::Diagnostics& d) {
  const SceneEvaluator::Impl& e = impl_of(evaluator);
  if (!e.clip_graph) return true;
  const S::Composition& comp = *e.pkg->composition();
  bool ok = true;
  const auto& tracks = e.clip_graph->tracks();
  for (std::uint32_t t = 0; t < tracks.size(); ++t)
    for (std::uint32_t c = 0; c < tracks[t].clips.size(); ++c) {
      if (tracks[t].clips[c].kind != S::ClipContent::StepClip) continue;
      const std::optional<Memo> m = e.clip_graph->later_layout(t, c);
      if (!m) continue;
      const ClipGraph::Layer& l = e.clip_graph->layers()[m->track];
      at_clip(d, ir::code("LAYER_UNSUPPORTED"), comp, {.track = t, .clip = c, .node = tracks[t].node, .property = tracks[t].property},
              subject(comp, tracks[t].node, tracks[t].property) + " is stepped from frame " + std::to_string(tracks[t].clips[c].start) +
                  " and may ask how " + node_name(comp, l.node) + " is seen, whose entry " + std::to_string(m->clip + 1) +
                  " is laid out at frame " + std::to_string(l.entries[m->clip].moment) +
                  " for a camera that follows a step clip too: a step cannot know what the steps make later");
      ok = false;
    }
  return ok;
}

std::optional<std::vector<Bake>> bake_steps(const ir::Container& package, unsigned threads, ir::Diagnostics& d,
                                            StepBakeStats* stats, StepCallout* callout, ExternalOutcome* external) {
  (void)threads;  // sequential (the header): the bytes do not depend on it
  const std::vector<StepClipPlan> plan = plan_steps(*package.package());
  // The external form needs the builder: its callout, or a replay of its recorded session. No
  // traced clip stands beside an external one (validation), so the stage is one or the other.
  if (const std::vector<ExternalClipPlan> xplan = plan_external(*package.package()); !xplan.empty()) {
    if (!callout) {
      const StepClipPlan& p = xplan.front().clip;
      d.add(ir::code("BAKE_INPUT_UNAVAILABLE"),
            "track " + std::to_string(p.track) + ", clip " + std::to_string(p.clip) +
                ": an external StepClip's samples are the builder's, and this build has no builder to call and no "
                "recorded writes");
      return std::nullopt;
    }
    EvaluatorOptions options;
    options.defer_missing_bakes = true;
    options.step_stage = true;
    options.curves_in_lines = true;
    auto evaluator = SceneEvaluator::create(package, d, options);
    if (!evaluator) return std::nullopt;
    if (!layouts_before_steps(*evaluator, d)) return std::nullopt;
    ExternalOutcome o = run_external_steps(*evaluator, xplan, *callout, d, stats);
    if (o.kind != ExternalOutcome::Kind::Baked) {
      if (external) *external = std::move(o);
      return std::nullopt;
    }
    std::vector<Bake> bakes = std::move(o.bakes);
    if (external) *external = std::move(o);
    return bakes;
  }
  if (plan.empty()) return std::vector<Bake>{};
  EvaluatorOptions options;
  options.defer_missing_bakes = true;
  options.step_stage = true;
  options.curves_in_lines = true;
  auto evaluator = SceneEvaluator::create(package, d, options);
  if (!evaluator) return std::nullopt;
  if (!layouts_before_steps(*evaluator, d)) return std::nullopt;
  const SceneEvaluator::Impl& e = impl_of(*evaluator);
  const S::Composition& comp = *e.pkg->composition();
  // Refusal 7: a step clip on a node that reaches a bake made after this stage (a Morph), or
  // whose step reads such a node, before any step is taken. A node is taken with what it
  // reaches (its ancestors and its values' reads: NodeReach; and what says at which time the step
  // finds it, own_time.h), not its children: a step clip on
  // a group never reads its morph child. A box read takes its target's subtree, as
  // check_springs_before_steps does. A read's frame is its target or an ancestor of it
  // (validation), so the target's reach covers it.
  bool ok = true;
  for (const StepClipPlan& p : plan) {
    if (e.unbaked.empty()) break;
    auto refuse = [&](std::uint32_t node, bool subtree, const std::string& how) {
      ir::Diagnostics why;
      if (reaches_no_later_bake(*evaluator, p.node, node, subtree, why)) return;
      ok = false;
      for (const ir::Diagnostic& x : why.items())
        at_clip(d, *x.code, comp, p,
                "track " + std::to_string(p.track) + ", clip " + std::to_string(p.clip) + ": the StepClip on " +
                    node_name(comp, p.node) + "." + property_name(p.property) + how + ": " + x.message);
    };
    refuse(p.node, false, "");
    const ClipGraph::Clip& gc = e.clip_graph->clip(p.track, p.clip);
    std::map<std::uint32_t, bool> targets;  // node -> whether a box read takes its subtree
    for (const auto* list : {&gc.step_live, &gc.captured})
      for (std::uint32_t r : *list) {
        const auto& re = e.read_entries[r];
        for (const std::uint32_t n : nodes_read(comp, re.node, re.channel, re.frame))
          targets[n] |= re.channel == S::ReadChannel::AnchorBox || re.channel == S::ReadChannel::PointsBox;
      }
    for (const auto& [x, box] : targets)
      if (x != p.node || box) refuse(x, box, " reads " + node_name(comp, x));
  }
  // Refusal 8 (C3 V7): a step whose read can take a StepTrail's geometry, which the trail stage
  // writes from the step clips' samples after this stage (trail.h TrailReach), asked per read.
  // Its start (sample 0) included: the base value's reads, or its predecessor's end's, back along
  // the clips that start from the current value (make_start, make_end). A step or spring
  // predecessor ends at its bake, whose reads are refused as its own.
  if (const TrailReach trails(*e.pkg); trails.any())
    for (const StepClipPlan& p : plan) {
      const ClipGraph::Track& gt = e.clip_graph->tracks()[p.track];
      const ClipGraph::Clip& gc = gt.clips[p.clip];
      std::vector<const std::vector<std::uint32_t>*> lists{&gc.step_live, &gc.captured};
      for (const auto* list : start_reads(gt, gc)) lists.push_back(list);
      bool refused = false;
      for (const auto* list : lists)
        for (std::uint32_t r : *list)
          if (const auto trail = trails.of(r); trail && !refused) {
            ok = false;
            refused = true;  // one message a clip
            at_clip(d, ir::code("BAKE_INPUT_UNAVAILABLE"), comp, p,
                    "track " + std::to_string(p.track) + ", clip " + std::to_string(p.clip) + ": the StepClip on " +
                        node_name(comp, p.node) + "." + property_name(p.property) +
                        (list == &gc.step_live || list == &gc.captured ? " reads" : " starts from a value that reads") +
                        " Composition.reads[" + std::to_string(r) + "], which can take the geometry of the StepTrail " +
                        node_name(comp, *trail) + ": trails are drawn from step clips' samples, baked after them, "
                        "so a step cannot read one");
          }
    }
  if (!ok) return std::nullopt;
  return run_step_bakes(*evaluator, plan, d, stats);
}

// ---------------------------------------------------------------- springs and step clips

bool check_springs_before_steps(const S::ScenePackage& pkg, ir::Diagnostics& d) {
  const S::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  const auto* tracks = comp ? comp->tracks() : nullptr;
  const auto* reads = comp ? comp->reads() : nullptr;
  if (nodes == nullptr || tracks == nullptr || reads == nullptr || reads->size() == 0) return true;
  const std::uint32_t count = nodes->size();
  std::vector<char> stepped(count, 0);  // a node with a StepClip on one of its tracks
  bool any = false;
  for (const S::Track* tr : *tracks)
    if (tr->clips() && tr->node() < count)
      for (const S::Clip* c : *tr->clips())
        if (c->content_type() == S::ClipContent::StepClip) any = stepped[tr->node()] = 1;
  if (!any) return true;
  // The roots of a spring's track, as check_springs_before_morphs takes them (morph_bake.cpp):
  // every clip's expressions and the property's base value. A StepClip's step is no root: at a
  // spring's bake its value is its samples.
  auto roots_of = [&](const S::Track& tr, std::vector<std::uint32_t>& out) {
    auto ref = [&](const S::ExprRef* r) {
      if (r && r->outputs()) out.insert(out.end(), r->outputs()->begin(), r->outputs()->end());
    };
    auto value = [&](S::Value type, const void* v) {
      if (type == S::Value::ExprRef) ref(static_cast<const S::ExprRef*>(v));
    };
    for (const S::Clip* clip : *tr.clips()) {
      if (const S::Tween* tw = clip->content_as_Tween()) {
        value(tw->from_type(), tw->from());
        value(tw->to_type(), tw->to());
        if (tw->rate() != kNone) out.push_back(tw->rate());
      } else if (const S::ExprClip* ec = clip->content_as_ExprClip()) {
        ref(ec->value());
      } else if (const S::Spring* sp = clip->content_as_Spring()) {
        value(sp->target_type(), sp->target());
      } else if (const S::ProgressClip* pc = clip->content_as_ProgressClip()) {
        ref(pc->value());
      } else if (const S::WarpClip* wc = clip->content_as_WarpClip()) {
        ref(wc->map());
      }
    }
    if (const auto* props = nodes->Get(tr.node())->properties())
      for (const S::Property* p : *props)
        if (p->id() == tr.property()) value(p->value_type(), p->value());
  };
  std::optional<NodeReach> reach;
  std::optional<Graph> graph;
  std::optional<TrailReach> trails;
  std::vector<std::vector<std::uint32_t>> children;
  std::vector<std::uint32_t> roots, targets;
  bool ok = true;
  for (std::uint32_t t = 0; t < tracks->size(); ++t) {
    const S::Track& tr = *tracks->Get(t);
    if (!tr.clips() || tr.node() >= count) continue;
    std::int64_t spring = -1;
    for (std::uint32_t c = 0; c < tr.clips()->size() && spring < 0; ++c)
      if (tr.clips()->Get(c)->content_type() == S::ClipContent::Spring) spring = c;
    if (spring < 0) continue;
    roots.clear();
    roots_of(tr, roots);
    if (roots.empty()) continue;
    if (!reach) {
      ir::Diagnostics unreported;  // validate_expressions refuses what does not validate
      reach = NodeReach::of(pkg, unreported);
      if (!reach) return true;
      graph = from_schema(comp->expr());
      children.assign(count, {});
      for (std::uint32_t i = 0; i < count; ++i)
        if (const std::int32_t parent = nodes->Get(i)->parent(); parent >= 0 && std::uint32_t(parent) < i)
          children[std::size_t(parent)].push_back(i);
    }
    targets.clear();
    for (std::uint32_t r : reads_of(*graph, roots)) {
      if (r >= reads->size()) continue;
      const S::Read& rd = *reads->Get(r);
      const std::size_t from = targets.size();
      targets.push_back(rd.node());
      if (rd.channel() == S::ReadChannel::AnchorBox || rd.channel() == S::ReadChannel::PointsBox)
        for (std::size_t at = from; at < targets.size(); ++at)
          for (std::uint32_t child : children[targets[at]]) targets.push_back(child);
    }
    // C3 V7: a read that can take a StepTrail's geometry (trail.h), which is drawn from stepped samples.
    if (!trails) trails.emplace(pkg);
    std::optional<std::uint32_t> trail;
    for (std::uint32_t r : reads_of(*graph, roots))
      if (!trail) trail = trails->of(r);
    if (trail) {
      ir::Diagnostic& diag = d.add(
          ir::code("BAKE_INPUT_UNAVAILABLE"),
          "track " + std::to_string(t) + ", clip " + std::to_string(spring) + ": the Spring on " +
              node_name(*comp, tr.node()) + "'s " + property_name(tr.property()) + " can read the geometry of the " +
              "StepTrail " + node_name(*comp, *trail) + ", drawn from step clips' samples; springs are baked before "
              "step clips, so the spring cannot read it");
      diag.node_id = nodes->Get(tr.node())->id();
      if (const auto* p = tr.clips()->Get(std::uint32_t(spring))->provenance()) {
        if (p->file()) diag.file = p->file()->str();
        diag.line = p->line();
      }
      ok = false;
      continue;
    }
    std::int64_t read = -1, step = -1;  // the first node read that is stepped or depends on one
    for (std::size_t k = 0; k < targets.size() && step < 0; ++k) {
      const std::uint32_t x = targets[k];
      if (x >= count) continue;
      if (stepped[x]) {
        read = step = x;
        break;
      }
      const auto reached = reach->reached(x, d);
      if (!reached) return false;
      const auto hit = std::find_if(reached->begin(), reached->end(), [&](std::uint32_t y) { return stepped[y] != 0; });
      if (hit == reached->end()) continue;
      read = x;
      step = *hit;
    }
    if (step < 0) continue;
    ir::Diagnostic& diag = d.add(
        ir::code("BAKE_INPUT_UNAVAILABLE"),
        "track " + std::to_string(t) + ", clip " + std::to_string(spring) + ": the Spring on " +
            node_name(*comp, tr.node()) + "'s " + property_name(tr.property()) + " reads " +
            node_name(*comp, std::uint32_t(read)) +
            (read == step ? std::string() : ", which depends on " + node_name(*comp, std::uint32_t(step))) +
            ", stepped by a StepClip; springs are baked before step clips, so the spring cannot read it");
    diag.node_id = nodes->Get(tr.node())->id();
    if (const auto* p = tr.clips()->Get(std::uint32_t(spring))->provenance()) {
      if (p->file()) diag.file = p->file()->str();
      diag.line = p->line();
    }
    ok = false;
  }
  return ok;
}

}  // namespace palladion::eval
