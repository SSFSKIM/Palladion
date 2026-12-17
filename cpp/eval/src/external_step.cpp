// The external step stage (step_bake.h, "the external step"; the stage page, section 4): every
// external StepClip's samples, one per frame, answered by the builder at callouts the stage
// makes. A query can also take a build-only selected cut (build_query.h).
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <tuple>

#include "palladion/eval/build_query.h"
#include "palladion/eval/properties.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/step_bake.h"
#include "palladion/eval/time.h"
#include "palladion/eval/trail.h"
#include "palladion/eval/validate.h"
#include "scene_impl.h"
#include "step_stage_impl.h"

namespace palladion::eval {

namespace {

using namespace step_stage;  // the shared helpers (step_stage_impl.h)
using Leave = ClipGraph::Leave;

const char* state_name(ReadState s) {
  switch (s) {
    case ReadState::Left: return "left";
    case ReadState::Capture: return "capture";
    case ReadState::Shown: return "shown";
    case ReadState::ShownBefore: return "shown_before";
  }
  return "?";
}

const char* kind_name(StepRequest::Kind k) {
  switch (k) {
    case StepRequest::Kind::Ordinary: return "ordinary";
    case StepRequest::Kind::Ending: return "ending";
    case StepRequest::Kind::Starting: return "starting";
  }
  return "?";
}

bool known(ReadState s) { return std::uint8_t(s) <= std::uint8_t(ReadState::ShownBefore); }

/// An external piece as the loop runs it.
struct Piece {
  const ExternalClipPlan* plan = nullptr;
  const TrackEval* track = nullptr;
  const ClipEval* clip = nullptr;
  std::uint32_t dims = 0;
  bool refused = false;  // STEP_NOT_FINITE reported
};

}  // namespace

std::vector<ExternalClipPlan> plan_external(const S::ScenePackage& pkg) {
  std::vector<ExternalClipPlan> out;
  const S::Composition* comp = pkg.composition();
  const auto* tracks = comp ? comp->tracks() : nullptr;
  const auto* solved = pkg.baked() ? pkg.baked()->solved() : nullptr;
  if (!tracks) return out;
  for (std::uint32_t t = 0; t < tracks->size(); ++t) {
    const S::Track& tr = *tracks->Get(t);
    const S::Node* node = comp->nodes() && tr.node() < comp->nodes()->size() ? comp->nodes()->Get(tr.node()) : nullptr;
    const S::Tracker* tracker = node ? node->kind_as_Tracker() : nullptr;
    for (std::uint32_t c = 0; tr.clips() && c < tr.clips()->size(); ++c) {
      const S::Clip& cl = *tr.clips()->Get(c);
      const S::StepClip* st = cl.content_as_StepClip();
      if (!st || st->source() == S::StepSource::Traced) continue;
      ExternalClipPlan x;
      x.clip = StepClipPlan{t, c, tr.node(), tr.property(), st->order()};
      if (solved && cl.interval() < solved->size()) {
        x.clip.f0 = solved->Get(cl.interval())->start();
        x.clip.f1 = solved->Get(cl.interval())->end();
      }
      x.marked = st->source() != S::StepSource::External;
      x.entry_calls = st->source() == S::StepSource::MarkedWithEntryCalls;
      x.heartbeat = tracker && tracker->heartbeat();
      for (std::uint32_t q = 0; st->reads() && q < st->reads()->size(); ++q)
        x.reads.push_back({st->reads()->Get(q)->read(), st->reads()->Get(q)->state()});
      out.push_back(std::move(x));
    }
  }
  return out;
}

ExternalOutcome run_external_steps(const SceneEvaluator& evaluator, std::span<const ExternalClipPlan> plan,
                                   StepCallout& callout, ir::Diagnostics& d, StepBakeStats* stats) {
  using Kind = StepRequest::Kind;
  ExternalOutcome out;
  const SceneEvaluator::Impl& e = impl_of(evaluator);
  const S::Composition& comp = *e.pkg->composition();
  if (plan.empty()) {
    out.kind = ExternalOutcome::Kind::Baked;
    return out;
  }
  if (!e.step_stage || !e.clip_graph) {
    d.add(ir::code("BUILD_INTERNAL"), "external step: the evaluator was not created for the step stage");
    return out;
  }
  const ClipGraph& graph = *e.clip_graph;
  e.query_framed_box.clear();  // this stage's queries mark it afresh
  const std::int64_t F = e.grid.frame_start(1);
  std::uint64_t steps_run = 0;
  auto internal = [&](const StepClipPlan& p, std::string why) {
    at_clip(d, ir::code("BUILD_INTERNAL"), comp, p,
            subject(comp, p.node, p.property) + ": the external StepClip at " + written_at(comp, p.track, p.clip) +
                " " + why + ": a defect of the engine or of the compile, not of the scene.");
  };

  // -- the pieces, the heartbeat and the cuts
  std::vector<Piece> pieces;
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::size_t> piece_of;  // (track, clip) -> piece
  for (const ExternalClipPlan& x : plan) {
    const StepClipPlan& p = x.clip;
    if (p.track >= e.tracks.size() || p.clip >= e.tracks[p.track].clips.size() ||
        e.tracks[p.track].clips[p.clip].kind != S::ClipContent::StepClip ||
        e.tracks[p.track].clips[p.clip].store < 0) {
      d.add(ir::code("BUILD_INTERNAL"), "external step: track " + std::to_string(p.track) + ", clip " +
                                            std::to_string(p.clip) + " is not a StepClip without its bake");
      return out;
    }
    if (p.f1 <= p.f0) {  // refusal 6: a key written at a single instant has no valid clip
      internal(p, "is written at frame " + std::to_string(p.f0) + " only (an updater attached and removed within one "
                                                                  "boundary)");
      return out;
    }
    Piece pc;
    pc.plan = &x;
    pc.track = &e.tracks[p.track];
    pc.clip = &pc.track->clips[p.clip];
    pc.dims = pc.track->components;
    piece_of[{p.track, p.clip}] = pieces.size();
    pieces.push_back(pc);
  }
  std::vector<const Piece*> beats;
  for (const Piece& pc : pieces)
    if (pc.plan->heartbeat) beats.push_back(&pc);
  std::sort(beats.begin(), beats.end(), [](const Piece* a, const Piece* b) { return a->plan->clip.f0 < b->plan->clip.f0; });
  if (beats.empty()) {
    internal(pieces[0].plan->clip, "has no heartbeat beside it");
    return out;
  }
  if (beats[0]->plan->clip.f0 != 0) {
    internal(beats[0]->plan->clip, "is the heartbeat's first piece but starts at frame " +
                                       std::to_string(beats[0]->plan->clip.f0) + ", not 0");
    return out;
  }
  std::set<std::int64_t> cuts;
  for (std::size_t i = 0; i < beats.size(); ++i) {
    if (!beats[i]->plan->marked || (i > 0 && beats[i]->plan->clip.f0 != beats[i - 1]->plan->clip.f1)) {
      internal(beats[i]->plan->clip, "is a heartbeat piece that is unmarked or does not start where the one before ends");
      return out;
    }
    if (beats[i]->plan->clip.property != S::PropertyId::Value || beats[i]->dims != 2) {
      internal(beats[i]->plan->clip, "is a heartbeat piece on " + property_name(beats[i]->plan->clip.property) +
                                         " with " + std::to_string(beats[i]->dims) +
                                         " components, not on Value with two");
      return out;
    }
    if (i > 0) cuts.insert(beats[i]->plan->clip.f0);
  }
  const std::int64_t last = beats.back()->plan->clip.f1;
  // Every frame of the bake scene is called: the heartbeat runs to its end.
  if (last != e.duration) {
    internal(beats.back()->plan->clip, "is the heartbeat's last piece and ends at frame " + std::to_string(last) +
                                           ", not at the scene's end, frame " + std::to_string(e.duration) +
                                           ": the frames after it would go uncalled");
    return out;
  }
  for (const Piece& pc : pieces) {
    const StepClipPlan& p = pc.plan->clip;
    if (p.f0 < 0 || p.f1 > last) {
      internal(p, "lies outside the heartbeat's frames [0, " + std::to_string(last) + "]");
      return out;
    }
    // Refusal 2: an E clip attached across a cut has one sample for two versions.
    if (auto it = cuts.upper_bound(p.f0); it != cuts.end() && *it < p.f1) {
      internal(p, "spans the cut at frame " + std::to_string(*it) + " unsplit");
      return out;
    }
    // Refusal 5: Python reads the composed value, but the start value and the reply are absolute.
    // An additive clip is in force at frame k from its start on, through its end and after it
    // (adding its end value) unless it is released (track_value): refused when that holds at any
    // of the piece's samples [f0, f1].
    const ClipGraph::Track& gt = graph.tracks()[p.track];
    for (std::uint32_t k : gt.index.additive) {
      const ClipGraph::Clip& c = gt.clips[k];
      if (c.start <= p.f1 && (!c.released || c.end > std::max(c.start, p.f0))) {
        at_clip(d, ir::code("STEP_EXTERNAL_REFUSED"), comp, p,
                "refusal 5 (an additive layer under an external clip): " + subject(comp, p.node, p.property) +
                    ": the external StepClip at " + written_at(comp, p.track, p.clip) + " [" + std::to_string(p.f0) +
                    ", " + std::to_string(p.f1) + "] lies over the additive clip at " + written_at(comp, p.track, k) +
                    ", from frame " + std::to_string(std::max(c.start, p.f0)) +
                    "; the builder's value is absolute and would apply the layer twice.");
        return out;
      }
    }
  }

  // -- the bounds the walk caches key on (as the traced loop)
  std::vector<std::int64_t> bounds;
  for (const ClipGraph::Track& tr : graph.tracks())
    for (const ClipGraph::Clip& c : tr.clips) bounds.insert(bounds.end(), {c.start, c.end});
  std::sort(bounds.begin(), bounds.end());
  bounds.erase(std::unique(bounds.begin(), bounds.end()), bounds.end());
  auto interval_of = [&](std::int64_t f) -> std::int64_t {
    const auto it = std::lower_bound(bounds.begin(), bounds.end(), f);
    return it != bounds.end() && *it == f ? -1 : std::int64_t(it - bounds.begin());
  };

  auto defect = [&](const StepClipPlan& at, std::int64_t k) {
    if (!e.step_defect.set) return false;
    const auto& x = e.step_defect;
    const TrackEval& tr = e.tracks[x.track];
    ir::Diagnostic& diag = at_clip(
        d, ir::code("BUILD_INTERNAL"), comp, at,
        subject(comp, at.node, at.property) + ": the external step read " + node_name(comp, tr.node) + "." +
            property_name(tr.property) + " (sample " + std::to_string(x.sample) + " of the StepClip at " +
            written_at(comp, x.track, x.clip) + ") at frame " + std::to_string(k) +
            " before the builder had written it: a defect of the engine, not of the scene.");
    diag.time_start = e.grid.frame_start(k);
    return true;
  };

  // -- the four states (the stage page, section 4, part 4)
  StateScene scenes[4];
  StateScene* cur = &scenes[0];      // shown at k
  StateScene* prev = &scenes[1];     // shown at k - 1
  StateScene* left = &scenes[2];     // the left limit at k
  StateScene* capture = &scenes[3];  // k with its zero-length writes, positive-length starts left out
  std::map<std::tuple<std::uint32_t, std::int64_t, std::uint8_t>, std::shared_ptr<const ClipGraph::Walk>> walks;
  std::map<std::tuple<std::uint32_t, std::uint8_t, std::int64_t>, std::vector<std::pair<std::uint32_t, std::uint32_t>>>
      reached_in;  // (read, state, interval) -> the step clips its reach holds there
  // A read the package does not declare, first met in a query: checked as a declared read is
  // (read_entry_invalid), its steps from the read graph's own rule (read_dependencies), and
  // kept for the stage under an index past the declared reads, which the caches above key by.
  using Entry = SceneEvaluator::Impl::ReadEntry;
  struct AdHoc {
    Entry entry;
    std::vector<std::uint32_t> positions;  // in graph.steps().order, sorted
  };
  const std::uint32_t declared_reads = std::uint32_t(e.read_entries.size());
  std::vector<AdHoc> adhoc;
  std::map<std::tuple<std::uint32_t, S::ReadChannel, S::PropertyId, std::uint32_t, std::uint32_t>, std::uint32_t>
      adhoc_of;
  auto entry_of = [&](std::uint32_t r) -> const Entry& {
    return r < declared_reads ? e.read_entries[r] : adhoc[r - declared_reads].entry;
  };
  auto reads_of = [&](std::uint32_t r) {
    return r < declared_reads ? std::vector<std::uint32_t>{r} : std::vector<std::uint32_t>{};
  };
  auto positions_of = [&](std::uint32_t r) {
    return r < declared_reads ? std::vector<std::uint32_t>{} : adhoc[r - declared_reads].positions;
  };

  auto leave_of = [](ReadState st, std::int64_t k) {
    switch (st) {
      case ReadState::Left: return Leave{k, true, false, false};
      case ReadState::Capture: return Leave{k, false, false, false};
      case ReadState::ShownBefore: return Leave{k - 1, false, false, true};
      default: return Leave{k, false, false, true};
    }
  };
  // Read r's value in state `st` at frame k: the steps it waits for run there first.
  // The part of state st at frame k that read r takes (ClipGraph::walk_of), cached by interval.
  auto walk_for = [&](ReadState st, std::int64_t k, std::uint32_t r, const Memo& reader) {
    const std::int64_t f = st == ReadState::ShownBefore ? k - 1 : k;
    const Leave leave = leave_of(st, k);
    if (const std::int64_t iv = interval_of(f); iv >= 0) {
      auto& slot = walks[{r, iv, std::uint8_t(st)}];
      if (!slot) slot = graph.walk_of(reads_of(r), leave, reader, positions_of(r));
      return slot;
    }
    return graph.walk_of(reads_of(r), leave, reader, positions_of(r));
  };
  auto take = [&](ReadState st, std::int64_t k, std::uint32_t r, const Memo& reader) {
    StateScene* sc = st == ReadState::Left      ? left
                     : st == ReadState::Capture ? capture
                     : st == ReadState::Shown   ? cur
                                                : prev;
    const std::int64_t f = st == ReadState::ShownBefore ? k - 1 : k;
    if (sc->frame != f) sc->reset(e, f);
    const std::int64_t t = e.grid.frame_start(f);
    const Activation activation = st == ReadState::Left      ? Activation{t, nullptr, true}
                                  : st == ReadState::Capture ? Activation{t, nullptr, false}
                                                             : Activation{};
    const std::shared_ptr<const ClipGraph::Walk> w = walk_for(st, k, r, reader);
    if (w)
      for (std::uint32_t pos : *w->steps) {
        const std::int32_t s = e.order_of[pos];
        if (s < 0 || sc->done[std::size_t(s)]) continue;
        sc->done[std::size_t(s)] = 1;
        sc->ran.push_back(std::uint32_t(s));
        e.run_step(*sc->scene, std::size_t(s), t, activation);
        ++steps_run;
      }
    if (r >= declared_reads) return e.read_value(entry_of(r), *sc->scene, activation);
    const std::uint32_t one[1] = {r};
    e.take_reads(one, *sc->scene, activation);
    return sc->scene->reads[r];
  };

  auto read_name = [&](std::uint32_t r) {
    const Entry& re = entry_of(r);
    std::string s = node_name(comp, re.node);
    if (re.channel == S::ReadChannel::Property)
      s += "." + property_name(re.property) + "[" + std::to_string(re.component) + "]";
    else
      s += std::string(" ") + S::EnumNameReadChannel(re.channel) + "[" + std::to_string(re.component) + "]";
    return s + (r < declared_reads ? " (read " + std::to_string(r) + ")" : std::string(" (a query's read)"));
  };

  // A callout's due set and what serving a read in it refuses.
  struct Call {
    Kind kind = Kind::Ordinary;
    std::int64_t k = 0;
    std::vector<std::size_t> due;                             // pieces, by (track, clip)
    std::set<std::pair<std::uint32_t, std::uint32_t>> writes;  // their (track, clip)
    // What has no value at k when the call opens: its due pieces, and in the ending callout at a
    // cut, the pieces the starting callout writes there (their sample 0, unwritten until then).
    std::set<std::pair<std::uint32_t, std::uint32_t>> unpublished;
    Memo reader;
  };
  // What a read may not take, asked once a read, before any value of it is served (the stage
  // page's refusals 7 and 8 of the traced kind, which the external kind refuses the same): a
  // runtime input (its value would bake the input's default), a bake made after this stage (a
  // Morph: reaches_no_later_bake), a StepTrail's geometry (drawn from the step clips' samples).
  std::optional<ReadInputs> inputs;
  {
    std::string error;
    const std::uint32_t slots = e.pkg->runtime_inputs() ? e.pkg->runtime_inputs()->size() : 0;
    const std::vector<NodeFacts> own = validate(e.graph, slots, error);
    ir::Diagnostics unreported;  // the package validated: nothing here is new
    auto through = facts_through_reads(*e.pkg, e.graph, own, unreported);
    if ((own.empty() && !e.graph.nodes.empty()) || !through) {
      internal(pieces[0].plan->clip, "found the package's binding times unreadable (" +
                                         (unreported.items().empty() ? error : unreported.items()[0].message) + ")");
      return out;
    }
    inputs.emplace(*e.pkg, std::move(*through));
  }
  const TrailReach trails(*e.pkg);
  std::map<std::uint32_t, bool> allowed;  // read -> whether it may be served
  auto read_allowed = [&](std::uint32_t r, const StepClipPlan& at, std::int64_t k, const std::string& as) {
    if (auto it = allowed.find(r); it != allowed.end()) return it->second;
    const Entry& re = entry_of(r);
    const ReadAt ra{re.node, re.channel, re.property, re.frame};
    const bool box = re.channel == S::ReadChannel::AnchorBox || re.channel == S::ReadChannel::PointsBox;
    bool ok = true;
    ir::Diagnostics why;
    if (inputs->carries(ra)) {
      ir::Diagnostic& diag = at_clip(
          d, ir::code("RUNTIME_INPUT_IN_BAKED_SINK"), comp, at,
          as + read_name(r) + ", which the builder takes at frame " + std::to_string(k) +
              ", depends on a runtime input: the external StepClip's samples are baked at build, and would hold the "
              "input's default. Make what the builder reads independent of the runtime input.");
      diag.time_start = e.grid.frame_start(k);
      ok = false;
    } else if (!reaches_no_later_bake(evaluator, re.node, box, why)) {
      for (const ir::Diagnostic& x : why.items())
        at_clip(d, *x.code, comp, at, as + read_name(r) + " reaches a bake made after the step stage: " + x.message);
      ok = false;
    } else if (const auto trail = trails.of(ra)) {
      at_clip(d, ir::code("BAKE_INPUT_UNAVAILABLE"), comp, at,
              as + read_name(r) + " can take the geometry of the StepTrail " + node_name(comp, *trail) +
                  ": trails are drawn from step clips' samples, baked after them, so the builder cannot read one");
      ok = false;
    }
    allowed[r] = ok;
    return ok;
  };

  // Serve read r in state st within call c: the reads it may not take, refusal 1, a tie, then
  // the value; nothing when refused.
  auto serve = [&](const Call& c, std::uint32_t r, ReadState st) -> std::optional<double> {
    const std::int64_t k = c.k;
    const StepClipPlan& at = pieces[c.due.empty() ? 0 : c.due[0]].plan->clip;
    if (st == ReadState::ShownBefore && k == 0) {
      ir::Diagnostic& diag = at_clip(d, ir::code("STEP_EXTERNAL_REFUSED"), comp, at,
                                     "refusal 1 (no state holds the read): " + read_name(r) +
                                         " in state shown_before at frame 0, which has no frame before it.");
      diag.time_start = 0;
      return std::nullopt;
    }
    if (!read_allowed(r, at, k, "")) return std::nullopt;
    if (st != ReadState::ShownBefore) {  // k - 1 is published whole before any callout at k
      const std::int64_t iv = interval_of(k);
      std::vector<std::pair<std::uint32_t, std::uint32_t>> fresh;
      const std::vector<std::pair<std::uint32_t, std::uint32_t>>* reached = &fresh;
      auto it = iv >= 0 ? reached_in.find({r, std::uint8_t(st), iv}) : reached_in.end();
      if (it != reached_in.end()) {
        reached = &it->second;
      } else {
        // A query's box read in a frame waits for its nodes' transforms as well, which the
        // read graph leaves out for a declared one's (ReadGraph::unplaced): refusal 1's
        // over-approximation (it may refuse a read that could be served) holds that.
        graph.steps_reached(reads_of(r), leave_of(st, k), c.reader, fresh, st == ReadState::Shown, positions_of(r));
        if (iv >= 0) reached = &(reached_in[{r, std::uint8_t(st), iv}] = std::move(fresh));
      }
      for (const auto& x : *reached)
        if (c.unpublished.count(x)) {
          const Piece& w = pieces[piece_of.at(x)];
          ir::Diagnostic& diag = at_clip(
              d, ir::code("STEP_EXTERNAL_REFUSED"), comp, at,
              "refusal 1 (a read that reaches a value this callout writes): " + read_name(r) + " in state " +
                  state_name(st) + " at frame " + std::to_string(k) + " (the " + kind_name(c.kind) +
                  " callout) reaches " + subject(comp, w.plan->clip.node, w.plan->clip.property) + ", whose value at " +
                  "that frame the builder writes " + (c.writes.count(x) ? "in that same callout" : "in the next one") +
                  " (the external StepClip at " + written_at(comp, x.first, x.second) + ").");
          diag.time_start = e.grid.frame_start(k);
          return std::nullopt;
        }
    }
    // Two zero-length writers of one property at k that neither comes before, which this state
    // holds and no frame shows: its value would be one of the two (SceneEvaluator::evaluate_in).
    if (const auto w = walk_for(st, k, r, c.reader); w && !w->ties.empty()) {
      const auto& tie = w->ties.front();  // track, clip, clip
      const ClipGraph::Track& tt = graph.tracks()[tie[0]];
      ir::Diagnostic& diag = at_clip(
          d, ir::code("AMBIGUOUS_PREDECESSOR"), comp, at,
          read_name(r) + " in state " + state_name(st) + " at frame " + std::to_string(k) + " takes " +
              subject(comp, tt.node, tt.property) + ", which " + written_at(comp, tie[0], tie[1]) + " and " +
              written_at(comp, tie[0], tie[2]) +
              " both write there with neither before the other: order them, or read it in another state.");
      diag.time_start = e.grid.frame_start(k);
      return std::nullopt;
    }
    const double v = take(st, k, r, c.reader);
    if (defect(at, k)) return std::nullopt;
    return v;
  };

  std::optional<BuildQueries> selected;
  struct Query final : StepQuery {
    std::function<std::optional<double>(const ReadKey&, ReadState)> f;
    std::function<std::optional<double>(const ReadKey&, std::string_view, QuerySelector)> other;
    std::optional<double> query(const ReadKey& read, ReadState state) override { return f(read, state); }
    std::optional<double> query(const ReadKey& read, std::string_view tag, QuerySelector selector) override {
      if (const auto state = declared_state(tag); state && !selector) return f(read, *state);
      return other(read, tag, selector);
    }
  };

  // Refusal 4's walk: whether computing `m` (at instant k) selects track `t`.
  auto selects = [&](const Memo& m0, std::uint32_t t, std::int64_t k) {
    std::vector<Memo> todo{m0};
    std::set<std::tuple<std::uint32_t, std::uint32_t, int>> seen;
    while (!todo.empty()) {
      const Memo m = todo.back();
      todo.pop_back();
      if (!seen.insert({m.track, m.clip, int(m.kind)}).second) continue;
      const ClipGraph::Clip& c = graph.clip(m.track, m.clip);
      if ((m.kind == Memo::Kind::End ? c.end : c.start) != k) continue;
      const ClipGraph::Plan p = graph.plan(m);
      if (p.walk)
        for (std::uint32_t pos : *p.walk->steps) {
          const EvalStep& step = graph.steps().order[pos];
          if (step.kind == EvalStep::Kind::Property && graph.track_of(step.node, step.property) == std::int32_t(t))
            return true;
        }
      for (const auto* needs : {&p.needs, p.walk ? &p.walk->needs : nullptr})
        if (needs) todo.insert(todo.end(), needs->begin(), needs->end());
    }
    return false;
  };

  // -- before any call: each piece's own node, and what its start reads (refusals 7 and 8, as the
  // traced loop asks of a step clip and its start); its declared reads are asked as they are served.
  for (const Piece& pc : pieces) {
    const StepClipPlan& p = pc.plan->clip;
    ir::Diagnostics why;
    if (!reaches_no_later_bake(evaluator, p.node, false, why)) {
      for (const ir::Diagnostic& x : why.items())
        at_clip(d, *x.code, comp, p,
                "the external StepClip on " + subject(comp, p.node, p.property) + " at " +
                    written_at(comp, p.track, p.clip) + " reaches a bake made after the step stage: " + x.message);
      return out;
    }
    const ClipGraph::Track& gt = graph.tracks()[p.track];
    for (const auto* list : start_reads(gt, gt.clips[p.clip]))
      for (std::uint32_t r : *list)
        if (!read_allowed(r, p, p.f0, "the start of " + subject(comp, p.node, p.property) + " reads ")) return out;
  }

  // -- the loop
  std::vector<std::size_t> order(pieces.size());
  for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
  std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
    return std::pair(pieces[a].plan->clip.track, pieces[a].plan->clip.clip) <
           std::pair(pieces[b].plan->clip.track, pieces[b].plan->clip.clip);
  });
  const ir::DiagnosticCode& invalid = ir::code("STEP_REPLY_INVALID");
  for (std::int64_t k = 0; k <= last; ++k) {
    if (cur->frame == k - 1) std::swap(cur, prev);
    std::vector<Kind> kinds;
    if (cuts.count(k))
      kinds = {Kind::Ending, Kind::Starting};
    else if (k == 0)
      kinds = {Kind::Starting};
    else
      kinds = {Kind::Ordinary};
    // The heartbeat piece covering k (its last at the last frame): the walks' nominal reader.
    const Piece* beat = beats.back();
    for (const Piece* b : beats)
      if (b->plan->clip.f0 <= k && k < b->plan->clip.f1) beat = b;
    for (const Kind kind : kinds) {
      Call call;
      call.kind = kind;
      call.k = k;
      call.reader = Memo{Memo::Kind::End, beat->plan->clip.track, beat->plan->clip.clip};
      for (std::size_t i : order) {
        const StepClipPlan& p = pieces[i].plan->clip;
        const bool marked = pieces[i].plan->marked;
        const bool due = kind == Kind::Ending     ? p.f1 == k
                         : kind == Kind::Starting ? marked && p.f0 == k
                                                  : (p.f0 < k && k <= p.f1) || (marked && p.f0 == k);
        if (kind == Kind::Ending && marked && p.f0 == k) call.unpublished.insert({p.track, p.clip});
        if (!due) continue;
        call.due.push_back(i);
        call.writes.insert({p.track, p.clip});
        call.unpublished.insert({p.track, p.clip});
      }
      // Refusal 4: a left-side value with no ending piece, read by a capture, a start or a
      // zero-length write at k.
      for (std::size_t i : call.due) {
        const ExternalClipPlan& x = *pieces[i].plan;
        if (!x.entry_calls || x.clip.f0 != k) continue;
        const std::uint32_t t = x.clip.track;
        bool ending = false;
        for (const Piece& pc : pieces) ending |= pc.plan->clip.track == t && pc.plan->clip.f1 == k;
        if (ending) continue;
        for (std::uint32_t gt = 0; gt < graph.tracks().size(); ++gt) {
          const ClipGraph::Track& tr = graph.tracks()[gt];
          for (std::uint32_t gc = 0; gc < tr.clips.size(); ++gc) {
            if (piece_of.count({gt, gc})) continue;
            const ClipGraph::Clip& c = tr.clips[gc];
            if (c.start != k) continue;
            std::vector<Memo> ms;
            if (c.end == c.start) ms.push_back({Memo::Kind::End, gt, gc});
            if (c.from_current) ms.push_back({Memo::Kind::Start, gt, gc});
            if (c.captures()) ms.push_back({Memo::Kind::Capture, gt, gc});
            for (const Memo& m : ms)
              if (selects(m, t, k)) {
                ir::Diagnostic& diag = at_clip(
                    d, ir::code("STEP_EXTERNAL_REFUSED"), comp, x.clip,
                    "refusal 4 (a value set by left-side calls on a key with no ending piece): the clip at " +
                        written_at(comp, gt, gc) + " reads " + subject(comp, x.clip.node, x.clip.property) +
                        " at frame " + std::to_string(k) +
                        ", where the package holds the value before the builder's calls at that boundary and the "
                        "release the value after them (the external StepClip at " +
                        written_at(comp, x.clip.track, x.clip.clip) + ").");
                diag.time_start = e.grid.frame_start(k);
                return out;
              }
          }
        }
      }
      // The request: the due keys with their start values (never through a state scene), then
      // the declared reads.
      StepRequest req;
      req.frame = k;
      req.kind = kind;
      std::set<std::pair<std::uint32_t, ReadState>> declared;
      for (std::size_t i : call.due) {
        const Piece& pc = pieces[i];
        const StepClipPlan& p = pc.plan->clip;
        StepRequest::Due due;
        due.track = p.track;
        due.clip = p.clip;
        due.j = k - p.f0;
        due.n = p.f1 - p.f0;
        due.marked = pc.plan->marked;
        due.entry_calls = pc.plan->entry_calls;
        due.heartbeat = pc.plan->heartbeat;
        due.has_start = (due.marked && due.j == 0) || (!due.marked && due.j == 1);
        if (due.has_start && due.j == 0) {
          // Refusal 1's form for a marked piece's start, taken at k before the call: it may reach
          // a value this callout writes (another piece advancing at k), unwritten until the reply.
          std::vector<std::pair<std::uint32_t, std::uint32_t>> reached;
          graph.steps_reached_from({Memo::Kind::Start, p.track, p.clip}, k, reached);
          for (const auto& x : reached)
            if (call.unpublished.count(x)) {
              const Piece& w = pieces[piece_of.at(x)];
              ir::Diagnostic& diag = at_clip(
                  d, ir::code("STEP_EXTERNAL_REFUSED"), comp, p,
                  "refusal 1 (a start that reaches a value this callout writes): the start of " +
                      subject(comp, p.node, p.property) + " at frame " + std::to_string(k) + " (the " +
                      kind_name(kind) + " callout, the external StepClip at " + written_at(comp, p.track, p.clip) +
                      ") reaches " + subject(comp, w.plan->clip.node, w.plan->clip.property) +
                      ", whose value at that frame the builder writes in that same callout (the external StepClip "
                      "at " + written_at(comp, x.first, x.second) + ").");
              diag.time_start = e.grid.frame_start(k);
              return out;
            }
        }
        if (due.has_start) {
          const Vec4& v = e.start_of(*pc.track, *pc.clip);
          if (defect(p, k)) return out;
          due.start.assign(v.begin(), v.begin() + pc.dims);
        }
        req.due.push_back(std::move(due));
        for (const auto& [r, st] : pc.plan->reads) declared.insert({r, st});
      }
      for (const auto& [r, st] : declared) {
        const StepClipPlan& at = pieces[call.due.empty() ? 0 : call.due[0]].plan->clip;
        if (r >= e.read_entries.size() || e.read_entries[r].captured) {
          internal(at, "declares read " + std::to_string(r) + ", which is no live read of the package");
          return out;
        }
        if (!known(st)) {
          at_clip(d, invalid, comp, at,
                  "frame " + std::to_string(k) + ": read " + std::to_string(r) + " is declared in state tag " +
                      std::to_string(int(st)) + ", which the stage does not know.");
          return out;
        }
        const std::optional<double> v = serve(call, r, st);
        if (!v) return out;
        req.reads.push_back({r, st, *v});
      }
      // The call, with its queries served from the states as they stand now.
      bool query_refused = false;
      std::set<std::pair<std::uint32_t, std::uint8_t>> asked;
      Query q;
      q.f = [&](const ReadKey& key, ReadState st) -> std::optional<double> {
        const StepClipPlan& at = pieces[call.due.empty() ? 0 : call.due[0]].plan->clip;
        if (!known(st)) {
          at_clip(d, invalid, comp, at,
                  "frame " + std::to_string(k) + " (the " + kind_name(kind) + " callout): a query names state tag " +
                      std::to_string(int(st)) + ", which the stage does not know.");
          query_refused = true;
          return std::nullopt;
        }
        std::int64_t r = -1;
        for (std::uint32_t i = 0; i < e.read_entries.size() && r < 0; ++i) {
          const auto& re = e.read_entries[i];
          if (!re.captured && re.node == key.node && re.channel == key.channel && re.property == key.property &&
              re.component == key.component && re.frame == key.frame)
            r = i;
        }
        if (r < 0) {
          const auto tag = std::tuple(key.node, key.channel, key.property, key.component, key.frame);
          if (auto it = adhoc_of.find(tag); it != adhoc_of.end()) {
            r = it->second;
          } else {
            std::optional<std::string> why =
                read_entry_invalid(comp, key.node, key.channel, key.property, key.component, key.frame);
            if (!why && key.node == beats[0]->plan->clip.node) why = "it reads the heartbeat";
            if (!why)  // the rules validate_expressions holds a declared read to (validate.h)
              switch (read_rule(comp, key.node, key.channel, key.property, key.frame)) {
                case ReadRule::Fine: break;
                case ReadRule::ChoiceNotGlyph: why = "it reads choice of a node that is not a Glyph (C3 AD9)"; break;
                case ReadRule::BoxHoldsViewGroup:
                  why = "it is a box of a node that holds the view group, which takes in the camera's content";
                  break;
                case ReadRule::UnframedUnderViewGroup:
                case ReadRule::FramedOutsideViewGroup:
                  why = "it reads the view group or under it framed outside the group (unframed, or at a node "
                        "above it), so its value holds the camera's transform";
                  break;
              }
            if (why) {
              const std::string named = key.node < comp.nodes()->size() ? node_name(comp, key.node)
                                                                        : "node " + std::to_string(key.node);
              at_clip(d, invalid, comp, at,
                      "frame " + std::to_string(k) + " (the " + kind_name(kind) + " callout): a query of " + named +
                          " channel " + std::to_string(int(key.channel)) + " property " +
                          std::to_string(int(key.property)) + "[" + std::to_string(key.component) +
                          "] is no read a package could declare: " + *why + ".");
              query_refused = true;
              return std::nullopt;
            }
            if (graph.steps().position.empty()) {  // read_graph builds it for a package with an external clip
              internal(at, "meets a query of a read the package does not declare, and the package has no read "
                           "graph to serve it from (a plan that names traced StepClips as external)");
              query_refused = true;
              return std::nullopt;
            }
            AdHoc a{{key.node, key.channel, key.property, key.component, false, key.frame}, {}};
            for (std::size_t dep : read_dependencies(comp, key.node, key.channel, key.property, key.frame,
                                                     e.children, graph.steps().unplaced))
              a.positions.push_back(graph.steps().position[dep]);
            std::sort(a.positions.begin(), a.positions.end());
            a.positions.erase(std::unique(a.positions.begin(), a.positions.end()), a.positions.end());
            // A box read in a frame marks its subtree as a declared one does (in_framed_box): what
            // the states computed before it is computed again under the marks.
            const bool box = key.channel == S::ReadChannel::AnchorBox || key.channel == S::ReadChannel::PointsBox;
            if (box && key.frame != kWorldFrame && e.mark_query_framed_box(key.node))
              for (StateScene& sc : scenes) sc.frame = std::numeric_limits<std::int64_t>::min();
            r = declared_reads + std::uint32_t(adhoc.size());
            adhoc.push_back(std::move(a));
            adhoc_of.emplace(tag, std::uint32_t(r));
          }
        }
        if (!asked.insert({std::uint32_t(r), std::uint8_t(st)}).second) {
          at_clip(d, invalid, comp, at,
                  "frame " + std::to_string(k) + " (the " + kind_name(kind) + " callout): " +
                      read_name(std::uint32_t(r)) + " in state " + state_name(st) + " is queried twice in one call.");
          query_refused = true;
          return std::nullopt;
        }
        const std::optional<double> v = serve(call, std::uint32_t(r), st);
        if (!v) {
          query_refused = true;
          return std::nullopt;
        }
        out.queries.push_back({k, kind, key, st, *v});
        return v;
      };
      if (selected) selected->open_call();
      q.other = [&](const ReadKey& key, std::string_view tag, QuerySelector selector) -> std::optional<double> {
        if (!selected) selected.emplace(evaluator);
        const auto v = selected->query(k, key, tag, selector, d);
        if (!v) {
          query_refused = true;
          return {};
        }
        out.queries.push_back({k, kind, key, std::nullopt, *v, {selector->begin(), selector->end()}});
        return *v;
      };
      StepReply reply = callout.call(req, q);
      if (query_refused) return out;
      const StepClipPlan& at = pieces[call.due.empty() ? 0 : call.due[0]].plan->clip;
      if (reply.kind == StepReply::Kind::Rebuild) {
        out.kind = ExternalOutcome::Kind::Rebuild;
        out.moves = std::move(reply.moves);
        return out;
      }
      if (reply.kind == StepReply::Kind::Refusal) {
        if (const ir::DiagnosticCode* code = ir::find_diagnostic_code(reply.code)) {
          ir::Diagnostic& diag = at_clip(d, *code, comp, at, reply.text);
          diag.time_start = e.grid.frame_start(k);
        } else {
          at_clip(d, invalid, comp, at,
                  "frame " + std::to_string(k) + " (the " + kind_name(kind) + " callout): the builder refused with " +
                      "the unregistered code " + reply.code + ": " + reply.text);
        }
        return out;
      }
      if (reply.kind != StepReply::Kind::Writes) {  // a byte off the wire or a record names no kind
        at_clip(d, invalid, comp, at,
                "frame " + std::to_string(k) + " (the " + kind_name(kind) + " callout): the builder's reply is of kind " +
                    std::to_string(int(reply.kind)) + ", which is none of writes, rebuild and refusal.");
        return out;
      }
      // Writes: one value per due key, by position, each of its property's components.
      std::string bad;
      if (reply.values.size() != call.due.size())
        bad = std::to_string(reply.values.size()) + " values for " + std::to_string(call.due.size()) + " due keys";
      for (std::size_t q2 = 0; bad.empty() && q2 < call.due.size(); ++q2) {
        const Piece& pc = pieces[call.due[q2]];
        if (reply.values[q2].size() != pc.dims)
          bad = subject(comp, pc.plan->clip.node, pc.plan->clip.property) + " has " +
                std::to_string(reply.values[q2].size()) + " components, not " + std::to_string(pc.dims);
        else if (pc.plan->heartbeat &&
                 (reply.values[q2][0] != double(req.due[q2].j) || (pc.dims > 1 && reply.values[q2][1] != 0)))
          bad = "the heartbeat's value is not (" + std::to_string(req.due[q2].j) + ", 0)";
      }
      if (!bad.empty()) {
        at_clip(d, invalid, comp, at,
                "frame " + std::to_string(k) + " (the " + kind_name(kind) + " callout): " + bad + ".");
        return out;
      }
      // Refusal 2 of the traced form: a value that is not finite, or a change a mix overflows on.
      bool refused = false;
      for (std::size_t q2 = 0; q2 < call.due.size(); ++q2) {
        Piece& pc = pieces[call.due[q2]];
        const StepClipPlan& p = pc.plan->clip;
        const auto& values = e.step_samples[std::size_t(pc.clip->store)].values;
        const PropertyInfo* info = property_info(p.property);
        const bool mixed = !(info && info->discrete) && p.property != S::PropertyId::Rotation;
        const std::int64_t j = req.due[q2].j;
        for (std::uint32_t c = 0; c < pc.dims; ++c) {
          const double v = reply.values[q2][c];
          const double before = j == 0 ? v : !values.empty() ? values[values.size() - pc.dims + c] : req.due[q2].start[c];
          if (std::isfinite(v) && (!mixed || std::isfinite(v - before))) continue;
          refused = pc.refused = true;
          ir::Diagnostic& diag = at_clip(
              d, ir::code("STEP_NOT_FINITE"), comp, p,
              subject(comp, p.node, p.property) + ": the external StepClip at " + written_at(comp, p.track, p.clip) +
                  " [" + std::to_string(p.f0) + ", " + std::to_string(p.f1) + ") is not finite at frame " +
                  std::to_string(k) + " (step " + std::to_string(j) + " of " + std::to_string(p.f1 - p.f0) +
                  "): component " + std::to_string(c) + " is " + number(v) + "; the value before it was " +
                  number(before) + (std::isfinite(v) ? ", and the change between them overflows." : "."));
          diag.time_start = e.grid.frame_start(k);
          break;
        }
      }
      if (refused) return out;
      // The samples, written together once the whole reply is checked.
      for (std::size_t q2 = 0; q2 < call.due.size(); ++q2) {
        const Piece& pc = pieces[call.due[q2]];
        auto& values = e.step_samples[std::size_t(pc.clip->store)].values;
        const std::int64_t j = req.due[q2].j;
        if (j == 1 && !pc.plan->marked) values.insert(values.end(), req.due[q2].start.begin(), req.due[q2].start.end());
        if (values.size() != std::size_t(j) * pc.dims) {
          internal(pc.plan->clip, "had " + std::to_string(values.size() / pc.dims) + " samples before step " +
                                      std::to_string(j));
          return out;
        }
        values.insert(values.end(), reply.values[q2].begin(), reply.values[q2].end());
      }
      // A belt (part 3 (c)): what this frame's states computed before the reply is computed again.
      for (StateScene* sc : {cur, left, capture})
        if (sc->frame == k) sc->reset(e, k);
      // F3's belt, after the ending reply: a clip ending at the cut whose end reaches an ending
      // piece whose last step changed it. Passing it proves nothing (BAKE_ANIMATION_INPUT is the
      // compile's).
      if (kind == Kind::Ending)
        for (std::uint32_t gt = 0; gt < graph.tracks().size(); ++gt) {
          const ClipGraph::Track& tr = graph.tracks()[gt];
          for (std::uint32_t gc = 0; gc < tr.clips.size(); ++gc) {
            const ClipGraph::Clip& c = tr.clips[gc];
            if (c.end != k || c.end == c.start || piece_of.count({gt, gc})) continue;
            std::vector<std::pair<std::uint32_t, std::uint32_t>> reached;
            graph.steps_reached_from({Memo::Kind::End, gt, gc}, k, reached);
            for (const auto& x : reached) {
              auto it = piece_of.find(x);
              if (it == piece_of.end()) continue;
              const Piece& w = pieces[it->second];
              if (w.plan->clip.f1 != k) continue;
              const auto& v = e.step_samples[std::size_t(w.clip->store)].values;
              const std::size_t n = std::size_t(w.plan->clip.f1 - w.plan->clip.f0);
              bool changed = false;
              for (std::uint32_t c2 = 0; c2 < w.dims; ++c2)
                changed |= v[n * w.dims + c2] != v[(n - 1) * w.dims + c2];
              if (!changed) continue;
              ir::Diagnostic& diag = at_clip(
                  d, ir::code("STEP_EXTERNAL_REFUSED"), comp, w.plan->clip,
                  "refusal 3 (an animation's end that reads a value the builder's left-side calls changed): the clip "
                  "at " +
                      written_at(comp, gt, gc) + " ends at frame " + std::to_string(k) + " reading " +
                      subject(comp, w.plan->clip.node, w.plan->clip.property) +
                      ", which the builder changed at that boundary (the external StepClip at " +
                      written_at(comp, x.first, x.second) + ").");
              diag.time_start = e.grid.frame_start(k);
              return out;
            }
          }
        }
    }
  }
  if (stats) stats->steps_run += steps_run;

  for (const Piece& pc : pieces) {
    const StepClipPlan& p = pc.plan->clip;
    const auto& values = e.step_samples[std::size_t(pc.clip->store)].values;
    if (values.size() != std::size_t(p.f1 - p.f0 + 1) * pc.dims) {
      internal(p, "was written " + std::to_string(values.size() / pc.dims) + " samples, not " +
                      std::to_string(p.f1 - p.f0 + 1));
      return out;
    }
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    const std::vector<double> none;
    fbb.Finish(S::CreateBakedTrackDataDirect(fbb, F, pc.dims, &values, &none));
    out.bakes.push_back(
        {p.track, p.clip, std::vector<std::uint8_t>(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize())});
  }
  std::sort(out.bakes.begin(), out.bakes.end(),
            [](const Bake& a, const Bake& b) { return std::pair(a.track, a.clip) < std::pair(b.track, b.clip); });
  out.kind = ExternalOutcome::Kind::Baked;
  return out;
}

}  // namespace palladion::eval
