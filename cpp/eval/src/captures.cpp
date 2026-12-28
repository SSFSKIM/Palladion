#include "palladion/eval/captures.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <queue>
#include <set>
#include <string>
#include <tuple>
#include <utility>

#include "palladion/eval/expr_program.h"
#include "palladion/eval/properties.h"
#include "palladion/eval/time.h"
#include "palladion/ir/self_check.h"
#include "equal_steps.h"
#include "lease.h"
#include "node_marks.h"
#include "own_time.h"
#include "scene_impl.h"

namespace palladion::eval {

namespace {

namespace S = palladion::schema;

void append(std::vector<std::uint32_t>& out, S::Value type, const void* v) {
  if (type == S::Value::ExprRef && v && static_cast<const S::ExprRef*>(v)->outputs())
    for (std::uint32_t o : *static_cast<const S::ExprRef*>(v)->outputs()) out.push_back(o);
}
void append(std::vector<std::uint32_t>& out, const S::ExprRef* ref) { append(out, S::Value::ExprRef, ref); }

/// The roots of a clip's own expressions.
std::vector<std::uint32_t> roots_of(const S::Clip& clip) {
  std::vector<std::uint32_t> out;
  if (const S::Tween* tw = clip.content_as_Tween()) {
    append(out, tw->from_type(), tw->from());
    append(out, tw->to_type(), tw->to());
    if (tw->rate() != kNone) out.push_back(tw->rate());
  } else if (const S::ExprClip* ec = clip.content_as_ExprClip()) {
    append(out, ec->value());
  } else if (const S::Spring* sp = clip.content_as_Spring()) {
    append(out, sp->target_type(), sp->target());
  } else if (const S::ProgressClip* pc = clip.content_as_ProgressClip()) {
    append(out, pc->value());
  } else if (const S::WarpClip* wc = clip.content_as_WarpClip()) {
    append(out, wc->map());
  } else if (const S::StepClip* st = clip.content_as_StepClip()) {
    append(out, st->step());
  }
  return out;
}

const char* kind_name(Memo::Kind k) {
  switch (k) {
    case Memo::Kind::Start: return "the value it starts from";
    case Memo::Kind::End: return "its end value";
    case Memo::Kind::Capture: return "its captures";
    case Memo::Kind::Places: return "what it takes at its start";
    case Memo::Kind::Outline: return "what it takes at its end";
    case Memo::Kind::Layout: return "the place it is laid out in";
    case Memo::Kind::Before: return "its distance just before";
  }
}

/// Per node, whether no instant shows it: its Visible, or that of a node it stands under, is 0 and nothing changes it.
std::vector<char> never_shown(const S::Composition& comp) {
  std::vector<char> tracked(comp.nodes()->size(), 0), out(tracked);
  if (const auto* tracks = comp.tracks())
    for (const S::Track* t : *tracks)
      if (t->property() == S::PropertyId::Visible && t->clips() && t->clips()->size()) tracked[t->node()] = 1;
  for (std::uint32_t i = 0; i < out.size(); ++i) {
    const S::Node& n = *comp.nodes()->Get(i);
    out[i] = n.parent() >= 0 && out[std::size_t(n.parent())];
    if (const auto* props = n.properties(); props && !out[i] && !tracked[i])
      for (const S::Property* p : *props)
        if (const auto* v = p->id() == S::PropertyId::Visible ? p->value_as_Constant() : nullptr)
          out[i] = v->values() && v->values()->size() == 1 && v->values()->Get(0) == 0;
  }
  return out;
}

/// The choice a value is, where it is a constant one that names an entry or plain flat; else -1.
std::int32_t constant_choice(const Graph& graph, S::Value type, const void* v) {
  double x = -1;
  if (type == S::Value::Constant && v) {
    const auto* values = static_cast<const S::Constant*>(v)->values();
    if (values && values->size() == 1) x = values->Get(0);
  } else if (type == S::Value::ExprRef && v) {
    const auto* o = static_cast<const S::ExprRef*>(v)->outputs();
    if (o && o->size() == 1 && o->Get(0) < graph.nodes.size() && graph.nodes[o->Get(0)].op == ExprOp::Const) x = graph.nodes[o->Get(0)].value;
  }
  return x >= 0 && x < 1e6 && x == std::floor(x) ? std::int32_t(x) : -1;
}

}  // namespace

// ------------------------------------------------------------------ the clip graph

ClipGraph::ClipGraph(const S::ScenePackage& pkg, const Graph& graph, ReadGraph steps,
                     std::span<const S::SolvedInterval> solved, std::span<const Predecessor> predecessors)
    : steps_(std::move(steps)) {
  const S::Composition& comp = *pkg.composition();
  const auto* reads = comp.reads();
  const std::uint32_t node_count = comp.nodes() ? comp.nodes()->size() : 0;
  TimeDomains domains = TimeDomains::of_composition(comp);
  domain_of_ = std::move(domains.of), domain_parent_ = std::move(domains.parent);
  property_track_.assign(step_index(node_count, EvalStep::Kind::Property), -1);
  geometry_track_.assign(node_count, -1);
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::int32_t> preds;
  for (const Predecessor& p : predecessors) preds[{p.track, p.clip}] = p.predecessor;
  const std::vector<char> reading = reading_nodes(graph);
  // The reads an expression reaches, live or captured (out of range left to validation).
  auto split = [&](const std::vector<std::uint32_t>& roots, std::vector<std::uint32_t>* live,
                   std::vector<std::uint32_t>* captured) {
    std::vector<std::uint32_t> in_range;
    for (std::uint32_t o : roots)
      if (o < graph.nodes.size()) in_range.push_back(o);
    for (std::uint32_t r : reads_of(graph, in_range, reading)) {
      if (!reads || r >= reads->size()) continue;
      if (!reads->Get(r)->captured())
        live->push_back(r);
      else if (captured)
        captured->push_back(r);
    }
  };
  const auto* tracks = comp.tracks();
  for (std::uint32_t i = 0; i < node_count; ++i) {
    const S::Node& n = *comp.nodes()->Get(i);
    if (!has_layers(n)) continue;
    if (layer_of_.empty()) layer_of_.assign(node_count, -1);
    layer_of_[i] = std::int32_t(layers_.size());
    Layer& l = layers_.emplace_back();
    l.node = i;
    for (const S::WorldLayer* e : *n.world()) {
      const S::TimeAnchor& at = *e->laid_out_at();  // checked at validation, as its index is
      std::int64_t moment = 0;
      if (at.kind() == S::TimeAnchorKind::Cue)
        moment = FrameGrid(pkg.frame_rate()->num(), pkg.frame_rate()->den()).nearest_frame(comp.cues()->Get(at.index())->time());
      else if (at.kind() != S::TimeAnchorKind::SceneStart && at.index() < solved.size())
        moment = at.kind() == S::TimeAnchorKind::IntervalStart ? solved[at.index()].start() : solved[at.index()].end();
      l.entries.push_back({moment, e->as_seen(), e->plane() != S::LayerPlane::Upright});
    }
    std::int32_t base = 0;
    if (const auto* props = n.properties())
      for (const S::Property* p : *props)
        if (p->id() == S::PropertyId::WorldChoice) base = constant_choice(graph, p->value_type(), p->value());
    layer_base_.push_back(base);
  }
  for (Layer& l : layers_)
    for (std::uint32_t k = 0; k < l.entries.size(); ++k)
      if (const S::WorldLayer& e = *comp.nodes()->Get(l.node)->world()->Get(k); e.on() < node_count && e.on_as() == S::OnLayer::Lies) {
        const std::int32_t on = layer_of_[e.on()];
        l.entries[k].lies_on = on;
        if (on >= 0) layers_[std::size_t(on)].ground = true;
      }
  if (!layers_.empty()) {
    read_layers_.assign(reads ? reads->size() : 0, {-1, -1});
    for (std::uint32_t r = 0; r < read_layers_.size(); ++r) {
      const S::Read& read = *reads->Get(r);
      const auto of = [&](std::uint32_t n) {
        const std::int32_t l = layer_holding(comp, n);
        return l < 0 ? -1 : layer_of_[std::size_t(l)];
      };
      if (read.channel() == S::ReadChannel::Seen) read_layers_[r] = {of(read.node()), -1};
      if (read.channel() == S::ReadChannel::PlaceIn) read_layers_[r] = {of(read.node()), of(read.frame())};
    }
    const auto step = [&](std::uint32_t node, EvalStep::Kind kind, S::PropertyId p = {}) { eye_.push_back(steps_.position[step_index(node, kind, p)]); };
    const Viewer eye = laid_for(comp);
    if (const std::uint32_t c = eye.camera; c < node_count) {
      step(c, EvalStep::Kind::Transform);
      step(c, EvalStep::Kind::Property, S::PropertyId::VerticalFov);
      step(c, EvalStep::Kind::Property, S::PropertyId::LensShift);
    }
    if (const std::uint32_t g = eye.group; g < node_count) {
      step(g, EvalStep::Kind::Transform);
      // The stroke scale it gives, without the Paint steps, whose fades may follow what is seen.
      for (std::int32_t m = std::int32_t(g); m >= 0; m = comp.nodes()->Get(std::uint32_t(m))->parent())
        step(std::uint32_t(m), EvalStep::Kind::Property, S::PropertyId::StrokeScale);
    }
  }
  const EqualSteps equal_steps(comp);
  for (std::uint32_t t = 0; tracks && t < tracks->size(); ++t) {
    const S::Track& str = *tracks->Get(t);
    Track tr;
    tr.node = str.node();
    tr.property = str.property();
    if (tr.property == S::PropertyId::Geometry)
      geometry_track_[tr.node] = std::int32_t(t);
    else
      property_track_[step_index(tr.node, EvalStep::Kind::Property, tr.property)] = std::int32_t(t);
    if (const auto* props = comp.nodes()->Get(tr.node)->properties())
      for (const S::Property* p : *props)
        if (p->id() == tr.property) {
          std::vector<std::uint32_t> roots;
          append(roots, p->value_type(), p->value());
          split(roots, &tr.base_live, nullptr);
        }
    for (std::uint32_t c = 0; str.clips() && c < str.clips()->size(); ++c) {
      const S::Clip& sc = *str.clips()->Get(c);
      Clip clip;
      if (sc.interval() < solved.size()) {
        clip.start = solved[sc.interval()].start();
        clip.end = solved[sc.interval()].end();
      }
      clip.absolute = sc.mode() == S::ClipMode::Absolute;
      clip.released = sc.release();
      clip.kind = sc.content_type();
      const S::Tween* tw = sc.content_as_Tween();
      // A StepClip (C3 AD13) has a start, its sample 0, which the step stage computes.
      clip.from_current = (tw && tw->from_type() == S::Value::FromCurrent) ||
                          clip.kind == S::ClipContent::ProgressClip || clip.kind == S::ClipContent::StepClip;
      if (auto it = preds.find({t, c}); it != preds.end() && clip.from_current) clip.pred = it->second;
      split(roots_of(sc), &clip.live, &clip.captured);
      if (clip.kind == S::ClipContent::StepClip) clip.step_live = std::move(clip.live), clip.live.clear();
      if (tr.property == S::PropertyId::WorldChoice && tw && tw->rate() == kNone) clip.holds = constant_choice(graph, tw->to_type(), tw->to());
      tr.clips.push_back(std::move(clip));
    }
    std::vector<std::int64_t> starts, ends;
    for (const Clip& c : tr.clips) {
      starts.push_back(c.start);
      ends.push_back(c.end);
    }
    const std::vector<std::int32_t> equal = equal_step_ids(equal_steps, str, starts, ends);
    for (std::size_t c = 0; c < tr.clips.size(); ++c) tr.clips[c].equal_step = equal[c];
    tr.index = ClipIndex::of(tr.clips);
    tracks_.push_back(std::move(tr));
  }

  for (std::uint32_t r = 0; reads && r < reads->size(); ++r) {
    const S::Read& e = *reads->Get(r);
    if (e.drawing() == kAnyDrawing) continue;
    Named& named = named_[r];
    named.of = {e.node(), drawing_of(*comp.nodes()->Get(e.node()), e.drawing()), false};
    for (std::size_t dep : drawing_place(comp, e.node(), e.frame())) named.place.push_back(steps_.position[dep]);
  }

  // The nodes that choose: what each of their drawings reads, and what their clips pick.
  trail_.assign(node_count, 0);
  curve_.assign(node_count, 0);
  const auto constant = [](S::Value type, const void* v) -> std::optional<double> {
    if (type == S::Value::Constant && v)
      if (const auto* values = static_cast<const S::Constant*>(v)->values(); values && values->size() == 1)
        return values->Get(0);
    return std::nullopt;
  };
  for (std::uint32_t i = 0; i < node_count; ++i) {
    const S::Node& n = *comp.nodes()->Get(i);
    const auto* path = n.kind_as_Path2D();
    trail_[i] = path && path->source_type() == S::PathSource::StepTrail;
    curve_[i] = path && path->source_type() == S::PathSource::ParametricCurve;
    const auto* alternates = alternates_of(n);
    if (!alternates && !(n.kind_as_Glyph() && geometry_track_[i] >= 0)) continue;
    Choosing c;
    c.items = drawings_of(n) - (alternates ? alternates->size() : 0);
    std::optional<double> base = property_info(S::PropertyId::Choice)->unset[0];
    if (const auto* props = n.properties())
      for (const S::Property* p : *props)
        if (p->id() == S::PropertyId::Choice) base = constant(p->value_type(), p->value());
    if (base) c.base = drawing_of(n, *base);
    for (std::uint32_t k = 0; alternates && k < alternates->size(); ++k) {
      Choosing::Alternate& a = c.alternates.emplace_back();
      a.curve = alternates->Get(k)->source_type() == S::PathSource::ParametricCurve;
      std::vector<std::uint32_t> roots;
      each_point_root(*alternates->Get(k), [&](std::uint32_t o) { roots.push_back(o); });
      split(roots, &a.reads, nullptr);
      c.differ = c.differ || a.curve || !a.reads.empty();
    }
    c.differ = c.differ || geometry_track_[i] >= 0;
    if (const std::int32_t t = track_of(i, S::PropertyId::Choice); t >= 0)
      for (std::uint32_t k = 0; k < tracks_[std::size_t(t)].clips.size(); ++k) {
        const S::Tween* tw = tracks->Get(std::uint32_t(t))->clips()->Get(k)->content_as_Tween();
        if (tw && tw->rate() == kNone)
          if (const auto to = constant(tw->to_type(), tw->to())) tracks_[std::size_t(t)].clips[k].drawing = drawing_of(n, *to);
      }
    if (choosing_of_.empty()) choosing_of_.assign(node_count, -1);
    choosing_of_[i] = std::int32_t(choosing_.size());
    choosing_.push_back(std::move(c));
  }
  for (std::uint32_t i = 0; i < node_count && !choosing_of_.empty(); ++i)
    if (choosing_of_[i] >= 0 && geometry_track_[i] >= 0)
      for (Clip& w : tracks_[std::size_t(geometry_track_[i])].clips)
        w.drawing = drawn(i, choosing_[std::size_t(choosing_of_[i])], {w.start}, nullptr);

  // The captured outlines without their bakes, and what each takes.
  std::vector<std::vector<std::uint32_t>> children;
  std::vector<char> hidden;  // by node, with layers: never_shown
  each_captured(comp, [&](std::uint32_t node, std::uint32_t k, const S::OutlineCapture& c) {
    if (outline_bake(pkg, node, k)) return;
    if (children.empty()) children = content_of(comp);
    Outline o{node, k, &c, 0, 0, {}, {}, {kNone, kNone, kNone}};
    if (c.interval() < solved.size()) o.start = solved[c.interval()].start(), o.end = solved[c.interval()].end();
    Choosing& own = choosing_[std::size_t(choosing_of_[node])];
    own.alternates[k].outline = std::int32_t(outlines_.size());
    own.differ = true;
    const std::uint32_t frame = embedding_of(comp, node);
    const auto wait = [&](Wants& w, const std::vector<std::size_t>& deps) {
      for (std::size_t dep : deps) w.steps.push_back(steps_.position[dep]);
    };
    wait(o.at_start, drawing_place(comp, outline_place(node, c), frame));
    for (const S::OutlineEnd* end : {c.source(), c.target()}) {
      if (end->move()) {
        std::vector<std::uint32_t> roots;
        append(roots, end->move());
        split(roots, &o.at_start.reads, nullptr);
      }
      if (end->node() == kNone) continue;  // the scene's origin
      Wants& w = end->at_end() ? o.at_end : o.at_start;
      const std::uint32_t its = embedding_of(comp, end->node());
      const S::Node& n = *comp.nodes()->Get(end->node());
      if (!end->point())
        w.drawings.push_back({end->node(), end->choice() == kNone ? kShown : drawing_of(n, end->choice()), end->node() != node});
      if (end->point()) {
        wait(w, read_dependencies(comp, {end->node(), S::ReadChannel::AnchorBox, S::PropertyId::Translation, its}, children,
                                  steps_.unplaced));
      } else if (end->node() == node) {
        if (own_end_apart(n, *end)) wait(o.at_start, drawing_place(comp, node, n.parent() < 0 ? kWorldFrame : std::uint32_t(n.parent())));
      } else {
        // Without a choice, a Glyph's place is the chosen item's at the start.
        wait(o.at_start, end->choice() == kNone
                             ? read_dependencies(comp, {end->node(), S::ReadChannel::World, S::PropertyId::Translation, its}, {}, {})
                             : drawing_place(comp, end->node(), its));
      }
      if (its != frame)
        for (std::uint32_t card : {its, frame})
          if (card != kWorldFrame) o.at_start.steps.push_back(steps_.position[step_index(card, EvalStep::Kind::Transform)]);
    }
    // How each is seen, of what lies in another layer than the node that draws it (outline_capture.cpp seen_elsewhere).
    if (!layers_.empty() && hidden.empty()) hidden = never_shown(comp);
    if (!layers_.empty() && !hidden[node]) {
      const std::uint32_t asked[3] = {c.source()->node(), c.target()->node(), outline_place(node, c)};
      for (std::size_t k = 0; k < 3; ++k) {
        const std::uint32_t n = asked[k];
        if (n == kNone || hidden[n] || layer_holding(comp, n) == layer_holding(comp, node)) continue;
        o.held[k] = n;
        for (Wants* w : {&o.at_start, k == 1 && layer_holding(comp, n) >= 0 ? &o.at_end : nullptr})
          for (const std::uint32_t x : {n, node}) {
            if (!w) continue;
            wait(*w, read_dependencies(comp, {x, S::ReadChannel::Seen, S::PropertyId::Translation, kWorldFrame}, {}, {}));
            if (const std::int32_t l = layer_holding(comp, x); l >= 0) w->layers.push_back(std::uint32_t(layer_of_[std::size_t(l)]));
          }
      }
    }
    for (Wants* w : {&o.at_start, &o.at_end}) {
      std::sort(w->steps.begin(), w->steps.end());
      w->steps.erase(std::unique(w->steps.begin(), w->steps.end()), w->steps.end());
    }
    outlines_.push_back(std::move(o));
  });
}

bool ClipGraph::leaves_out(const Leave& leave, const Memo* reader, std::uint32_t t, std::uint32_t k) const {
  // As Activation's rule (scene_impl.h).
  const Clip& c = tracks_[t].clips[k];
  return !leave.shows && ((leave.self && reader && reader->of_clip() && reader->track == t && reader->clip == k) ||
                          (c.start == leave.at && (leave.steps || c.end > c.start)));
}

void ClipGraph::layouts_needed(const std::set<std::int32_t>& asked, const Leave& leave, const Memo& reader,
                               std::vector<Memo>& needs) const {
  const std::uint32_t reading = reading_node(leave, reader);
  for (std::int32_t k : asked) {
    if (k < 0 || !at_one_time(reading, layers_[std::size_t(k)].node)) continue;
    const std::int32_t choice = choice_in(std::uint32_t(k), leave, &reader);
    for (std::uint32_t e = 0; e < layers_[std::size_t(k)].entries.size(); ++e)
      if (choice < 0 || choice == std::int32_t(e) + 1) on_plane(std::uint32_t(k), e, leave, reader, needs, nullptr);
  }
}

std::int32_t ClipGraph::choice_in(std::uint32_t layer, const Leave& leave, const Memo* reader) const {
  const std::int32_t t = track_of(layers_[layer].node, S::PropertyId::WorldChoice);
  if (t < 0) return layer_base_[layer];
  const Track& tr = tracks_[std::size_t(t)];
  const ClipIndex::Selection sel = tr.index.select(
      tr.clips, leave.at, [&](std::uint32_t k) { return leaves_out(leave, reader, std::uint32_t(t), k); }, false);
  if (sel.active >= 0 || !tr.index.additive.empty()) return -1;
  return sel.held >= 0 ? tr.clips[std::size_t(sel.held)].holds : layer_base_[layer];
}

bool ClipGraph::asked_early(std::uint32_t layer, std::uint32_t entry, const Clip& by) const {
  const std::vector<Layer::Entry>& entries = layers_[layer].entries;
  const std::int64_t last = std::min(by.end, entries[entry].moment - 1);
  if (last < by.start) return false;
  const auto asks = [&](const Leave& leave) {
    const std::int32_t choice = choice_in(layer, leave, nullptr);
    if (choice < 0) return true;
    if (layers_[layer].ground) return std::uint32_t(choice) > entry;  // each carries over what lies there
    std::uint32_t k = std::uint32_t(choice);  // back through those that each began as the one before was seen
    while (k > entry + 1 && k <= entries.size() && entries[k - 1].as_seen) --k;
    return k == entry + 1;
  };
  // The choice changes only where a clip of it starts or ends. At the first frame also as it is left, for the start.
  if (asks({by.start, false, false, true}) || asks({by.start, false, false, false})) return true;
  if (const std::int32_t t = track_of(layers_[layer].node, S::PropertyId::WorldChoice); t >= 0)
    for (const Clip& c : tracks_[std::size_t(t)].clips)
      for (const std::int64_t at : {c.start, c.end})
        if (at > by.start && at <= last && asks({at, false, false, true})) return true;
  return false;
}

std::optional<Memo> ClipGraph::later_layout(std::uint32_t track, std::uint32_t clip_at) const {
  if (layers_.empty()) return std::nullopt;
  // Every step `from` wait for, whatever clip is in force.
  const auto closure = [&](std::vector<std::uint32_t> from) {
    NodeMarks seen(steps_.order.size());
    std::vector<std::uint32_t> out;
    while (!from.empty()) {
      const std::uint32_t s = from.back();
      from.pop_back();
      if (!seen.mark(s)) continue;
      out.push_back(s);
      from.insert(from.end(), steps_.waits[s].begin(), steps_.waits[s].end());
    }
    return out;
  };
  const auto track_at = [&](std::uint32_t s) {
    const EvalStep& step = steps_.order[s];
    return step.kind == EvalStep::Kind::Property ? track_of(step.node, step.property) : -1;
  };
  const Clip& c = clip(track, clip_at);
  std::vector<std::uint32_t> reads = c.step_live, from;
  for (std::uint32_t r : reads) from.insert(from.end(), steps_.read_steps[r].begin(), steps_.read_steps[r].end());
  for (std::uint32_t s : closure(std::move(from))) {
    reads.insert(reads.end(), steps_.order[s].reads.begin(), steps_.order[s].reads.end());
    if (const std::int32_t t = track_at(s); t >= 0)
      for (const Clip& k : tracks_[std::size_t(t)].clips) reads.insert(reads.end(), k.captured.begin(), k.captured.end());
  }
  // A read of one drawing takes what the points of that drawing read.
  std::set<std::uint32_t> met, asked;
  while (!reads.empty()) {
    const std::uint32_t r = reads.back();
    reads.pop_back();
    if (!met.insert(r).second) continue;
    for (const std::int32_t l : read_layers_[r])
      if (l >= 0) asked.insert(std::uint32_t(l));
    const auto named = named_.find(r);
    if (named == named_.end()) continue;
    const Choosing* chooses = choosing(named->second.of.node);
    if (const auto* a = chooses && named->second.of.drawing >= 0 ? chooses->alternate(named->second.of.drawing) : nullptr)
      reads.insert(reads.end(), a->reads.begin(), a->reads.end());
  }
  for (std::size_t before = 0; before != asked.size();) {  // and the grounds they lie on, and those in turn
    before = asked.size();
    for (const std::uint32_t l : std::vector<std::uint32_t>(asked.begin(), asked.end()))
      for (const Layer::Entry& e : layers_[l].entries)
        if (e.lies_on >= 0) asked.insert(std::uint32_t(e.lies_on));
  }
  for (std::uint32_t l : asked)
    for (std::uint32_t k = 0; k < layers_[l].entries.size(); ++k) {
      const Memo m{Memo::Kind::Layout, l, k};
      if (at_one_time(tracks_[track].node, layers_[l].node) && !asked_early(l, k, c)) continue;
      for (std::uint32_t s : closure(layout_steps(m)))
        if (const std::int32_t t = track_at(s); t >= 0 && std::any_of(tracks_[std::size_t(t)].clips.begin(), tracks_[std::size_t(t)].clips.end(),
                                                                      [](const Clip& x) { return x.kind == S::ClipContent::StepClip; }))
          return m;
    }
  return std::nullopt;
}

void ClipGraph::on_plane(std::uint32_t layer, std::uint32_t entry, const Leave& leave, const Memo& reader, std::vector<Memo>& needs,
                         std::vector<std::uint32_t>* steps) const {
  std::set<std::pair<std::uint32_t, std::uint32_t>> met;
  const auto visit = [&](auto&& self, std::uint32_t l, std::uint32_t k) -> void {
    if (!met.insert({l, k}).second) return;
    needs.push_back({Memo::Kind::Layout, l, k});
    const auto step = [&](std::uint32_t node, S::PropertyId p) {
      if (steps) steps->push_back(steps_.position[step_index(node, EvalStep::Kind::Property, p)]);
    };
    const std::int32_t on = layers_[l].entries[k].lies_on;
    if (on < 0) {
      if (layers_[l].entries[k].plane) step(layers_[l].node, S::PropertyId::Distance), step(layers_[l].node, S::PropertyId::PlaneTurn);
      return;
    }
    const std::uint32_t g = std::uint32_t(on);
    step(layers_[g].node, S::PropertyId::WorldChoice);
    // Up to the entry in force there: each carries the places over from the one before it.
    const std::int32_t choice = choice_in(g, leave, &reader);
    const std::size_t last = choice < 0 ? layers_[g].entries.size() : std::min(std::size_t(choice), layers_[g].entries.size());
    for (std::uint32_t e = 0; e < last; ++e) self(self, g, e);
  };
  visit(visit, layer, entry);
}

std::vector<std::uint32_t> ClipGraph::layout_steps(const Memo& m) const {
  std::vector<std::uint32_t> out;
  if (m.kind == Memo::Kind::Layout) out = eye_;
  const Layer& l = layers_[m.track];
  out.push_back(steps_.position[step_index(l.node, EvalStep::Kind::Property, S::PropertyId::Distance)]);
  const std::uint32_t k = m.kind == Memo::Kind::Before ? m.clip - 1 : m.clip;
  if (l.entries[k].plane) {
    std::vector<Memo> needs;
    on_plane(m.track, k, m.kind == Memo::Kind::Before ? Leave{l.entries[m.clip].moment, true, false, false} : Leave{l.entries[k].moment, false, false, true}, m,
             needs, &out);
  }
  std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end()), out.end());
  return out;
}

