#include "palladion/eval/step_bake.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <optional>
#include <memory>
#include <string>
#include <tuple>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/properties.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/time.h"
#include "palladion/eval/trail.h"
#include "scene_impl.h"

namespace palladion::eval {

namespace {

namespace S = palladion::schema;

std::atomic<bool> groups_reversed{false};

std::string node_name(const S::Composition& comp, std::uint32_t i) {
  const S::Node& n = *comp.nodes()->Get(i);
  std::string s = n.type_name() ? n.type_name()->str() : "node";
  if (n.key()) s += "[" + n.key()->str() + "]";
  return s + " (node " + std::to_string(i) + ")";
}

std::string property_name(S::PropertyId p) {
  const PropertyInfo* info = property_info(p);
  return info ? std::string(info->name) : "?";
}

/// `Node[key].property (the node at file:line)`, as the track stage names a track (tracks.cpp).
std::string subject(const S::Composition& comp, std::uint32_t node, S::PropertyId property) {
  const S::Node& n = *comp.nodes()->Get(node);
  std::string s = n.type_name() ? n.type_name()->str() : "node";
  if (n.key()) s += "[" + n.key()->str() + "]";
  s += "." + property_name(property);
  if (const auto* p = n.provenance(); p && p->file())
    s += " (the node at " + p->file()->str() + ":" + std::to_string(p->line()) + ")";
  return s;
}

const S::Clip& clip_of(const S::Composition& comp, std::uint32_t track, std::uint32_t clip) {
  return *comp.tracks()->Get(track)->clips()->Get(clip);
}

/// `file:line` of a clip, or `clip C of track T` where it has none.
std::string written_at(const S::Composition& comp, std::uint32_t track, std::uint32_t clip) {
  if (const auto* p = clip_of(comp, track, clip).provenance(); p && p->file())
    return p->file()->str() + ":" + std::to_string(p->line());
  return "clip " + std::to_string(clip) + " of track " + std::to_string(track);
}

/// A diagnostic at a step clip: its node's id and the clip's file and line.
ir::Diagnostic& at_clip(ir::Diagnostics& d, const ir::DiagnosticCode& code, const S::Composition& comp,
                        const StepClipPlan& p, std::string message) {
  ir::Diagnostic& diag = d.add(code, std::move(message));
  diag.node_id = comp.nodes()->Get(p.node)->id();
  if (const auto* pr = clip_of(comp, p.track, p.clip).provenance()) {
    if (pr->file()) diag.file = pr->file()->str();
    diag.line = pr->line();
  }
  return diag;
}

std::string number(double v) {
  char buf[40];
  std::snprintf(buf, sizeof buf, "%.17g", v);
  return buf;
}

/// One instant's state that the loop's reads share (S3 of a frame, or S1 at a clip's end):
/// its steps run on demand, each once; reset for another instant by blanking what ran.
struct StateScene {
  std::unique_ptr<EvaluatedScene> scene;
  std::vector<char> done;
  std::vector<std::uint32_t> ran;
  std::int64_t frame = std::numeric_limits<std::int64_t>::min();

  void reset(const SceneEvaluator::Impl& e, std::int64_t f) {
    if (!scene) {
      scene = std::make_unique<EvaluatedScene>(e.blank_scene(e.grid.frame_start(f)));
      done.assign(e.order.size(), 0);
    } else {
      for (std::uint32_t s : ran) {
        scene->nodes[e.order[s].node] = e.blank;
        done[s] = 0;
      }
      std::fill(scene->reads.begin(), scene->reads.end(), 0.0);
      std::fill(scene->has_read.begin(), scene->has_read.end(), 0);
      scene->in_frame.clear();
    }
    ran.clear();
    scene->time = e.grid.frame_start(f);
    frame = f;
  }
};

/// A step clip as the loop runs it.
struct Run {
  const StepClipPlan* plan = nullptr;
  const TrackEval* track = nullptr;
  const ClipEval* clip = nullptr;
  std::uint32_t dims = 0;
  std::vector<std::uint32_t> live, captured;  // its step's reads (ClipGraph::Clip)
  Vec4 prev{}, out{};
  bool refused = false;  // STEP_NOT_FINITE reported: its first bad frame only
};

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
      if (!st) continue;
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

