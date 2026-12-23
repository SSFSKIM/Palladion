#include "palladion/eval/trail.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>

#include "palladion/eval/bake.h"
#include "palladion/eval/properties.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/resources.h"
#include "scene_impl.h"

namespace palladion::eval {

namespace {

namespace S = palladion::schema;

const S::StepTrail* step_trail(const S::Node& n) {
  const S::Path2D* path = n.kind_as_Path2D();
  return path ? path->source_as_StepTrail() : nullptr;
}

std::string name_of(const S::Composition& comp, std::uint32_t i) {
  const S::Node& n = *comp.nodes()->Get(i);
  std::string s = n.type_name() ? n.type_name()->str() : "node";
  if (n.key()) s += "[" + n.key()->str() + "]";
  return s + " (node " + std::to_string(i) + ")";
}

bool report(ir::Diagnostics& d, const ir::DiagnosticCode& code, const S::Composition& comp, std::uint32_t node,
            std::string message) {
  ir::Diagnostic& diag = d.add(code, std::move(message));
  if (comp.nodes() && node < comp.nodes()->size()) {
    const S::Node& n = *comp.nodes()->Get(node);
    diag.node_id = n.id();
    if (const auto* p = n.provenance()) {
      if (p->file()) diag.file = p->file()->str();
      diag.line = p->line();
    }
  }
  return false;
}

/// Whether float32 holds `v`: it narrows to a finite value (a magnitude below 0x1.ffffffp127).
bool held(double v) { return std::isfinite(static_cast<float>(v)); }

void extend(Bounds& b, double x, double y) {
  b.min = {std::min(b.min[0], x), std::min(b.min[1], y), 0.0};
  b.max = {std::max(b.max[0], x), std::max(b.max[1], y), 0.0};
}

Bounds nan_bounds() {
  constexpr double nan = std::numeric_limits<double>::quiet_NaN();
  Bounds b;
  b.min = {nan, nan, nan};
  b.max = {nan, nan, nan};
  return b;
}

std::string number(double v) {
  char buf[40];
  std::snprintf(buf, sizeof buf, "%.17g", v);
  return buf;
}

void subtree(std::uint32_t node, std::span<const std::vector<std::uint32_t>> children, std::vector<std::uint32_t>& out) {
  for (std::vector<std::uint32_t> stack{node}; !stack.empty();) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    out.push_back(x);
    stack.insert(stack.end(), children[x].begin(), children[x].end());
  }
}

// Without clips and masks, which no box but their own counts.
std::vector<std::vector<std::uint32_t>> content_of(const S::Composition& comp) {
  const std::uint32_t count = comp.nodes() ? comp.nodes()->size() : 0;
  std::vector<std::vector<std::uint32_t>> out(count);
  for (std::uint32_t i = 0; i < count; ++i)
    if (const std::int32_t parent = comp.nodes()->Get(i)->parent();
        parent >= 0 && std::uint32_t(parent) < i && comp.nodes()->Get(i)->part() == S::Part::Content)
      out[std::size_t(parent)].push_back(i);
  return out;
}

bool is_box(S::ReadChannel c) { return c == S::ReadChannel::AnchorBox || c == S::ReadChannel::PointsBox; }

}  // namespace

// ---------------------------------------------------------------- the range