std::vector<std::uint32_t> ClipGraph::layouts_under(std::uint32_t read) const {
  std::vector<std::uint32_t> out;
  if (read < read_layers_.size())
    for (const std::int32_t l : read_layers_[read])
      if (l >= 0)
        for (const std::uint32_t s : layout_steps({Memo::Kind::Layout, std::uint32_t(l), 0})) out.push_back(s);
  return out;
}

std::optional<std::int32_t> ClipGraph::drawn(std::uint32_t node, const Choosing& c, const Leave& leave,
                                             const Memo* reader) const {
  const std::int32_t t = track_of(node, S::PropertyId::Choice);
  if (t < 0) return c.base;
  const Track& tr = tracks_[std::size_t(t)];
  if (!tr.index.additive.empty()) return std::nullopt;
  const ClipIndex::Selection sel = tr.index.select(
      tr.clips, leave.at, [&](std::uint32_t k) { return leaves_out(leave, reader, std::uint32_t(t), k); }, false);
  if (sel.active >= 0) return std::nullopt;
  return sel.held >= 0 ? tr.clips[std::size_t(sel.held)].drawing : c.base;
}

std::int32_t ClipGraph::outline_of(std::uint32_t node, std::int32_t drawing) const {
  const Choosing* c = choosing(node);
  const Choosing::Alternate* a = c && drawing >= 0 ? c->alternate(drawing) : nullptr;
  return a ? a->outline : -1;
}