  StateScene scenes[3];
  StateScene* cur = &scenes[0];   // S3 at frame k
  StateScene* prev = &scenes[1];  // S3 at frame k - 1
  StateScene* left = &scenes[2];  // S1 at frame k
  std::map<std::tuple<std::uint32_t, std::int64_t, bool>, std::shared_ptr<const ClipGraph::Walk>> walks;
  std::map<std::tuple<std::size_t, std::uint32_t, std::int64_t>, bool> taken_now;  // (run, read, interval)
  std::vector<std::pair<std::uint32_t, std::uint32_t>> reached;

  // A box read over a curve whose partial trim is under a warp at that instant (scene.h
  // EvaluatedPath::Refusal): the curve, refused as its draw would be. Set by `take`.
  std::optional<std::uint32_t> under_warp;
  auto box_under_warp = [&](const EvaluatedScene& sc, std::uint32_t r) -> std::optional<std::uint32_t> {
    const auto& x = e.read_entries[r];
    if (x.channel != S::ReadChannel::AnchorBox && x.channel != S::ReadChannel::PointsBox) return std::nullopt;
    std::vector<std::uint32_t> stack{x.node};
    while (!stack.empty()) {
      const std::uint32_t m = stack.back();
      stack.pop_back();
      const auto& path = sc.nodes[m].geometry.path;
      if (path && !path->complete && path->refusal == EvaluatedPath::Refusal::TrimUnderWarp) return m;
      stack.insert(stack.end(), e.children[m].begin(), e.children[m].end());
    }
    return std::nullopt;
  };

