#include "palladion/eval/tracks.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>

#include "palladion/eval/captures.h"
#include "palladion/eval/expr_graph.h"
#include "palladion/eval/properties.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/time.h"
#include "equal_steps.h"

namespace palladion::eval {

namespace {

namespace S = palladion::schema;

struct Span {
  std::int64_t start, end;
  bool empty() const { return start == end; }
};

class Resolver {
 public:
  Resolver(const S::ScenePackage& pkg, std::span<const S::SolvedInterval> solved, ir::Diagnostics& d)
      : pkg_(pkg), comp_(*pkg.composition()), solved_(solved), d_(d),
        grid_(pkg.frame_rate()->num(), pkg.frame_rate()->den()), equal_(comp_) {}

  std::optional<std::vector<Predecessor>> run();
  bool check_structure();
  /// The external StepClips and the heartbeat, as a whole (check_structure).
  bool external_whole(bool traced_steps,
                      const std::optional<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>>& external_order);

 private:
  const S::Track& track(std::uint32_t t) const { return *comp_.tracks()->Get(t); }
  const S::Clip& clip(std::uint32_t t, std::uint32_t c) const { return *track(t).clips()->Get(c); }
  Span span(std::uint32_t t, std::uint32_t c) const {
    const S::SolvedInterval& s = solved_[clip(t, c).interval()];
    return {s.start(), s.end()};
  }
  bool absolute(std::uint32_t t, std::uint32_t c) const { return clip(t, c).mode() == S::ClipMode::Absolute; }
  /// An absolute clip that holds its end value: not released (Clip.release).
  bool holds(std::uint32_t t, std::uint32_t c) const { return absolute(t, c) && !clip(t, c).release(); }
  /// Whether the clip starts from the current value: a Tween from from_current(), a
  /// Spring, a ProgressClip (C3 AD7) or a StepClip (C3 AD13).
  bool reads_current(const S::Clip& c) const {
    if (c.content_type() == S::ClipContent::Spring || c.content_type() == S::ClipContent::ProgressClip ||
        c.content_type() == S::ClipContent::StepClip)
      return true;
    const auto* tw = c.content_as_Tween();
    return tw && tw->from_type() == S::Value::FromCurrent;
  }

  ir::Diagnostic& add(const ir::DiagnosticCode& code, std::uint32_t t, std::uint32_t c, std::string message);
  bool invalid(std::uint32_t t, std::int64_t c, const std::string& what);
  std::string where(std::uint32_t t, std::uint32_t c) const;
  std::string subject(std::uint32_t t) const;

  bool check_value(std::uint32_t t, std::uint32_t c, S::Value type, const void* value, const char* what);
  bool node_invalid(std::uint32_t node, const std::string& what);
  void conflicts(std::uint32_t t);
  void zero_length_releases(std::uint32_t t);
  void zero_length_steps(std::uint32_t t);
  /// RUNTIME_INPUT_IN_BAKED_SINK for each resolved clip of `kind` whose start value
  /// depends on a runtime input (`facts_`'s binding times), naming the clip as `name`.
  void baked_starts(std::span<const Predecessor> resolved, S::ClipContent kind, const std::string& name);
  /// BAKE_INPUT_UNAVAILABLE for each resolved Spring that starts from a StepClip's end,
  /// directly or through clips that start from the current value (C3 AD13): springs are
  /// baked before step clips.
  void springs_from_steps(std::span<const Predecessor> resolved);
  /// The predecessor, -1 for the base value, or nothing (reported) when ambiguous.
  std::optional<std::int32_t> predecessor(std::uint32_t t, std::uint32_t c);
  void held_ambiguity(std::uint32_t t);
  /// The runtime input a clip's end value depends on, through its own values and its
  /// predecessors', or nothing.
  std::optional<std::uint32_t> input_of_end(std::uint32_t t, std::int32_t c);
  std::optional<std::uint32_t> input_of(S::Value type, const void* value);
  std::optional<std::uint32_t> input_of_nodes(std::span<const std::uint32_t> nodes);
  /// input_of's result for a runtime input reached only through what a value reads of
  /// another node (facts through reads), which names no slot.
  static constexpr std::uint32_t kThroughReads = 0xFFFFFFFFu;