void ClipGraph::in_force(std::uint32_t t, const Leave& leave, const Memo* reader, std::optional<std::int32_t> drawing,
                         Walk& out, std::vector<std::uint32_t>& reads) const {
  // As track_value and run_geometry select (scene.cpp).
  const Track& tr = tracks_[t];
  const std::int64_t at = leave.at;
  const auto left_out = [&](std::uint32_t k) { return leaves_out(leave, reader, t, k); };
  auto active_clip = [&](std::uint32_t k) {
    const Clip& c = tr.clips[k];
    reads.insert(reads.end(), c.live.begin(), c.live.end());
    if (c.kind == S::ClipContent::StepClip) {  // its samples: at its start, sample 0 is its start
      out.stepped = true;
      if (c.start == at) out.needs.push_back({Memo::Kind::Start, t, k});
      return;
    }
    if (c.from_current) out.needs.push_back({Memo::Kind::Start, t, k});
    if (c.captures()) out.needs.push_back({Memo::Kind::Capture, t, k});
  };
  if (tr.property == S::PropertyId::Geometry && choosing(tr.node)) {
    // The warps of the drawing drawn. Where an evaluation alone gives it, or a warp's, any that may count.
    const auto counts = [&](std::uint32_t k) { return !drawing || !tr.clips[k].drawing || tr.clips[k].drawing == drawing; };
    const bool known = drawing && std::all_of(tr.clips.begin(), tr.clips.end(), [](const Clip& c) { return c.drawing.has_value(); });
    if (known) {
      const ClipIndex::Selection sel =
          tr.index.select(tr.clips, at, [&](std::uint32_t k) { return left_out(k) || !counts(k); }, false);
      if (sel.active >= 0)
        active_clip(std::uint32_t(sel.active));
      else if (sel.held >= 0)
        out.needs.push_back({Memo::Kind::End, t, std::uint32_t(sel.held)});
      return;
    }
    for (std::uint32_t k = 0; k < tr.clips.size(); ++k) {
      if (tr.clips[k].start > at || left_out(k) || !counts(k)) continue;
      if (at < tr.clips[k].end)
        active_clip(k);
      else
        out.needs.push_back({Memo::Kind::End, t, k});
    }
    return;
  }
  const ClipIndex::Selection sel = tr.index.select(tr.clips, at, left_out);
  const std::int32_t active = sel.active, held = sel.held;
  if (active < 0 && sel.tie >= 0)  // another ended clip as late as the one held: no order between them
    out.ties.push_back({t, std::uint32_t(sel.tie), std::uint32_t(held)});
  if (active >= 0)
    active_clip(std::uint32_t(active));
  else if (held >= 0)
    out.needs.push_back({Memo::Kind::End, t, std::uint32_t(held)});
  else
    reads.insert(reads.end(), tr.base_live.begin(), tr.base_live.end());
  for (std::uint32_t k : tr.index.additive) {
    const Clip& c = tr.clips[k];
    if (at < c.start || (c.released && at >= c.end) || left_out(k)) continue;
    if (at < c.end)
      active_clip(k);
    else
      out.needs.push_back({Memo::Kind::End, t, k});
  }
}

/// What some reads and drawings wait for in one state, latest step first: `out` its walk.
struct ClipGraph::Walker {
  const ClipGraph& g;
  const Leave& leave;
  const Memo& reader;
  Walk& out;
  std::vector<std::uint32_t>* taken;  // where not null, every read taken
  std::uint32_t reading = 0;          // the node at whose time the state is (reading_node)
  std::priority_queue<std::uint32_t> queue;

  void step(std::uint32_t node, EvalStep::Kind kind, S::PropertyId p = {}) {
    queue.push(g.steps_.position[step_index(node, kind, p)]);
  }
  bool unplaced(std::uint32_t node) const { return !g.steps_.unplaced.empty() && g.steps_.unplaced[node]; }

  void read(std::uint32_t r) {
    if (taken) taken->push_back(r);
    const auto named = g.named_.find(r);
    if (named == g.named_.end()) {
      for (std::uint32_t w : g.steps_.read_steps[r]) queue.push(w);
      return;
    }
    for (std::uint32_t w : named->second.place) queue.push(w);
    points(named->second.of, false);
  }
  void track(std::uint32_t t, std::optional<std::int32_t> drawing) {
    std::vector<std::uint32_t> in;
    g.in_force(t, leave, &reader, drawing, out, in);
    for (std::uint32_t r : in) read(r);
  }
  /// Of a step whose node stands at a time not known here, all it waits for, whichever clip is in force; `but` not.
  void all(std::uint32_t s, std::uint32_t but = ~0u) {
    const EvalStep& step = g.steps_.order[s];
    if (taken) taken->insert(taken->end(), step.reads.begin(), step.reads.end());
    for (std::uint32_t w : g.steps_.waits[s])
      if (w != but) queue.push(w);
    const std::int32_t t = step.kind == EvalStep::Kind::Property   ? g.track_of(step.node, step.property)
                           : step.kind == EvalStep::Kind::Geometry ? g.geometry_track_[step.node]
                                                                   : -1;
    out.stepped = out.stepped || (step.kind == EvalStep::Kind::Geometry && g.trail_[step.node]) ||
                  (t >= 0 && std::ranges::any_of(g.tracks_[std::size_t(t)].clips, [](const Clip& c) { return c.kind == S::ClipContent::StepClip; }));
  }
  /// The points `d` is, with its node's transform step where `transform` (a curve's sampling follows it in any case).
  void points(const Drawing& d, bool transform) {
    using P = S::PropertyId;
    using K = EvalStep::Kind;
    const Choosing* c = g.choosing(d.node);
    if (!g.at_one_time(reading, d.node)) {
      const std::uint32_t own = g.steps_.position[step_index(d.node, K::Transform)];
      all(g.steps_.position[step_index(d.node, K::Geometry)], transform || g.curve_[d.node] ? ~0u : own);
      if (transform || (c && std::ranges::any_of(c->alternates, &Choosing::Alternate::curve))) queue.push(own);
      return;
    }
    if (!c && d.drawing == kShown) {
      const std::uint32_t at = g.steps_.position[step_index(d.node, K::Geometry)];
      transform = transform || g.curve_[d.node];
      out.stepped = out.stepped || g.trail_[d.node];
      if (g.names(g.steps_.order[at])) {
        for (P p : kGeometryProps) step(d.node, K::Property, p);
        for (std::uint32_t r : g.steps_.order[at].reads) read(r);
        if (transform) step(d.node, K::Transform);
        return;
      }
      if (taken) taken->insert(taken->end(), g.steps_.order[at].reads.begin(), g.steps_.order[at].reads.end());
      const std::uint32_t own = g.steps_.position[step_index(d.node, K::Transform)];
      for (std::uint32_t w : g.steps_.waits[at])
        if (w != own || transform) queue.push(w);
      return;
    }
    if (d.trimmed)
      for (P p : {P::TrimStart, P::TrimEnd, P::DashOffset}) step(d.node, K::Property, p);
    if (!c) return;  // an item, constant and never warped
    std::optional<std::int32_t> drawing = d.drawing;
    if (d.drawing == kShown) {
      drawing = g.drawn(d.node, *c, leave, &reader);
      step(d.node, K::Property, P::Choice);
    }
    if (const std::int32_t t = g.geometry_track_[d.node]; t >= 0) track(std::uint32_t(t), drawing);
    const auto take = [&](const Choosing::Alternate& a) {
      for (std::uint32_t r : a.reads) read(r);
      if (a.outline >= 0) out.needs.push_back({Memo::Kind::Outline, std::uint32_t(a.outline), 0});
      transform = transform || a.curve;
    };
    if (!drawing)
      std::for_each(c->alternates.begin(), c->alternates.end(), take);
    else if (const Choosing::Alternate* a = *drawing >= 0 ? c->alternate(*drawing) : nullptr)
      take(*a);
    if (transform) step(d.node, K::Transform);
  }
  /// What step `s` waits for here.
  void waits(std::uint32_t s) {
    const EvalStep& step = g.steps_.order[s];
    if (step.kind == EvalStep::Kind::Geometry) {
      points({step.node, kShown, true}, !unplaced(step.node));
    } else if (step.kind != EvalStep::Kind::Property) {
      for (std::uint32_t w : g.steps_.waits[s]) queue.push(w);
      if (taken) taken->insert(taken->end(), step.reads.begin(), step.reads.end());
    } else if (const std::int32_t t = g.track_of(step.node, step.property); t >= 0) {
      if (g.at_one_time(reading, step.node))
        track(std::uint32_t(t), std::nullopt);
      else
        all(s);
    } else {
      for (std::uint32_t r : step.reads) read(r);
    }
  }
};

std::shared_ptr<const ClipGraph::Walk> ClipGraph::walk(Wants wants, const Leave& leave, const Memo& reader) const {
  auto& reads = wants.reads;
  std::sort(reads.begin(), reads.end());
  reads.erase(std::unique(reads.begin(), reads.end()), reads.end());
  if (wants.empty()) return nullptr;
  // Keyed by the reads (a box read's steps are its whole subtree), the node, the
  // state and, where it changes the state, the reader.
  const Clip* const rc = leave.self && !leave.shows && reader.of_clip() ? &clip(reader.track, reader.clip) : nullptr;
  const bool by_reader = rc && !(rc->end > rc->start && rc->start == leave.at);
  std::vector<std::int64_t> key(reads.begin(), reads.end());
  key.insert(key.end(), {-1, wants.warp_of});
  key.insert(key.end(), wants.steps.begin(), wants.steps.end());
  key.push_back(-2);
  for (const Drawing& d : wants.drawings) key.insert(key.end(), {std::int64_t(d.node), d.drawing, d.trimmed});
  key.push_back(-3);
  key.insert(key.end(), wants.layers.begin(), wants.layers.end());
  key.push_back(-4);
  const std::size_t closure_size = key.size();  // what the reads take with every clip in force
  const std::uint32_t reading = reading_node(leave, reader);
  key.insert(key.end(), {leave.at, leave.shows ? 2 : leave.steps ? 1 : 0, by_reader ? std::int64_t(reader.track) : -1,
                         by_reader ? std::int64_t(reader.clip) : -1,
                         domain_of_.empty() ? 0 : std::int64_t(domain_of_[reading])});
  {
    std::lock_guard lock(walks_->mutex);
    if (auto it = walks_->by_key.find(key); it != walks_->by_key.end()) return it->second;
  }
  auto out = std::make_shared<Walk>();
  std::vector<std::uint32_t> taken;  // with layers: the reads taken on the way, whose layouts the walk needs
  Walker walker{*this, leave, reader, *out, layers_.empty() ? nullptr : &taken, reading, {}};
  for (std::uint32_t r : reads) walker.read(r);
  if (wants.warp_of >= 0) {  // what the node's geometry step waits for, and its placement
    const std::uint32_t node = std::uint32_t(wants.warp_of);
    // Under the view group, its placement is its warp_waits' (ReadGraph::capture_in_view): not
    // its transform step, whose world holds the camera.
    const bool in_view = !steps_.capture_in_view.empty() && steps_.capture_in_view[node];
    walker.points({node, kShown, false}, !in_view && !walker.unplaced(node));
    if (!steps_.warp_waits.empty())
      for (std::uint32_t w : steps_.warp_waits[node]) walker.queue.push(w);
  }
  for (const Drawing& d : wants.drawings) walker.points(d, false);
  for (std::uint32_t s : wants.steps) walker.queue.push(s);
  // A step waits only for earlier positions: taken latest first, each position
  // comes out once, after every step that waits for it.
  const auto traverse = [](std::priority_queue<std::uint32_t>& queue, auto&& waits_of) {
    auto ran = std::make_shared<std::vector<std::uint32_t>>();
    while (!queue.empty()) {
      const std::uint32_t s = queue.top();
      queue.pop();
      if (!ran->empty() && ran->back() == s) continue;
      ran->push_back(s);
      waits_of(s);
    }
    std::reverse(ran->begin(), ran->end());
    return ran;
  };
  // Every clip in force, once per set of reads; none for the drawings a node is asked for, which wait for another part
  // of the scene in each state.
  const bool by_state = !wants.drawings.empty() || (wants.warp_of >= 0 && choosing(std::uint32_t(wants.warp_of))) ||
                        std::any_of(reads.begin(), reads.end(), [&](std::uint32_t r) { return named_.contains(r); });
  const std::vector<std::int64_t> closure_key(key.begin(), key.begin() + std::ptrdiff_t(closure_size));
  std::shared_ptr<const Closure> closure;
  if (!by_state) {
    std::lock_guard lock(walks_->mutex);
    if (auto it = walks_->closures.find(closure_key); it != walks_->closures.end()) closure = it->second;
  }
  if (!by_state && !closure) {
    auto c = std::make_shared<Closure>();
    std::priority_queue<std::uint32_t> queue = walker.queue;
    c->steps = traverse(queue, [&](std::uint32_t s) {
      for (std::uint32_t w : steps_.waits[s]) queue.push(w);
    });
    for (std::uint32_t s : *c->steps) {
      const EvalStep& step = steps_.order[s];
      if (step.kind == EvalStep::Kind::Geometry) {
        c->stepped = c->stepped || trail_[step.node];
        c->fixed = c->fixed && !(choosing(step.node) && choosing(step.node)->differ);
      }
      c->fixed = c->fixed && !names(step);
      const std::int32_t t = step.kind == EvalStep::Kind::Property ? track_of(step.node, step.property) : -1;
      if (t < 0) continue;
      c->tracked.emplace_back(s, std::uint32_t(t));
      c->fixed = c->fixed && steps_.waits[s].empty();
    }
    std::lock_guard lock(walks_->mutex);
    walks_->size += c->steps->size();
    closure = walks_->closures.emplace(closure_key, std::move(c)).first->second;
  }
  const bool fixed = closure && closure->fixed;
  if (fixed) {
    // No tracked property here reads another node: the same steps in every state,
    // and the computations of what is in force in this one.
    out->steps = closure->steps;
    out->stepped = out->stepped || closure->stepped;
    std::vector<std::uint32_t> in;
    for (const auto& [s, t] : closure->tracked)
      if (at_one_time(reading, tracks_[t].node)) in_force(t, leave, &reader, std::nullopt, *out, in);
    if (!layers_.empty()) {
      taken.insert(taken.end(), in.begin(), in.end());
      for (std::uint32_t s : *out->steps)
        if (const EvalStep& step = steps_.order[s]; step.kind != EvalStep::Kind::Property || track_of(step.node, step.property) < 0)
          taken.insert(taken.end(), step.reads.begin(), step.reads.end());
    }
  } else {
    // A tracked property waits only for the reads in force, a node that chooses for what it draws; every other step
    // for all it waits for.
    out->steps = traverse(walker.queue, [&](std::uint32_t s) { walker.waits(s); });
  }
  if (!layers_.empty()) {
    std::set<std::int32_t> asked(wants.layers.begin(), wants.layers.end());
    for (std::uint32_t r : taken) asked.insert(read_layers_[r].begin(), read_layers_[r].end());
    layouts_needed(asked, leave, reader, out->needs);
  }
  std::lock_guard lock(walks_->mutex);
  if (walks_->size > (std::size_t(1) << 22)) {  // a bound on what the cache holds
    walks_->closures.clear();
    walks_->by_key.clear();
    walks_->size = 0;
  }
  walks_->size += (fixed ? 0 : out->steps->size()) + out->needs.size();
  return walks_->by_key.emplace(std::move(key), std::move(out)).first->second;
}