std::optional<TrailRange> trail_range(const TrailPrep& prep, std::int64_t t) {
  if (!prep.baked || prep.clips.empty()) return std::nullopt;
  // The last clip that starts at or before t: none, no sample reached.
  const auto after = std::upper_bound(prep.clips.begin(), prep.clips.end(), t,
                                      [](std::int64_t x, const TrailClip& c) { return x < c.start; });
  if (after == prep.clips.begin()) return std::nullopt;
  const TrailClip& c = *std::prev(after);
  TrailRange out;
  std::uint64_t reached = c.before + c.samples;  // held across the gap after it
  if (t < c.end) {
    // Within the clip, by integers: sample k is the frame start + k's, and a shutter step
    // between frame starts shows the holder's value mixed toward sample k + 1.
    const std::int64_t local = t - c.start, k = local / c.step;
    reached = c.before + std::uint64_t(k);
    if (local != k * c.step && reached > 0 && c.data && !c.copies) {
      std::array<double, 4> v{};
      const std::uint32_t dims = std::min<std::uint32_t>(c.data->dims(), 4);
      sample_step(*c.data, prep.property, local, std::span<double>(v.data(), dims));
      out.head = std::array<double, 2>{v[0], v[1]};
    }
  }
  if (reached == 0) return std::nullopt;
  out.resource = prep.resource;
  out.data = prep.data;
  out.points = prep.points;
  out.total = prep.total;
  out.last = reached;
  out.first = prep.keep == 0 || prep.keep >= reached ? 1 : reached - prep.keep + 1;
  return out;
}

std::optional<TrailRange> trail_range(const SceneEvaluator::Impl& e, const EvaluatedNode&, std::uint32_t i,
                                      std::int64_t t) {
  if (i >= e.nodes.size() || !e.nodes[i].trail) return std::nullopt;
  return trail_range(*e.nodes[i].trail, t);
}

std::optional<TrailRange> held_range(const TrailPrep& prep, const NodeGeometry& g) {
  if (g.kind != NodeGeometry::Kind::Trail || g.last == 0 || !prep.baked) return std::nullopt;
  TrailRange out;
  out.resource = prep.resource;
  out.data = prep.data;
  out.points = prep.points;
  out.total = prep.total;
  out.first = g.first;
  out.last = g.last;
  if (g.head) out.head = g.head_point;
  return out;
}

std::shared_ptr<const EvaluatedPath> materialise_trail(const TrailRange& range) {
  auto out = std::make_shared<EvaluatedPath>();
  if (range.last < range.first || range.first == 0 || 2 * range.last + 1 >= range.points.size()) return out;
  const std::size_t n = std::size_t(range.last - range.first + 1) + (range.head ? 1 : 0);
  out->verbs.reserve(n + 1);
  out->points.reserve(2 * (n + 1));
  out->verbs.push_back(std::uint8_t(S::PathVerb::MoveTo));
  for (std::uint64_t j = range.first - 1; j <= range.last; ++j) {
    if (j >= range.first) out->verbs.push_back(std::uint8_t(S::PathVerb::LineTo));
    out->points.push_back(range.points[2 * j]);
    out->points.push_back(range.points[2 * j + 1]);
  }
  if (range.head) {
    out->verbs.push_back(std::uint8_t(S::PathVerb::LineTo));
    out->points.push_back((*range.head)[0]);
    out->points.push_back((*range.head)[1]);
  }
  return out;
}

Bounds trail_window_bounds(const TrailPrep& prep, const std::optional<TrailRange>& range) {
  Bounds b;
  if (!range) return b;
  if (range->first == 1 && !prep.prefix.empty()) {  // keep 0: points 0..last
    const auto& p = prep.prefix[std::size_t(range->last)];
    b.min = {p[0], p[1], 0.0};
    b.max = {p[2], p[3], 0.0};
  } else {
    for (std::uint64_t j = range->first - 1; j <= range->last; ++j)
      extend(b, range->points[2 * j], range->points[2 * j + 1]);
  }
  if (range->head) extend(b, (*range->head)[0], (*range->head)[1]);
  return b;
}

void set_trail_geometry(const TrailPrep& prep, const std::optional<TrailRange>& range, NodeGeometry& out) {
  out.kind = NodeGeometry::Kind::Trail;
  out.resource = prep.resource;
  out.path = nullptr;
  out.first = range ? range->first : 0;
  out.last = range ? range->last : 0;
  out.head = range && range->head;
  out.head_point = out.head ? *range->head : std::array<double, 2>{};
  out.window_bounds = !prep.baked ? nan_bounds() : prep.window ? trail_window_bounds(prep, range) : Bounds{};
}

// ---------------------------------------------------------------- load

