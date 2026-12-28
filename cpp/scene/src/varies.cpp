// What varies (the plan's D5): one of N1's three mirrors (D2b). It restates static_path.cpp's
// pass (its `varies`, `own_varies` and `clips_vary`) with five differences, and what a read's
// value is computed from in scene.cpp (take_reads, subtree_box, relative, local_of) beside
// reads.cpp's read_graph:
//
// 1. A read is followed, not flagged. A step varies when its own inputs vary, when a structural
//    input varies exactly as static_path.cpp has it, or when one of its live reads varies; a
//    read varies by its channel (ReadDeps below). Trunk carries a read's time into its reader
//    (facts_through_reads), which makes a reader of anything with a track vary at every
//    instant; here a value's own time is its expression's own Time leaf, a read being a leaf.
// 2. A clip's class is N1's: constant over its run, a ProgressClip for which
//    progress_clip_varies is false on those own-time facts; stepped, a StepClip that copies its
//    samples (D11: of a discrete property, or held: it changes at a frame's start and holds inside
//    a frame); moving, every other clip, known or not (D3). ClipEval::holds is never read. A
//    StepClip's samples are baked, so it changes where they do and is still where they repeat.
// 3. Over all time it gives the resident set.
// 4. Between any two instants, in either order, it gives the steps to run again.
//
// 5. A value that reads the time through tables, clamps, comparisons and choices changes where it moves (time_changes.h,
//    D22); trunk has it change at every instant.
//
// What a source of change is, line by line, is static_path.cpp's; a change there is carried
// here with a fixture (D2), and the tripwire names this file.
#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>

#include "frame_layers.h"
#include "program.h"