ClipGraph::Plan ClipGraph::plan(const Memo& m) const {
  Plan out;
  if (m.of_outline()) {
    const Outline& o = outlines_[m.track];
    if (m.kind == Memo::Kind::Places) {  // state 2 at its start
      out.leave = {o.start, false, false};
      out.walk = walk(o.at_start, out.leave, m);
    } else {  // state 1 at its end
      out.leave = {o.end, true, false};
      out.needs.push_back({Memo::Kind::Places, m.track, 0});
      out.walk = walk(o.at_end, out.leave, m);
    }
    return out;
  }
  if (m.of_layer()) {
    const Layer::Entry& e = layers_[m.track].entries[m.clip];
    out.leave = m.kind == Memo::Kind::Before ? Leave{e.moment, true, false, false} : Leave{e.moment, false, false, true};
    const Layer& l = layers_[m.track];
    const bool carries = l.ground && e.plane && m.clip > 0 && l.entries[m.clip - 1].plane;
    if (m.kind == Memo::Kind::Layout && ((e.as_seen && m.clip > 0) || carries))
      out.needs = {{Memo::Kind::Layout, m.track, m.clip - 1}, {Memo::Kind::Before, m.track, m.clip}};
    if (m.kind == Memo::Kind::Layout && e.lies_on >= 0) {
      std::vector<Memo> on;
      on_plane(m.track, m.clip, out.leave, m, on, nullptr);
      out.needs.insert(out.needs.end(), on.begin() + 1, on.end());  // but for itself
    }
    if (m.kind == Memo::Kind::Before && l.entries[m.clip - 1].plane) on_plane(m.track, m.clip - 1, out.leave, m, out.needs, nullptr);
    out.walk = walk({{}, layout_steps(m), -1, {}, {}}, out.leave, m);
    return out;
  }
  const Track& tr = tracks_[m.track];
  const Clip& c = tr.clips[m.clip];
  switch (m.kind) {
    case Memo::Kind::Start:  // state 2 at its start
      out.leave = {c.start, false, true};
      if (c.pred >= 0) {
        out.needs.push_back({Memo::Kind::End, m.track, std::uint32_t(c.pred)});
        return out;
      }
      out.walk = walk({tr.base_live, {}, -1, {}, {}}, out.leave, m);
      return out;
    case Memo::Kind::End:  // state 1 at its end; a step's, state 2
      out.leave = c.end > c.start ? Leave{c.end, true, false} : Leave{c.end, false, true};
      if (c.kind == S::ClipContent::StepClip) return out;  // its sample N
      if (c.from_current) out.needs.push_back({Memo::Kind::Start, m.track, m.clip});
      if (c.captures()) out.needs.push_back({Memo::Kind::Capture, m.track, m.clip});
      if (c.kind != S::ClipContent::Spring) out.walk = walk({c.live, {}, -1, {}, {}}, out.leave, m);  // a spring's is baked
      return out;
    case Memo::Kind::Capture:  // state 2 at its start; a warp's, with its node's geometry then
      out.leave = {c.start, false, true};
      out.walk = walk({c.captured, {}, c.kind == S::ClipContent::WarpClip ? std::int64_t(tr.node) : -1, {}, {}}, out.leave, m);
      return out;
    default: return out;  // an outline's or a layer's, above
  }
}

std::vector<char> ClipGraph::outlines_after_steps() const {
  // Everything the outlines need, found from them, then from what takes a step clip's value back to them.
  std::vector<Memo> found;
  std::map<std::tuple<int, std::uint32_t, std::uint32_t>, std::uint32_t> place;
  std::vector<std::vector<std::uint32_t>> needed_by;
  const auto find = [&](const Memo& m) {
    const auto [it, fresh] = place.try_emplace({int(m.kind), m.track, m.clip}, std::uint32_t(found.size()));
    if (fresh) found.push_back(m), needed_by.emplace_back();
    return it->second;
  };
  for (std::uint32_t o = 0; o < outlines_.size(); ++o) find({Memo::Kind::Outline, o, 0});
  std::vector<std::uint32_t> after;
  for (std::uint32_t k = 0; k < found.size(); ++k) {
    const Memo m = found[k];
    const Plan p = plan(m);
    if ((m.of_clip() && clip(m.track, m.clip).kind == S::ClipContent::StepClip) || (p.walk && p.walk->stepped)) {
      after.push_back(k);
      continue;
    }
    for (const Memo& n : p.needs) needed_by[find(n)].push_back(k);
    if (p.walk)
      for (const Memo& n : p.walk->needs) needed_by[find(n)].push_back(k);
  }
  std::vector<char> stepped(found.size(), 0);
  while (!after.empty()) {
    const std::uint32_t k = after.back();
    after.pop_back();
    if (std::exchange(stepped[k], 1)) continue;
    after.insert(after.end(), needed_by[k].begin(), needed_by[k].end());
  }
  stepped.resize(outlines_.size());
  return stepped;
}

void ClipGraph::steps_reached(std::vector<std::uint32_t> reads, const Leave& leave, const Memo& reader,
                              std::vector<std::pair<std::uint32_t, std::uint32_t>>& out, bool starting,
                              std::vector<std::uint32_t> positions) const {
  reach(walk({std::move(reads), std::move(positions), -1, {}, {}}, leave, reader).get(), leave, reader, {}, starting, out);
}

void ClipGraph::steps_reached_from(const Memo& m, std::int64_t at,
                                   std::vector<std::pair<std::uint32_t, std::uint32_t>>& out) const {
  reach(nullptr, Leave{at, true, false, false}, m, {m}, false, out);
}

void ClipGraph::reach(const Walk* first, const Leave& leave, const Memo& reader, std::vector<Memo> memos,
                      bool starting,
                      std::vector<std::pair<std::uint32_t, std::uint32_t>>& out) const {
  // The clips a walk's tracked steps select in its state (as in_force), and the
  // computations it needs at the same instant, each through its own plan; a computation
  // at an earlier instant reads only frames before this one.
  const std::int64_t at = leave.at;
  std::set<std::tuple<std::uint32_t, std::uint32_t, int>> seen;
  auto visit = [&](const Walk* w, const Leave& lv, const Memo& by) {
    if (!w) return;
    for (std::uint32_t pos : *w->steps) {
      const EvalStep& step = steps_.order[pos];
      const std::int32_t t = step.kind == EvalStep::Kind::Property ? track_of(step.node, step.property) : -1;
      if (t < 0) continue;
      const Track& tr = tracks_[std::size_t(t)];
      const ClipIndex::Selection sel = tr.index.select(
          tr.clips, at, [&](std::uint32_t k) { return leaves_out(lv, &by, std::uint32_t(t), k); }, false);
      if (sel.active >= 0 && tr.clips[std::size_t(sel.active)].kind == S::ClipContent::StepClip &&
          (tr.clips[std::size_t(sel.active)].start < at || (starting && tr.clips[std::size_t(sel.active)].start == at)))
        out.emplace_back(std::uint32_t(t), std::uint32_t(sel.active));
    }
    memos.insert(memos.end(), w->needs.begin(), w->needs.end());
  };
  visit(first, leave, reader);
  while (!memos.empty()) {
    const Memo m = memos.back();
    memos.pop_back();
    if (m.of_outline()) continue;  // the step stage refuses what draws one (step_bake.h)
    if (instant(m) != at || !seen.insert({m.track, m.clip, int(m.kind)}).second) continue;
    if (m.kind == Memo::Kind::End && clip(m.track, m.clip).kind == S::ClipContent::StepClip) {  // its sample N, at this frame
      out.emplace_back(m.track, m.clip);
      continue;
    }
    const Plan p = plan(m);
    memos.insert(memos.end(), p.needs.begin(), p.needs.end());
    visit(p.walk.get(), p.leave, m);
  }
  std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end()), out.end());
}

bool ClipGraph::check(const S::ScenePackage& pkg, ir::Diagnostics& d) const {
  // Every need of a clip leads to the same instant or an earlier one, so a cycle of clips lies at one
  // instant; and it holds a computation that reads state 2 (a start, a capture, a
  // step's end), since without one each need between clips of different tracks
  // follows the read graph (acyclic) and each within a track a predecessor (acyclic
  // too). Those, and the ends of positive length that read live (state 1), are
  // where a tie shows: depth first from each, along needs at the same instant; one
  // on the path found again is a cycle. A captured outline is needed from its start on and needs its end, and a layer's
  // moment lies anywhere, so a cycle with either can span instants: depth first from each, along every need.
  const S::Composition& comp = *pkg.composition();
  auto name = [&](std::uint32_t node) {
    const S::Node& nd = *comp.nodes()->Get(node);
    std::string s = nd.type_name() ? nd.type_name()->str() : "node";
    if (nd.key()) s += "[" + nd.key()->str() + "]";
    return s + " (node " + std::to_string(node) + ")";
  };
  auto describe = [&](const Memo& m) {
    if (m.of_outline()) {
      const Outline& o = outlines_[m.track];
      return name(o.node) + "'s captured outline " + std::to_string(o.alternate) + " [" + std::to_string(o.start) + ", " +
             std::to_string(o.end) + ")";
    }
    if (m.of_layer())
      return name(layers_[m.track].node) + "'s entry " + std::to_string(m.clip + 1) + ", laid out at frame " + std::to_string(instant(m));
    const Track& tr = tracks_[m.track];
    const Clip& c = tr.clips[m.clip];
    return name(tr.node) + "'s " + std::string(property_info(tr.property) ? property_info(tr.property)->name : "?") +
           " clip " + std::to_string(m.clip) + " [" + std::to_string(c.start) + ", " + std::to_string(c.end) + ")";
  };
  auto locate = [&](ir::Diagnostic& diag, const Memo& m, std::int64_t at) {
    const S::Node& nd =
        *comp.nodes()->Get(m.of_outline() ? outlines_[m.track].node : m.of_layer() ? layers_[m.track].node : tracks_[m.track].node);
    diag.node_id = nd.id();
    const auto* prov = m.of_clip() ? comp.tracks()->Get(m.track)->clips()->Get(m.clip)->provenance() : nullptr;
    if (!prov) prov = nd.provenance();
    if (prov) {
      if (prov->file()) diag.file = prov->file()->str();
      diag.line = prov->line();
    }
    if (pkg.frame_rate() && pkg.frame_rate()->num() > 0 && pkg.frame_rate()->den() > 0)
      diag.time_start = FrameGrid(pkg.frame_rate()->num(), pkg.frame_rate()->den()).frame_start(at);
  };
  std::vector<std::uint32_t> first(tracks_.size() + 1, 0);
  for (std::size_t t = 0; t < tracks_.size(); ++t) first[t + 1] = first[t] + std::uint32_t(tracks_[t].clips.size());
  std::vector<std::size_t> first_entry(layers_.size() + 1, 3 * std::size_t(first.back()) + 2 * outlines_.size());
  for (std::size_t l = 0; l < layers_.size(); ++l) first_entry[l + 1] = first_entry[l] + 2 * layers_[l].entries.size();
  auto id = [&](const Memo& m) {
    if (m.of_outline()) return 3 * std::size_t(first.back()) + 2 * m.track + (m.kind == Memo::Kind::Outline);
    if (m.of_layer()) return first_entry[m.track] + 2 * m.clip + (m.kind == Memo::Kind::Before);
    return std::size_t(first[m.track] + m.clip) * 3 + std::size_t(m.kind);
  };
  struct Frame {
    Memo memo;
    Plan plan;
    const Walk* walk = nullptr;  // the plan's, unless its needs were gone through already
    std::size_t next = 0;        // into plan.needs, then the walk's needs
    std::size_t count() const { return plan.needs.size() + (walk ? walk->needs.size() : 0); }
    const Memo& at(std::size_t k) const { return k < plan.needs.size() ? plan.needs[k] : walk->needs[k - plan.needs.size()]; }
  };
  bool ok = true;
  /// One search: its memos' states (0 new, 1 on the path, 2 done) and the walks gone through.
  struct Search {
    bool across = false;  // along every need, not only those at one instant
    std::vector<char> state;
    std::set<std::shared_ptr<const Walk>> checked;
  };
  auto enter = [&](Search& s, std::vector<Frame>& path, const Memo& m) {
    s.state[id(m)] = 1;
    Frame f{m, plan(m)};
    if (f.plan.walk && !s.checked.contains(f.plan.walk)) f.walk = f.plan.walk.get();
    if (f.walk && (!s.across || !m.of_clip()))
      for (const auto& tie : f.walk->ties) {
        const Memo a{Memo::Kind::End, tie[0], tie[1]}, b{Memo::Kind::End, tie[0], tie[2]};
        const bool left_limit = f.plan.leave.steps;  // the end of a clip of positive length, or of an outline
        ir::Diagnostic& diag = d.add(
            ir::code("AMBIGUOUS_PREDECESSOR"),
            describe(a) + " and " + describe(b) + " set the property at the same instant, and " + describe(m) +
                (left_limit ? " reads it live at its end, frame " + std::to_string(f.plan.leave.at) +
                                  ", before what starts there (the instant's left limit)"
                            : " reads it at frame " + std::to_string(f.plan.leave.at) +
                                  " with the instant's steps applied (its start or its captures)") +
                ", where nothing holds after them: neither comes first.");
        locate(diag, b, f.plan.leave.at);
        ok = false;
      }
    path.push_back(std::move(f));
  };
  auto search = [&](Search& s, const Memo& m) {
    if (s.state[id(m)] || !ok) return;
    std::vector<Frame> path;
    enter(s, path, m);
    while (!path.empty() && ok) {
      Frame& f = path.back();
      if (f.next == f.count()) {
        s.state[id(f.memo)] = 2;
        if (f.walk) s.checked.insert(f.plan.walk);
        path.pop_back();
        continue;
      }
      const Memo n = f.at(f.next++);
      if (s.state[id(n)] == 2 || (!s.across && (!n.of_clip() || instant(n) != instant(f.memo)))) continue;
      if (s.state[id(n)] == 0) {
        enter(s, path, n);
        continue;
      }
      // A cycle: from n's frame on the path to the top.
      std::size_t from = 0;
      while (id(path[from].memo) != id(n)) ++from;
      std::string what;
      bool outlines = false;
      for (std::size_t q = from; q < path.size(); ++q) {
        what += (what.empty() ? "" : "; ") + describe(path[q].memo) + ", " + kind_name(path[q].memo.kind);
        outlines = outlines || path[q].memo.of_outline();
      }
      const std::int64_t at = instant(n);
      ir::Diagnostic& diag =
          d.add(ir::code("EXPR_READ_CYCLE"),
                outlines ? "these need one another's values: " + what +
                               ". A captured outline is made from what its ends draw, which then can't be made from it."
                         : "at frame " + std::to_string(at) + " these clips need one another's values: " + what +
                               ". A clip's start reads its instant with that instant's steps applied, and a step's end "
                               "too, so steps at one instant that capture or read one another have no order.");
      locate(diag, n, at);
      ok = false;
    }
  };
  const std::size_t memos = first_entry.back();
  Search clips{false, std::vector<char>(memos, 0), {}};
  for (std::uint32_t t = 0; t < tracks_.size() && ok; ++t)
    for (std::uint32_t k = 0; k < tracks_[t].clips.size() && ok; ++k) {
      const Clip& c = tracks_[t].clips[k];
      // An end of positive length reads state 1 live, where a tie can show that
      // frames and state 2 do not: what superseded it starts at that instant (a
      // step, or a clip after a released one). A released clip's end is never read.
      if (c.from_current && c.pred < 0) search(clips, {Memo::Kind::Start, t, k});
      if (c.kind != S::ClipContent::Spring && c.kind != S::ClipContent::StepClip &&
          (c.end == c.start || (!c.released && !c.live.empty())))
        search(clips, {Memo::Kind::End, t, k});
      if (c.captures()) search(clips, {Memo::Kind::Capture, t, k});
    }
  Search across{true, std::vector<char>(outlines_.empty() && layers_.empty() ? 0 : memos, 0), {}};
  for (std::uint32_t o = 0; o < outlines_.size() && ok; ++o) search(across, {Memo::Kind::Outline, o, 0});
  for (std::uint32_t l = 0; l < layers_.size() && ok; ++l)
    for (std::uint32_t k = 0; k < layers_[l].entries.size() && ok; ++k) search(across, {Memo::Kind::Layout, l, k});
  return ok;
}