std::optional<TrailPrep> prepare_trail(
    const ir::Container& package, std::uint32_t node, const FrameGrid& grid,
    const std::function<const S::BakedTrackData*(std::uint32_t, std::uint32_t)>& bake, bool defer,
    TrailProblem& why) {
  const S::ScenePackage& pkg = *package.package();
  const S::Composition& comp = *pkg.composition();
  auto refuse = [&](std::string message, const ir::DiagnosticCode* code = nullptr) -> std::optional<TrailPrep> {
    why = {code ? code : &ir::code("PACKAGE_INVALID"), std::move(message)};
    return std::nullopt;
  };
  const S::StepTrail& st = *step_trail(*comp.nodes()->Get(node));
  TrailPrep p;
  p.track = st.track();
  p.keep = st.keep();
  const S::Track& tr = *comp.tracks()->Get(p.track);  // check_trails: in range, with clips
  p.property = tr.property();
  // Its clips by their solved spans: in time order and disjoint, as the member reads them.
  const auto* solved = pkg.baked() ? pkg.baked()->solved() : nullptr;
  const std::int64_t frame = grid.frame_start(1);
  for (std::uint32_t c = 0; c < tr.clips()->size(); ++c) {
    const std::uint32_t iv = tr.clips()->Get(c)->interval();
    if (!solved || iv >= solved->size()) return refuse("clip " + std::to_string(c) + " of its track has no solved interval");
    const S::SolvedInterval& s = *solved->Get(iv);
    TrailClip x;
    x.clip = c;
    x.start = grid.frame_start(s.start());
    x.end = grid.frame_start(s.end());
    x.step = frame;
    x.samples = std::uint64_t(s.end() - s.start());
    x.before = p.total;
    x.data = bake(p.track, c);
    if (const S::StepClip* step = tr.clips()->Get(c)->content_as_StepClip()) x.copies = step_copies(*step, p.property);
    if (!p.clips.empty() && x.start < p.clips.back().end)
      return refuse("clip " + std::to_string(c) + " of its track (Composition.tracks[" + std::to_string(p.track) +
                    "]) starts at frame " + std::to_string(s.start()) + ", before clip " +
                    std::to_string(c - 1) + " ends: a trail's clips are in time order and do not overlap");
    p.total += x.samples;
    p.clips.push_back(x);
  }
  // Its polyline (Baked.trails, sorted by node: check_trails).
  const auto* rows = pkg.baked() ? pkg.baked()->trails() : nullptr;
  const S::BakedTrail* row = nullptr;
  if (rows) {
    const auto at = std::lower_bound(rows->begin(), rows->end(), node,
                                     [](const S::BakedTrail* r, std::uint32_t n) { return r->node() < n; });
    if (at != rows->end() && at->node() == node) row = *at;
  }
  if (!row) {
    if (!defer) return refuse("it has no polyline in Baked.trails; the package skipped the trail stage");
    p.whole = nan_bounds();  // not baked yet (EvaluatorOptions::defer_missing_bakes)
    return p;
  }
  const std::uint32_t index = row->path()->index();
  if (index >= package.resources.size()) return refuse("its polyline's resource is out of range");
  const auto bytes = package.resource(index);
  if (const std::string bad = path_data_problem(bytes); !bad.empty()) return refuse("its polyline " + bad);
  p.data = flatbuffers::GetRoot<S::PathData>(bytes.data());
  const auto* verbs = p.data->verbs();
  const std::size_t count = verbs ? verbs->size() : 0;
  if (count != p.total + 1)
    return refuse("its polyline holds " + std::to_string(count) + " points, not its track's " +
                  std::to_string(p.total) + " samples and the first doubled (" + std::to_string(p.total + 1) + ")");
  for (std::size_t k = 0; k < count; ++k)
    if (verbs->Get(k) != std::uint8_t(k == 0 ? S::PathVerb::MoveTo : S::PathVerb::LineTo))
      return refuse("its polyline is not one MoveTo then LineTos (verb " + std::to_string(k) + ")");
  p.points = std::span<const double>(p.data->points()->data(), p.data->points()->size());
  for (std::size_t j = 0; j < p.points.size(); ++j)
    if (!held(p.points[j]))
      return refuse("its polyline's point " + std::to_string(j / 2) + " (sample " + std::to_string(j / 2) + " of " +
                        std::to_string(p.total) + "), component " + std::to_string(j % 2) + ", is " +
                        number(p.points[j]) + ", which float32 does not hold",
                    &ir::code("TRAIL_SAMPLE_UNREPRESENTABLE"));
  p.baked = true;
  p.resource = package.resources[index].hash;
  for (std::size_t j = 0; j + 1 < p.points.size(); j += 2) extend(p.whole, p.points[j], p.points[j + 1]);
  // A later clip's start (its sample 0, not in the polyline) is where a head in its first frame mixes
  // from: after a released clip, the base value, which may lie off the polyline. Held, and in the
  // bounds, so the whole polyline's box still holds every head.
  for (const TrailClip& c : p.clips) {
    if (c.before == 0 || c.copies || !c.data || !c.data->values() || c.data->values()->size() < 2) continue;  // held: no head mixes from it
    const double x = c.data->values()->Get(0), y = c.data->values()->Get(1);
    if (!held(x) || !held(y))
      return refuse("clip " + std::to_string(c.clip) + " of its track starts at (" + number(x) + ", " + number(y) +
                        "), which float32 does not hold: a head in its first frame mixes from it",
                    &ir::code("TRAIL_SAMPLE_UNREPRESENTABLE"));
    extend(p.whole, x, y);
  }
  // Whether a box read names it: a read of its own box or of an ancestor's.
  if (const auto* reads = comp.reads())
    for (const S::Read* r : *reads) {
      if (!is_box(r->channel())) continue;
      for (std::int32_t x = std::int32_t(node); x >= 0 && !p.window; x = comp.nodes()->Get(std::uint32_t(x))->parent())
        p.window = std::uint32_t(x) == r->node();
      if (p.window) break;
    }
  if (p.window && p.keep == 0) {
    p.prefix.reserve(count);
    Bounds b;
    for (std::size_t j = 0; j < count; ++j) {
      extend(b, p.points[2 * j], p.points[2 * j + 1]);
      p.prefix.push_back({b.min[0], b.min[1], b.max[0], b.max[1]});
    }
  }
  return p;
}