  // Read r's value in state `st` at frame f: the steps it waits for run there first.
  auto take = [&](StateScene& st, std::int64_t f, bool left_limit, std::uint32_t r, const Run& reader) {
    const Leave leave = left_limit ? Leave{f, true, false, false} : Leave{f, false, false, true};
    const Memo memo{Memo::Kind::End, reader.plan->track, reader.plan->clip};
    std::shared_ptr<const ClipGraph::Walk> w;
    const std::int64_t iv = interval_of(f);
    if (iv >= 0) {
      auto& slot = walks[{r, iv, left_limit}];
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
    if (!under_warp) under_warp = box_under_warp(*st.scene, r);
    return st.scene->reads[r];
  };

  std::int64_t first = std::numeric_limits<std::int64_t>::max(), last = std::numeric_limits<std::int64_t>::min();
  for (const Run& r : runs) {
    first = std::min(first, r.plan->f0 + 1);
    last = std::max(last, r.plan->f1);
  }
  std::vector<double> reads(e.read_entries.size(), 0.0);
  std::vector<std::size_t> group;
  bool refused = false;
  const bool reversed = groups_reversed.load(std::memory_order_relaxed);
  for (std::int64_t k = first; k <= last; ++k) {
    // The clips advancing at k; none, the next frame where one does.
    std::int64_t next = std::numeric_limits<std::int64_t>::max();
    bool any = false;
    for (const Run& r : runs) {
      if (r.plan->f0 < k && k <= r.plan->f1) any = true;
      if (r.plan->f0 + 1 > k) next = std::min(next, r.plan->f0 + 1);
    }
    if (!any) {
      if (next == std::numeric_limits<std::int64_t>::max()) break;
      k = next - 1;
      continue;
    }
    if (cur->frame == k - 1) std::swap(cur, prev);
    cur->reset(e, k);
    for (std::size_t g = 0; g < runs.size();) {
      std::size_t h = g;
      while (h < runs.size() && runs[h].plan->order == runs[g].plan->order) ++h;
      group.clear();
      for (std::size_t i = g; i < h; ++i)
        if (runs[i].plan->f0 < k && k <= runs[i].plan->f1) group.push_back(i);
      if (reversed) std::reverse(group.begin(), group.end());
      for (std::size_t i : group) {
        Run& run = runs[i];
        const StepClipPlan& p = *run.plan;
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
          const std::int64_t iv = at_end ? -1 : interval_of(k);
          bool now;
          if (auto it = taken_now.find({i, r, iv}); iv >= 0 && it != taken_now.end()) {
            now = it->second;
          } else {
            reached.clear();
            graph.steps_reached({r}, at_end ? Leave{k, true, false, false} : Leave{k, false, false, true},
                                Memo{Memo::Kind::End, p.track, p.clip}, reached);
            now = std::all_of(reached.begin(), reached.end(), [&](const auto& x) { return order.at(x) < p.order; });
            if (iv >= 0) taken_now[{i, r, iv}] = now;
          }
          const auto& mis = e.step_misread;
          if (mis.on && mis.track == p.track && mis.clip == p.clip && mis.frame == k && mis.read == r) now = !now;
          if (now && at_end) {
            if (left->frame != k) left->reset(e, k);
            reads[r] = take(*left, k, true, r, run);
          } else if (now) {
            reads[r] = take(*cur, k, false, r, run);
          } else {
            if (prev->frame != k - 1) prev->reset(e, k - 1);
            reads[r] = take(*prev, k - 1, false, r, run);
          }
          if (defect(run, k)) return std::nullopt;
          if (under_warp && !run.refused) {
            run.refused = refused = true;
            ir::Diagnostic& diag = at_clip(
                d, ir::code("PLOT_TRIM_UNDER_WARP"), comp, p,
                subject(comp, p.node, p.property) + ": the StepClip at " + written_at(comp, p.track, p.clip) +
                    " reads the box of " + node_name(comp, *under_warp) + " at frame " + std::to_string(k) +
                    ", a curve whose partial trim is under a warp: the trim is measured on the curve's parameter, "
                    "which a warp does not keep");
            diag.time_start = e.grid.frame_start(k);
          }
          under_warp.reset();
        }
        // Progress, the previous sample, elapsed seconds and the frame period (package.fbs StepClip).
        const std::int64_t local = e.grid.frame_start(k) - run.clip->start;
        double params[7] = {double(local) / double(run.clip->end - run.clip->start)};
        for (std::uint32_t c = 0; c < run.dims; ++c) params[1 + c] = run.prev[c];
        params[1 + run.dims] = FrameGrid::seconds(local);
        params[2 + run.dims] = FrameGrid::seconds(F);
        run.clip->expr->evaluate(
            Point{FrameGrid::seconds(e.grid.frame_start(k)), e.inputs, std::span<const double>(params, 3 + run.dims),
                  reads},
            std::span<double>(run.out.data(), run.dims));
        if (run.refused) continue;
        // Refusal 2: a value that is not finite, or a change a mix per component overflows on.
        const PropertyInfo* info = property_info(p.property);
        const bool mixed = !(info && info->discrete) && p.property != S::PropertyId::Rotation;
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

std::optional<std::vector<Bake>> bake_steps(const ir::Container& package, unsigned threads, ir::Diagnostics& d,
                                            StepBakeStats* stats) {
  (void)threads;  // sequential (the header): the bytes do not depend on it
  const std::vector<StepClipPlan> plan = plan_steps(*package.package());
  if (plan.empty()) return std::vector<Bake>{};
  EvaluatorOptions options;
  options.defer_missing_bakes = true;
  options.step_stage = true;
  auto evaluator = SceneEvaluator::create(package, d, {}, options);
  if (!evaluator) return std::nullopt;
  const SceneEvaluator::Impl& e = impl_of(*evaluator);
  const S::Composition& comp = *e.pkg->composition();
  // Refusal 7: a step clip on a node that reaches a bake made after this stage (a Morph), or
  // whose step reads such a node, before any step is taken. A node is taken with what it
  // reaches (its ancestors and its values' reads: NodeReach), not its children: a step clip on
  // a group never reads its morph child. A box read takes its target's subtree, as
  // check_springs_before_steps does. A read's frame is its target or an ancestor of it
  // (validation), so the target's reach covers it.
  bool ok = true;
  for (const StepClipPlan& p : plan) {
    if (e.unbaked.empty()) break;
    auto refuse = [&](std::uint32_t node, bool subtree, const std::string& how) {
      ir::Diagnostics why;
      const std::uint32_t one[1] = {node};
      if (subtree ? evaluator->bakes_available(one, why) : e.missing_bakes(one, why)) return;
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
        targets[re.node] |= re.channel == S::ReadChannel::AnchorBox || re.channel == S::ReadChannel::PointsBox;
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
      for (std::int32_t k = gc.pred, hops = 0; hops <= std::int32_t(gt.clips.size()); ++hops) {
        if (k < 0) {
          lists.push_back(&gt.base_live);
          break;
        }
        const ClipGraph::Clip& pc = gt.clips[std::size_t(k)];
        if (pc.kind == S::ClipContent::StepClip || pc.kind == S::ClipContent::Spring) break;
        lists.push_back(&pc.live);
        lists.push_back(&pc.captured);
        if (!pc.from_current) break;
        k = pc.pred;
      }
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