bool check_captures(const S::ScenePackage& pkg, std::span<const S::SolvedInterval> solved,
                    std::span<const Predecessor> predecessors, ir::Diagnostics& diagnostics,
                    std::optional<ReadGraph> order) {
  const S::Composition* comp = pkg.composition();
  if (comp == nullptr) return true;
  bool any = comp->reads() && comp->reads()->size();
  if (const auto* tracks = comp->tracks())
    for (const S::Track* t : *tracks) any = any || t->property() == S::PropertyId::Geometry;
  each_captured(*comp, [&](auto, auto, const auto&) { any = true; });
  for (std::uint32_t i = 0; comp->nodes() && i < comp->nodes()->size() && !any; ++i) any = has_layers(*comp->nodes()->Get(i));
  if (!any) return true;
  const Graph graph = from_schema(comp->expr());
  if (!order) {
    // The reads as the validation stage checks them (a direct caller may not have run it).
    std::string error;
    const std::vector<NodeFacts> facts = validate(graph, error);
    if (facts.empty() && !graph.nodes.empty()) {
      diagnostics.add(ir::code("PACKAGE_INVALID"), error);
      return false;
    }
    if (!facts_through_reads(pkg, graph, facts, diagnostics)) return false;
    order = read_graph(pkg, graph, diagnostics);
    if (!order) return false;
  } else if (ir::self_check() && read_graph(pkg, graph, diagnostics) != order) {
    std::fprintf(stderr, "palladion: the read graph handed to the captures' check is not this composition's\n");
    std::abort();
  }
  const ClipGraph clips(pkg, graph, std::move(*order), solved, predecessors);
  return clips.check(pkg, diagnostics);
}

// ------------------------------------------------------------------ the evaluator's computations

namespace {


/// Node i's transform into its embedding's coordinates: its world transform for
/// Screen content, and under the view group (Composition.view_group) its transform in
/// the group's coordinates, the scene's (relative, as its draws' scene map), so that no
/// camera reaches the warped points; on an in-world card, the local transforms from just
/// below the card's root down to i (frame_snapshot.cpp's in_card_frame), from their
/// properties (local_of). Each from what the capture waits for (ReadGraph::warp_waits;
/// reads.h warp_frames).
Mat4 embedding_frame(const SceneEvaluator::Impl& e, EvaluatedScene& sc, std::uint32_t i,
                     const Activation& activation) {
  const NodePrep& p = e.nodes[i];
  if (p.in_view) return e.relative(sc, i, e.view_group, activation);
  if (p.embedding != S::Embedding::PlanarInWorld || p.card < 0) return sc.nodes[i].world;
  Mat4 m = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  for (std::uint32_t j = i; j != std::uint32_t(p.card); j = std::uint32_t(e.nodes[j].parent))
    m = multiply(e.local_of(sc.nodes[j], j, sc.time, activation), m);
  return m;
}

/// A warp's points at `t` with progress `progress`, from its captures, its live
/// reads in `reads`.
std::shared_ptr<const EvaluatedPath> warp(const SceneEvaluator::Impl& e, const TrackEval& tr, const ClipEval& c,
                                          const ClipMemo& memo, double progress, std::int64_t t,
                                          std::span<double> reads) {
  if (!memo.warp_start) return nullptr;
  // The identity is the start path itself, its own verbs and points: no way into the embedding
  // and back, so none that a singular transform at the clip's start can close.
  if (c.warp_identity) return memo.warp_start;
  const CapturesIn in(e, tr, c, reads);
  const double seconds = FrameGrid::seconds(t);
  const WarpMap map = [&](double x, double y) -> std::array<double, 2> {
    const double params[3] = {progress, x, y};
    double xy[2];
    c.expr->evaluate(Point{seconds, params, reads}, std::span<double>(xy, 2));
    return {xy[0], xy[1]};
  };
  return std::make_shared<const EvaluatedPath>(apply_warp(*memo.warp_start, memo.warp_frame, map, c.smooth_handles));
}

constexpr std::size_t kSharedStates = 8;  // the instants' states kept, latest used first

}  // namespace

CapturesIn::CapturesIn(const SceneEvaluator::Impl& e, const TrackEval& tr, const ClipEval& c,
                       std::span<double> reads)
    : reads_(reads), captured_(&e.captured_reads(tr, c)) {
  if (captured_->empty()) return;
  const ClipMemo& memo = e.captures_of(tr, c);
  saved_.reserve(captured_->size());
  for (std::size_t k = 0; k < captured_->size(); ++k) {
    saved_.push_back(reads_[(*captured_)[k]]);
    reads_[(*captured_)[k]] = memo.captured[k];
  }
}

CapturesIn::~CapturesIn() {
  for (std::size_t k = 0; k < saved_.size(); ++k) reads_[(*captured_)[k]] = saved_[k];
}

Memo SceneEvaluator::Impl::memo_of(const TrackEval& tr, const ClipEval& c, Memo::Kind kind) const {
  return {kind, std::uint32_t(&tr - tracks.data()), std::uint32_t(&c - tr.clips.data())};
}

bool SceneEvaluator::Impl::made(const Memo& m) const {
  // The step stage makes none: what it draws of one refuses it (step_stage_impl.h met_late_outline).
  if (m.of_outline()) return step_stage || outlines[m.track]->made[m.kind == Memo::Kind::Outline].load(std::memory_order_acquire);
  if (m.of_layer())
    return layouts[entry_at[m.track] + m.clip]->made[m.kind == Memo::Kind::Before].load(std::memory_order_acquire);
  const ClipMemo* memo = tracks[m.track].clips[m.clip].memo.get();
  return !memo || memo->made[std::size_t(m.kind)].load(std::memory_order_acquire);
}

void SceneEvaluator::Impl::ensure(const Memo& m) const {
  if (made(m)) return;
  // What `m` needs, transitively, made first, earliest needs first, from an explicit
  // stack: the stack holds a chain of any length (a long track of clips that start
  // from the one before, captures that reach back through other tracks), where a
  // computation calling the next would hold one frame per link. Each is then made
  // with its own needs already there.
  struct Frame {
    Memo memo;
    ClipGraph::Plan plan;
    std::size_t next = 0;
  };
  std::vector<Frame> stack;
  std::set<std::tuple<std::uint32_t, std::uint32_t, int>> seen;
  stack.push_back({m, clip_graph->plan(m)});
  while (!stack.empty()) {
    Frame& f = stack.back();
    const std::size_t own = f.plan.needs.size();
    const ClipGraph::Walk* walk = f.plan.walk.get();
    const std::size_t count = own + (walk && !walk->ensured.load(std::memory_order_acquire) ? walk->needs.size() : 0);
    if (f.next < count) {
      const Memo n = f.next < own ? f.plan.needs[f.next] : walk->needs[f.next - own];
      ++f.next;
      if (!made(n) && seen.insert({n.track, n.clip, int(n.kind)}).second) stack.push_back({n, clip_graph->plan(n)});
      continue;
    }
    const Memo done = f.memo;
    stack.pop_back();
    make(done);
  }
}

void SceneEvaluator::Impl::make(const Memo& m) const {
  // One of a node in a domain can need others of any domain at other instants, which no order made beforehand holds:
  // one thread at a time, and what is asked for while it is being made needs itself.
  std::unique_lock own(own_memos, std::defer_lock);
  if (!domains.empty()) {
    own.lock();
    const auto same = [&](const Memo& x) { return x.kind == m.kind && x.track == m.track && x.clip == m.clip; };
    if (std::any_of(making.begin(), making.end(), same)) {
      if (!circular) circular = m;
      if (m.kind == Memo::Kind::Capture) {  // no value of it, for whoever asked: every frame with it is refused (memos_hold)
        const TrackEval& tr = tracks[m.track];
        const ClipEval& c = tr.clips[m.clip];
        c.memo->captured.assign(captured_reads(tr, c).size(), std::numeric_limits<double>::quiet_NaN());
      }
      return;
    }
    making.push_back(m);
  }
  struct Made {
    std::vector<Memo>* making;
    ~Made() {
      if (making) making->pop_back();
    }
  } const done{domains.empty() ? nullptr : &making};
  auto once = [&](std::once_flag& flag, std::atomic<bool>& made, auto&& body) {
    std::call_once(flag, [&] {
      {
        std::lock_guard lock(taken.mutex);
        taken.memos.push_back(m);
      }
      body();
      made.store(true, std::memory_order_release);
    });
  };
  if (m.of_layer()) {
    LayoutMemo& memo = *layouts[entry_at[m.track] + m.clip];
    const bool before = m.kind == Memo::Kind::Before;
    once(before ? memo.before_once : memo.laid_once, memo.made[before],
         [&] { before ? make_before(m.track, m.clip) : make_layout(m.track, m.clip); });
    return;
  }
  if (m.of_outline()) {
    OutlineMemo& memo = *outlines[m.track];
    if (m.kind == Memo::Kind::Places)
      once(memo.places_once, memo.made[0], [&] { make_places(m.track); });
    else
      once(memo.once, memo.made[1], [&] { make_outline(m.track); });
    return;
  }
  const TrackEval& tr = tracks[m.track];
  const ClipEval& c = tr.clips[m.clip];
  ClipMemo& memo = *c.memo;
  std::atomic<bool>& made = memo.made[std::size_t(m.kind)];
  switch (m.kind) {
    case Memo::Kind::Start: once(memo.start_once, made, [&] { make_start(tr, c); }); return;
    case Memo::Kind::End:
      once(memo.end_once, made, [&] {
        if (c.kind == S::ClipContent::WarpClip)
          make_warp_end(tr, c);
        else
          make_end(tr, c);
      });
      return;
    case Memo::Kind::Capture: once(memo.capture_once, made, [&] { make_captures(tr, c); }); return;
    default: return;  // an outline's or a layer's, above
  }
}

void SceneEvaluator::Impl::take_in_force(const TrackEval& tr, const ClipEval* c, const StepScene& scene,
                                         const Activation& activation) const {
  if (!clip_graph) return;  // no read at all
  const std::uint32_t t = std::uint32_t(&tr - tracks.data());
  if (c)
    take_reads(clip_graph->clip(t, std::uint32_t(c - tr.clips.data())).live, scene, activation);
  else
    take_reads(clip_graph->tracks()[t].base_live, scene, activation);
}

void SceneEvaluator::Impl::ensure_needs(const ClipGraph::Plan& plan) const {
  for (const Memo& n : plan.needs) ensure(n);
  const ClipGraph::Walk* walk = plan.walk.get();
  if (walk && !walk->ensured.load(std::memory_order_acquire)) {  // a shared walk's needs, made once
    for (const Memo& n : walk->needs) ensure(n);
    std::lock_guard lock(taken.mutex);
    if (!walk->ensured.exchange(true, std::memory_order_acq_rel)) taken.walks.push_back(plan.walk);
  }
}

void SceneEvaluator::Impl::in_state(const Memo& m,
                                    const std::function<void(EvaluatedScene&, const Activation&)>& take) const {
  const ClipGraph::Plan plan = clip_graph->plan(m);
  ensure_needs(plan);
  const std::int64_t t = grid.frame_start(plan.leave.at);
  const ClipEval* const self = plan.leave.self ? &tracks[m.track].clips[m.clip] : nullptr;
  const Activation activation{t, self, plan.leave.steps};
  // At the instant of the node's own time, whatever shows it.
  const std::uint32_t domain = domains.empty() ? 0 : domain_of[m.of_outline() ? clip_graph->outlines()[m.track].node : tracks[m.track].node];
  // A state is the same for every computation that reads it where none leaves its reader out, or its reader, of positive
  // length, starts at the instant and is left out anyway (state 2 at the start of such clips).
  if ((!self || self->end > self->start) && domains.empty()) {
    // The instant's state, evaluated once for every computation that reads it while
    // it is kept: each runs the steps it needs that no earlier one ran. A few states
    // are kept, the latest used; one dropped is evaluated again when asked.
    std::shared_ptr<SharedState> st, dropped;
    {
      std::lock_guard lock(states.mutex);
      const std::pair<std::int64_t, bool> key{t, plan.leave.steps};
      auto it = std::find_if(states.kept.begin(), states.kept.end(), [&](const auto& k) { return k.first == key; });
      if (it != states.kept.end()) {
        st = it->second;
        states.kept.erase(it);
      } else {
        st = std::make_shared<SharedState>();
      }
      states.kept.insert(states.kept.begin(), {key, st});
      if (states.kept.size() > kSharedStates) {
        dropped = std::move(states.kept.back().second);
        states.kept.pop_back();
      }
    }
    if (dropped) recycle(std::move(dropped));
    const Activation independent{t, nullptr, plan.leave.steps};
    std::lock_guard lock(st->mutex);
    if (!st->scene) {
      st->scene = Lease::take(*this, t, {}, 0);
      {
        std::lock_guard pool(scratch.mutex);
        if (!scratch.free_done.empty()) {
          st->done = std::move(scratch.free_done.back());
          scratch.free_done.pop_back();
        }
      }
      if (st->done.empty()) st->done.assign(order.size(), 0);
    }
    if (plan.walk && st->complete.insert(plan.walk).second)
      for (std::uint32_t pos : *plan.walk->steps) {
        const std::int32_t s = order_of[pos];
        if (s < 0 || st->done[std::size_t(s)]) continue;
        st->done[std::size_t(s)] = 1;
        st->ran.push_back(std::uint32_t(s));
        run_step(*st->scene, std::size_t(s), t, independent);
      }
    take(*st->scene, independent);
    return;
  }
  Lease lease(*this, t, activation, domain);
  if (plan.walk)
    for (std::uint32_t pos : *plan.walk->steps) {
      const std::int32_t s = order_of[pos];
      if (s < 0) continue;  // a property evaluation drops: blank
      run_step(lease.scene(), std::size_t(s), t, activation);
      lease.touch(order[std::size_t(s)].node);
    }
  take(lease.scene(), activation);
}

namespace {
thread_local std::uint64_t t_instants_dropped = 0;
}  // namespace
std::uint64_t instants_dropped() { return t_instants_dropped; }

std::shared_ptr<const EvaluatedScene> SceneEvaluator::Impl::steps_at(std::int64_t t, const Activation& activation,
                                                                     std::vector<std::uint32_t> from, std::uint32_t domain) const {
  return run_at(t, activation, steps_of(std::move(from)), domain);
}

std::vector<std::uint32_t> SceneEvaluator::Impl::steps_of(std::vector<std::uint32_t> stack) const {
  const ReadGraph& graph = clip_graph->steps();
  std::vector<std::uint32_t> steps;
  {
    NodeMarks seen(graph.order.size());
    while (!stack.empty()) {
      const std::uint32_t s = stack.back();
      stack.pop_back();
      if (!seen.mark(s)) continue;
      if (order_of[s] >= 0) steps.push_back(std::uint32_t(order_of[s]));
      stack.insert(stack.end(), graph.waits[s].begin(), graph.waits[s].end());
    }
  }
  std::sort(steps.begin(), steps.end());
  return steps;
}