bool check_trails(const S::ScenePackage& pkg, ir::Diagnostics& d) {
  const S::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  const auto* rows = pkg.baked() ? pkg.baked()->trails() : nullptr;
  if (!nodes) {
    if (rows && rows->size()) d.add(ir::code("PACKAGE_INVALID"), "Baked.trails names nodes of a package that has none");
    return !(rows && rows->size());
  }
  const std::uint32_t count = nodes->size();
  const auto* tracks = comp->tracks();
  const std::uint32_t track_count = tracks ? tracks->size() : 0;
  bool ok = true;
  // The tracks of each trail node's own trim, dash offset and geometry.
  std::map<std::uint32_t, std::vector<S::PropertyId>> own;
  for (std::uint32_t i = 0; i < count; ++i) {
    const S::StepTrail* st = step_trail(*nodes->Get(i));
    if (!st) continue;
    own[i];
    const std::string name = name_of(*comp, i);
    auto bad = [&](const std::string& why) { ok = report(d, ir::code("PACKAGE_INVALID"), *comp, i, name + ": " + why) && ok; };
    if (st->track() >= track_count) {
      bad("its StepTrail names track " + std::to_string(st->track()) + ", which does not exist (" +
          std::to_string(track_count) + " tracks)");
      continue;
    }
    const S::Track& tr = *tracks->Get(st->track());
    const std::string which = "its StepTrail's track, Composition.tracks[" + std::to_string(st->track()) + "]";
    if (tr.node() == i) bad(which + ", is one of its own: a trail draws another node's stepped state");
    if (!tr.clips() || tr.clips()->size() == 0) {
      bad(which + ", holds no clip: an empty track has no sample to draw");
      continue;
    }
    for (std::uint32_t c = 0; c < tr.clips()->size(); ++c)
      if (tr.clips()->Get(c)->content_type() != S::ClipContent::StepClip) {
        bad(which + " holds clip " + std::to_string(c) + ", a " +
            std::string(S::EnumNameClipContent(tr.clips()->Get(c)->content_type())) + ": a trail's track holds only StepClips");
        break;
      }
    const PropertyInfo* info = property_info(tr.property());
    if (!info || info->components < 2)
      bad(which + " steps " + (info ? std::string(info->name) : std::string("an unknown property")) +
          ", which has fewer than 2 components: a trail draws components 0 and 1");
    else if (tr.property() == S::PropertyId::Rotation)
      bad(which + " steps rotation, whose playback between samples is an arc: a trail's head is a point on the "
                  "line between two samples");
    // Trim, dash and warp: not built on a trail yet.
    const S::Path2D& path = *nodes->Get(i)->kind_as_Path2D();
    auto unimplemented = [&](const std::string& what) {
      ok = report(d, ir::code("SCHEMA_MEMBER_UNIMPLEMENTED"), *comp, i,
                  name + ": " + what + " on a StepTrail path is not built yet; draw the trail whole, or set keep") &&
           ok;
    };
    if (path.dash()) unimplemented("a Dash");
    if (const auto* props = nodes->Get(i)->properties())
      for (const S::Property* prop : *props) {
        if (prop->id() != S::PropertyId::TrimStart && prop->id() != S::PropertyId::TrimEnd) continue;
        const S::Constant* k = prop->value_as_Constant();
        const double unset = property_info(prop->id())->unset[0];
        if (!k || !k->values() || k->values()->size() != 1 || k->values()->Get(0) != unset)
          unimplemented(std::string(prop->id() == S::PropertyId::TrimStart ? "a TrimStart" : "a TrimEnd") +
                        " off its default");
      }
  }
  if (!own.empty())
    for (std::uint32_t t = 0; t < track_count; ++t) {
      const S::Track& tr = *tracks->Get(t);
      if (!own.count(tr.node()) || !tr.clips() || tr.clips()->size() == 0) continue;
      const char* what = tr.property() == S::PropertyId::TrimStart    ? "a clip on TrimStart"
                         : tr.property() == S::PropertyId::TrimEnd    ? "a clip on TrimEnd"
                         : tr.property() == S::PropertyId::DashOffset ? "a clip on DashOffset"
                         : tr.property() == S::PropertyId::Geometry   ? "a WarpClip"
                                                                      : nullptr;
      if (what)
        ok = report(d, ir::code("SCHEMA_MEMBER_UNIMPLEMENTED"), *comp, tr.node(),
                    name_of(*comp, tr.node()) + ": " + what + " (Composition.tracks[" + std::to_string(t) +
                        "]) on a StepTrail path is not built yet; draw the trail whole, or set keep") &&
             ok;
    }
  // Baked.trails (absent in the wire form): one per StepTrail node, sorted by node, which is how
  // prepare_trail finds a node's.
  if (rows)
    for (std::uint32_t k = 0; k < rows->size(); ++k) {
      const S::BakedTrail& r = *rows->Get(k);
      const std::string at = "Baked.trails[" + std::to_string(k) + "]";
      if (r.node() >= count || !step_trail(*nodes->Get(r.node()))) {
        d.add(ir::code("PACKAGE_INVALID"), at + ": node " + std::to_string(r.node()) + " is not a StepTrail");
        ok = false;
      } else if (k > 0 && rows->Get(k - 1)->node() >= r.node()) {
        ok = report(d, ir::code("PACKAGE_INVALID"), *comp, r.node(),
                    at + " is out of order or repeated; trails are sorted by node, one each") &&
             ok;
      } else if (r.path() == nullptr) {
        ok = report(d, ir::code("PACKAGE_INVALID"), *comp, r.node(), at + " names no resource") && ok;
      }
    }
  return ok;
}