  const S::ScenePackage& pkg_;
  const S::Composition& comp_;
  std::span<const S::SolvedInterval> solved_;
  ir::Diagnostics& d_;
  FrameGrid grid_;
  EqualSteps equal_;
  Graph graph_;
  std::vector<NodeFacts> facts_;
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::int32_t> resolved_;
  std::map<std::pair<std::uint32_t, std::int32_t>, std::optional<std::uint32_t>> taint_;
};

std::string Resolver::where(std::uint32_t t, std::uint32_t c) const {
  const S::Clip& cl = clip(t, c);
  std::string s = "the clip";
  if (const auto* p = cl.provenance(); p && p->file()) s += " at " + p->file()->str() + ":" + std::to_string(p->line());
  const Span sp = span(t, c);
  s += " [" + std::to_string(sp.start) + ", " + std::to_string(sp.end) + ")";
  return s;
}

std::string Resolver::subject(std::uint32_t t) const {
  const S::Track& tr = track(t);
  const S::Node& n = *comp_.nodes()->Get(tr.node());
  std::string s = n.type_name() ? n.type_name()->str() : "node";
  if (n.key()) s += "[" + n.key()->str() + "]";
  const PropertyInfo* info = property_info(tr.property());
  s += "." + std::string(info ? info->name : "?");
  if (const auto* p = n.provenance(); p && p->file())
    s += " (the node at " + p->file()->str() + ":" + std::to_string(p->line()) + ")";
  return s;
}

ir::Diagnostic& Resolver::add(const ir::DiagnosticCode& code, std::uint32_t t, std::uint32_t c, std::string message) {
  ir::Diagnostic& diag = d_.add(code, std::move(message));
  const auto* nodes = comp_.nodes();
  if (nodes && track(t).node() < nodes->size()) diag.node_id = nodes->Get(track(t).node())->id();
  if (track(t).clips() && c < track(t).clips()->size())
    if (const auto* p = clip(t, c).provenance()) {
      if (p->file()) diag.file = p->file()->str();
      diag.line = p->line();
    }
  return diag;
}

bool Resolver::invalid(std::uint32_t t, std::int64_t c, const std::string& what) {
  add(ir::code("PACKAGE_INVALID"), t, c < 0 ? ~0u : std::uint32_t(c),
      "track " + std::to_string(t) + (c < 0 ? "" : ", clip " + std::to_string(c)) + ": " + what);
  return false;
}

bool Resolver::check_value(std::uint32_t t, std::uint32_t c, S::Value type, const void* value, const char* what) {
  const PropertyInfo* info = property_info(track(t).property());
  if (type == S::Value::FromCurrent)
    return invalid(t, c, std::string(what) + " is from_current(), valid only as an absolute Tween's from");
  if (value == nullptr) return invalid(t, c, std::string(what) + " has no value");
  std::size_t n = 0;
  switch (type) {
    case S::Value::Constant: {
      const auto* v = static_cast<const S::Constant*>(value)->values();
      n = v ? v->size() : 0;
      break;
    }
    case S::Value::ExprRef: {
      const auto* o = static_cast<const S::ExprRef*>(value)->outputs();
      n = o ? o->size() : 0;
      break;
    }
    default: return invalid(t, c, std::string(what) + " has no value");
  }
  if (n != info->components)
    return invalid(t, c, std::string(what) + " has " + std::to_string(n) + " components; " + std::string(info->name) +
                             " has " + std::to_string(info->components));
  return true;
}

bool Resolver::node_invalid(std::uint32_t node, const std::string& what) {
  const S::Node& n = *comp_.nodes()->Get(node);
  ir::Diagnostic& diag = d_.add(ir::code("PACKAGE_INVALID"), what);
  diag.node_id = n.id();
  if (const auto* p = n.provenance()) {
    if (p->file()) diag.file = p->file()->str();
    diag.line = p->line();
  }
  return false;
}

bool Resolver::check_structure() {
  const auto* nodes = comp_.nodes();
  const std::uint32_t node_count = nodes ? nodes->size() : 0;
  const std::uint32_t intervals =
      comp_.timing() && comp_.timing()->intervals() ? comp_.timing()->intervals()->size() : 0;
  bool ok = true;
  bool traced_steps = false;                                                   // a traced StepClip
  std::optional<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>> external_order;  // the first external's
  // Base values: sorted by id and unique, components, and never from_current().
  for (std::uint32_t i = 0; i < node_count; ++i)
    if (const auto* props = nodes->Get(i)->properties()) {
      int previous = -1;
      for (const S::Property* p : *props) {
        const PropertyInfo* info = property_info(p->id());
        std::string what = "node " + std::to_string(i) + "'s property " + std::to_string(int(p->id()));
        if (!info) return node_invalid(i, what + " does not exist");
        if (int(p->id()) <= previous)
          return node_invalid(i, what + " (" + std::string(info->name) +
                                     ") is out of order or repeated; a node's properties are sorted by id and unique");
        previous = int(p->id());
        if (p->id() == S::PropertyId::Geometry) {
          ok = node_invalid(i, what + " (geometry) has no base value: only a WarpClip writes it") && ok;
          continue;
        }
        std::size_t n = 0;
        if (p->value_type() == S::Value::Constant && p->value_as_Constant()->values())
          n = p->value_as_Constant()->values()->size();
        else if (p->value_type() == S::Value::ExprRef && p->value_as_ExprRef()->outputs())
          n = p->value_as_ExprRef()->outputs()->size();
        else {
          ok = node_invalid(i, what + " (" + std::string(info->name) +
                                   ") is not a constant or an expression; from_current() is valid only as an absolute "
                                   "Tween's from");
          continue;
        }
        if (n != info->components)
          ok = node_invalid(i, what + " (" + std::string(info->name) + ") has " + std::to_string(n) +
                                   " components, not " + std::to_string(info->components));
      }
    }
  if (!comp_.tracks()) return external_whole(false, std::nullopt) && ok;
  std::set<std::pair<std::uint32_t, int>> seen;
  std::optional<std::set<std::int32_t>> glyph_parents;  // C3 AD9: nodes their Glyph children draw
  auto glyph_parent = [&](std::uint32_t node) {
    if (!glyph_parents) {
      glyph_parents.emplace();
      for (std::uint32_t i = 0; i < node_count; ++i)
        if (nodes->Get(i)->kind_type() == S::NodeKind::Glyph) glyph_parents->insert(nodes->Get(i)->parent());
    }
    return glyph_parents->count(std::int32_t(node)) > 0;
  };
  for (std::uint32_t t = 0; t < comp_.tracks()->size(); ++t) {
    const S::Track& tr = track(t);
    if (tr.node() >= node_count) return invalid(t, -1, "node " + std::to_string(tr.node()) + " does not exist");
    if (!property_info(tr.property())) return invalid(t, -1, "property " + std::to_string(int(tr.property())) + " does not exist");
    if (!seen.insert({tr.node(), int(tr.property())}).second)
      return invalid(t, -1, "a second track for " + subject(t) + "; one (node, property) has one track");
    if (!tr.clips()) continue;
    if (tr.property() == S::PropertyId::Geometry && tr.clips()->size()) {  // C3 AD8: a warp maps points
      const S::NodeKind kind = nodes->Get(tr.node())->kind_type();
      if (kind != S::NodeKind::Path2D && kind != S::NodeKind::Text && kind != S::NodeKind::Equation &&
          kind != S::NodeKind::Glyph)
        ok = invalid(t, 0, "a WarpClip maps a node's control points, and " + subject(t) + " is a " +
                               std::string(S::EnumNameNodeKind(kind)) + ", which has none") &&
             ok;
      else if ((kind == S::NodeKind::Text || kind == S::NodeKind::Equation) && glyph_parent(tr.node()))
        ok = invalid(t, 0, "a WarpClip maps a node's control points, and " + subject(t) + " is a " +
                               std::string(S::EnumNameNodeKind(kind)) +
                               " drawn by its Glyph children, which has none of its own; warp the glyphs") &&
             ok;
    }
    for (std::uint32_t c = 0; c < tr.clips()->size(); ++c) {
      const S::Clip& cl = clip(t, c);
      if (cl.interval() >= intervals)
        return invalid(t, c, "interval " + std::to_string(cl.interval()) + " does not exist");
      if (cl.mode() != S::ClipMode::Absolute && cl.mode() != S::ClipMode::Additive)
        return invalid(t, c, "unknown clip mode");
      if (cl.blend() != S::ClipBlend::None) return invalid(t, c, "unknown blend mode");
      if (cl.content() == nullptr) {  // a tag without its table
        ok = invalid(t, c, "the clip has no content") && ok;
        continue;
      }
      switch (cl.content_type()) {
        case S::ClipContent::Tween: {
          const S::Tween& tw = *cl.content_as_Tween();
          if (tw.from_type() == S::Value::FromCurrent) {
            if (cl.mode() != S::ClipMode::Absolute)
              ok = invalid(t, c, "an additive Tween starts from an offset, not from_current()") && ok;
          } else {
            ok = check_value(t, c, tw.from_type(), tw.from(), "the Tween's from") && ok;
          }
          ok = check_value(t, c, tw.to_type(), tw.to(), "the Tween's to") && ok;
          break;
        }
        case S::ClipContent::ExprClip: {
          const S::ExprClip& ec = *cl.content_as_ExprClip();
          ok = (ec.value() ? check_value(t, c, S::Value::ExprRef, ec.value(), "the ExprClip's value")
                           : invalid(t, c, "the ExprClip has no value")) &&
               ok;
          break;
        }
        case S::ClipContent::Spring: {
          const S::Spring& sp = *cl.content_as_Spring();
          if (cl.mode() != S::ClipMode::Absolute) ok = invalid(t, c, "a Spring is an absolute clip") && ok;
          ok = check_value(t, c, sp.target_type(), sp.target(), "the Spring's target") && ok;
          if (!(std::isfinite(sp.stiffness()) && sp.stiffness() > 0 && std::isfinite(sp.mass()) && sp.mass() > 0 &&
                std::isfinite(sp.damping()) && sp.damping() >= 0))
            ok = invalid(t, c, "a Spring needs a finite positive stiffness and mass and a finite non-negative damping") && ok;
          break;
        }
        case S::ClipContent::ProgressClip: {  // C3 AD7
          const S::ProgressClip& pc = *cl.content_as_ProgressClip();
          if (cl.mode() != S::ClipMode::Absolute) ok = invalid(t, c, "a ProgressClip is an absolute clip") && ok;
          ok = (pc.value() ? check_value(t, c, S::Value::ExprRef, pc.value(), "the ProgressClip's value")
                           : invalid(t, c, "the ProgressClip has no value")) &&
               ok;
          break;
        }
        case S::ClipContent::StepClip: {  // C3 AD13
          const S::StepClip& st = *cl.content_as_StepClip();
          if (cl.mode() != S::ClipMode::Absolute) ok = invalid(t, c, "a StepClip is an absolute clip") && ok;
          // An unknown `source` or `state` is refused before this, by the schema's enum check.
          if (st.source() == S::StepSource::Traced) {
            traced_steps = true;
            ok = (st.step() ? check_value(t, c, S::Value::ExprRef, st.step(), "the StepClip's step")
                            : invalid(t, c, "the StepClip has no step")) &&
                 ok;
            if (st.reads() && st.reads()->size())
              ok = invalid(t, c, "a traced StepClip declares no reads: only an external one does") && ok;
            break;
          }
          // The external form (the stage plan, section 4): the builder's samples, no step.
          if (!external_order) external_order = {t, c, st.order()};
          if (st.order() != std::get<2>(*external_order))
            ok = invalid(t, c, "every external StepClip is one group: its order " + std::to_string(st.order()) +
                                   " is not track " + std::to_string(std::get<0>(*external_order)) + ", clip " +
                                   std::to_string(std::get<1>(*external_order)) + "'s " +
                                   std::to_string(std::get<2>(*external_order))) &&
                 ok;
          if (st.step()) ok = invalid(t, c, "an external StepClip has no step: the builder answers its samples") && ok;
          const std::uint32_t reads = comp_.reads() ? comp_.reads()->size() : 0;
          const S::ExternalRead* before = nullptr;
          for (std::uint32_t q = 0; st.reads() && q < st.reads()->size(); ++q) {
            const S::ExternalRead* r = st.reads()->Get(q);
            const std::string what = "the external StepClip's read " + std::to_string(q);
            if (r->read() >= reads)
              ok = invalid(t, c, what + " names Composition.reads[" + std::to_string(r->read()) + "], past its " +
                                     std::to_string(reads)) &&
                   ok;
            else if (comp_.reads()->Get(r->read())->captured())
              ok = invalid(t, c, what + " names a captured read: its state carries what `captured` would") && ok;
            if (before && std::pair(before->read(), std::uint8_t(before->state())) >=
                              std::pair(r->read(), std::uint8_t(r->state())))
              ok = invalid(t, c, what + " is out of order or repeated: the reads are sorted by (read, state) and "
                                        "unique") &&
                   ok;
            before = r;
          }
          break;
        }
        case S::ClipContent::WarpClip: {  // C3 AD8: a map of a point, on the Geometry track only
          const S::WarpClip& wc = *cl.content_as_WarpClip();
          if (cl.mode() != S::ClipMode::Absolute) ok = invalid(t, c, "a WarpClip is an absolute clip") && ok;
          const std::size_t n = wc.map() && wc.map()->outputs() ? wc.map()->outputs()->size() : 0;
          if (n != 2) ok = invalid(t, c, "a WarpClip's map has 2 outputs (x, y), not " + std::to_string(n)) && ok;
          break;
        }
        default: ok = invalid(t, c, "the clip has no content") && ok;
      }
      const bool geometry = track(t).property() == S::PropertyId::Geometry;
      if (geometry != (cl.content_type() == S::ClipContent::WarpClip))
        ok = invalid(t, c, geometry ? "the Geometry track holds WarpClips only"
                                    : "a WarpClip is on the Geometry track") &&
             ok;
    }
  }
  return external_whole(traced_steps, external_order) && ok;
}

bool Resolver::external_whole(bool traced_steps,
                              const std::optional<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>>& external_order) {
  const auto* nodes = comp_.nodes();
  const std::uint32_t node_count = nodes ? nodes->size() : 0;
  bool ok = true;
  // The external form, whole: no traced StepClip beside an external one (a bake scene runs
  // every updater as external; the manifest lift, the stage plan's section 8, is what would
  // lift this), and its heartbeat: one Tracker marked `heartbeat`, exactly when an external
  // StepClip exists, under a root, and named by no read.
  if (traced_steps && external_order)
    ok = invalid(std::get<0>(*external_order), std::get<1>(*external_order),
                 "an external StepClip beside a traced one: in a scene with an external updater every updater is "
                 "external (until the manifest lift)") &&
         ok;
  std::int64_t heartbeat = -1;
  for (std::uint32_t i = 0; i < node_count; ++i) {
    const S::Tracker* tk = nodes->Get(i)->kind_as_Tracker();
    if (!tk || !tk->heartbeat()) continue;
    if (heartbeat >= 0) {
      ok = node_invalid(i, "node " + std::to_string(i) + " is a second heartbeat (node " + std::to_string(heartbeat) +
                               " is one)") &&
           ok;
      continue;
    }
    heartbeat = i;
    const std::int32_t parent = nodes->Get(i)->parent();
    if (parent < 0 || nodes->Get(std::uint32_t(parent))->parent() >= 0)
      ok = node_invalid(i, "node " + std::to_string(i) + ", the heartbeat, is not a child of a root") && ok;
  }
  if ((heartbeat >= 0) != bool(external_order))
    ok = (heartbeat >= 0 ? node_invalid(std::uint32_t(heartbeat), "node " + std::to_string(heartbeat) +
                                                                     " is a heartbeat in a scene with no external StepClip")
                         : invalid(std::get<0>(*external_order), std::get<1>(*external_order),
                                   "an external StepClip in a scene with no heartbeat")) &&
         ok;
  // Its pieces: on its Value track (two components), each a marked external StepClip; that they
  // chain from frame 0 to the scene's end is the stage's to check, on solved spans.
  if (heartbeat >= 0 && comp_.tracks())
    for (std::uint32_t t = 0; t < comp_.tracks()->size(); ++t) {
      const S::Track& tr = *comp_.tracks()->Get(t);
      if (tr.node() != std::uint32_t(heartbeat) || !tr.clips() || tr.clips()->size() == 0) continue;
      if (tr.property() != S::PropertyId::Value) {
        ok = invalid(t, 0, "the heartbeat's track is on " + std::string(S::EnumNamePropertyId(tr.property())) +
                               ": its pieces are on its Value track") &&
             ok;
        continue;
      }
      for (std::uint32_t c = 0; c < tr.clips()->size(); ++c) {
        const S::StepClip* st = tr.clips()->Get(c)->content_as_StepClip();
        if (!st || st->source() != S::StepSource::Marked)
          ok = invalid(t, c, "the heartbeat's clip is not a marked external StepClip: its pieces are a chain of them") &&
               ok;
      }
    }
  if (heartbeat >= 0 && comp_.reads())
    for (std::uint32_t r = 0; r < comp_.reads()->size(); ++r)
      if (comp_.reads()->Get(r)->node() == std::uint32_t(heartbeat))
        ok = node_invalid(std::uint32_t(heartbeat), "Composition.reads[" + std::to_string(r) +
                                                        "] reads the heartbeat, which nothing reads") &&
             ok;
  return ok;
}

void Resolver::zero_length_releases(std::uint32_t t) {
  for (std::uint32_t c = 0; c < track(t).clips()->size(); ++c)
    if (clip(t, c).release() && span(t, c).empty()) {
      ir::Diagnostic& diag =
          add(ir::code("PACKAGE_INVALID"), t, c,
              subject(t) + ": " + where(t, c) +
                  " is released and solves to zero length: a released clip is absent from its end, which here is its "
                  "start, so it would set nothing. Give it a positive length, or do not release it.");
      diag.time_start = grid_.frame_start(span(t, c).start);
    }
}

void Resolver::zero_length_steps(std::uint32_t t) {
  for (std::uint32_t c = 0; c < track(t).clips()->size(); ++c)
    if (clip(t, c).content_type() == S::ClipContent::StepClip && span(t, c).empty()) {
      // An external one is the bake scene's record of an updater (the stage page, section 4): one
      // written at a single frame is refusal 6, a defect of that scene's compile, not the author's.
      const bool external = clip(t, c).content_as_StepClip()->source() != S::StepSource::Traced;
      ir::Diagnostic& diag =
          external ? add(ir::code("BUILD_INTERNAL"), t, c,
                         subject(t) + ": " + where(t, c) +
                             " is an external StepClip written at frame " + std::to_string(span(t, c).start) +
                             " only (refusal 6: an updater attached and removed within one frame has no samples to "
                             "write): a defect of the engine or of the compile, not of the scene.")
                   : add(ir::code("PACKAGE_INVALID"), t, c,
                         subject(t) + ": " + where(t, c) +
                             " is a StepClip and solves to zero length: it takes no step. Give its interval a "
                             "positive minimum length.");
      diag.time_start = grid_.frame_start(span(t, c).start);
    }
}

void Resolver::conflicts(std::uint32_t t) {
  std::vector<std::uint32_t> abs;
  for (std::uint32_t c = 0; c < track(t).clips()->size(); ++c)
    if (absolute(t, c) && !span(t, c).empty()) abs.push_back(c);
  // By start, then the order written: a conflict is reported at the clip that starts
  // later, or that was written later.
  std::stable_sort(abs.begin(), abs.end(), [&](auto a, auto b) { return span(t, a).start < span(t, b).start; });
  std::int64_t holder = -1;  // the clip so far with the latest end
  for (std::uint32_t c : abs) {
    const Span s = span(t, c);
    if (holder >= 0) {
      const Span h = span(t, std::uint32_t(holder));
      if (s.start < h.end) {
        ir::Diagnostic& diag = add(ir::code("PROPERTY_CONFLICT"), t, c,
                                   subject(t) + ": " + where(t, c) + " overlaps " + where(t, std::uint32_t(holder)) +
                                       " in frames [" + std::to_string(s.start) + ", " +
                                       std::to_string(std::min(s.end, h.end)) + "); both are absolute");
        diag.time_start = grid_.frame_start(s.start);
        diag.time_end = grid_.frame_start(std::min(s.end, h.end));
      }
      if (s.end > h.end) holder = c;
    } else {
      holder = c;
    }
  }
}

std::optional<std::int32_t> Resolver::predecessor(std::uint32_t t, std::uint32_t c) {
  const Span me = span(t, c);
  std::int64_t best = -1;
  std::vector<std::uint32_t> tied;
  for (std::uint32_t w = 0; w < track(t).clips()->size(); ++w) {
    if (w == c || !holds(t, w)) continue;  // a released clip resolves past
    const Span s = span(t, w);
    if (s.end > me.start) continue;
    if (me.empty() && s.empty() && s.start == me.start) {  // simultaneous with c: unordered
      add(ir::code("AMBIGUOUS_PREDECESSOR"), t, c,
          subject(t) + ": " + where(t, c) + " starts from the current value, but " + where(t, w) +
              " sets the property at the same instant and neither comes first.");
      return std::nullopt;
    }
    if (best < 0) {
      best = w;
      continue;
    }
    const Span b = span(t, std::uint32_t(best));
    if (s.end > b.end || (s.end == b.end && s.start > b.start)) {
      best = w;
      tied.clear();
    } else if (s.end == b.end && s.start == b.start) {
      tied.push_back(w);
    }
  }
  // Equal steps (equal_steps.h) are one write: the first of them in clip order. Tied
  // clips of positive length share frames (PROPERTY_CONFLICT) and stay ambiguous.
  const bool steps = best >= 0 && span(t, std::uint32_t(best)).empty();
  const auto other = std::find_if(tied.begin(), tied.end(), [&](std::uint32_t w) {
    return !steps || !equal_(clip(t, std::uint32_t(best)), clip(t, w));
  });
  if (other != tied.end()) {
    add(ir::code("AMBIGUOUS_PREDECESSOR"), t, c,
        subject(t) + ": " + where(t, c) + " starts from the current value, but " + where(t, std::uint32_t(best)) +
            " and " + where(t, *other) + " both end last before it and neither comes first.");
    return std::nullopt;
  }
  return std::int32_t(best);
}

void Resolver::held_ambiguity(std::uint32_t t) {
  std::map<std::int64_t, std::vector<std::uint32_t>> instants;  // zero-length absolute clips by frame
  for (std::uint32_t c = 0; c < track(t).clips()->size(); ++c)
    if (absolute(t, c) && span(t, c).empty()) instants[span(t, c).start].push_back(c);
  for (const auto& [at, clips] : instants) {
    // Equal steps (equal_steps.h) are one write; otherwise the first that differs
    // from the first is the second writer named.
    const auto other = std::find_if(clips.begin() + 1, clips.end(),
                                    [&](std::uint32_t w) { return !equal_(clip(t, clips[0]), clip(t, w)); });
    if (other == clips.end()) continue;
    // The pair holds from `at` until a later writer that holds its end supersedes
    // it: a step after `at`, or a clip spanning the instant the walk stands at. A
    // released clip spanning it hides the pair only while it runs, and hands the
    // property back at its end, where the walk goes on. Positive-length absolute
    // clips do not overlap (conflicts), so at most one spans any instant. This is
    // what frames show; a writer starting at an instant does not supersede the pair
    // in that instant's left limit or, for a clip of positive length, with its steps
    // applied: the readers of those states are ClipGraph::check's (captures.h).
    std::int64_t now = at;
    bool shown = false;
    for (;;) {
      bool superseded = false;
      std::int64_t spanning = -1;
      for (std::uint32_t w = 0; w < track(t).clips()->size(); ++w) {
        if (!absolute(t, w)) continue;
        const Span s = span(t, w);
        superseded = superseded || (holds(t, w) && at < s.end && s.end <= now);
        if (s.start <= now && now < s.end) spanning = w;
      }
      if (superseded || (spanning >= 0 && holds(t, std::uint32_t(spanning)))) break;
      if (spanning < 0) {
        shown = true;
        break;
      }
      now = span(t, std::uint32_t(spanning)).end;
    }
    if (!shown) continue;
    ir::Diagnostic& diag =
        add(ir::code("AMBIGUOUS_PREDECESSOR"), t, *other,
            subject(t) + ": " + where(t, clips[0]) + " and " + where(t, *other) +
                " set the property at the same instant, so the value held from frame " + std::to_string(now) +
                (now == at ? std::string() : " (where the released clips spanning their instant have ended)") +
                " has two latest writers.");
    diag.time_start = grid_.frame_start(now);
  }
}

std::optional<std::uint32_t> Resolver::input_of_nodes(std::span<const std::uint32_t> nodes) {
  bool through = false;
  for (std::uint32_t o : nodes) {
    if (o >= facts_.size() || !facts_[o].has_runtime_input) continue;
    std::vector<std::uint32_t> stack{o};  // the first slot it reads
    std::vector<char> seen(graph_.nodes.size(), 0);
    while (!stack.empty()) {
      const std::uint32_t x = stack.back();
      stack.pop_back();
      if (seen[x]) continue;
      seen[x] = 1;
      if (graph_.nodes[x].op == ExprOp::RuntimeInput) return graph_.nodes[x].index;
      for (std::uint32_t k : graph_.nodes[x].operands()) stack.push_back(k);
    }
    through = true;  // carried by a read (facts through reads): no slot of its own
  }
  return through ? std::optional<std::uint32_t>(kThroughReads) : std::nullopt;
}

std::optional<std::uint32_t> Resolver::input_of(S::Value type, const void* value) {
  if (type != S::Value::ExprRef || value == nullptr) return std::nullopt;
  const auto* o = static_cast<const S::ExprRef*>(value)->outputs();
  if (!o) return std::nullopt;
  const std::vector<std::uint32_t> outs(o->begin(), o->end());
  return input_of_nodes(outs);
}

std::optional<std::uint32_t> Resolver::input_of_end(std::uint32_t t, std::int32_t c) {
  const auto key = std::make_pair(t, c);
  if (auto it = taint_.find(key); it != taint_.end()) return it->second;
  std::optional<std::uint32_t> in;
  if (c < 0) {  // the base value
    const S::Node& n = *comp_.nodes()->Get(track(t).node());
    if (n.properties())
      for (const S::Property* p : *n.properties())
        if (p->id() == track(t).property()) in = input_of(p->value_type(), p->value());
  } else {
    const S::Clip& cl = clip(t, std::uint32_t(c));
    auto from_current = [&]() -> std::optional<std::uint32_t> {
      const auto it = resolved_.find({t, std::uint32_t(c)});
      return it == resolved_.end() ? std::nullopt : input_of_end(t, it->second);
    };
    switch (cl.content_type()) {
      case S::ClipContent::Tween: {
        const S::Tween& tw = *cl.content_as_Tween();
        in = tw.from_type() == S::Value::FromCurrent ? from_current() : input_of(tw.from_type(), tw.from());
        if (!in) in = input_of(tw.to_type(), tw.to());
        if (!in && tw.rate() != kNone) {
          const std::uint32_t r[1] = {tw.rate()};
          in = input_of_nodes(r);
        }
        break;
      }
      case S::ClipContent::ExprClip: in = input_of(S::Value::ExprRef, cl.content_as_ExprClip()->value()); break;
      case S::ClipContent::ProgressClip:
        in = from_current();
        if (!in) in = input_of(S::Value::ExprRef, cl.content_as_ProgressClip()->value());
        break;
      case S::ClipContent::Spring: {
        const S::Spring& sp = *cl.content_as_Spring();
        in = from_current();
        if (!in) in = input_of(sp.target_type(), sp.target());
        break;
      }
      case S::ClipContent::StepClip:  // C3 AD13: from the current value, then its step
        in = from_current();
        if (!in) in = input_of(S::Value::ExprRef, cl.content_as_StepClip()->step());
        break;
      default: break;
    }
  }
  taint_[key] = in;
  return in;
}

void Resolver::baked_starts(std::span<const Predecessor> resolved, S::ClipContent kind, const std::string& name) {
  for (const Predecessor& p : resolved) {
    if (clip(p.track, p.clip).content_type() != kind) continue;
    const auto slot = input_of_end(p.track, p.predecessor);
    if (!slot) continue;
    std::string input = "a runtime input";
    if (*slot == kThroughReads)
      input = "a runtime input, read from another node,";
    else if (pkg_.runtime_inputs() && *slot < pkg_.runtime_inputs()->size() &&
             pkg_.runtime_inputs()->Get(*slot)->name())
      input = "runtime input '" + pkg_.runtime_inputs()->Get(*slot)->name()->str() + "'";
    add(ir::code("RUNTIME_INPUT_IN_BAKED_SINK"), p.track, p.clip,
        subject(p.track) + ": the " + std::string(S::EnumNameClipContent(kind)) + " at " + where(p.track, p.clip) +
            " is baked at build from the current value, which depends on " + input + " through " +
            (p.predecessor < 0 ? std::string("the property's base value")
                               : where(p.track, std::uint32_t(p.predecessor)) + " and what it starts from") +
            ". Give the property a value independent of the runtime input before the " + name + ".");
  }
}

void Resolver::springs_from_steps(std::span<const Predecessor> resolved) {
  for (const Predecessor& p : resolved) {
    if (clip(p.track, p.clip).content_type() != S::ClipContent::Spring) continue;
    std::vector<std::uint32_t> through;
    std::int32_t at = p.predecessor;
    while (at >= 0 && clip(p.track, std::uint32_t(at)).content_type() != S::ClipContent::StepClip &&
           reads_current(clip(p.track, std::uint32_t(at)))) {
      through.push_back(std::uint32_t(at));
      const auto it = resolved_.find({p.track, std::uint32_t(at)});
      at = it == resolved_.end() ? -1 : it->second;
    }
    if (at < 0 || clip(p.track, std::uint32_t(at)).content_type() != S::ClipContent::StepClip) continue;
    std::string via;
    for (std::uint32_t c : through) via += (via.empty() ? ", through " : " and ") + where(p.track, c);
    add(ir::code("BAKE_INPUT_UNAVAILABLE"), p.track, p.clip,
        subject(p.track) + ": " + where(p.track, p.clip) + ", a Spring, starts from the end of " +
            where(p.track, std::uint32_t(at)) + ", a StepClip" + via +
            "; springs are baked before step clips. Set the property between them, or write the motion after "
            "the step clip as a step clip.");
  }
}

std::optional<std::vector<Predecessor>> Resolver::run() {
  // The shape stage 2 checked (check_tracks): rechecked so a direct call is safe; it
  // adds nothing for a package that passed.
  if (!check_structure()) return std::nullopt;
  const std::uint32_t intervals =
      comp_.timing() && comp_.timing()->intervals() ? comp_.timing()->intervals()->size() : 0;
  if (solved_.size() != intervals) {
    d_.add(ir::code("PACKAGE_INVALID"), "the solved times do not match the timing table; solve the timing first");
    return std::nullopt;
  }
  std::vector<Predecessor> out;
  if (!comp_.tracks()) return out;
  const std::size_t before = d_.items().size();
  for (std::uint32_t t = 0; t < comp_.tracks()->size(); ++t) {
    if (!track(t).clips()) continue;
    zero_length_releases(t);
    zero_length_steps(t);
    conflicts(t);
    held_ambiguity(t);
    for (std::uint32_t c = 0; c < track(t).clips()->size(); ++c) {
      if (!absolute(t, c) || !reads_current(clip(t, c))) continue;
      if (const auto p = predecessor(t, c)) {
        out.push_back({t, c, *p});
        resolved_[{t, c}] = *p;
      }
    }
  }
  if (d_.items().size() != before) return std::nullopt;

  // A spring's start is baked: it may not depend on a runtime input.
  std::string error;
  graph_ = from_schema(comp_.expr());
  facts_ = validate(graph_, pkg_.runtime_inputs() ? pkg_.runtime_inputs()->size() : 0, error);
  baked_starts(out, S::ClipContent::Spring, "spring");
  springs_from_steps(out);
  if (d_.items().size() != before) return std::nullopt;
  // A step clip's start is baked too (C3 AD13), and the value it starts from may read the
  // scene: its binding times are taken through reads.
  if (std::any_of(out.begin(), out.end(), [&](const Predecessor& p) {
        return clip(p.track, p.clip).content_type() == S::ClipContent::StepClip;
      })) {
    // Validation refused any malformed read or cycle of reads already, so a refusal here is a
    // defect: the check fails rather than take facts without reads, which would let a runtime
    // input reach the start through a read unseen.
    ir::Diagnostics why;
    auto through = facts_through_reads(pkg_, graph_, facts_, why);
    if (!through) {
      std::string what;
      for (const ir::Diagnostic& x : why.items()) what += (what.empty() ? "" : "; ") + x.message;
      d_.add(ir::code("BUILD_INTERNAL"),
             "track stage: a step clip's start could not take binding times through the scene's reads, which "
             "validation accepted: " + what + ": a defect of the engine, not of the scene.");
      return std::nullopt;
    }
    facts_ = std::move(*through);
    taint_.clear();
    baked_starts(out, S::ClipContent::StepClip, "step clip");
    if (d_.items().size() != before) return std::nullopt;
  }
  // Captures (C3 AD7): computations that need one another at one instant.
  if (!check_captures(pkg_, solved_, out, d_)) return std::nullopt;
  return out;
}

}  // namespace

bool check_tracks(const schema::ScenePackage& package, ir::Diagnostics& diagnostics) {
  if (!package.composition()) return true;
  return Resolver(package, {}, diagnostics).check_structure();
}

std::optional<std::vector<Predecessor>> resolve_tracks(const schema::ScenePackage& package,
                                                       std::span<const schema::SolvedInterval> solved,
                                                       ir::Diagnostics& diagnostics) {
  if (!package.composition()) return std::vector<Predecessor>{};
  return Resolver(package, solved, diagnostics).run();
}

}  // namespace palladion::eval