std::shared_ptr<const EvaluatedScene> SceneEvaluator::Impl::run_at(std::int64_t t, const Activation& activation,
                                                                   std::span<const std::uint32_t> steps, std::uint32_t domain) const {
  const auto lease = std::make_shared<Lease>(*this, t, activation, domain);
  const StepScene view(lease->scene());
  for (std::uint32_t s : steps) {
    lease->touch(order[s].node);
    run_step(view, s, t, activation);
  }
  return {lease, &lease->scene()};
}

ReadsAhead::InForce SceneEvaluator::Impl::in_force_at(const ReadsAhead& ahead, std::int64_t frame) const {
  ReadsAhead::InForce out;
  ClipGraph::Leave shown;
  shown.at = frame, shown.shows = true, shown.node = ahead.node;
  const auto walk = clip_graph->walk_of(ahead.reads, shown, Memo{});
  // A layout may be asked for while one is made, which may need a curve that has cuts of its own to ask for.
  out.given = std::ranges::none_of(walk->needs, [](const Memo& m) { return m.of_layer(); });
  const ReadGraph& graph = clip_graph->steps();
  for (std::uint32_t at : *walk->steps) {
    const EvalStep& step = graph.order[at];
    out.given = out.given && (step.kind == EvalStep::Kind::Property || step.kind == EvalStep::Kind::Transform) &&
                (domains.empty() || TimeDomains::holds(*this, domain_of[step.node], domain_of[ahead.node]));
    if (order_of[at] >= 0) out.steps.push_back(std::uint32_t(order_of[at]));
    const auto running = [&](std::int64_t start, std::int64_t end) {
      out.since = std::max(out.since, start), out.until = std::min(out.until, end);
      out.from = std::max(out.from, start), out.to = std::min(out.to, end);
    };
    if (step.kind == EvalStep::Kind::Transform) {
      // Where a layout places it (local_of): a pose is held as a clip's end is, the first from the start on, and a travel
      // runs as a clip does.
      const NodePrep& p = nodes[step.node];
      const auto trip = std::ranges::upper_bound(p.travels, frame, {}, &NodePrep::Travel::start);
      if (trip != p.travels.end()) out.to = std::min(out.to, trip->start);
      const bool travels = trip != p.travels.begin() && frame < std::prev(trip)->until;
      if (travels) running(std::prev(trip)->start, std::prev(trip)->until);
      else if (trip != p.travels.begin()) out.from = std::max(out.from, std::prev(trip)->until);
      for (std::size_t k = 1; k < p.layout.size(); ++k) {
        const std::int64_t pose = p.layout[k].first;
        if (frame < pose) {
          out.to = std::min(out.to, pose);
          break;
        }
        out.from = std::max(out.from, pose);
        if (!travels) out.since = std::max(out.since, pose);
      }
      continue;
    }
    const std::int32_t t = step.kind == EvalStep::Kind::Property ? clip_graph->track_of(step.node, step.property) : -1;
    if (t < 0) continue;
    const ClipGraph::Track& tr = clip_graph->tracks()[std::size_t(t)];
    const auto& clips = tr.clips;
    const ClipIndex::Selection on = tr.index.select(clips, frame, [](std::uint32_t) { return false; }, false);
    if (on.active >= 0) running(clips[std::size_t(on.active)].start, clips[std::size_t(on.active)].end);
    else if (on.held >= 0) out.since = std::max(out.since, clips[std::size_t(on.held)].end);
    // Where the track has another selection.
    const auto s = std::ranges::upper_bound(tr.index.by_start, frame, {}, [&](std::uint32_t k) { return clips[k].start; });
    if (s != tr.index.by_start.end()) out.to = std::min(out.to, clips[*s].start);
    if (s != tr.index.by_start.begin()) {
      const ClipGraph::Clip& last = clips[*std::prev(s)];
      out.from = std::max(out.from, last.end <= frame ? last.end : last.start);
    }
    const auto e = std::ranges::upper_bound(tr.index.by_end, frame, {}, [&](std::uint32_t k) { return clips[k].end; });
    if (e != tr.index.by_end.end()) out.to = std::min(out.to, clips[*e].end);
    if (e != tr.index.by_end.begin()) out.from = std::max(out.from, clips[*std::prev(e)].end);
    for (std::uint32_t k : tr.index.additive) {
      const ClipGraph::Clip& c = clips[k];
      if (frame < c.start) {
        out.to = std::min(out.to, c.start);
      } else if (frame < c.end) {
        running(c.start, c.end);
      } else {
        out.from = std::max(out.from, c.end);
        if (!c.released) out.since = std::max(out.since, c.end);  // a released one is gone, and says nothing
      }
    }
  }
  return out;
}

const ReadsAhead::InForce& SceneEvaluator::Impl::in_force(ReadsAhead& ahead, std::int64_t frame) const {
  auto in = std::ranges::find_if(ahead.in_force, [&](const auto& x) { return x.from <= frame && frame < x.to; });
  if (in == ahead.in_force.end()) in = keep_latest(ahead.in_force, runs_kept(), in_force_at(ahead, frame));
  in->used = ++ahead.uses;
  return *in;
}

std::optional<std::array<std::int64_t, 2>> SceneEvaluator::Impl::run_about(const SourcePrep::TimedCurve& curve, std::int64_t frame) const {
  std::int64_t since = 0, until = std::numeric_limits<std::int64_t>::max();
  if (curve.ahead) {
    const std::lock_guard one(curve.ahead->mutex);
    const ReadsAhead::InForce& in = in_force(*curve.ahead, frame);
    if (!in.given) return {};
    since = in.since, until = in.until;
  }
  const auto next = std::ranges::upper_bound(curve.turns, frame);
  if (next != curve.turns.begin()) since = std::max(since, *std::prev(next));
  if (next != curve.turns.end()) until = std::min(until, *next);
  return run_ends(frame, since, until);
}

std::shared_ptr<const ReadsAhead::Run> SceneEvaluator::Impl::run_of(ReadsAhead& ahead, std::int64_t frame,
                                                                    const std::array<std::int64_t, 2>& ends) const {
  const std::lock_guard one(ahead.mutex);
  auto kept = std::ranges::find_if(ahead.runs, [&](const auto& x) { return x.run->ends == ends; });
  if (kept == ahead.runs.end()) {
    const ReadsAhead::InForce& in = in_force(ahead, frame);
    auto run = std::make_shared<ReadsAhead::Run>();
    run->ends = ends;
    Activation activation;
    activation.as_of = grid.frame_start(frame);
    for (int k = 0; k < 2; ++k) {
      Lease lease(*this, ends[k], activation, domains.empty() ? 0 : domain_of[ahead.node]);
      const StepScene view(lease.scene());
      for (std::uint32_t s : in.steps) {
        lease.touch(order[s].node);
        run_step(view, s, ends[k], activation);
      }
      take_reads(ahead.reads, view, activation);
      for (std::uint32_t r : ahead.reads) run->values[k].push_back(view.reads[r]);
    }
    kept = keep_latest(ahead.runs, runs_kept(), {0, std::move(run)});
  }
  kept->used = ++ahead.uses;
  return kept->run;
}

void SceneEvaluator::Impl::recycle(std::shared_ptr<SharedState> st) const {
  // A state no longer kept, once no computation holds it: its scene back to the
  // free list.
  // Under its lock, so the last computation's writes are seen; another owner still
  // holding it keeps it (and it is freed with the last).
  std::lock_guard lock(st->mutex);
  if (st.use_count() != 1 || !st->scene) return;
  std::vector<std::uint32_t> touched;
  touched.reserve(st->ran.size());
  for (std::uint32_t s : st->ran) {
    touched.push_back(order[s].node);
    st->done[s] = 0;
  }
  Lease::give(*this, std::move(st->scene), touched);
  std::lock_guard pool(scratch.mutex);
  scratch.free_done.push_back(std::move(st->done));
}

void SceneEvaluator::Impl::forget_instants() {
  t_instants_dropped += taken.memos.size() + taken.walks.size();
  for (const Memo& m : taken.memos)
    if (m.of_outline())
      outlines[m.track] = std::make_shared<OutlineMemo>();
    else if (m.of_layer())
      layouts[entry_at[m.track] + m.clip] = std::make_shared<LayoutMemo>();
    else
      tracks[m.track].clips[m.clip].memo = std::make_shared<ClipMemo>();
  for (const auto& walk : taken.walks) walk->ensured.store(false, std::memory_order_release);
  taken.memos.clear();
  taken.walks.clear();
  for (const auto& curve : timed_curves) curve->kept.clear();
  for (const auto& ahead : reads_ahead) ahead->in_force.clear(), ahead->runs.clear();
  for (auto& kept = states.kept; !kept.empty();) {
    std::shared_ptr<SharedState> st = std::move(kept.back().second);
    kept.pop_back();
    recycle(std::move(st));
  }
}

// ------------------------------------------------------------------ how layers are laid out (package.fbs Node.world)

const LayoutMemo& SceneEvaluator::Impl::layout_of(std::uint32_t layer, std::uint32_t entry) const {
  ensure({Memo::Kind::Layout, layer, entry});
  return *layouts[entry_at[layer] + entry];
}

void SceneEvaluator::Impl::at_moment(const Memo& m, const std::function<void(EvaluatedScene&)>& take) const {
  const ClipGraph::Plan plan = clip_graph->plan(m);
  ensure_needs(plan);
  const std::int64_t t = grid.frame_start(plan.leave.at);
  const Activation activation = plan.leave.shows ? Activation{} : Activation{t, nullptr, plan.leave.steps};
  Lease lease(*this, t, activation, domains.empty() ? 0 : domain_of[layers[m.track].node]);  // at the layer's own time
  for (std::uint32_t pos : *plan.walk->steps)
    if (const std::int32_t s = order_of[pos]; s >= 0) {
      run_step(lease.scene(), std::size_t(s), t, activation);
      lease.touch(order[std::size_t(s)].node);
    }
  take(lease.scene());
}

void SceneEvaluator::Impl::make_before(std::uint32_t layer, std::uint32_t entry) const {
  at_moment({Memo::Kind::Before, layer, entry}, [&](EvaluatedScene& sc) {
    LayoutMemo& memo = *layouts[entry_at[layer] + entry];
    memo.before = sc.nodes[layers[layer].node][S::PropertyId::Distance][0];
    if (layers[layer].entries[entry - 1].plane != S::LayerPlane::Upright) memo.plane_before = on_plane(layer, entry - 1, sc, memo.fault_before);
  });
}

std::optional<OnPlane> SceneEvaluator::Impl::on_plane(std::uint32_t layer, std::uint32_t entry, const StepScene& scene, std::string& why) const {
  const LayoutMemo& memo = layout_of(layer, entry);
  if (!memo.fault.empty()) return why = "its entry " + std::to_string(entry + 1) + " is laid out nowhere: " + memo.fault, std::nullopt;
  const LayerPrep::Entry& e = layers[layer].entries[entry];
  if (!e.lies) {
    const EvaluatedNode& n = scene.node(layers[layer].node);
    const double distance = n[S::PropertyId::Distance][0];
    if (!(distance > 0 && std::isfinite(distance))) return why = distance_fault(distance), std::nullopt;
    return OnPlane{memo.laid.stands_on(distance, n[S::PropertyId::PlaneTurn]), layer, memo.laid.plane->place};
  }
  std::optional<OnPlane> now = under(e, scene, why);
  if (!now) return std::nullopt;
  now->place = memo.laid.plane->place;
  if (!carry(e, e.moment, memo.grounds, now->grounds, now->place, why)) return std::nullopt;
  return now;
}

bool SceneEvaluator::Impl::carry(const LayerPrep::Entry& e, std::int64_t since, std::span<const std::uint32_t> from,
                                 std::span<const std::uint32_t> to, std::optional<Homography>& place, std::string& why) const {
  if (!e.lies) return true;
  const std::uint32_t on = std::uint32_t(e.on);
  const std::vector<LayerPrep::Entry>& entries = layers[on].entries;
  const std::string ground = "its ground, node " + std::to_string(layers[on].node) + ", ";
  if (to[0] < from[0]) return why = ground + "is back at an entry from before the one on which it was laid", false;
  std::span<const std::uint32_t> had = from.subspan(1);
  for (std::uint32_t k = from[0];; ++k) {
    if (k == to[0]) return carry(entries[k], since, had, to.subspan(1), place, why);
    if (entries[k + 1].plane == S::LayerPlane::Upright) return why = ground + "was on no plane meanwhile", false;
    if (!entries[k + 1].apart.empty()) return why = ground + entries[k + 1].apart, false;
    if (entries[k + 1].moment <= since)
      return why = ground + "had its entry " + std::to_string(k + 2) + " at frame " + std::to_string(entries[k + 1].moment) + ", before it was laid on the one before that", false;
    const LayoutMemo& next = layout_of(on, k + 1);
    if (!next.plane_before) return why = ground + "was not there just before its entry " + std::to_string(k + 2) + ": " + next.fault_before, false;
    if (!carry(entries[k], since, had, next.plane_before->grounds, place, why)) return false;
    place = place && next.carried ? std::optional(after(*next.carried, *place)) : std::nullopt;
    had = next.grounds, since = entries[k + 1].moment;
  }
}

std::optional<OnPlane> SceneEvaluator::Impl::under(const LayerPrep::Entry& e, const StepScene& scene, std::string& why) const {
  const LayerPrep& g = layers[std::size_t(e.on)];
  const std::string ground = "its ground, node " + std::to_string(g.node) + ", ";
  const std::uint32_t choice = choice_of(std::uint32_t(e.on), scene.node(g.node)).value_or(0);
  if (choice == 0 || g.entries[choice - 1].plane == S::LayerPlane::Upright) return why = ground + "is on no plane then", std::nullopt;
  std::optional<OnPlane> now = on_plane(std::uint32_t(e.on), choice - 1, scene, why);
  if (!now) return why = ground + "is not there: " + why, std::nullopt;
  now->grounds.insert(now->grounds.begin(), choice - 1);
  return now;
}