// ---------------------------------------------------------------- the trail stage

std::optional<std::vector<TrailBaked>> bake_trails(const S::ScenePackage& pkg, const PackageResources& resources,
                                                   ir::Diagnostics& d) {
  std::vector<TrailBaked> out;
  const S::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  if (!nodes) return out;
  const auto* solved = pkg.baked() ? pkg.baked()->solved() : nullptr;
  const auto* rows = pkg.baked() ? pkg.baked()->tracks() : nullptr;
  bool ok = true;
  for (std::uint32_t i = 0; i < nodes->size(); ++i) {
    const S::StepTrail* st = step_trail(*nodes->Get(i));
    if (!st) continue;
    const std::string name = name_of(*comp, i);
    const S::Track& tr = *comp->tracks()->Get(st->track());  // check_trails: in range, StepClips only
    auto refuse = [&](const ir::DiagnosticCode& code, const std::string& why) {
      ok = report(d, code, *comp, i, name + ": " + why) && ok;
    };
    std::vector<double> points;
    std::int64_t previous_end = std::numeric_limits<std::int64_t>::min();
    bool held_all = true;
    for (std::uint32_t c = 0; c < tr.clips()->size() && held_all; ++c) {
      const std::string clip = "clip " + std::to_string(c) + " of its track (Composition.tracks[" +
                               std::to_string(st->track()) + "])";
      const std::uint32_t iv = tr.clips()->Get(c)->interval();
      if (!solved || iv >= solved->size()) {
        refuse(ir::code("BUILD_INTERNAL"), clip + " has no solved interval: the trail stage runs after the solve");
        held_all = false;
        break;
      }
      const S::SolvedInterval& s = *solved->Get(iv);
      if (s.start() < previous_end) {
        refuse(ir::code("PACKAGE_INVALID"), clip + " starts at frame " + std::to_string(s.start()) + ", before the clip before it ends at frame " +
                                      std::to_string(previous_end) + ": a trail's clips are in time order and do not overlap");
        held_all = false;
        break;
      }
      previous_end = s.end();
      const std::uint64_t frames = std::uint64_t(s.end() - s.start());
      // Its bake (Baked.tracks, sorted by track then clip: the step stage's rows).
      const S::BakedTrack* row = nullptr;
      if (rows) {
        const auto at = std::lower_bound(rows->begin(), rows->end(), std::pair(st->track(), c),
                                         [](const S::BakedTrack* r, std::pair<std::uint32_t, std::uint32_t> k) {
                                           return std::pair(r->track(), r->clip()) < k;
                                         });
        if (at != rows->end() && at->track() == st->track() && at->clip() == c) row = *at;
      }
      const S::BakedTrackData* data = nullptr;
      if (row && row->data() && row->data()->index() < resources.count) {
        const auto bytes = resources.bytes(row->data()->index());
        flatbuffers::Verifier verifier(bytes.data(), bytes.size());
        if (verifier.VerifyBuffer<S::BakedTrackData>(nullptr)) data = flatbuffers::GetRoot<S::BakedTrackData>(bytes.data());
      }
      const std::uint32_t dims = data ? data->dims() : 0;
      const std::size_t values = data && data->values() ? data->values()->size() : 0;
      if (!data || dims < 2 || values != (frames + 1) * dims) {
        refuse(ir::code("BUILD_INTERNAL"), clip + " has no bake of one sample per frame of its " + std::to_string(frames) +
                                     " and its start: the step stage writes every StepClip's before this stage");
        held_all = false;
        break;
      }
      // A later clip's start (sample 0) is not drawn, but a head in its first frame mixes from it
      // once a sample is reached (prepare_trail's bounds take it too).
      const S::StepClip* step = tr.clips()->Get(c)->content_as_StepClip();
      const bool copies = step && step_copies(*step, tr.property());  // held: no head mixes from its start
      for (std::uint32_t k = 0; !points.empty() && !copies && k < 2 && held_all; ++k)
        if (const double v = data->values()->Get(k); !held(v)) {
          refuse(ir::code("TRAIL_SAMPLE_UNREPRESENTABLE"),
                 clip + ", its start (sample 0, frame " + std::to_string(s.start()) + "), component " +
                     std::to_string(k) + ": " + number(v) +
                     ", which float32 does not hold, and a head in its first frame mixes from it");
          held_all = false;
        }
      for (std::uint64_t j = 1; j <= frames && held_all; ++j)
        for (std::uint32_t k = 0; k < 2; ++k) {
          const double v = data->values()->Get(std::uint32_t(j * dims + k));
          if (!held(v)) {
            refuse(ir::code("TRAIL_SAMPLE_UNREPRESENTABLE"),
                   clip + ", sample " + std::to_string(j) + " of " + std::to_string(frames) + " (frame " +
                       std::to_string(s.start() + std::int64_t(j)) + "), component " + std::to_string(k) + ": " +
                       number(v) + ", which float32 does not hold, so the trail could not be drawn whole");
            held_all = false;
            break;
          }
          points.push_back(v);
        }
    }
    if (!held_all) continue;
    // One open polyline, its first point doubled (Manim's degenerate first curve).
    points.insert(points.begin(), {points[0], points[1]});
    std::vector<std::uint8_t> verbs(points.size() / 2, std::uint8_t(S::PathVerb::LineTo));
    verbs[0] = std::uint8_t(S::PathVerb::MoveTo);
    flatbuffers::FlatBufferBuilder fbb(1024 + 8 * points.size() + verbs.size());
    fbb.ForceDefaults(true);
    fbb.Finish(S::CreatePathDataDirect(fbb, &verbs, &points));
    out.push_back({i, {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()}});
  }
  if (!ok) return std::nullopt;
  return out;
}

