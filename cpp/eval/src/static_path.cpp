// The static path (K1.e): within one frame's shutter interval, a step of evaluation
// (reads.h) whose own inputs hold and whose every input step holds gives the value it
// gave at the first shutter step, so later shutter steps start from a copy of the
// first step's scene and run only the steps that vary. A frame in which no step varies
// is the first step's scene alone (frame_snapshot.cpp: every per-step vector collapses).
//
// What holds is decided from the package (root I1's binding times, through reads:
// facts_through_reads) and the frame's interval, never from values: nothing here
// depends on which frames were evaluated before (scene.h).
//
// A node with time of its own, or below one, is asked about the stretch of that time which the interval shows
// (Impl::domain_spans): a drawing that is held has one instant of it, over which nothing of its own changes.
#include <algorithm>
#include <limits>

#include "own_time.h"
#include "palladion/eval/property_set.h"
#include "scene_impl.h"

namespace palladion::eval {

namespace {

using Kind = EvalStep::Kind;
using StaticPlan = SceneEvaluator::Impl::StaticPlan;

/// The steps of one node that vary over the interval, as the pass reaches them.
struct NodeVaries {
  PropertySet properties;
  bool transform = false, paint = false, geometry = false;
  bool shows = false;  // of its paint, whether it is visible
  bool has(S::PropertyId p) const { return properties.has(p); }
  bool any(const PropertySet& of) const { return properties.any(of); }
};

constexpr PropertySet kTransformSet(kTransformProps), kPaintSet(kPaintProps), kGeometrySet(kGeometryProps);

/// A closed interval of Flicks: a frame's first to last shutter step, or all time; or from one frame to another (evaluate_stretch).
struct Span {
  std::int64_t t0 = std::numeric_limits<std::int64_t>::min();
  std::int64_t t1 = std::numeric_limits<std::int64_t>::max();
  bool frames = false;  // then a clip that holds within a frame may change, too
  bool all() const {
    return t0 == std::numeric_limits<std::int64_t>::min() && t1 == std::numeric_limits<std::int64_t>::max();
  }
  bool inside(std::int64_t t) const { return t0 < t && t <= t1; }  // after t0: it changes what holds
};

/// Whether the track's value changes within the span: a clip starts or ends after t0,
/// absolute or additive; else a clip whose value moves runs at t0. Two binary searches
/// over what plan_static_path sorted (a track may hold tens of thousands of clips).
bool clips_vary(const StaticPlan::Track& tr, Span span) {
  const auto bound = std::upper_bound(tr.bounds.begin(), tr.bounds.end(), span.t0);
  if (bound != tr.bounds.end() && *bound <= span.t1) return true;
  auto moving = std::upper_bound(tr.moving.begin(), tr.moving.end(), span.t0,
                                 [](std::int64_t t, const auto& run) { return t < run.first; });
  return moving != tr.moving.begin() && span.t0 < std::prev(moving)->second;
}

/// The same; `frames`: over a stretch of a domain's own time or of a film, which may lie in several frames: a clip that holds within
/// one may change from one to the next.
bool clips_vary(const SceneEvaluator::Impl& e, std::int32_t track, Span span, bool frames) {
  const StaticPlan::Track& tr = e.static_plan.tracks[std::size_t(track)];
  if (clips_vary(tr, span)) return true;
  if (!frames || span.all() || e.grid.frame_at(span.t0) == e.grid.frame_at(span.t1)) return false;
  return std::any_of(tr.stepping.begin(), tr.stepping.end(),
                     [&](const auto& run) { return run.first <= span.t1 && span.t0 < run.second; });
}

/// Whether a step's own inputs change over the span (not those of the steps it waits
/// on). A source of change is one line here: a clip kind in ClipEval::holds, a pose
/// or a travel of a node's place in the Transform case, a change of points in the
/// Geometry case (what an alternate's points read is `varies`' to say). `opened`: what the step sees outside its domain that
/// stands over a whole frame, of which the span is part.
bool own_varies(const SceneEvaluator::Impl& e, const EvalStep& step, Span scene, std::span<const TimeSpan> domains,
                SceneEvaluator::Impl::Opened opened = SceneEvaluator::Impl::Opened::None) {
  const NodePrep& p = e.nodes[step.node];
  Span span = scene;
  const bool own_time = !e.domains.empty() && e.domain_of[step.node] != 0, frames = own_time || scene.frames;
  if (own_time) {
    if (!scene.all()) span = {domains[e.domain_of[step.node]].first, domains[e.domain_of[step.node]].last};
    if (span.t0 == span.t1) return false;  // nothing of its own changes, nor what it sees of the rest
    if (opened != SceneEvaluator::Impl::Opened::All && e.sees_outside(step)) return true;
  }
  switch (step.kind) {
    case Kind::Property: {
      if (step.property == S::PropertyId::Geometry) return false;  // no value (run_geometry applies warps)
      const std::int32_t t = p.track[std::size_t(step.property)];
      // A base value under clips is read only where none is in force; taken as read.
      return p.base[std::size_t(step.property)].time ||
             (t >= 0 && clips_vary(e, t, span, frames));
    }
    case Kind::Transform: {
      if (p.layout.size() > 1) {  // the key pose in force, by frame
        if (span.all()) return true;
        auto pose = [&](std::int64_t t) {
          return std::upper_bound(p.layout.begin(), p.layout.end(), e.grid.frame_at(t),
                                  [](std::int64_t f, const auto& box) { return f < box.first; });
        };
        if (pose(span.t0) != pose(span.t1)) return true;
      }
      if (!p.travels.empty()) {  // a travel moves the node over every frame of its [start, until)
        if (span.all()) return true;
        const std::int64_t f0 = e.grid.frame_at(span.t0), f1 = e.grid.frame_at(span.t1);
        // The first travel that ends after f0 (sorted and disjoint: their ends ascend too).
        auto tr = std::upper_bound(p.travels.begin(), p.travels.end(), f0,
                                   [](std::int64_t f, const NodePrep::Travel& x) { return f < x.until; });
        if (tr != p.travels.end() && tr->start <= f1) return true;
      }
      return false;
    }
    case Kind::Paint:
    case Kind::Gradient:
    case Kind::Content:
      return false;
    case Kind::Geometry: {
      if (p.timed() || p.surface_time || (p.skin && p.skin->rig->timed)) return true;
      if (p.uses_rows() && p.uses_rows()->time) return true;
      // A StepTrail's range (trail.h) grows every frame a clip of its track runs, whatever the values:
      // the track holds only StepClips of 2 or more components (check_trails), none of which holds
      // (ClipEval::holds), so clips_vary counts every clip of the track running over the span.
      if (p.trail) {
        const std::uint32_t of = e.domains.empty() ? 0 : e.domain_of[e.tracks[p.trail->track].node];
        if (of == 0 || own_time || scene.all()) return clips_vary(e, std::int32_t(p.trail->track), span, frames);
        // Of a node with time of its own: as far as that has come.
        const Span its{domains[of].first, domains[of].last};
        return its.t0 != its.t1 && clips_vary(e, std::int32_t(p.trail->track), its, true);
      }
      const std::int32_t w = p.track[std::size_t(S::PropertyId::Geometry)];
      return w >= 0 && clips_vary(e, w, span, frames);
    }
  }
  return true;
}

/// Whether `node` has time of its own that stands still over the span: then nothing that it reads moves for it.
bool held(const SceneEvaluator::Impl& e, std::uint32_t node, Span span, std::span<const TimeSpan> domains) {
  return !e.domains.empty() && e.domain_of[node] != 0 && !span.all() && domains[e.domain_of[node]].point();
}

/// Whether the points of alternate `s` may move over the span: with time itself, or with what they read, whose steps are
/// before this one. A box is taken as one that may.
bool reads_vary(const SceneEvaluator::Impl& e, const SourcePrep& s, const std::vector<NodeVaries>& varies) {
  return s.own_time || std::any_of(s.reads.begin(), s.reads.end(), [&](std::uint32_t r) {
    const auto& read = e.read_entries[r];
    if (read.channel == S::ReadChannel::Property) return varies[read.node].has(read.property);
    return read.channel != S::ReadChannel::World || read.frame != kWorldFrame || varies[read.node].transform;
  });
}

/// Whether step `step` varies over the span: its own inputs, or a step it waits on
/// (reads.h), whose node's flags `varies` holds from the steps before it. A read of
/// another node is in the reading value's binding time (facts_through_reads), but for an alternate's points
/// (reads_vary). `first`: the scene at the span's start, where there is one, by which a node that chooses is asked of the
/// alternate it draws there alone, which it draws over the span where its Choice holds.
/// `marks`: per step of `order` found varying, where the package has a SoftPicture in use (PictureWaits).
bool varies(const SceneEvaluator::Impl& e, std::uint32_t s, Span span, std::span<const TimeSpan> domains,
            std::vector<NodeVaries>& varies, std::vector<char>& marks, const EvaluatedScene* first = nullptr) {
  const EvalStep& step = e.order[s];
  const NodePrep& p = e.nodes[step.node];
  NodeVaries& v = varies[step.node];
  const NodeVaries* parent = p.parent >= 0 ? &varies[std::size_t(p.parent)] : nullptr;
  bool out = own_varies(e, step, span, domains, e.opened(s));
  if (const PictureWaits* w = e.waits_for_picture(s)) {
    out = out || std::any_of(w->steps.begin(), w->steps.end(), [&](std::uint32_t x) { return marks[x] != 0; }) ||
          std::any_of(w->placed.begin(), w->placed.end(),
                      [&](std::uint32_t m) { return own_varies(e, {Kind::Transform, m, {}, {}}, span, domains); });
  }
  switch (step.kind) {
    case Kind::Property:
      if (out) v.properties.add(step.property);
      return out;
    case Kind::Transform:
      // A Glyph's Choice: the chosen item's placement is in its transform (reads.h); on any other kind but a
      // redraw slot it is refused at build.
      out = out || v.any(kTransformSet) || v.has(S::PropertyId::Choice) || (parent && parent->transform);
      v.transform = out;
      return out;
    case Kind::Paint:
      v.shows = out || v.has(S::PropertyId::Visible) || (parent && parent->shows) ||
                (p.ordered && place_follows(
                                  e.nodes, *p.ordered,
                                  [&](std::uint32_t i) { return varies[i].has(S::PropertyId::Order); },
                                  [&](std::uint32_t i) { return varies[i].shows; }));
      out = v.shows || v.any(kPaintSet) || (parent && parent->paint);
      v.paint = out;
      return out;
    case Kind::Geometry:
      // Path operations read TrimStart, TrimEnd and DashOffset (path_ops.h apply_path_ops,
      // draws_as_source), all in kGeometryProps. Of the world transform, only a curve's
      // sampling reads it (its stretch, scene.cpp run_geometry): a warp's points are taken
      // through the placement it captured at its clip's start (captures.cpp embedding_frame),
      // and any other node's points hold while it moves, its world bounds following its
      // transform step (run_step). So a moving parent (a 2D camera's view group) reruns no
      // geometry but a curve's.
      // A Glyph's Choice also picks its outline, which its geometry step reads whether or not its
      // transform step has run before it (an unplaced node's, reads.h).
      out = out || v.any(kGeometrySet) || v.has(S::PropertyId::Choice) ||
            (v.transform && (first ? bool(p.drawn(first->nodes[step.node]).curve) : p.samples_curve())) ||
            (!held(e, step.node, span, domains) &&
             (first ? reads_vary(e, p.drawn(first->nodes[step.node]), varies)
                    : p.any_source([&](const SourcePrep& s) { return reads_vary(e, s, varies); }))) ||
            // Copies and clouds stand, and lines in space run, by the rows of their tables, at the moment each is at (package.fbs SampleTime).
            (p.uses_rows() && std::ranges::any_of(p.uses_rows()->tables, [&](std::uint32_t t) { return varies[t].has(S::PropertyId::SampleTime); }));
      v.geometry = out;
      return out;
    case Kind::Gradient:
      return out || gradient_follows(p, v.geometry, [&](std::uint32_t node, std::span<const S::PropertyId> ids) {
               return varies[node].any(ids);
             });
    case Kind::Content:
      return out;
  }
  return true;
}

}  // namespace

void SceneEvaluator::Impl::plan_static_path() {
  static_plan.maybe.clear();
  static_plan.opening = false;
  // Per track: every clip's start and end, and the spans in which a clip whose value
  // moves runs (ClipEval::holds), merged.
  static_plan.tracks.assign(tracks.size(), {});
  for (std::size_t k = 0; k < tracks.size(); ++k) {
    StaticPlan::Track& out = static_plan.tracks[k];
    for (const ClipEval& c : tracks[k].clips) {
      out.bounds.push_back(c.start);
      out.bounds.push_back(c.end);
      if (c.start < c.end) (c.holds ? out.stepping : out.moving).emplace_back(c.start, c.end);
    }
    std::sort(out.bounds.begin(), out.bounds.end());
    out.bounds.erase(std::unique(out.bounds.begin(), out.bounds.end()), out.bounds.end());
    std::sort(out.moving.begin(), out.moving.end());
    std::size_t n = 0;
    for (const auto& run : out.moving)
      if (n > 0 && run.first <= out.moving[n - 1].second)
        out.moving[n - 1].second = std::max(out.moving[n - 1].second, run.second);
      else
        out.moving[n++] = run;
    out.moving.resize(n);
  }
  std::vector<NodeVaries> flags(nodes.size());
  std::vector<char> marks(picture_waits_at.size(), 0);
  for (std::uint32_t s = 0; s < order.size(); ++s)
    if (varies(*this, s, Span{}, {}, flags, marks)) {
      static_plan.maybe.push_back(s);
      static_plan.opening = static_plan.opening || read_at_opening(nodes, order[s]);
      if (!marks.empty()) marks[s] = 1;
    }
}

std::vector<std::uint32_t> SceneEvaluator::Impl::varying_steps(std::int64_t t0, std::int64_t t1,
                                                              const EvaluatedScene* first, bool frames) const {
  std::vector<std::uint32_t> out;
  if (static_plan.maybe.empty()) return out;
  const std::vector<TimeSpan> own = domain_spans(t0, t1);
  // Steps outside `maybe` hold at all times, so their flags stay clear.
  std::vector<NodeVaries> flags(nodes.size());
  std::vector<char> marks(picture_waits_at.size(), 0);
  for (std::uint32_t s : static_plan.maybe)
    if (varies(*this, s, Span{t0, t1, frames}, own, flags, marks, first)) {
      out.push_back(s);
      if (!marks.empty()) marks[s] = 1;
    }
  return out;
}

bool read_at_opening(std::span<const NodePrep> nodes, const EvalStep& step) {
  using P = S::PropertyId;
  const NodePrep& p = nodes[step.node];
  const bool property = step.kind == Kind::Property;
  if (p.at_hit && step.property == P::ShaderElement) return false;
  // The user's Gradient gathers shader numbers at the user's own time. A material that also needs
  // a map, an implicit inside, a scale or a texture at opening still gathers those there.
  if (step.kind == Kind::Gradient && (p.kind == S::NodeKind::Surface || p.kind == S::NodeKind::Density) &&
      p.maps.empty() && p.inside < 0 && !p.shader_values.empty() &&
      std::ranges::all_of(p.shader_values, [&](std::uint32_t i) { return nodes[i].at_hit; }))
    return false;
  if (p.holds_mark && property && step.property == P::PaintRank) return true;
  if (is_shader(p.kind) || p.kind == S::NodeKind::FrameFinish || p.kind == S::NodeKind::Footage) return property;
  if ((p.kind == S::NodeKind::Surface || p.kind == S::NodeKind::SurfaceMark) &&
      (step.kind == Kind::Paint || step.kind == Kind::Gradient ||
       (property && (step.property == P::BaseColor || step.property == P::Emission || step.property == P::Metalness ||
                     step.property == P::Roughness || step.property == P::ColorByShare || step.property == P::CutColor || step.property == P::RestSize || step.property == P::InsideShare || step.property == P::Coat ||
                     step.property == P::CoatRoughness || step.property == P::ZIndex || step.property == P::Translucency || step.property == P::TranslucentColor || step.property == P::TranslucentStraight || step.property == P::TranslucentRoughness))))
    return true;
  if (p.kind == S::NodeKind::Density && (step.kind == Kind::Paint || step.kind == Kind::Gradient || (property && (step.property == P::LightColor || step.property == P::Strength || step.property == P::Age)) || step.kind == Kind::Geometry)) return true;
  if (p.kind == S::NodeKind::Lines && (step.kind == Kind::Paint || (property && is_line_look(step.property)))) return true;
  if (const auto* rows = p.by_rows(); rows && (rows->looks || (p.copies && p.copies->marks))) return step.kind == Kind::Geometry;  // what its rows make of it, or of the surfaces or marks below it
  if (p.card < 0) return false;
  if (std::uint32_t(p.card) == step.node)  // the card itself: its plane is a value of each step
    return step.kind != Kind::Transform && !(property && kTransformSet.has(step.property));
  // On a card a node lies where its transform properties put it, below the card. Its transform step follows the card's
  // too, and by itself only a layout pose or a travel.
  return step.kind != Kind::Transform || p.layout.size() > 1 || !p.travels.empty();
}

namespace {

/// `scene` at `t`: a copy of `first`'s nodes at `place` (`owned`, in its order), in which `run` runs again.
void run_again(const SceneEvaluator::Impl& e, const EvaluatedScene& first, std::span<const std::uint32_t> run,
               std::span<const std::uint32_t> owned, std::span<const std::int32_t> place, std::int64_t t, EvaluatedScene& scene) {
  // Each step that runs again takes its reads anew, as at the first step.
  e.follow(scene, first, t);
  scene.nodes.clear();
  scene.nodes.reserve(owned.size());
  for (std::uint32_t i : owned) scene.nodes.push_back(first.nodes[i]);
  const StepScene step(scene, first.nodes, place);
  for (std::uint32_t s : run) e.run_step(step, s, t, {});
  e.settle(scene);
}

/// The nodes that the steps `run` write (a step writes its own node alone: run_step), and each node's place there, else -1.
std::vector<std::uint32_t> written_by(const SceneEvaluator::Impl& e, std::span<const std::uint32_t> run, std::vector<std::int32_t>& place) {
  std::vector<std::uint32_t> owned;
  place.assign(e.nodes.size(), -1);
  for (std::uint32_t s : run)
    if (const std::uint32_t i = e.order[s].node; place[i] < 0) {
      place[i] = std::int32_t(owned.size());
      owned.push_back(i);
    }
  return owned;
}

}  // namespace

void SceneEvaluator::Impl::evaluate_opening(std::int64_t t, FrameSteps& steps) const {
  const EvaluatedScene& first = steps.scenes[0];
  steps.opens_apart = false;
  if (t == first.time || !static_plan.opening) return;
  const std::vector<std::uint32_t> run = varying_steps(t, first.time);
  if (std::ranges::none_of(run, [&](std::uint32_t s) { return read_at_opening(nodes, order[s]); })) return;
  steps.opens_apart = true;
  const std::vector<std::uint32_t> owned = written_by(*this, run, steps.opening_place);
  run_again(*this, first, run, owned, steps.opening_place, t, steps.opening);
}

void SceneEvaluator::Impl::evaluate_steps(std::span<const std::int64_t> times, FrameSteps& out) const {
  // `out`'s scenes keep their storage from the frame it held before (FrameSteps::resize): each
  // is overwritten here, so a frame is the same whatever `out` held.
  out.place.clear();
  out.rerun.clear();
  out.opens_apart = false;
  out.resize(1);
  evaluate_into(times[0], out.scenes[0]);
  if (times.size() == 1) return;
  out.rerun = varying_steps(times.front(), times.back(), &out.scenes[0]);
  if (out.rerun.empty()) return;  // held: every step's scene is the first's
  // Every later scene points into the first's nodes (place): sized once, before any takes them.
  out.resize(times.size());
  // R in a frame is the first step's: no later scene inherits it.
  EvaluatedScene& first = out.scenes[0];
  first.in_frame.clear();
  const std::vector<std::uint32_t> owned = written_by(*this, out.rerun, out.place);
  for (std::size_t k = 1; k < times.size(); ++k) run_again(*this, first, out.rerun, owned, out.place, times[k], out.scenes[k]);
}

void SceneEvaluator::Impl::evaluate_stretch(std::span<const std::int64_t> times, std::span<const char> asked, const std::function<void(std::span<const char> written)>& begin,
                                            const std::function<void(std::size_t k, const EvaluatedScene&)>& each) const {
  const EvaluatedScene first = [&] {
    EvaluatedScene out = evaluate(times[0]);
    out.in_frame.clear();
    return out;
  }();
  std::vector<std::uint32_t> run = times.size() > 1 ? varying_steps(times.front(), times.back(), &first, true) : std::vector<std::uint32_t>{};
  std::erase_if(run, [&](std::uint32_t s) { return !asked[order[s].node]; });
  std::vector<std::int32_t> place;
  const std::vector<std::uint32_t> owned = written_by(*this, run, place);
  std::vector<char> written(nodes.size(), 0);
  for (const std::uint32_t i : owned) written[i] = 1;
  begin(written);
  EvaluatedScene now = first, later;
  each(0, now);
  for (std::size_t k = 1; k < times.size(); ++k) {
    run_again(*this, first, run, owned, place, times[k], later);
    for (std::size_t j = 0; j < owned.size(); ++j) now.nodes[owned[j]] = std::move(later.nodes[j]);
    now.time = later.time, now.reads = later.reads, now.has_read = later.has_read, now.in_frame = later.in_frame, now.domain = later.domain, now.domains = later.domains;
    each(k, now);
  }
}

void SceneEvaluator::Impl::evaluate_steps(std::span<const std::int64_t> times, std::vector<EvaluatedScene>& out) const {
  FrameSteps steps;
  evaluate_steps(times, steps);
  out.clear();
  out.push_back(std::move(steps.scenes[0]));
  for (std::size_t k = 1; k < steps.scenes.size(); ++k) {
    EvaluatedScene& later = steps.scenes[k];
    EvaluatedScene whole;
    whole.time = later.time;
    whole.nodes = out[0].nodes;
    for (std::uint32_t i = 0; i < steps.place.size(); ++i)
      if (const std::int32_t at = steps.place[i]; at >= 0) whole.nodes[i] = std::move(later.nodes[std::size_t(at)]);
    whole.reads = std::move(later.reads);
    whole.has_read = std::move(later.has_read);
    whole.in_frame = std::move(later.in_frame);
    whole.domain = later.domain;
    whole.domains = std::move(later.domains);
    out.push_back(std::move(whole));
  }
}

}  // namespace palladion::eval