void SceneEvaluator::Impl::make_layout(std::uint32_t layer, std::uint32_t entry) const {
  const LayerPrep::Entry& e = layers[layer].entries[entry];
  LayoutMemo& memo = *layouts[entry_at[layer] + entry];
  at_moment({Memo::Kind::Layout, layer, entry}, [&](EvaluatedScene& sc) {
    const std::optional<SeeingCamera> camera = seeing(sc, laid_eye, memo.fault);
    if (!camera) return;
    const double distance = sc.nodes[layers[layer].node][S::PropertyId::Distance][0];
    const auto stands = [&](S::Stands as, double at) {
      if (as != S::Stands::World || (at > 0 && std::isfinite(at))) return true;
      memo.fault = distance_fault(at);
      return false;
    };
    if (!e.lies && !stands(e.stands, distance)) return;
    std::optional<LayerMap> before;
    std::optional<Drawn> drawn;  // the same of one that was on a plane
    if (e.as_seen && entry == 0) before = camera->frame;
    if (e.as_seen && entry > 0) {
      const LayoutMemo& last = *layouts[entry_at[layer] + entry - 1];
      if (!last.fault.empty()) {
        memo.fault = "the entry before it, as which it begins, is laid out nowhere";
        return;
      }
      if (last.laid.plane) {
        if (!memo.plane_before || !memo.plane_before->place) {
          memo.fault = "the entry before it, as which it begins, " + (memo.plane_before ? std::string("shows nothing: its plane goes through the eye of its layout")
                                                                                       : "is on no plane then: " + memo.fault_before);
          return;
        }
        drawn = Drawn{after(see(memo.plane_before->plane, *camera), *memo.plane_before->place), last.laid.plane->width};
      } else if (stands(last.laid.stands, memo.before)) {
        before = eval::seen_by(last.laid, *camera, memo.before).map;
        if (last.laid.leans) drawn = Drawn{after(Homography::of(before->affine), last.laid.leans->seen), last.laid.leans->width};
      } else {
        return;
      }
    }
    if (e.plane == S::LayerPlane::Upright) {
      if (!drawn) {
        memo.laid = lay_out(e.stands, before, e.anchor, *camera, distance);
      } else if (e.stands != S::Stands::World) {
        memo.fault = "it begins as an entry on a plane is seen, and stands on none itself, nor in the world";
      } else if (std::optional<LaidOut> laid = lay_out(*drawn, e.anchor, *camera, distance)) {
        memo.laid = std::move(*laid);
      } else {
        memo.fault = "the entry before it, as which it begins, shows nothing of its anchor there, or is seen from its edge";
      }
      return;
    }
    if (before && !drawn) drawn = drawn_flat(*before);
    if (drawn && !(drawn->seen(e.anchor)[2] > 0)) {
      memo.fault = "its anchor lies behind the eye that saw it";
      return;
    }
    WorldPlane plane;
    if (e.lies) {
      const std::optional<OnPlane> ground = under(e, sc, memo.fault);
      if (!ground) return;
      memo.grounds = ground->grounds;
      if (e.plane == S::LayerPlane::InPlan && layers[std::size_t(e.on)].entries[memo.grounds[0]].plane != S::LayerPlane::InPlan) {
        memo.fault = "it lies in plan on node " + std::to_string(layers[std::size_t(e.on)].node) + ", whose drawing is no plan but as seen";
        return;
      }
      plane = ground->plane;
      memo.laid = lie_on_plane(e.plane, ground->place, drawn, e.anchor, *camera, plane);
    } else {
      const auto& turn = sc.nodes[layers[layer].node][S::PropertyId::PlaneTurn];
      memo.laid = lay_on_plane(e.plane, drawn, e.anchor, *camera, distance, turn);
      plane = memo.laid.stands_on(distance, turn);
    }
    if (layers[layer].ground && memo.plane_before) memo.carried = meet(plane, *camera, see(memo.plane_before->plane, *camera), 1);
  });
}

std::optional<SeeingCamera> SceneEvaluator::Impl::seeing(const StepScene& scene, const Viewer& eye, std::string& why) const {
  LayerMap frame;
  if (eye.group != kWorldFrame) {
    frame.affine = affine2(scene.node(eye.group).world);
    std::vector<std::uint32_t> up;  // the group's inherited stroke scale, from the root down as its Paint step has it
    for (std::int32_t m = std::int32_t(eye.group); m >= 0; m = nodes[std::size_t(m)].parent) up.push_back(std::uint32_t(m));
    frame.stroke = scene.node(up.back())[S::PropertyId::StrokeScale][0];
    for (std::size_t k = up.size() - 1; k-- > 0;) frame.stroke *= scene.node(up[k])[S::PropertyId::StrokeScale][0];
  }
  const S::Camera* camera = eye.camera < nodes.size() ? pkg->composition()->nodes()->Get(eye.camera)->kind_as_Camera() : nullptr;
  const double distance = camera ? camera->frame_distance() : frame_distance;
  if (!in_world) return SeeingCamera::flat(frame, distance, why);
  const EvaluatedNode& c = scene.node(eye.camera);
  const auto& shift = c[S::PropertyId::LensShift];
  return SeeingCamera::of(c.world, c[S::PropertyId::VerticalFov][0], {shift[0], shift[1]}, distance, eye.height, frame, why);
}

std::optional<std::uint32_t> SceneEvaluator::Impl::choice_of(std::uint32_t layer, const EvaluatedNode& n) const {
  const double v = n[S::PropertyId::WorldChoice][0];
  if (!(v >= 0 && v <= double(layers[layer].entries.size()) && v == std::floor(v))) return std::nullopt;
  return std::uint32_t(v);
}

std::array<double, 10> SceneEvaluator::Impl::seen(std::uint32_t node, std::uint32_t through, const StepScene& scene) const {
  std::array<double, 10> out;
  out.fill(std::numeric_limits<double>::quiet_NaN());
  std::string why;
  const std::optional<SeeingCamera> now = seeing(scene, asked_of(*pkg->composition(), through), why);
  if (!now || (!masked.empty() && masked[node])) return out;
  const auto is = [&](const std::array<double, 6>& map, double z) {
    std::copy(map.begin(), map.end(), out.begin());
    out[6] = z, out[7] = out[8] = 0, out[9] = 1;
    return out;
  };
  std::int32_t layer = layer_holding(*pkg->composition(), node);
  if (layer >= 0) node = std::uint32_t(layer), layer = clip_graph->layer_of(node);
  const std::optional<std::uint32_t> choice = layer < 0 ? 0 : choice_of(std::uint32_t(layer), scene.node(node));
  if (!choice) return out;
  if (*choice == 0) return is(now->frame.affine, now->frame_plane());
  const LayoutMemo& memo = layout_of(std::uint32_t(layer), *choice - 1);
  if (memo.laid.plane) {
    const std::optional<OnPlane> on = on_plane(std::uint32_t(layer), *choice - 1, scene, why);
    if (!on || !on->place) return out;
    const Homography h = after(see(on->plane, *now), *on->place);
    for (std::size_t c = 0; c < 3; ++c) out[2 * c] = h.m[3 * c], out[2 * c + 1] = h.m[3 * c + 1], out[7 + c] = h.m[3 * c + 2];
    out[6] = h(memo.laid.anchor)[2] / (*on->place)(memo.laid.anchor)[2];
    return out;
  }
  const double distance = scene.node(node)[S::PropertyId::Distance][0];
  if (!memo.fault.empty() || (memo.laid.stands == S::Stands::World && !(distance > 0))) return out;
  const SeenAt at = eval::seen_by(memo.laid, *now, distance);
  if (memo.laid.leans) {
    const Homography h = after(Homography::of(at.map.affine), memo.laid.leans->seen);
    for (std::size_t c = 0; c < 3; ++c) out[2 * c] = h.m[3 * c], out[2 * c + 1] = h.m[3 * c + 1], out[7 + c] = h.m[3 * c + 2];
    out[6] = at.z;
    return out;
  }
  return is(at.map.affine, at.z);
}

std::optional<std::array<SceneEvaluator::Impl::Lying, 2>> SceneEvaluator::Impl::lying(std::uint32_t lamp, std::uint32_t part, const StepScene& scene,
                                                                                      const Activation& activation, bool sheet) const {
  const S::Composition& comp = *pkg->composition();
  const auto side = [&](std::uint32_t n, bool is_lamp) -> std::optional<Lying> {
    Lying s;
    s.space = layout_space(comp, n);
    s.own = affine2(relative(scene, n, s.space, activation));
    s.layer = layer_holding(comp, n);
    if (!masked.empty() && (masked[n] || (s.layer >= 0 && masked[std::size_t(s.layer)]))) return std::nullopt;
    if (s.space == kWorldFrame && view_group != kWorldFrame) s.stands = S::Stands::Fixed;
    if (s.layer < 0) return s;
    const EvaluatedNode& l = scene.node(std::uint32_t(s.layer));
    const std::uint32_t k = std::uint32_t(clip_graph->layer_of(std::uint32_t(s.layer)));
    const std::uint32_t choice = choice_of(k, l).value_or(0);  // one shown with none is refused by its frame (FrameLayers)
    if (choice == 0) return s;
    const LayoutMemo& memo = layout_of(k, choice - 1);
    if (!memo.fault.empty()) return std::nullopt;
    s.stands = memo.laid.stands;
    if (!memo.laid.plane) return s.plane = laid_plane(memo.laid, l[S::PropertyId::Distance][0]), s;
    std::string why;
    const std::optional<OnPlane> on = on_plane(k, choice - 1, scene, why);
    if (!on || !on->place) return std::nullopt;
    // Each by its own place on the plane, but a part drawn as seen, which is lit as the card at its anchor.
    const bool plan = layers[k].entries[choice - 1].plane == S::LayerPlane::InPlan;
    s.plane = laid_plane(memo.laid, on->plane, *on->place, plan, plan || is_lamp ? Vec2d{s.own[4], s.own[5]} : memo.laid.anchor);
    if (plan && !is_lamp) s.on_plan = std::array{picture_of(memo.laid), s.plane};
    return s;
  };
  std::optional<Lying> from = side(lamp, !sheet), to = side(part, false);
  if (!from || !to) return std::nullopt;
  if (from->stands != to->stands) from->plane = to->plane = {};  // each as its layout has it, on one plane
  return std::array{*from, *to};
}

std::optional<std::array<SceneEvaluator::Impl::Lying, 2>> SceneEvaluator::Impl::two_of(std::uint32_t n, std::uint32_t part, std::optional<std::array<std::uint32_t, 2>> under,
                                                                                       const StepScene& scene) const {
  if (!under) return lying(n, part, scene, {});
  std::array<Lying, 2> two;  // on one plane, whatever moves it
  const std::array<std::uint32_t, 2> of{n, part};
  for (std::size_t k = 0; k < 2; ++k) two[k].space = (*under)[k], two[k].own = affine2(relative(scene, of[k], (*under)[k], {}));
  return two;
}

SceneEvaluator::Impl::CasterIn SceneEvaluator::Impl::caster_in(std::uint32_t caster, std::uint32_t part, std::optional<std::array<std::uint32_t, 2>> under,
                                                               const StepScene& scene) const {
  const auto two = two_of(caster, part, under, scene);
  if (!two) return {.height = std::nan("")};
  const auto& [from, to] = *two;
  const auto place = [&](double x, double y) {
    const auto& o = from.own;
    return place_between(from.plane, {o[0] * x + o[2] * y + o[4], o[1] * x + o[3] * y + o[5]}, 0, to.plane, to.own);
  };
  const auto at = place_by(*two, caster, scene, {}), zero = place(0, 0), x = place(1, 0), y = place(0, 1);
  // The space above it, by itself: its own size may be nothing.
  std::array<double, 6> above{1, 0, 0, 1, 0, 0};
  double own = 1;
  if (caster == from.space) {  // which holds the part
    const auto m = affine2(local_in(scene, caster, {}));
    own = std::sqrt(std::fabs(m[0] * m[3] - m[1] * m[2]));
  } else if (const std::uint32_t up = std::uint32_t(nodes[caster].parent); up != from.space) {
    above = affine2(relative(scene, up, from.space, {}));
  }
  return {{x[0] - zero[0], x[1] - zero[1], y[0] - zero[0], y[1] - zero[1], at[0], at[1]}, at[2], size_between(from.plane, above, to.plane, to.own) / own};
}

SceneEvaluator::Impl::LampIn SceneEvaluator::Impl::lamp_in(std::uint32_t lamp, bool far, std::uint32_t part, std::optional<std::array<std::uint32_t, 2>> under,
                                                           const StepScene& scene) const {
  auto two = two_of(lamp, part, under, scene);
  if (!two) return {{std::nan(""), std::nan(""), std::nan("")}};
  auto& [from, to] = *two;
  if (!far) return {place_by(*two, lamp, scene, {}), size_between(from.plane, from.own, to.plane, to.own)};
  // Said of the picture and not of the world, it is as its layout's eye has it, however a plan lies there.
  if (from.stands != to.stands && to.on_plan) from.plane = (*to.on_plan)[0], to.plane = (*to.on_plan)[1];
  // The direction is in the coordinates of whom the lamp lies under.
  const std::uint32_t up = std::uint32_t(nodes[lamp].parent);
  const std::array<double, 6> above = up == from.space || lamp == from.space ? std::array<double, 6>{1, 0, 0, 1, 0, 0} : affine2(relative(scene, up, from.space, {}));
  const auto& d = scene.node(lamp)[S::PropertyId::Translation];
  return {direction_between(from.plane, above, {d[0], d[1], d[2]}, to.plane, to.own)};
}

std::optional<SceneEvaluator::Impl::LampStands> SceneEvaluator::Impl::lamp_stands(std::uint32_t lamp, const StepScene& scene) const {
  const auto two = lying(lamp, lamp, scene, {});
  if (!two || (*two)[0].stands != S::Stands::World) return std::nullopt;
  Lying from = (*two)[0], world;  // the world's own axes, as a part that lies there
  world.own = {1, 0, 0, 1, 0, 0};
  if (pkg->composition()->nodes()->Get(lamp)->kind_as_FormLamp()->kind() == S::FormLampKind::Near)
    return LampStands{place_by({from, world}, lamp, scene, {}), size_between(from.plane, from.own, world.plane, world.own)};
  const std::uint32_t k = std::uint32_t(clip_graph->layer_of(std::uint32_t(from.layer))), up = std::uint32_t(nodes[lamp].parent);
  from.plane = picture_of(layout_of(k, choice_of(k, scene.node(std::uint32_t(from.layer))).value_or(0) - 1).laid);
  const std::array<double, 6> above = up == from.space || lamp == from.space ? std::array<double, 6>{1, 0, 0, 1, 0, 0} : affine2(relative(scene, up, from.space, {}));
  const auto& d = scene.node(lamp)[S::PropertyId::Translation];
  return LampStands{direction_between(from.plane, above, {d[0], d[1], d[2]}, world.plane, world.own), 1};
}

std::optional<std::array<Vec3d, 4>> SceneEvaluator::Impl::room_in(std::uint32_t part, std::uint32_t sheet, const StepScene& scene) const {
  const auto two = lying(sheet, part, scene, {}, true);
  return two ? std::optional(space_between((*two)[1].plane, (*two)[1].own, (*two)[0].plane, (*two)[0].own)) : std::nullopt;
}

std::array<double, 3> SceneEvaluator::Impl::place_in(std::uint32_t lamp, std::uint32_t part, const StepScene& scene,
                                                     const Activation& activation) const {
  const auto two = lying(lamp, part, scene, activation);
  return two ? place_by(*two, lamp, scene, activation) : std::array<double, 3>{std::nan(""), std::nan(""), std::nan("")};
}

std::array<double, 3> SceneEvaluator::Impl::place_by(const std::array<Lying, 2>& two, std::uint32_t lamp, const StepScene& scene,
                                                     const Activation& activation) const {
  const auto& [from, to] = two;
  // The lamp's own height over its layout: what each node adds, in the units of the one above it.
  double height = 0;
  bool below = true;  // its layer
  for (std::int32_t m = std::int32_t(lamp); m >= 0 && std::uint32_t(m) != from.space; m = nodes[std::size_t(m)].parent) {
    const Mat4 local = local_in(scene, std::uint32_t(m), activation);
    const bool layer = m == from.layer;
    // The layer's own z counts of a lamp that is the layer itself; nothing above it does.
    height = height * std::sqrt(std::fabs(local[0] * local[5] - local[1] * local[4])) +
             (below && (!layer || std::uint32_t(m) == lamp) ? local[14] : 0);
    below = below && !layer;
  }
  return place_between(from.plane, {from.own[4], from.own[5]}, height, to.plane, to.own);
}