// ---------------------------------------------------------------- what reads a trail

TrailReach::TrailReach(const S::ScenePackage& pkg) : package_(&pkg) {
  const S::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  if (!nodes) return;
  for (std::uint32_t i = 0; i < nodes->size(); ++i)
    if (step_trail(*nodes->Get(i))) {
      if (trails_.empty()) trails_.assign(nodes->size(), 0);
      trails_[i] = 1;
    }
  if (trails_.empty()) return;
  graph_ = from_schema(comp->expr());
  content_ = content_of(*comp);
  roots_ = std::make_unique<const ValueRoots>(*comp);
}

std::optional<std::uint32_t> TrailReach::of(std::uint32_t read) const {
  if (trails_.empty()) return std::nullopt;
  const auto* reads = package_->composition()->reads();
  if (!reads || read >= reads->size()) return std::nullopt;
  return of(ReadAt::of(*reads->Get(read)));
}

std::optional<std::uint32_t> TrailReach::of(const ReadAt& read) const {
  if (trails_.empty() || read.node >= content_.size()) return std::nullopt;
  const S::Composition& comp = *package_->composition();
  const auto* reads = comp.reads();
  const ValueRoots& roots = *roots_;
  std::vector<char> seen(reads ? reads->size() : 0, 0);
  std::vector<ReadAt> queue{read};
  std::vector<std::uint32_t> sub;
  for (std::size_t q = 0; q < queue.size(); ++q) {
    const ReadAt e = queue[q];
    if (is_box(e.channel) && e.node < content_.size()) {
      sub.clear();
      subtree(e.node, content_, sub);
      for (std::uint32_t m : sub)
        if (trails_[m]) return m;
    }
    // What the read's value is computed from, and what those values read in turn.
    for (const ReadSource& src : read_sources(comp, e)) {
      const auto from = src.property ? roots.property(src.node, *src.property) : roots.geometry(src.node);
      if (from.empty()) continue;
      for (std::uint32_t next : reads_of(graph_, from))
        if (next < seen.size() && !seen[next]) {
          seen[next] = 1;
          queue.push_back(ReadAt::of(*reads->Get(next)));
        }
    }
  }
  return std::nullopt;
}

}  // namespace palladion::eval