namespace palladion::scene::detail {

namespace {

using Kind = EvalStep::Kind;
using P = S::PropertyId;

constexpr P kShows = P(eval::kPropertyCount);  // in Scratch::properties, the bit beyond the last property

constexpr P kFadeProps[] = {P::Visible, P::Opacity, P::Brightness};
constexpr PropertySet kTransformSet = [] {
  PropertySet out(kTransformProps);
  out.add(P::Choice);
  return out;
}();
constexpr PropertySet kPaintSet(kPaintProps), kFadeSet(kFadeProps);
constexpr PropertySet kGeometrySet = [] {
  PropertySet out(kGeometryProps);
  out.add(P::Choice);
  return out;
}();

/// validate's binding times over the graph, a read a leaf: what has a Time leaf of its own.
struct OwnTime {
  const std::vector<eval::NodeFacts>& facts;
  explicit OwnTime(const EvalImpl& e) : facts(e.facts) {}
  bool of(std::span<const std::uint32_t> outputs) const {
    for (std::uint32_t o : outputs)
      if (o >= facts.size() || facts[o].has_time) return true;
    return false;
  }
};

constexpr std::int64_t kBeforeAll = -(std::int64_t(1) << 50);  // some 18 days before a scene begins, in flicks

}  // namespace

Varies::Varies(const EvalImpl& e, bool every_step, const Carry* carry, std::int64_t unknown_read, std::span<const OpenedScene::View> views)
    : e_(e), frame_period_(e.grid.frame_start(1)), every_step_(every_step), ordered_(!e.ordered.empty()), times_(e) {
  if (carry && carry->on() && !every_step) {
    under_ = carry->under;
    read_node_ = carry->read_node;
    group_ = carry->group;
    carried_ = std::any_of(under_.begin(), under_.end(), [](char u) { return u != 0; });
  }
  const std::size_t count = e.nodes.size();
  const S::Composition* comp = e.pkg ? e.pkg->composition() : nullptr;
  const OwnTime own(e);

  // Own time of each base value and each geometry: trunk's flag (time through a read included)
  // is an upper bound; where it is set, the expression's own Time leaf decides. A value that is
  // not one of the package's expressions keeps trunk's flag (it is not a read's time).
  base_time_.assign(count * eval::kPropertyCount, 0);
  geometry_time_.assign(count, 0);
  TimeChanges times(e.graph, e.facts, frame_period_);
  std::unordered_map<std::size_t, std::uint32_t> known;  // per value that its own time leaves still somewhere, its place in own_at_
  own_at_.assign(1, 0);
  const auto keep = [&](std::size_t at, std::span<const TimeChange> changes) {
    known.emplace(at, std::uint32_t(own_at_.size() - 1));
    own_times_.insert(own_times_.end(), changes.begin(), changes.end());
    own_at_.push_back(std::uint32_t(own_times_.size()));
  };
  // Whether `outputs` have a Time leaf; and if they do, when that changes them, kept for the value `at`.
  const auto timed = [&](std::size_t at, std::span<const std::uint32_t> outputs) {
    if (!own.of(outputs)) return false;
    if (std::vector<TimeChange> changes; times.of(outputs, changes)) keep(at, changes);
    return true;
  };
  const auto geometry_at = [&](std::uint32_t node) { return count * eval::kPropertyCount + node; };
  for (std::uint32_t i = 0; i < count; ++i) {
    const eval::NodePrep& p = e.nodes[i];
    const S::Node* node = comp && comp->nodes() && i < comp->nodes()->size() ? comp->nodes()->Get(i) : nullptr;
    for (std::size_t k = 0; k < eval::kPropertyCount; ++k) {
      if (!p.base[k].time) continue;
      bool time = true;
      const bool view = p.footage && p.footage->view && k == std::size_t(P::SampleTime);
      if (view && !p.footage->own_clock) time = false;
      if (node && node->properties())
        for (const S::Property* prop : *node->properties())
          if (std::size_t(prop->id()) == k)
            if (const auto* ref = prop->value_as_ExprRef())
              time = !ref->outputs() || timed(i * eval::kPropertyCount + k, {ref->outputs()->data(), ref->outputs()->size()});
      if (p.footage && p.footage->own_clock && k == std::size_t(P::SampleTime)) {  // its slot's: it moves while that lasts
        std::vector<TimeChange> moves;
        const auto view = std::ranges::find(views, i, &OpenedScene::View::node);
        if (!p.footage->view) moves.push_back({p.footage->from, p.footage->until});
        else if (view != views.end())
          for (const Change& c : view->scene->impl().varies->changes()) moves.push_back({c.first, c.last});
        if (!p.footage->view || view == views.end() || !view->scene->impl().varies->always()) keep(i * eval::kPropertyCount + k, moves);
      }
      // A view's picture is another under another shutter, at whichever instant. What shows one at rest is so given a change
      // that lies before every scene: it stands among what may change, in slots of a worker's own, and no frame waits on it.
      if (view && !std::exchange(time, true)) keep(i * eval::kPropertyCount + k, {});
      if (view && known.contains(i * eval::kPropertyCount + k) && own_at_.back() == *(own_at_.end() - 2)) {
        own_times_.push_back({kBeforeAll, kBeforeAll});
        own_at_.back() = std::uint32_t(own_times_.size());
      }
      base_time_[i * eval::kPropertyCount + k] = time;
    }
    if (p.source_timed() || p.surface_time) {
      bool time = true;
      if (node) {
        if (const auto* sf = node->kind_as_Surface()) {
          std::vector<std::uint32_t> all;
          eval::each_surface_root(*sf, [&](std::uint32_t o) { all.push_back(o); });
          if (!all.empty()) {
            // What a record holds of the formula are the values of what reads a table (KernelInfo::values). Where the time is
            // in it besides, that is for the GPU to work out in binary32, whose clamps and comparisons turn at other
            // instants, and each frame's record is its own.
            const auto& leaves = p.surface ? p.kernel.leaves : p.bend_kernel.leaves;
            // What a shader makes is the frame's own too, whatever the shader is given.
            time = p.kernel.made() || (std::find(leaves.begin(), leaves.end(), eval::kTimeLeaf) != leaves.end() ? own.of(all) : timed(geometry_at(i), all));
          }
        } else if (const auto* form = node->kind_as_Form()) {
          const auto* o = form->values() ? form->values()->outputs() : nullptr;
          time = !o || timed(geometry_at(i), {o->data(), o->size()});
        } else if (const auto* room = node->kind_as_WideLight()) {
          const auto* o = room->values()->outputs();
          time = timed(geometry_at(i), {o->data(), o->size()});
        } else if (node->kind_as_RestMesh()) {
          time = timed(geometry_at(i), p.linear.values);
        } else {
          std::vector<std::uint32_t> roots;
          eval::each_point_root(*node, [&](std::uint32_t o) {
            if (o != eval::kNone) roots.push_back(o);
          });
          time = timed(geometry_at(i), roots);
        }
      }
      geometry_time_[i] = time;
    }
    if (const eval::NodePrep::RowsUse* rows = p.uses_rows(); rows && rows->time) {  // the time in what works its rows out
      geometry_time_[i] = 1;
      std::vector<TimeChange> changes;
      // Where the time itself is in a formula, the GPU works it out, and what it is given is each instant's own (as of a
      // surface's formula, above), even where a clamp holds the value. Of 2D nodes the values themselves are written.
      const auto by_time = [](const std::shared_ptr<const eval::RowAsk>& ask) {
        return ask && std::ranges::any_of(ask->plan.values, [](const eval::RowPlan::Value& v) { return std::ranges::count(v.leaves, eval::kNone) > 0; });
      };
      const eval::NodePrep::RowsPrep* made = p.by_rows();
      if (made && ((made->places && made->places->plan.made) || (made->looks && made->looks->plan.made))) continue;
      if (!own.of(rows->outputs) || (!(made && (by_time(made->places) || by_time(made->looks) || (p.copies && p.copies->forms && by_time(p.copies->forms->values)))) && times.of(rows->outputs, changes)))
        keep(geometry_at(i), changes);
    }
  }

  if (!known.empty()) {
    own_of_.assign(e.order.size(), -1);
    for (std::size_t s = 0; s < e.order.size(); ++s) {
      const EvalStep& step = e.order[s];
      const bool property = step.kind == Kind::Property && step.property != P::Geometry;
      if (!property && step.kind != Kind::Geometry) continue;
      const auto it = known.find(property ? step.node * eval::kPropertyCount + std::size_t(step.property) : geometry_at(step.node));
      if (it != known.end()) own_of_[s] = std::int32_t(it->second);
    }
  }

  // Each track's clip starts and ends, and the spans in which a moving clip runs, merged
  // (static_path.cpp plan_static_path), by N1's classes.
  const auto* ptracks = comp ? comp->tracks() : nullptr;
  tracks_.assign(e.tracks.size(), {});
  // A StepTrail's track (C3 V7): every clip moving, whatever its property, since the trail's range
  // grows each frame a clip runs (own_varies).
  std::vector<char> trail_track(e.tracks.size(), 0);
  for (const eval::NodePrep& p : e.nodes)
    if (p.trail && p.trail->track < trail_track.size()) trail_track[p.trail->track] = 1;
  for (std::size_t t = 0; t < e.tracks.size(); ++t) {
    const eval::TrackEval& tr = e.tracks[t];
    const S::Track* pt = ptracks && t < ptracks->size() ? ptracks->Get(std::uint32_t(t)) : nullptr;
    const bool parallel = pt && pt->clips() && pt->clips()->size() == tr.clips.size();
    Track& out = tracks_[t];
    out.constant.assign(tr.clips.size(), 0);
    out.copied.assign(tr.clips.size(), 0);
    for (std::size_t c = 0; c < tr.clips.size(); ++c) {
      const eval::ClipEval& ce = tr.clips[c];
      out.bounds.push_back(ce.start);
      out.bounds.push_back(ce.end);
      bool constant = false;
      if (ce.kind == S::ClipContent::ProgressClip && parallel) {
        const S::Clip& clip = *pt->clips()->Get(std::uint32_t(c));
        const auto* pc = clip.content_as_ProgressClip();
        const auto* o = pc && pc->value() ? pc->value()->outputs() : nullptr;
        if (o) {
          const std::vector<std::uint32_t> outputs(o->begin(), o->end());
          constant = !eval::progress_clip_varies(*e.pkg, e.graph, own.facts, outputs, tr.components);
        }
      }
      out.constant[c] = constant;
      if (constant || ce.start >= ce.end) continue;
      if (ce.kind == S::ClipContent::StepClip && !trail_track[t] && step_runs(ce, tr, out)) {
        out.copied[c] = ce.copies;
        continue;
      }
      out.moving.emplace_back(ce.start, ce.end);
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
    std::sort(out.stepped.begin(), out.stepped.end(),
              [](const Track::Stepped& a, const Track::Stepped& b) { return a.first < b.first; });
    std::int64_t reach = std::numeric_limits<std::int64_t>::min();
    for (Track::Stepped& c : out.stepped) c.reach = reach = std::max(reach, c.last);
  }

  // What each live read's value is computed from (D5.1), for the reads some step takes.
  const std::size_t read_count = e.read_entries.size();
  reads_.assign(read_count, {});
  std::vector<char> live(read_count, 0);
  for (const EvalStep& step : e.order)
    for (std::uint32_t r : step.reads)
      if (r < read_count) live[r] = 1;
  // A number of a rig goes by what the rig's inputs read, which may be numbers of others: `told[r]`, of the reads that are none.
  std::map<std::uint32_t, std::vector<std::uint32_t>> told;
  for (std::uint32_t r = 0; r < e.rig_reads.size() && r < read_count; ++r) {
    if (!live[r] || e.read_entries[r].channel != S::ReadChannel::RigNumber) continue;
    std::vector<std::uint32_t> all = e.rig_reads[r];
    std::set<std::uint32_t> seen(all.begin(), all.end());
    for (std::size_t k = 0; k < all.size(); ++k)
      for (std::uint32_t q : e.rig_reads[all[k]])
        if (seen.insert(q).second) all.push_back(q);
    std::erase_if(all, [&](std::uint32_t q) { return e.read_entries[q].channel == S::ReadChannel::RigNumber; });
    told.emplace(r, std::move(all));
  }
  for (const auto& [r, of] : told)
    for (std::uint32_t q : of) live[q] = 1;
  std::vector<std::int32_t> transform_at(count, -1);
  for (std::uint32_t s = 0; s < e.order.size(); ++s)
    if (e.order[s].kind == Kind::Transform) transform_at[e.order[s].node] = std::int32_t(s);
  const eval::ReadGraph* graph = e.clip_graph ? &e.clip_graph->steps() : nullptr;
  auto subtree = [&](std::uint32_t root) {
    std::vector<std::uint32_t> out{root};
    for (std::size_t k = 0; k < out.size(); ++k)
      for (std::uint32_t c : e.content[out[k]]) out.push_back(c);
    return out;
  };
  // From `m` up to just below `frame` (kWorldFrame: to the root).
  auto chain = [&](std::int32_t m, std::uint32_t frame, std::vector<std::uint32_t>& into) {
    for (; m >= 0 && std::uint32_t(m) != frame; m = e.nodes[std::size_t(m)].parent) into.push_back(std::uint32_t(m));
  };
  for (std::uint32_t r = 0; r < read_count; ++r) {
    if (!live[r]) continue;
    ReadDeps& d = reads_[r];
    const EvalImpl::ReadEntry& entry = e.read_entries[r];
    if (!graph || r >= graph->read_steps.size() || entry.node >= count ||
        (unknown_read >= 0 && std::uint32_t(unknown_read) == r)) {  // OpenOptions::unknown_read: D3
      d.always = true;
      continue;
    }
    // The steps the read graph orders it after, as trunk states them (reads.cpp read_graph).
    for (std::uint32_t q : graph->read_steps[r]) {
      if (q >= e.order_of.size()) {
        d.always = true;
        break;
      }
      if (const std::int32_t s = e.order_of[q]; s >= 0) d.steps.push_back(std::uint32_t(s));
    }
    switch (entry.channel) {
      case S::ReadChannel::Property:  // that property's step
        break;
      case S::ReadChannel::Seen:  // the steps of the eye and of the node's place; a layout is a constant
        break;
      case S::ReadChannel::PlaceIn:  // as World in a frame, of both nodes
        for (const std::uint32_t n : {entry.node, entry.frame}) chain(std::int32_t(n), eval::layout_space(*e.pkg->composition(), n), d.placed);
        break;
      case S::ReadChannel::World:
        // In the world frame, the node's transform step. In a frame, the locals of the node and
        // its ancestors below the frame (their transform properties' steps, in read_steps), and
        // the layout origin local_of folds in, which no step holds.
        if (entry.frame != eval::kWorldFrame) chain(std::int32_t(entry.node), entry.frame, d.placed);
        break;
      case S::ReadChannel::AnchorBox:
      case S::ReadChannel::PointsBox: {
        const bool one = entry.drawing != eval::kAnyDrawing;
        const std::vector<std::uint32_t> sub = one ? std::vector<std::uint32_t>{entry.node} : subtree(entry.node);
        if (one) {  // one drawing's points are made for the read, by no step: its expressions' own time, its warps
          const eval::NodePrep& p = e.nodes[entry.node];
          const std::int32_t k = eval::drawing_of(*comp->nodes()->Get(entry.node), entry.drawing);
          const std::size_t own_items = p.glyph_choices();
          const bool timed = k >= 0 && std::size_t(k) >= own_items && std::size_t(k) - own_items < p.alternates.size() &&
                             p.alternates[std::size_t(k) - own_items].timed();
          if (timed || p.track[std::size_t(P::Geometry)] >= 0) {
            d.always = true;
            break;
          }
        }
        if (entry.frame == eval::kWorldFrame) {
          // Every point through its node's world transform: the subtree's transform steps too (a
          // geometry step does not vary when only its transform moves).
          for (std::uint32_t m : sub) {
            if (transform_at[m] < 0) {
              d.always = true;
              break;
            }
            d.steps.push_back(std::uint32_t(transform_at[m]));
          }
        } else {
          // R(m) of every node of the subtree but the frame, and of the read's node's ancestors
          // below the frame: their placements (their transform properties are in read_steps).
          // A curve's or a warped node's points follow placement further (point_frames): a
          // curve's through its geometry step, which varies with its transform; a warp's through
          // the placement its clip captured, fixed over the clip, its geometry step's.
          for (std::uint32_t m : sub)
            if (m != entry.frame) d.placed.push_back(m);
          if (entry.node != entry.frame) chain(e.nodes[entry.node].parent, entry.frame, d.placed);
        }
        break;
      }
      case S::ReadChannel::RigNumber: {
        // A figure's rig works it out of what it is told: values that go by what they read (`told`, below) and, of one that
        // acts, by the time.
        const auto& rig = e.nodes[entry.node].rig;
        d.always = !rig || rig->timed, d.followed = rig && e.domains.empty();
        break;
      }
      default:
        d.always = true;  // a channel N1 has no rule for: its reader varies at every instant (D3)
    }
    std::sort(d.steps.begin(), d.steps.end());
    d.steps.erase(std::unique(d.steps.begin(), d.steps.end()), d.steps.end());
    std::sort(d.placed.begin(), d.placed.end());
    d.placed.erase(std::unique(d.placed.begin(), d.placed.end()), d.placed.end());
  }

  for (const auto& [r, of] : told) {
    ReadDeps& d = reads_[r];
    for (std::uint32_t q : of) {
      const ReadDeps& from = reads_[q];
      if (from.always) d.always = true, d.followed = false;
      d.steps.insert(d.steps.end(), from.steps.begin(), from.steps.end());
      d.placed.insert(d.placed.end(), from.placed.begin(), from.placed.end());
    }
    for (auto* x : {&d.steps, &d.placed}) {
      std::sort(x->begin(), x->end());
      x->erase(std::unique(x->begin(), x->end()), x->end());
    }
  }

  // Over all time: the steps that can vary at some instant, and the nodes that hold one.
  ever_flag_.assign(e.order.size(), 0);
  node_varies_.assign(count, 0);
  for (std::uint32_t s = 0; s < e.order.size(); ++s) ever_.push_back(s);
  index_nodes();
  if (!every_step_) {  // one pass over every step, over all time; then only those that varied
    Scratch sc = scratch();
    enter(Span{}, false, sc);
    std::vector<std::uint32_t> out;
    for (std::uint32_t j = 0; j < ever_.size(); ++j)
      if (carried_ ? step_varies<true>(j, Span{}, sc) : step_varies<false>(j, Span{}, sc)) out.push_back(ever_[j]);
    ever_ = std::move(out);
    index_nodes();
  }
  for (std::uint32_t s : ever_) {
    ever_flag_[s] = 1;
    node_varies_[e.order[s].node] = 1;
  }
  join_changes();
  layers_ = part_of(e_.layer_run);
  one_epoch();
}

std::vector<Varies::Range> Varies::part_of(std::vector<std::uint32_t> stack) const {
  std::vector<Range> out;
  if (stack.empty() || ever_.empty()) return out;
  // Those steps and whatever is asked to tell whether one of them varies (step_varies), which may be more than it waits for:
  // of a box that is read, the node's own transform, where only what makes that is taken.
  const auto after = waits();
  std::vector<std::int32_t> slot_of(e_.order.size(), -1);
  for (std::uint32_t slot = 0; slot < ever_.size(); ++slot) slot_of[ever_[slot]] = std::int32_t(slot);
  std::vector<char> in(e_.order.size(), 0);
  while (!stack.empty()) {
    const std::uint32_t s = stack.back();
    stack.pop_back();
    if (std::exchange(in[s], 1)) continue;
    stack.insert(stack.end(), after[s].begin(), after[s].end());
    if (const Follows* f = slot_of[s] < 0 ? nullptr : follows(std::uint32_t(slot_of[s])))
      for (const std::uint32_t x : f->slots) stack.push_back(ever_[x]);
  }
  for (std::uint32_t slot = 0; slot < ever_.size(); ++slot) {
    if (!in[ever_[slot]]) continue;
    if (out.empty() || out.back().end != slot) out.push_back({slot, slot});
    ++out.back().end;
  }
  return out;
}

// What own_varies and read_varies ask of a span, as intervals of time. A step varies by itself or because one before it
// does, so a span over which nothing here changes is one over which no step varies, and the reverse.
void Varies::join_changes() {
  always_ = every_step_ && !ever_.empty();
  std::vector<std::uint32_t> seen;
  ChangesByTime found = times_.found();
  for (std::uint32_t slot = 0; slot < ever_.size() && !always_; ++slot) always_ = own_changes(slot, found, seen);
  if (!always_) {
    times_.into_scene(found);
    join(found.scene);
    changes_ = std::move(found.scene);
  }
  changes_.shrink_to_fit();
}

bool Varies::own_changes(std::uint32_t slot, ChangesByTime& found, std::vector<std::uint32_t>& seen, bool within) const {
  const std::uint32_t s = ever_[slot];
  const EvalStep& step = e_.order[s];
  const eval::NodePrep& p = e_.nodes[step.node];
  const std::uint32_t domain = times_.none() ? 0 : e_.domain_of[step.node];
  const auto of = [&](std::uint32_t node) -> std::vector<Change>& {
    return times_.none() || e_.domain_of[node] == 0 ? found.scene : found.own[e_.domain_of[node]];
  };
  // At every instant of its node's time: in the scene's own, always.
  const auto whenever = [&] {
    if (domain != 0) found.whenever[domain] = 1;
    return domain == 0;
  };
  if (domain != 0 && (found.whenever[domain] || e_.sees_outside(step))) return whenever();
  std::vector<Change>& out = of(step.node);
  auto take_track = [&](std::int32_t t) {
    if (t < 0) return;
    const auto& [ends, moving, stepped, constant, copied] = tracks_[std::size_t(t)];
    std::vector<Change>& to = of(e_.tracks[std::size_t(t)].node);  // a trail's can be another's
    for (std::int64_t b : ends) to.push_back({b, b});
    for (const auto& [start, end] : moving) to.push_back({start, end});
    // In the scene's time a span asked about is a frame long or longer, or lies in one, over which a sample holds; in
    // another it may be shorter than a sample, and pass from one into the next within a frame of the scene.
    for (const Track::Stepped& c : stepped)
      if (&to != &found.scene)
        for (std::int64_t t = c.first; t <= c.last; t += frame_period_) to.push_back({t, t});
      else if (!within) to.push_back({c.first, c.last});
  };
  auto take_own = [&] {
    const auto own = own_times(s);
    if (own) out.insert(out.end(), own->begin(), own->end());
    return own.has_value();
  };
  auto at_frame = [&](std::int64_t f) {
    if (e_.grid.frame_in_range(f)) return e_.grid.frame_start(f);
    return f < 0 ? std::numeric_limits<std::int64_t>::min() : std::numeric_limits<std::int64_t>::max();
  };
  seen.clear();
  auto take_placement = [&](std::uint32_t node) {
    if (std::find(seen.begin(), seen.end(), node) != seen.end()) return;
    seen.push_back(node);
    const eval::NodePrep& q = e_.nodes[node];
    if (q.layout.size() > 1)
      for (const auto& [frame, box] : q.layout) of(node).push_back({at_frame(frame), at_frame(frame)});
    for (const eval::NodePrep::Travel& x : q.travels) of(node).push_back({at_frame(x.start), at_frame(x.until)});
  };
  switch (step.kind) {
    case Kind::Property:
      if (step.property == P::Geometry) break;
      if (base_time_[std::size_t(step.node) * eval::kPropertyCount + std::size_t(step.property)] && !take_own()) return whenever();
      take_track(p.track[std::size_t(step.property)]);
      break;
    case Kind::Transform: take_placement(step.node); break;
    case Kind::Paint: break;
    case Kind::Gradient:
    case Kind::Content:
      if (const Follows* f = follows(slot))
        for (std::uint32_t m : f->placed) take_placement(m);
      break;
    case Kind::Geometry:
      if (geometry_time_[step.node] && !take_own()) return whenever();
      take_track(p.trail ? std::int32_t(p.trail->track) : p.track[std::size_t(P::Geometry)]);
      break;
    default: return whenever();
  }
  for (std::uint32_t r : step.reads) {
    if (r >= reads_.size() || reads_[r].always) return whenever();
    for (std::uint32_t d : reads_[r].steps)
      if (d >= s) return whenever();  // not yet reached there: taken as varying
    for (std::uint32_t n : reads_[r].placed) take_placement(n);
  }
  return false;
}

// Whether light goes through a surface by what this image says, so that another place of it is as good as another shape.
static bool thins(const eval::NodePrep::MapPrep& m) {
  return m.kind == schema::SurfaceMapKind::Cut || (m.kind == schema::SurfaceMapKind::Color && m.alpha);
}

std::vector<std::vector<std::uint32_t>> Varies::waits() const {
  // As step_varies has it, a step at a time.
  std::vector<std::vector<std::uint32_t>> own(e_.nodes.size()), out(e_.order.size());
  for (std::uint32_t s : ever_) own[e_.order[s].node].push_back(s);
  for (std::uint32_t s : ever_) {
    const EvalStep& step = e_.order[s];
    const eval::NodePrep& p = e_.nodes[step.node];
    std::vector<std::uint32_t>& to = out[s];
    for (std::uint32_t r : step.reads)
      if (r < reads_.size() && !e_.seen_outside(times_.none() ? 0 : e_.domain_of[step.node], r))
        for (std::uint32_t d : reads_[r].steps)
          if (ever_flag_[d]) to.push_back(d);
    const auto properties = [&](std::span<const P> ids) {
      for (std::uint32_t d : own[step.node])
        if (e_.order[d].kind == Kind::Property && std::find(ids.begin(), ids.end(), e_.order[d].property) != ids.end()) to.push_back(d);
    };
    const auto step_of = [&](std::uint32_t node, Kind kind) {
      for (std::uint32_t d : own[node])
        if (e_.order[d].kind == kind) to.push_back(d);
    };
    const auto order_of = [&](std::uint32_t node) {
      for (const std::uint32_t d : own[node])
        if (e_.order[d].kind == Kind::Property && e_.order[d].property == P::Order) to.push_back(d);
    };
    switch (step.kind) {
      case Kind::Property: break;
      case Kind::Transform:
        properties(kTransformProps);
        properties(std::span<const P>({P::Choice}));  // where a glyph's chosen item is placed
        if (p.parent >= 0) step_of(std::uint32_t(p.parent), Kind::Transform);
        break;
      case Kind::Paint:
        properties(kPaintProps);
        if (p.parent >= 0) step_of(std::uint32_t(p.parent), Kind::Paint);
        // Beside whom it stands, and whether that one shows, which its parent's paint step says (eval's place_follows).
        if (p.ordered) {
          order_of(step.node);
          for (const std::uint32_t by : p.ordered->reach) {
            order_of(by);
            if (e_.nodes[by].parent >= 0) step_of(std::uint32_t(e_.nodes[by].parent), Kind::Paint);
          }
        }
        break;
      case Kind::Geometry:
        properties(kGeometryProps);
        properties(std::span<const P>({P::Choice}));
        if (p.samples_curve()) step_of(step.node, Kind::Transform);
        if (const eval::NodePrep::RowsUse* rows = p.uses_rows())  // and where its tables stand
          for (const std::uint32_t t : rows->tables)
            for (const std::uint32_t d : own[t])
              if (e_.order[d].kind == Kind::Property && e_.order[d].property == P::SampleTime) to.push_back(d);
        break;
      case Kind::Gradient:
        for (const auto& m : p.maps)
          if (thins(m) && m.paint->seen_from == eval::kHere)
            for (std::uint32_t d : own[m.paint->node])
              if (e_.order[d].kind == Kind::Property && std::ranges::find(eval::kImageProps, e_.order[d].property) != std::end(eval::kImageProps)) to.push_back(d);
        break;
      default: break;
    }
  }
  return out;
}

std::vector<Varies::Changes> Varies::changes_of(std::span<const std::uint32_t> nodes) const {
  std::vector<Changes> out(nodes.size());
  const auto after = waits();
  std::vector<std::int32_t> slot_of(e_.order.size(), -1);
  for (std::uint32_t slot = 0; slot < ever_.size(); ++slot) slot_of[ever_[slot]] = std::int32_t(slot);
  std::vector<std::vector<std::uint32_t>> own(e_.nodes.size());
  for (std::uint32_t s : ever_)
    if (const Kind k = e_.order[s].kind; k == Kind::Transform || k == Kind::Paint || k == Kind::Geometry ||
        (k == Kind::Gradient && std::ranges::any_of(e_.nodes[e_.order[s].node].maps, thins)))
      own[e_.order[s].node].push_back(s);
  // What is painted onto a surface that may let light through stops some of it.
  const auto lets_by = [&](std::uint32_t i) {
    if (e_.nodes[i].lets_through || std::ranges::any_of(e_.nodes[i].maps, thins)) return true;
    for (std::int32_t m = std::int32_t(i); m >= 0; m = e_.nodes[std::size_t(m)].parent) {
      const eval::NodePrep& p = e_.nodes[std::size_t(m)];
      if (const std::size_t k = std::size_t(P::Opacity); p.track[k] >= 0 || p.base[k].program || (p.base.states(k) && p.base[k].values[0] < 1)) return true;
    }
    return false;
  };
  std::map<std::uint32_t, std::vector<std::uint32_t>> looks;
  for (const auto& mark : e_.marks) looks[mark.node];
  if (!looks.empty())
    for (std::uint32_t s : ever_)
      if (const auto at = looks.find(e_.order[s].node); at != looks.end()) at->second.push_back(s);
      else if (const eval::EvalStep& step = e_.order[s]; e_.nodes[step.node].holds_mark && step.kind == Kind::Property && step.property == P::PaintRank)
        for (auto& [node, own_steps] : looks)  // which lies over which, by what holds them
          for (std::int32_t up = e_.nodes[node].parent; up >= 0; up = e_.nodes[std::size_t(up)].parent)
            if (std::uint32_t(up) == step.node) own_steps.push_back(s);
  // Surfaces that bound one body together have its cut faces from all of them, by the first.
  std::map<std::uint32_t, std::vector<std::uint32_t>> bodies;
  for (std::uint32_t i = 0; i < e_.nodes.size(); ++i)
    if (const std::uint32_t first = e_.nodes[i].body_with; first != eval::kNone) {
      auto& all = bodies[first];
      if (all.empty()) all.push_back(first);
      all.push_back(i);
    }
  std::vector<std::uint32_t> seen(e_.order.size(), 0), stack, placed;
  ChangesByTime found = times_.found();
  for (std::uint32_t n = 0; n < nodes.size(); ++n) {
    stack = own[nodes[n]];
    const auto& own_cuts = e_.nodes[nodes[n]].cut_by;
    for (const std::uint32_t c : own_cuts) stack.insert(stack.end(), own[c].begin(), own[c].end());
    for (const std::uint32_t m : lets_by(nodes[n]) ? std::span<const std::uint32_t>(e_.nodes[nodes[n]].marks) : std::span<const std::uint32_t>()) {
      const auto& of = looks[e_.marks[m].node];
      stack.insert(stack.end(), of.begin(), of.end());
      if (const std::uint32_t over = e_.marks[m].copies; over != eval::kNone) stack.insert(stack.end(), own[over].begin(), own[over].end());
    }
    if (!own_cuts.empty() && !bodies.empty()) {
      const std::uint32_t with = e_.nodes[nodes[n]].body_with;
      if (const auto body = bodies.find(with != eval::kNone ? with : nodes[n]); body != bodies.end())
        for (const std::uint32_t other : body->second) stack.insert(stack.end(), own[other].begin(), own[other].end());
    }
    for (const auto& m : e_.nodes[nodes[n]].maps)  // a video that says where it has holes: whenever another frame of it shows
      if (thins(m) && m.paint->footage != eval::kNone) {
        if (e_.nodes[m.paint->footage].footage->view) out[n].always = true;
        for (const std::uint32_t s : ever_)
          if (e_.order[s].node == m.paint->footage && e_.order[s].kind == Kind::Property && e_.order[s].property == P::SampleTime) stack.push_back(s);
      }
    if (const std::int32_t over = e_.nodes[nodes[n]].copied; over >= 0)  // the rows that it is copied for
      stack.insert(stack.end(), own[std::size_t(over)].begin(), own[std::size_t(over)].end());
    found.clear();
    while (!stack.empty() && !out[n].always) {
      const std::uint32_t s = stack.back();
      stack.pop_back();
      if (std::exchange(seen[s], n + 1) == n + 1) continue;
      out[n].always = own_changes(std::uint32_t(slot_of[s]), found, placed);
      stack.insert(stack.end(), after[s].begin(), after[s].end());
    }
    out[n].at = std::exchange(found.scene, {});
    if (times_.none()) continue;
    times_.into_scene(found);  // of the nodes with time of their own, as the scene shows it
    out[n].at.insert(out[n].at.end(), found.scene.begin(), found.scene.end());
  }
  return out;
}

std::vector<std::uint32_t> Varies::led_by(std::uint32_t node) const {
  const auto after = waits();
  std::vector<char> led(e_.order.size(), 0), geometry(e_.nodes.size(), 0);
  std::vector<PropertySet> properties(e_.nodes.size());
  std::vector<std::uint32_t> out;
  for (std::uint32_t slot = 0; slot < ever_.size(); ++slot) {  // in their order, in which a step stands after those that it waits for
    const std::uint32_t s = ever_[slot];
    const EvalStep& step = e_.order[s];
    bool is = step.node == node || std::any_of(after[s].begin(), after[s].end(), [&](std::uint32_t d) { return led[d] != 0; });
    if (const Follows* f = follows(slot)) is = is || std::any_of(f->slots.begin(), f->slots.end(), [&](std::uint32_t x) { return led[ever_[x]] != 0; });
    if (step.kind == Kind::Gradient)
      is = is || eval::gradient_follows(e_.nodes[step.node], geometry[step.node] != 0, [&](std::uint32_t n, std::span<const P> ids) { return properties[n].any(ids); });
    if (!is) continue;
    led[s] = 1;
    if (step.kind == Kind::Property) properties[step.node].add(step.property);
    if (step.kind == Kind::Geometry) geometry[step.node] = 1;
    out.push_back(s);
  }
  return out;
}

std::vector<std::uint32_t> Varies::placing(std::uint32_t node) const {
  const auto after = waits();
  std::vector<char> seen(e_.order.size(), 0);
  std::vector<std::uint32_t> stack, out;
  for (std::uint32_t s : ever_)
    if (e_.order[s].node == node && (e_.order[s].kind == Kind::Transform || e_.order[s].kind == Kind::Property)) stack.push_back(s);
  while (!stack.empty()) {
    const std::uint32_t s = stack.back();
    stack.pop_back();
    if (std::exchange(seen[s], 1)) continue;
    out.push_back(s);
    stack.insert(stack.end(), after[s].begin(), after[s].end());
  }
  std::sort(out.begin(), out.end());
  return out;
}

void Varies::index_nodes() {
  node_slot_.assign(e_.nodes.size(), -1);
  node_slots_ = 0;
  for (std::uint32_t s : ever_)
    if (std::int32_t& k = node_slot_[e_.order[s].node]; k < 0) k = std::int32_t(node_slots_++);
  follows_.clear();
  follows_at_.clear();
  if (e_.picture_waits.empty()) return;
  std::vector<std::int32_t> slot_of(e_.order.size(), -1);
  for (std::uint32_t slot = 0; slot < ever_.size(); ++slot) slot_of[ever_[slot]] = std::int32_t(slot);
  follows_at_.assign(ever_.size(), -1);
  for (std::uint32_t slot = 0; slot < ever_.size(); ++slot) {
    const eval::PictureWaits* w = e_.waits_for_picture(ever_[slot]);
    if (!w) continue;
    follows_at_[slot] = std::int32_t(follows_.size());
    Follows& f = follows_.emplace_back();
    for (std::uint32_t s : w->steps)
      if (slot_of[s] >= 0) f.slots.push_back(std::uint32_t(slot_of[s]));
    for (std::uint32_t m : w->placed)
      if (e_.nodes[m].layout.size() > 1 || !e_.nodes[m].travels.empty()) f.placed.push_back(m);
  }
}

Varies::Scratch Varies::scratch() const {
  Scratch s;
  if (ever_.empty()) return s;  // nothing can vary: no query has a step to visit
  s.properties.assign(node_slots_, {});
  s.transform.assign(node_slots_, 0);
  s.paint.assign(node_slots_, 0);
  s.geometry.assign(node_slots_, 0);
  if (!under_.empty()) {
    s.transform_carried.assign(node_slots_, 0);
    s.paint_carried.assign(node_slots_, 0);
    s.paint_vo.assign(node_slots_, 0);
  }
  s.step.assign(ever_.size(), 0);
  s.read.assign(reads_.size(), -1);
  return s;
}

bool Varies::step_runs(const eval::ClipEval& ce, const eval::TrackEval& tr, Track& out) const {
  auto& [bounds, moving, stepped, constant, copied] = out;
  const std::int64_t F = frame_period_, n = (ce.end - ce.start) / F;
  const auto* v = ce.baked ? ce.baked->values() : nullptr;
  const std::size_t dims = tr.components;
  // A plan's samples may be of a part of its clip (resources.fbs BakedTrackData.first), outside of which it holds. That
  // some of them hold until the next (jumps) is left out: such a frame counts as one that moves.
  if (!v || ce.baked->step() != F || dims == 0 || v->size() == 0 || v->size() % dims != 0) return false;
  const std::int64_t first = ce.baked->first(), last = first + std::int64_t(v->size() / dims) - 1;
  if (first < 0 || last > n) return false;
  if (!ce.copies && eval::is_turn(tr.property)) return false;  // normalized between samples, copied at them
  const double* x = v->data() - first * std::int64_t(dims);
  // Whether sample i's value and the next one's differ, or, where they are mixed, the frame between them is not one
  // value to the bit: from + (to - from) u is `from` for two equal samples unless that is -0.0.
  auto differs = [&](std::int64_t i) {
    for (std::size_t j = std::size_t(i) * dims, end = j + dims; j < end; ++j)
      if (std::bit_cast<std::uint64_t>(x[j]) != std::bit_cast<std::uint64_t>(x[j + dims]) ||
          (!ce.copies && x[j] == 0 && std::signbit(x[j])))
        return true;
    return false;
  };
  for (std::int64_t i = first; i < last;) {
    if (!differs(i)) {
      ++i;
      continue;
    }
    std::int64_t j = i + 1;
    while (j < last && differs(j)) ++j;
    if (ce.copies) {
      stepped.push_back({ce.start, ce.start + (i + 1) * F, ce.start + j * F, 0});
    } else {
      moving.emplace_back(ce.start + i * F, ce.start + j * F);
      bounds.insert(bounds.end(), {ce.start + i * F, ce.start + j * F});
    }
    i = j;
  }
  return true;
}

std::vector<std::int64_t> Varies::cuts_of(const Track& tr) const {
  const auto& [bounds, moving, stepped, constant, copied] = tr;
  std::vector<std::int64_t> out = bounds;
  for (const Track::Stepped& c : stepped)
    for (std::int64_t t = c.first; t <= c.last; t += frame_period_) out.push_back(t);
  if (!stepped.empty()) {
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
  }
  return out;
}

bool Varies::reached(std::uint32_t s, const Scratch& sc) const {
  const auto it = std::lower_bound(ever_.begin(), ever_.end(), s);
  return it != ever_.end() && *it == s && sc.step[std::size_t(it - ever_.begin())];
}

bool Varies::clips_vary(const Track& tr, Span span) const {
  const auto bound = std::upper_bound(tr.bounds.begin(), tr.bounds.end(), span.t0);
  if (bound != tr.bounds.end() && *bound <= span.t1) return true;
  auto moving = std::upper_bound(tr.moving.begin(), tr.moving.end(), span.t0,
                                 [](std::int64_t t, const auto& run) { return t < run.first; });
  if (moving != tr.moving.begin() && span.t0 < std::prev(moving)->second) return true;
  // A stepped clip: its sample index (scene.cpp step_value's, clamped to its run) differs at the
  // span's ends exactly when one of its changes, start + kF, lies in (t0, t1]. The clips that
  // can hold one start changing by t1 and stop after t0.
  const std::int64_t F = frame_period_;
  const auto& st = tr.stepped;
  auto i = std::upper_bound(st.begin(), st.end(), span.t1,
                            [](std::int64_t t, const Track::Stepped& c) { return t < c.first; });
  while (i != st.begin()) {
    const Track::Stepped& c = *--i;
    if (c.reach <= span.t0) break;  // neither it nor any clip before it changes after t0
    if (c.last <= span.t0) continue;
    const std::int64_t next = span.t0 < c.first ? c.first : c.start + ((span.t0 - c.start) / F + 1) * F;
    if (next <= span.t1) return true;  // next <= last, as t0 < last
  }
  return false;
}

bool Varies::placement_varies(std::uint32_t node, Span span) const {
  const eval::NodePrep& p = e_.nodes[node];
  if (p.layout.size() > 1) {  // the key pose in force, by frame
    if (span.all()) return true;
    auto pose = [&](std::int64_t t) {
      return std::upper_bound(p.layout.begin(), p.layout.end(), e_.grid.frame_at(t),
                              [](std::int64_t f, const auto& box) { return f < box.first; });
    };
    if (pose(span.t0) != pose(span.t1)) return true;
  }
  if (!p.travels.empty()) {  // a travel moves the node over every frame of its [start, until)
    if (span.all()) return true;
    const std::int64_t f0 = e_.grid.frame_at(span.t0), f1 = e_.grid.frame_at(span.t1);
    auto tr = std::upper_bound(p.travels.begin(), p.travels.end(), f0,
                               [](std::int64_t f, const eval::NodePrep::Travel& x) { return f < x.until; });
    if (tr != p.travels.end() && tr->start <= f1) return true;
  }
  return false;
}

std::optional<std::span<const TimeChange>> Varies::own_times(std::uint32_t s) const {
  if (own_of_.empty() || own_of_[s] < 0) return {};
  const std::size_t k = std::size_t(own_of_[s]);
  return std::span(own_times_).subspan(own_at_[k], own_at_[k + 1] - own_at_[k]);
}

bool Varies::time_varies(std::uint32_t s, Span span) const {
  const auto own = own_times(s);
  if (!own) return true;
  const auto next = std::partition_point(own->begin(), own->end(), [&](const TimeChange& c) { return c.last <= span.t0; });
  return next != own->end() && next->first <= span.t1;
}

void Varies::enter(Span span, bool ends, Scratch& sc) const {
  if (times_.none()) return;
  sc.own.resize(times_.domains());
  sc.own[0] = span;
  if (ends) {  // the first may be worked out again for the second: a copy
    const std::vector<Span> from = standing(span.t0, sc);
    const std::vector<Span>& to = standing(span.t1, sc);
    for (std::size_t d = 1; d < sc.own.size(); ++d)
      sc.own[d] = from[d].all() || to[d].all() ? Span{} : Span::between(from[d].t0, to[d].t0);
    return;
  }
  const auto spans = span.all() ? std::vector<eval::TimeSpan>{} : e_.domain_spans(span.t0, span.t1);
  for (std::uint32_t d = 1; d < sc.own.size(); ++d) {
    const eval::TimeSpan& x = spans.empty() ? times_.ever(d) : spans[d];
    sc.own[d] = {x.first, x.last};
  }
}

const std::vector<Span>& Varies::standing(std::int64_t t, Scratch& sc) const {
  if (sc.standing[1].t == t && !sc.standing[1].own.empty()) std::swap(sc.standing[0], sc.standing[1]);
  if (sc.standing[0].t != t || sc.standing[0].own.empty()) {
    std::swap(sc.standing[0], sc.standing[1]);
    const auto at = e_.domain_spans(t, t);
    sc.standing[0].t = t;
    sc.standing[0].own.resize(at.size());
    for (std::size_t d = 0; d < at.size(); ++d) sc.standing[0].own[d] = {at[d].first, at[d].last};
  }
  return sc.standing[0].own;
}

bool Varies::own_varies(std::uint32_t s, Span scene, const Scratch& sc) const {
  const EvalStep& step = e_.order[s];
  const eval::NodePrep& p = e_.nodes[step.node];
  const Span span = span_of(step.node, scene, sc);
  if (!sc.own.empty() && e_.domain_of[step.node] != 0) {
    // What it sees that goes by the film's frame is as at the frame's opening: another in the next frame though its own
    // time is the same at both instants, and the same over a frame though that goes on.
    const auto opened = e_.opened(s);
    if (opened != EvalImpl::Opened::None &&
        (scene.all() || !times_.rests(e_.domain_of[step.node], e_.grid.frame_at(scene.t0), e_.grid.frame_at(scene.t1))))
      return true;
    if (span.t0 == span.t1) return false;  // nothing of its own changes, nor what it sees of the rest
    if (opened != EvalImpl::Opened::All && e_.sees_outside(step)) return true;
  }
  switch (step.kind) {
    case Kind::Property: {
      if (step.property == P::Geometry) return false;  // no value (run_geometry applies warps)
      const std::int32_t t = p.track[std::size_t(step.property)];
      return (base_time_[std::size_t(step.node) * eval::kPropertyCount + std::size_t(step.property)] && time_varies(s, span)) ||
             (t >= 0 && clips_vary(tracks_[std::size_t(t)], span));
    }
    case Kind::Transform:
      return placement_varies(step.node, span);
    case Kind::Paint:
    case Kind::Gradient:
    case Kind::Content:
      return false;
    case Kind::Geometry: {
      if (geometry_time_[step.node] && time_varies(s, span)) return true;
      // A StepTrail's range (eval/trail.h) grows every frame a clip of its track runs, whatever the
      // values (static_path.cpp's line): its track's clips are all moving (the constructor), so
      // clips_vary answers; none while its track's time is held.
      if (p.trail) {
        const Span its = span_of(e_.tracks[p.trail->track].node, scene, sc);
        return its.t0 != its.t1 && clips_vary(tracks_[p.trail->track], its);
      }
      const std::int32_t w = p.track[std::size_t(P::Geometry)];
      return w >= 0 && clips_vary(tracks_[std::size_t(w)], span);
    }
  }
  return true;  // a step kind N1 does not know (D3)
}

bool Varies::read_varies(std::uint32_t r, std::uint32_t at, Span span, Scratch& sc) const {
  if (r >= reads_.size()) return true;
  if (sc.read[r] >= 0) return sc.read[r] != 0;
  const ReadDeps& d = reads_[r];
  bool out = d.always;
  for (std::size_t k = 0; !out && k < d.steps.size(); ++k)
    out = d.steps[k] >= at || reached(d.steps[k], sc);  // a step not yet reached is taken as varying
  for (std::size_t k = 0; !out && k < d.placed.size(); ++k) out = placement_varies(d.placed[k], span_of(d.placed[k], span, sc));
  sc.read[r] = out ? 1 : 0;
  sc.touched_reads.push_back(r);
  return out;
}

template <bool C>
bool Varies::step_varies(std::uint32_t slot, Span span, Scratch& sc, bool forced) const {
  const std::uint32_t s = ever_[slot];
  const EvalStep& step = e_.order[s];
  const std::uint32_t i = step.node;
  const eval::NodePrep& p = e_.nodes[i];
  bool out = forced || own_varies(s, span, sc);
  for (std::size_t k = 0; !out && k < step.reads.size(); ++k)
    out = !e_.seen_outside(sc.own.empty() ? 0 : e_.domain_of[i], step.reads[k]) && read_varies(step.reads[k], s, span, sc);
  // A node's flags by its place among the nodes with a step of ever_ (a parent with none holds).
  const std::size_t at = std::size_t(node_slot_[i]);
  const std::int32_t up = p.parent >= 0 ? node_slot_[std::size_t(p.parent)] : -1;
  PropertySet& props = sc.properties[at];
  if (const Follows* f = follows(slot))
    out = out || std::any_of(f->slots.begin(), f->slots.end(), [&](std::uint32_t x) { return sc.step[x] != 0; }) ||
          std::any_of(f->placed.begin(), f->placed.end(), [&](std::uint32_t m) { return placement_varies(m, span_of(m, span, sc)); });
  switch (step.kind) {
    case Kind::Property:
      if (out) props.add(step.property);
      break;
    case Kind::Transform:
      out = out || props.any(kTransformSet);
      if (!C || !under_[i]) {
        out = out || (up >= 0 && sc.transform[std::size_t(up)]);
        sc.transform[at] = out;
        break;
      }
      // D19, under the group: real where the node's own placement or one below the group varies; else
      // carried where the group's world does (it changes the world, not what any record holds).
      if (std::uint32_t(p.parent) != group_) out = out || (up >= 0 && sc.transform[std::size_t(up)]);
      sc.transform[at] = out;
      sc.transform_carried[at] =
          !out && up >= 0 &&
          (std::uint32_t(p.parent) == group_ ? sc.transform[std::size_t(up)] : sc.transform_carried[std::size_t(up)]);
      out = out || (sc.transform_carried[at] && read_node_[i]);
      break;
    case Kind::Paint: {
      // Its reads, and where it may be ordered by others, whether their parents show (static_path.cpp): a parent that
      // fades leaves it as it is.
      bool own = out;
      if (ordered_) {
        const auto varies_at = [&](std::uint32_t n, P p) {
          return node_slot_[n] >= 0 && sc.properties[std::size_t(node_slot_[n])].has(p);
        };
        own = own || (p.ordered && eval::place_follows(
                                       e_.nodes, *p.ordered,
                                       [&](std::uint32_t n) { return varies_at(n, P::Order); },
                                       [&](std::uint32_t n) { return varies_at(n, kShows); }));
        if (own || props.has(P::Visible) ||
            (p.parent >= 0 && varies_at(std::uint32_t(p.parent), kShows)))
          props.add(kShows);
      }
      out = own || props.any(kPaintSet);
      if (!C || !under_[i]) {
        out = out || (up >= 0 && sc.paint[std::size_t(up)]);
        sc.paint[at] = out;
        // The part of Visible, Opacity and Brightness, which a node under the group inherits as a real change.
        if (C)
          sc.paint_vo[at] = own || props.any(kFadeSet) ||
                            (up >= 0 && sc.paint_vo[std::size_t(up)]);
        break;
      }
      // D19, under the group: the group's (or an ancestor's) StrokeScale alone is carried; its
      // Visible, Opacity and Brightness, and any paint property below the group, are real.
      const bool child = std::uint32_t(p.parent) == group_;
      out = out || (up >= 0 && (child ? sc.paint_vo[std::size_t(up)] : sc.paint[std::size_t(up)]));
      sc.paint[at] = out;
      sc.paint_carried[at] =
          !out && up >= 0 && (child ? sc.paint[std::size_t(up)] : sc.paint_carried[std::size_t(up)]);
      out = out || (sc.paint_carried[at] && read_node_[i]);
      break;
    }
    case Kind::Geometry:
      out = out ||
            ((sc.transform[at] || (C && sc.transform_carried[at])) && p.samples_curve()) ||
            props.any(kGeometrySet) || (p.uses_rows() && std::ranges::any_of(p.uses_rows()->tables, [&](std::uint32_t t) {
              return node_slot_[t] >= 0 && sc.properties[std::size_t(node_slot_[t])].has(P::SampleTime);
            }));
      sc.geometry[at] = out;
      break;
    case Kind::Gradient:
      out = out || eval::gradient_follows(p, sc.geometry[at], [&](std::uint32_t node, std::span<const P> ids) {
              return node_slot_[node] >= 0 && sc.properties[std::size_t(node_slot_[node])].any(ids);
            });
      break;
    case Kind::Content: break;
  }
  sc.step[slot] = out;
  return out;
}

template <bool C>
void Varies::clear(Scratch& sc) const {
  for (std::uint32_t slot = 0; slot < ever_.size(); ++slot) {
    const std::size_t at = std::size_t(node_slot_[e_.order[ever_[slot]].node]);
    sc.step[slot] = 0;
    sc.properties[at] = {};
    sc.transform[at] = 0;
    sc.paint[at] = 0;
    sc.geometry[at] = 0;
    if (C) sc.transform_carried[at] = sc.paint_carried[at] = sc.paint_vo[at] = 0;
  }
  for (std::uint32_t r : sc.touched_reads) sc.read[r] = -1;
  sc.touched_reads.clear();
}

void Varies::steps(Span span, Scratch& sc, std::vector<std::uint32_t>& out) const {
  out.clear();
  if (every_step_) {
    out = ever_;
    return;
  }
  enter(span, false, sc);
  // Steps outside `ever_` hold at all times: their flags stay clear. With no node under the group
  // (carried_ clear), the query is the one before D19, with none of its tests.
  if (!carried_) {
    for (std::uint32_t slot = 0; slot < ever_.size(); ++slot)
      if (step_varies<false>(slot, span, sc)) out.push_back(ever_[slot]);
    clear<false>(sc);
    return;
  }
  for (std::uint32_t slot = 0; slot < ever_.size(); ++slot)
    if (step_varies<true>(slot, span, sc)) out.push_back(ever_[slot]);
  clear<true>(sc);
}

bool Varies::any(Span span, Scratch& sc) const {
  if (every_step_) return !ever_.empty();
  bool out = false;
  enter(span, false, sc);
  if (!carried_) {
    for (std::uint32_t slot = 0; slot < ever_.size() && !out; ++slot) out = step_varies<false>(slot, span, sc);
    clear<false>(sc);
    return out;
  }
  for (std::uint32_t slot = 0; slot < ever_.size() && !out; ++slot) out = step_varies<true>(slot, span, sc);
  clear<true>(sc);
  return out;
}

// -- Presence's queries: the same tests over the stretches of slots an epoch needs ------------------

void Varies::one_epoch() {
  presence_ = false;
  epoch_first_.assign(1, std::numeric_limits<std::int64_t>::min());
  ranges_.clear();
  if (!ever_.empty()) ranges_.push_back({0, std::uint32_t(ever_.size())});
  epoch_at_ = {0, std::uint32_t(ranges_.size())};
  epoch_always_.assign(1, always_ ? 1 : 0);
  tagged_.clear();
  tagged_own_.clear();
  present_.clear();
  placed_.clear();
  opacity_.clear();
  // Until index_presence knows better, what is read at a frame's opening may need any step.
  const bool opens = std::ranges::any_of(ever_, [&](std::uint32_t s) { return eval::read_at_opening(e_.nodes, e_.order[s]); });
  opening_ = opens ? ranges_ : std::vector<Range>{};
  opening_changes_ = opens ? changes_ : std::vector<Change>{};
  opening_always_ = opens && always_;
}

std::uint32_t Varies::epoch(std::int64_t frame) const {
  if (epoch_first_.size() == 1) return 0;
  return std::uint32_t(std::upper_bound(epoch_first_.begin(), epoch_first_.end(), frame) - epoch_first_.begin() - 1);
}

bool Varies::same_ranges(std::uint32_t a, std::uint32_t b) const {
  if (a == b) return true;
  const Range *x = ranges_begin(a), *xe = ranges_end(a), *y = ranges_begin(b), *ye = ranges_end(b);
  if (xe - x != ye - y) return false;
  for (; x != xe; ++x, ++y)
    if (x->begin != y->begin || x->end != y->end) return false;
  return true;
}

template <bool C>
void Varies::clear_in(const Range* begin, const Range* end, Scratch& sc) const {
  for (const Range* r = begin; r != end; ++r)
    for (std::uint32_t slot = r->begin; slot < r->end; ++slot) {
      const std::size_t at = std::size_t(node_slot_[e_.order[ever_[slot]].node]);
      sc.step[slot] = 0;
      sc.properties[at] = {};
      sc.transform[at] = 0;
      sc.paint[at] = 0;
    sc.geometry[at] = 0;
      if (C) sc.transform_carried[at] = sc.paint_carried[at] = sc.paint_vo[at] = 0;
    }
  for (std::uint32_t r : sc.touched_reads) sc.read[r] = -1;
  sc.touched_reads.clear();
}

template <bool C>
void Varies::steps_in(std::span<const Range> at, std::uint32_t to, std::uint32_t from, Span span, Scratch& sc, std::vector<std::uint32_t>& out) const {
  const Range *r = at.data(), *re = r + at.size();
  if (to == from) {
    for (const Range* x = r; x != re; ++x)
      for (std::uint32_t slot = x->begin; slot < x->end; ++slot)
        if (step_varies<C>(slot, span, sc)) out.push_back(ever_[slot]);
  } else {
    // A step needed at `to` and not at `from` runs whatever its inputs: its value is older than `from`.
    const Range *f = ranges_begin(from), *fe = ranges_end(from);
    for (const Range* x = r; x != re; ++x)
      for (std::uint32_t slot = x->begin; slot < x->end; ++slot) {
        while (f != fe && f->end <= slot) ++f;
        if (step_varies<C>(slot, span, sc, f == fe || slot < f->begin)) out.push_back(ever_[slot]);
      }
  }
  clear_in<C>(r, re, sc);
}

template <bool C>
bool Varies::any_in(std::uint32_t epoch, Span span, Scratch& sc) const {
  const Range *r = ranges_begin(epoch), *re = ranges_end(epoch), *x = r;
  bool out = false;
  for (; x != re && !out; ++x)
    for (std::uint32_t slot = x->begin; slot < x->end && !out; ++slot) out = step_varies<C>(slot, span, sc);
  clear_in<C>(r, x, sc);
  return out;
}

void Varies::steps(std::int64_t from, std::int64_t to, Scratch& sc, std::vector<std::uint32_t>& out) const {
  out.clear();
  if (every_step_) {
    out = ever_;
    return;
  }
  if (ever_.empty()) return;
  const Span span = Span::between(from, to);
  enter(span, true, sc);
  const std::uint32_t et = epoch_at(to), ef = epoch_at(from);
  if (carried_)
    steps_in<true>(needs(et), et, ef, span, sc, out);
  else
    steps_in<false>(needs(et), et, ef, span, sc, out);
}

void Varies::needed(std::int64_t t, std::vector<std::uint32_t>& out) const {
  out.clear();
  if (every_step_ || !presence_) {
    out = ever_;
    return;
  }
  const std::uint32_t e = epoch_at(t);
  for (const Range* x = ranges_begin(e); x != ranges_end(e); ++x)
    for (std::uint32_t slot = x->begin; slot < x->end; ++slot) out.push_back(ever_[slot]);
}

bool Varies::opening_varies(std::int64_t t0, std::int64_t t1) const {
  if (opening_always_) return true;
  const auto next = std::partition_point(opening_changes_.begin(), opening_changes_.end(), [&](const Change& c) { return c.last <= t0; });
  return next != opening_changes_.end() && next->first <= t1;
}

void Varies::opening_steps(std::int64_t from, std::int64_t to, Scratch& sc, std::vector<std::uint32_t>& out) const {
  if (every_step_) return opening_steps(to, out);
  out.clear();
  if (opening_.empty()) return;
  const Span span = Span::between(from, to);
  enter(span, true, sc);
  const std::uint32_t et = epoch_at(to), ef = epoch_at(from);
  const std::vector<Range> at = opening_at(et);
  carried_ ? steps_in<true>(at, et, ef, span, sc, out) : steps_in<false>(at, et, ef, span, sc, out);
}

void Varies::part_steps(std::span<const Range> part, std::int64_t from, std::int64_t to, Scratch& sc, std::vector<std::uint32_t>& out) const {
  if (every_step_) return part_steps(part, out);
  out.clear();
  if (part.empty() || from == to) return;
  // A layer's place is read whole, what the view group carries too, and no draw is kept by it: none of D19.
  const Span span = Span::between(from, to);
  enter(span, true, sc);
  for (const Range& r : part)
    for (std::uint32_t slot = r.begin; slot < r.end; ++slot)
      if (step_varies<false>(slot, span, sc)) out.push_back(ever_[slot]);
  clear_in<false>(part.data(), part.data() + part.size(), sc);
}

void Varies::opening_steps(std::int64_t t, std::vector<std::uint32_t>& out) const { steps_of(opening_at(epoch_at(t)), out); }

std::vector<Varies::Range> Varies::opening_at(std::uint32_t epoch) const {
  std::vector<Range> out;
  const Range *x = ranges_begin(epoch), *end = ranges_end(epoch);
  for (const Range& r : opening_) {
    while (x != end && x->end <= r.begin) ++x;
    for (const Range* y = x; y != end && y->begin < r.end; ++y) out.push_back({std::max(r.begin, y->begin), std::min(r.end, y->end)});
  }
  return out;
}

void Varies::steps_of(std::span<const Range> ranges, std::vector<std::uint32_t>& out) const {
  out.clear();
  for (const Range& r : ranges) out.insert(out.end(), ever_.begin() + r.begin, ever_.begin() + r.end);
}

bool Varies::any(std::int64_t frame, Span span, Scratch& sc) const {
  if (every_step_) return !ever_.empty();
  if (ever_.empty()) return false;
  const std::uint32_t e = epoch(frame);
  enter(span, false, sc);
  return carried_ ? any_in<true>(e, span, sc) : any_in<false>(e, span, sc);
}

void Varies::steps(std::int64_t frame, Span span, Scratch& sc, std::vector<std::uint32_t>& out) const {
  out.clear();
  if (every_step_) out = ever_;
  if (every_step_ || ever_.empty()) return;
  const std::uint32_t e = epoch(frame);
  enter(span, false, sc);
  carried_ ? steps_in<true>(needs(e), e, e, span, sc, out) : steps_in<false>(needs(e), e, e, span, sc, out);
}

bool Varies::holds(std::int64_t a, std::int64_t b, Span span, Scratch& sc) const {
  if (every_step_) return ever_.empty();
  if (ever_.empty()) return true;
  const std::uint32_t ea = epoch(a), eb = epoch(b);
  if (!same_ranges(ea, eb)) return false;
  enter(span, false, sc);
  return !(carried_ ? any_in<true>(ea, span, sc) : any_in<false>(ea, span, sc));
}

namespace {
bool holds_frame(const Varies::Frames& f, std::int64_t frame) {
  const auto x = std::upper_bound(f.begin(), f.end(), frame, [](std::int64_t v, const auto& g) { return v < g.first; });
  return x != f.begin() && frame < std::prev(x)->second;
}
}  // namespace

bool Varies::present_at(std::uint32_t node, std::int64_t frame) const {
  return !presence_ || holds_frame(present_[node], frame);
}
bool Varies::placed_at(std::uint32_t node, std::int64_t frame) const {
  return !presence_ || holds_frame(placed(node), frame);
}

bool Varies::needed_at(std::uint32_t s, std::int64_t frame) const {
  if (!presence_ || !ever_flag_[s]) return true;
  const std::uint32_t slot = std::uint32_t(std::lower_bound(ever_.begin(), ever_.end(), s) - ever_.begin());
  const std::uint32_t e = epoch(frame);
  const Range *r = ranges_begin(e), *re = ranges_end(e);
  const Range* x = std::upper_bound(r, re, slot, [](std::uint32_t v, const Range& g) { return v < g.begin; });
  return x != r && slot < std::prev(x)->end;
}

bool Varies::sent_alike(std::int64_t a, std::int64_t b, const eval::Shutter& shutter) const {
  if (!e_.sent) return true;
  const std::int64_t at = e_.grid.frame_start(a), to = e_.grid.frame_start(b);
  const auto x = e_.sent->between(e_.grid, at), y = e_.sent->between(e_.grid, to);
  return x.one == y.one && x.next == y.next && x.share == y.share && !e_.sent_goes_on(at, eval::last_instant(e_, a, shutter)) &&
         !e_.sent_goes_on(to, eval::last_instant(e_, b, shutter));
}

void Varies::runs(std::int64_t first, std::int64_t end, const eval::Shutter& shutter,
                  std::vector<OpenedScene::Run>& out) const {
  const eval::FrameGrid& grid = e_.grid;
  out.clear();
  const bool never = !shutter.fault().empty() || (!presence_ && always_);
  std::size_t at = 0;  // presence off: the first change not over before the pair asked about
  // Presence on: the own changes begun by the pair's last instant and not over before its first, by index.
  std::size_t next = 0;
  std::vector<std::uint32_t> live;
  Scratch scratch;  // presence off, and a node with time of its own
  if (!presence_ && !times_.none()) scratch = this->scratch();
  for (std::int64_t f = first; f < end; ++f) {
    bool holds = !never && f > first && grid.frame_in_range(f - 1) && grid.frame_in_range(f);
    if (holds) {
      const std::int64_t from = grid.frame_start(f - 1), to = eval::last_instant(e_, f, shutter);
      if (!presence_ && !times_.none()) {
        holds = this->holds(f - 1, f, Span{from, to}, scratch);
      } else if (!presence_) {
        while (at < changes_.size() && changes_[at].last <= from) ++at;
        holds = at == changes_.size() || changes_[at].first > to;
      } else {
        while (next < tagged_.size() && tagged_[next].first <= to) live.push_back(std::uint32_t(next++));
        std::erase_if(live, [&](std::uint32_t k) { return tagged_[k].last <= from; });
        // Neighbours in two epochs need different steps (consecutive epochs differ): not one run.
        const std::uint32_t e = epoch(f);
        holds = epoch(f - 1) == e && !epoch_always_[e];
        const Range *r = ranges_begin(e), *re = ranges_end(e);
        const auto needs = [&](std::uint32_t slot) {
          const Range* x = std::upper_bound(r, re, slot, [](std::uint32_t v, const Range& g) { return v < g.begin; });
          return x != r && slot < std::prev(x)->end;
        };
        for (std::size_t k = 0; holds && k < live.size(); ++k) holds = !needs(tagged_[live[k]].slot);
        const auto spans = holds && !tagged_own_.empty() ? e_.domain_spans(from, to) : std::vector<eval::TimeSpan>{};
        for (std::uint32_t d = 1; holds && d < spans.size(); ++d) {
          const eval::TimeSpan own = spans[d];
          if (own.point()) continue;
          const std::vector<Own>& all = tagged_own_[d];
          auto x = std::partition_point(all.begin(), all.end(), [&](const Own& c) { return c.first <= own.last; });
          while (holds && x != all.begin() && (--x)->reach > own.first) holds = !(x->last > own.first && needs(x->slot));
        }
      }
    }
    if (holds && sent_alike(f - 1, f, shutter))
      ++out.back().length;
    else
      out.push_back({f, 1});
  }
}

}  // namespace palladion::scene::detail