bool SceneEvaluator::Impl::check_layouts(ir::Diagnostics& d) {
  bool ok = true;
  const auto choice_at = [&](std::uint32_t l, std::int64_t frame) {
    const std::vector<std::uint32_t> at{clip_graph->steps().position[step_index(layers[l].node, EvalStep::Kind::Property, S::PropertyId::WorldChoice)]};
    return steps_at(grid.frame_start(frame), {}, at, domains.empty() ? 0 : domain_of[layers[l].node])->nodes[layers[l].node][S::PropertyId::WorldChoice][0];
  };
  for (std::uint32_t l = 0; l < layers.size(); ++l)
    for (std::uint32_t k = 1; layers[l].ground && k < layers[l].entries.size(); ++k) {
      LayerPrep::Entry& e = layers[l].entries[k];
      if (e.plane == S::LayerPlane::Upright || e.moment <= 0) continue;  // nothing was laid down before the first frame
      const double before = choice_at(l, e.moment - 1), then = choice_at(l, e.moment);
      if (before != double(k) || then != double(k + 1))
        e.apart = "went to its entry " + std::to_string(k + 1) + " by choice " + std::to_string(before) + " and then " + std::to_string(then) + " about frame " +
                  std::to_string(e.moment) + ", and not from the one before it right to it";
    }
  for (std::uint32_t l = 0; l < layers.size(); ++l) {
    const S::Node& n = *pkg->composition()->nodes()->Get(layers[l].node);
    for (std::uint32_t k = 0; k < layers[l].entries.size(); ++k) {
      const LayerPrep::Entry& e = layers[l].entries[k];
      const auto refuse = [&](const std::string& what) {
        ir::Diagnostic& x = d.add(ir::code("LAYER_INVALID"), "entry " + std::to_string(k + 1) + " of node " + std::to_string(layers[l].node) +
                                                                 ", laid out at frame " + std::to_string(e.moment) + ": " + what);
        x.node_id = n.id();
        x.time_start = grid.frame_start(e.moment);
        if (const auto* p = n.provenance()) {
          if (p->file()) x.file = p->file()->str();
          x.line = p->line();
        }
        ok = false;
      };
      if (const LayoutMemo& memo = layout_of(l, k); !memo.fault.empty()) refuse(memo.fault);
      if (!e.as_seen || e.moment <= 0) continue;
      if (const double v = choice_at(l, e.moment - 1); v != double(k))
        refuse("it begins as the one before it is seen, but the frame before shows it by choice " + std::to_string(v) + " and not " + std::to_string(k));
    }
  }
  return memos_hold(d) && ok;
}

const Vec4& SceneEvaluator::Impl::start_of(const TrackEval& tr, const ClipEval& c) const {
  if (!c.memo) return c.start_value;
  ensure(memo_of(tr, c, Memo::Kind::Start));
  return c.memo->start;
}

const Vec4& SceneEvaluator::Impl::end_of(const TrackEval& tr, const ClipEval& c) const {
  if (!c.memo) return c.end_value;
  ensure(memo_of(tr, c, Memo::Kind::End));
  return c.memo->end;
}

bool SceneEvaluator::Impl::never_opaque(std::uint32_t node) const {
  for (std::int32_t i = std::int32_t(node); i >= 0; i = takes_room(nodes[std::size_t(i)].part) ? nodes[std::size_t(i)].parent : -1) {
    const NodePrep& p = nodes[std::size_t(i)];
    const auto below = [](double v) { return float(v) < 1; };
    const ValueSource& base = p.base[std::size_t(S::PropertyId::Opacity)];
    const std::int32_t track = p.track[std::size_t(S::PropertyId::Opacity)];
    if (base.program || !below(base.values[0])) continue;
    if (track < 0) return true;
    const TrackEval& tr = tracks[std::size_t(track)];
    if (tr.index.additive.empty() && std::ranges::all_of(tr.clips, [&](const ClipEval& c) {
          return c.kind != S::ClipContent::ExprClip && below(end_of(tr, c)[0]) && (c.kind != S::ClipContent::Tween || c.from_current || (!c.from.program && below(c.from.values[0])));
        }))
      return true;
  }
  return false;
}

const ClipMemo& SceneEvaluator::Impl::captures_of(const TrackEval& tr, const ClipEval& c) const {
  ensure(memo_of(tr, c, Memo::Kind::Capture));
  return *c.memo;
}

bool SceneEvaluator::Impl::needed(const Memo& m) const {
  std::call_once(needed_once, [&] {
    auto key = [](const Memo& x) { return std::tuple(x.track, x.clip, int(x.kind)); };
    std::vector<Memo> stack;
    auto add = [&](const Memo& x) {
      if (needed_memos.insert(key(x)).second) stack.push_back(x);
    };
    // What the states of every instant select, by track_value's rule
    // (ClipIndex::select): the running absolute clip's Start and Capture, else the
    // held one's End; and each additive clip's Start and Capture while it runs, its
    // End after it unless released. The selection changes only where a clip starts or
    // ends (a released one's end included), so the three states of each such instant
    // see every selection: between two of them it is that of the earlier one's S3.
    for (std::uint32_t t = 0; t < tracks.size(); ++t) {
      const TrackEval& tr = tracks[t];
      // The warps of a node that chooses count one drawing at a time: any of them may.
      const bool by_drawing = tr.property == S::PropertyId::Geometry && nodes[tr.node].chooses;
      auto runs = [&](std::uint32_t k) {
        if (tracks[t].clips[k].starts_current) add({Memo::Kind::Start, t, k});
        if (clip_graph && clip_graph->clip(t, k).captures()) add({Memo::Kind::Capture, t, k});
      };
      std::vector<std::int64_t> instants;
      for (std::uint32_t k = 0; k < tr.clips.size(); ++k) {
        const ClipEval& c = tr.clips[k];
        instants.push_back(c.start);
        instants.push_back(c.end);
        if (c.absolute && !by_drawing) continue;
        if (c.end > c.start) runs(k);
        if (!c.released) add({Memo::Kind::End, t, k});
      }
      std::sort(instants.begin(), instants.end());
      instants.erase(std::unique(instants.begin(), instants.end()), instants.end());
      for (std::int64_t at : instants)
        for (int state = 0; state < 3; ++state) {
          const Activation a = state == 2 ? Activation{} : Activation{at, nullptr, state == 0};
          const ClipIndex::Selection sel =
              tr.index.select(tr.clips, at, [&](std::uint32_t x) { return a.leaves_out(tr.clips[x]); });
          if (sel.active >= 0)
            runs(std::uint32_t(sel.active));
          else if (sel.held >= 0)
            add({Memo::Kind::End, t, std::uint32_t(sel.held)});
        }
    }
    // And what computing those needs, transitively.
    while (!stack.empty()) {
      const Memo x = stack.back();
      stack.pop_back();
      if (clip_graph) {
        const ClipGraph::Plan plan = clip_graph->plan(x);
        for (const Memo& n : plan.needs) add(n);
        if (plan.walk)
          for (const Memo& n : plan.walk->needs) add(n);
      } else if (const ClipEval& c = tracks[x.track].clips[x.clip]; x.kind == Memo::Kind::Start && c.pred >= 0) {
        add({Memo::Kind::End, x.track, std::uint32_t(c.pred)});
      } else if (x.kind == Memo::Kind::End && c.starts_current) {
        add({Memo::Kind::Start, x.track, x.clip});
      }
    }
  });
  return needed_memos.count(std::tuple(m.track, m.clip, int(m.kind))) > 0;
}

std::optional<ClipMemoValue> SceneEvaluator::clip_memo(const Memo& m, ir::Diagnostics& diagnostics) const {
  const Impl& e = *impl_;
  if (!m.of_clip() || m.track >= e.tracks.size() || m.clip >= e.tracks[m.track].clips.size() || !e.needed(m)) return std::nullopt;
  const TrackEval& tr = e.tracks[m.track];
  const ClipEval& c = tr.clips[m.clip];
  if (!e.unbaked.empty()) {  // a value that reaches a missing bake is NaN: refused, not given
    const std::uint32_t node[1] = {tr.node};
    if (!e.missing_bakes(node, diagnostics)) return std::nullopt;
  }
  const bool warp = c.kind == S::ClipContent::WarpClip;
  ClipMemoValue out;
  auto value = [&](const Vec4& v) { out.values.assign(v.begin(), v.begin() + tr.components); };
  switch (m.kind) {
    case Memo::Kind::Start:
      value(e.start_of(tr, c));
      return out;
    case Memo::Kind::End:
      if (warp)
        out.geometry = e.warp_end(tr, c);
      else
        value(e.end_of(tr, c));
      return out;
    case Memo::Kind::Capture: {
      const ClipMemo& memo = e.captures_of(tr, c);
      out.values = memo.captured;
      if (warp) {
        out.geometry = memo.warp_start;
        out.frame = memo.warp_frame;
      }
      return out;
    }
    default: return std::nullopt;
  }
}

std::shared_ptr<const EvaluatedPath> SceneEvaluator::Impl::warp_end(const TrackEval& tr, const ClipEval& c) const {
  ensure(memo_of(tr, c, Memo::Kind::End));
  return c.memo->warp_end;
}

void SceneEvaluator::Impl::make_start(const TrackEval& tr, const ClipEval& c) const {
  if (c.pred >= 0) {
    c.memo->start = end_of(tr, tr.clips[std::size_t(c.pred)]);
    return;
  }
  // The base value at the clip's start, its live reads taken in state 2.
  in_state(memo_of(tr, c, Memo::Kind::Start), [&](EvaluatedScene& sc, const Activation& activation) {
    take_in_force(tr, nullptr, sc, activation);
    base_value(tr.node, tr.property, c.start, sc, c.memo->start);
  });
}

void SceneEvaluator::Impl::make_end(const TrackEval& tr, const ClipEval& c) const {
  if (c.store >= 0) {  // a StepClip in the step stage: its sample N, once written
    step_value(tr, c, c.end - c.start, std::span<double>(c.memo->end.data(), tr.components));
    return;
  }
  // At the clip's end, from its start and captures, its own live reads taken in
  // state 1 there (a step's in state 2).
  const Vec4 start = c.starts_current ? start_of(tr, c) : Vec4{};
  in_state(memo_of(tr, c, Memo::Kind::End), [&](EvaluatedScene& sc, const Activation& activation) {
    take_in_force(tr, &c, sc, activation);
    const CapturesIn in(*this, tr, c, sc.reads);
    end_value_of(tr, c, start, sc.reads, c.memo->end);
  });
}

void SceneEvaluator::Impl::make_captures(const TrackEval& tr, const ClipEval& c) const {
  // At the clip's start, in state 2.
  in_state(memo_of(tr, c, Memo::Kind::Capture), [&](EvaluatedScene& sc, const Activation& activation) {
    const std::vector<std::uint32_t>& captured = captured_reads(tr, c);
    take_reads(captured, sc, activation);
    c.memo->captured.clear();
    for (std::uint32_t r : captured) c.memo->captured.push_back(sc.reads[r]);
    if (c.kind == S::ClipContent::WarpClip) {  // its node's points then, and their frame
      EvaluatedNode n = as_drawing(sc, tr.node, kShown, activation);
      draw(sc, n, tr.node, activation, false);
      const auto k = nodes[tr.node].chosen(n);
      c.memo->warp_drawing = k ? std::int32_t(*k) : kNothing;
      c.memo->warp_start = points_of(n, tr.node);
      c.memo->warp_frame = embedding_frame(*this, sc, tr.node, activation);
    }
  });
}

std::int32_t SceneEvaluator::Impl::warp_drawing(const TrackEval& tr, const ClipEval& c) const {
  const auto& known = clip_graph->clip(std::uint32_t(&tr - tracks.data()), std::uint32_t(&c - tr.clips.data())).drawing;
  return known ? *known : captures_of(tr, c).warp_drawing;
}

std::shared_ptr<const EvaluatedPath> SceneEvaluator::Impl::fixed_warp(const TrackEval& tr, const ClipEval& c) const {
  // C3 AD8's constant-input realization: a map that is the same over the clip
  // (ClipEval::warp_fixed) is realized once, not at every shutter step. It is exact, not
  // an approximation: a step's points are the map applied to the start points and frame
  // the clip captured once, and such a map reads nothing that differs between steps (not
  // its progress, time or a live read; a captured read is taken once at the clip's start), so
  // every step computes the same operations on the same numbers, bit for bit. The memo is
  // this evaluator's.
  //
  // From the captures alone: no state of the scene at the clip's end is evaluated, since
  // the map reads nothing live there. A computation that already holds an instant's
  // shared state (a capture running this node's geometry) can therefore take it without
  // asking for another instant's state, which could drop the one it holds.
  const ClipMemo& captures = captures_of(tr, c);
  std::call_once(c.memo->fixed_once, [&] {
    // The map reads only its captures, each by its place in the package's reads: a table
    // that reaches the last of them holds their values while the map runs, and a clip that
    // captures nothing needs none. Not one value per read of the package, for every clip.
    const std::vector<std::uint32_t>& captured = captured_reads(tr, c);
    std::vector<double> reads(captured.empty() ? 0 : std::size_t(*std::max_element(captured.begin(), captured.end())) + 1);
    c.memo->warp_fixed = warp(*this, tr, c, captures, 1.0, c.end, reads);
  });
  return c.memo->warp_fixed;
}

void SceneEvaluator::Impl::make_warp_end(const TrackEval& tr, const ClipEval& c) const {
  if (c.warp_fixed) {  // the same path while the clip runs and while it holds
    c.memo->warp_end = fixed_warp(tr, c);
    return;
  }
  // The map at progress 1, its live reads taken in state 1 at the clip's end.
  const ClipMemo& captures = captures_of(tr, c);
  in_state(memo_of(tr, c, Memo::Kind::End), [&](EvaluatedScene& sc, const Activation& activation) {
    take_in_force(tr, &c, sc, activation);
    c.memo->warp_end = warp(*this, tr, c, captures, 1.0, c.end, sc.reads);
  });
}

const std::vector<std::uint32_t>& SceneEvaluator::Impl::captured_reads(const TrackEval& tr, const ClipEval& c) const {
  static const std::vector<std::uint32_t> none;
  if (!c.memo || !clip_graph) return none;
  const Memo m = memo_of(tr, c, Memo::Kind::Capture);
  return clip_graph->clip(m.track, m.clip).captured;
}

std::shared_ptr<const EvaluatedPath> SceneEvaluator::Impl::warp_at(const TrackEval& tr, const ClipEval& c,
                                                                   std::int64_t t, const StepScene& scene,
                                                                   const Activation& activation) const {
  if (c.warp_fixed) return fixed_warp(tr, c);
  const ClipMemo& memo = captures_of(tr, c);
  take_in_force(tr, &c, scene, activation);
  return warp(*this, tr, c, memo, double(t - c.start) / double(c.end - c.start), t, scene.reads);
}

}  // namespace palladion::eval
