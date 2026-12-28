#include "palladion/daemon/lint/moments.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <set>

#include "ink.h"
#include "palladion/eval/copies.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/shaders.h"
#include "sweep.h"

namespace palladion::daemon::lint {

namespace S = palladion::schema;
using P = S::PropertyId;
using K = eval::NodeGeometry::Kind;

namespace {

std::uint64_t mix(std::uint64_t h, std::uint64_t v) {
  h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
  return h * 0xff51afd7ed558ccdull;
}
// To a ten-thousandth: what a rate function leaves short of its target is the target, and a drift
// no eye follows is a rest.
std::uint64_t mix(std::uint64_t h, double v) {
  return mix(h, std::uint64_t(std::isnan(v) ? 1 : std::llround(std::clamp(v, -1e9, 1e9) * 1e4)));
}

std::uint64_t mix(std::uint64_t h, const eval::EvaluatedPaint& g) {
  h = mix(h, std::uint64_t(g.kind) | std::uint64_t(g.spread) << 8 | std::uint64_t(g.interpolation) << 16 | std::uint64_t(g.premultiplied) << 24);
  const auto all = [&](const auto& values) {
    for (double v : values) h = mix(h, v);
  };
  all(g.color), all(g.place), all(g.from), all(g.to), all(g.sigma), all(g.growth.by), all(g.growth.horizon);
  h = mix(mix(h, g.alpha), std::uint64_t(g.tinted) | std::uint64_t(g.inverse) << 1 | std::uint64_t(g.pixelated) << 2 |
                             std::uint64_t(g.wrap_u) << 3 | std::uint64_t(g.wrap_v) << 5);
  for (const std::uint8_t b : g.image.bytes) h = mix(h, std::uint64_t(b));
  for (const auto& stop : g.stops) h = mix(h, stop.place), all(stop.color);
  h = mix(mix(h, g.grain.strength), g.brightness);
  return h;
}

std::uint64_t mix(std::uint64_t h, const eval::EvaluatedEdge& e) {
  h = mix(mix(mix(h, e.softness), e.grain.strength), std::uint64_t(e.places.size()));
  for (const auto& p : e.places) h = mix(mix(mix(h, p.at[0]), p.at[1]), p.share);
  for (const auto& stop : e.stops) {
    h = mix(h, stop.place);
    for (double v : stop.color) h = mix(h, v);
  }
  return h;
}

// A path without a source, filled with a whole blurred picture.
bool whole(const eval::EvaluatedNode& n) {
  return n.geometry.kind == K::None && n.paints && n.paints->fill && n.paints->fill->kind == eval::EvaluatedPaint::Kind::Soft;
}

// What a node looks like at an instant, 0 when it is not drawn: equal values are one picture of it.
std::uint64_t look(const eval::EvaluatedNode& n) {
  if ((n.geometry.kind == K::None && !whole(n)) || !n.visible || !eval::opacity_shows(n.opacity)) return 0;
  if (n.geometry.kind == K::Trail && !n.geometry.last) return 0;  // nothing traced yet
  const bool solid = n.geometry.kind == K::Mesh || n.geometry.kind == K::Kernel || n.geometry.kind == K::Shape;
  const double width = eval::stroke_width(n);
  if (!solid && !eval::fill_shows(n[P::FillOpacity][0]) && !eval::stroke_shows(width, n[P::StrokeOpacity][0])) return 0;
  std::uint64_t h = mix(mix(mix(std::uint64_t(n.geometry.kind), n.opacity), n.brightness), width);
  for (double v : n.world) h = mix(h, v);
  for (P p : solid ? std::initializer_list<P>{P::BaseColor, P::CutColor, P::ColorByShare, P::Emission, P::Metalness, P::Roughness}
                   : std::initializer_list<P>{P::FillColor, P::FillOpacity, P::StrokeColor, P::StrokeOpacity})
    for (double v : n[p]) h = mix(h, v);
  if (n.paints) {
    for (const auto* g : {&n.paints->fill, &n.paints->stroke}) h = *g ? mix(h, **g) : mix(h, std::uint64_t(0));
    for (const eval::EvaluatedPaint& image : n.paints->maps) h = mix(h, image);
    if (n.paints->edge) h = mix(h, *n.paints->edge);
    for (const auto& given : n.paints->shader)  // what a shader makes of them is not known, so any other number is another look
      for (double v : given) h = mix(h, v);
  }
  if (n.geometry.bent)
    for (float v : *n.geometry.bent) h = mix(h, double(v));
  if (n.geometry.path) {
    for (double v : n.geometry.path->points) h = mix(h, v);
  } else {
    std::uint64_t w[4];
    static_assert(sizeof n.geometry.resource.bytes == sizeof w);
    std::memcpy(w, n.geometry.resource.bytes.data(), sizeof w);
    for (std::uint64_t v : w) h = mix(h, v);
    h = mix(mix(mix(h, n.geometry.first), n.geometry.last), n.geometry.along);
    if (n.geometry.head) h = mix(mix(h, n.geometry.head_point[0]), n.geometry.head_point[1]);
  }
  return h | 1;
}

// A number that a shader of the scene's own is given: of a field, the moment of a field's samples or of a video, or how far
// the shader reaches. What is drawn of it is not known here; that it is another number is. It counts while the shader draws:
// as an effect that is on, or on a surface that is drawn, itself or by a texture that such a one reads.
struct Given {
  P what;
  std::set<std::uint32_t> effects, wearers;
};
std::map<std::uint32_t, Given> given_to_shaders(const S::Composition& c) {
  const auto& nodes = *c.nodes();
  std::map<std::uint32_t, Given> out;
  std::map<std::uint32_t, std::vector<std::uint32_t>> values;  // by shader
  for (std::uint32_t i = 0; i < nodes.size(); ++i)
    if (nodes[i]->kind_type() == S::NodeKind::ShaderValue && nodes[i]->parent() >= 0) values[std::uint32_t(nodes[i]->parent())].push_back(i);
  const auto add = [&](std::uint32_t shader, std::set<std::uint32_t> Given::* by, std::uint32_t user) {
    const auto tell = [&](std::uint32_t node, P what) { (out.try_emplace(node, Given{what, {}, {}}).first->second.*by).insert(user); };
    for (const std::uint32_t s : eval::shaders_of(c, shader)) {
      tell(s, P::ShaderReach);
      for (const std::uint32_t v : values[s]) tell(v, P::ShaderElement);
    }
    for (const std::uint32_t f : eval::fields_of(c, shader)) tell(f, eval::given_by(nodes[f]->kind_type()));
  };
  if (c.effects())
    for (const std::uint32_t e : *c.effects()) add(e, &Given::effects, e);
  for (std::uint32_t i = 0; i < nodes.size(); ++i)
    if (const std::uint32_t shader = eval::material_of(*nodes[i]); shader < nodes.size()) add(shader, &Given::wearers, i);
  return out;
}

// What each node looks like at the k-th of `count` frames, `frame(k)`, 0 when it is not seen, given to
// `take(k, looks, told)` on a few threads. `framed`: nor when it is flat and outside the frame. `told`, by the node that
// gives it, is what the scene's own shaders are given.
template <class Frame, class Take>
void each_look(const S::Composition& c, const eval::SceneEvaluator& evaluator, std::size_t count, const Frame& frame,
               bool framed, const Take& take) {
  const auto& nodes = *c.nodes();
  const std::uint32_t n = nodes.size();
  std::vector<std::vector<std::uint32_t>> children(n), below(n);  // `below`: whatever part a child is
  std::vector<std::uint32_t> roots, view;  // `view`: what every solid's picture depends on
  std::vector<std::uint32_t> acts;          // the nodes that are, or lie in, a clip or a mask, or fade what they draw as one
  std::vector<char> in_part(n, 0), fades(n, 0);
  const std::vector<char> copies = eval::flat_copies(c);
  if (const auto* tracks = c.tracks())
    for (const S::Track* t : *tracks)
      if (t->property() == P::LayerOpacity && t->node() < n) fades[t->node()] = 1;
  for (std::uint32_t i = 0; i < n; ++i) {
    const std::int32_t up = nodes[i]->parent();
    if (up >= 0) below[std::size_t(up)].push_back(i);
    in_part[i] = !eval::takes_room(nodes[i]->part()) || (up >= 0 && in_part[std::size_t(up)]);
    if (nodes[i]->part() == S::Part::Source || (up >= 0 && copies[std::size_t(up)])) {
      // no frame paints it: a change of it shows in what the pictures of it paint, or in its copies
    } else if (up < 0)
      roots.push_back(i);
    else if (nodes[i]->part() == S::Part::Content)  // nobody sees a clip's or a mask's ink, only what it leaves
      children[std::size_t(up)].push_back(i);
    if (in_part[i] || fades[i]) acts.push_back(i);
    if (nodes[i]->kind_type() == S::NodeKind::Camera || nodes[i]->kind_type() == S::NodeKind::Light ||
        nodes[i]->kind_type() == S::NodeKind::Cutter || nodes[i]->kind_type() == S::NodeKind::SurfaceMark)
      view.push_back(i);
  }

  const std::vector<eval::Ordered> ordered = eval::ordered_nodes(c);
  const std::map<std::uint32_t, Given> given = given_to_shaders(c);

  const eval::FrameGrid& grid = evaluator.grid();
  in_parallel(count, [&] { return Ink(evaluator, c); }, [&](std::size_t k, Ink& ink) {
    const eval::EvaluatedScene s = seen_at(evaluator, c, grid.frame_start(frame(k)));
    std::vector<std::uint64_t> out(n);
    std::uint64_t seen_from = 0;
    for (std::uint32_t i : view) {
      if (nodes[i]->kind_type() != S::NodeKind::Camera && !s.nodes[i].visible) {  // an unlit lamp, or what cuts nothing, whatever it does
        seen_from = mix(seen_from, std::uint64_t(0));
        continue;
      }
      for (double v : s.nodes[i].world) seen_from = mix(seen_from, v);
      for (P p : {P::VerticalFov, P::OrthoHeight, P::ExposureEv100, P::LightColor, P::Illuminance, P::Power, P::HorizonColor, P::GroundColor, P::LampRadius, P::ConeAngle, P::ConeSoftness,
                  P::LightSpecular, P::LightDiffuse})
        for (double v : s.nodes[i][p]) seen_from = mix(seen_from, v);
    }
    // What a clip, a mask or a fade does to the picture of everything in its group.
    std::vector<std::uint64_t> effect(acts.empty() ? 0 : n);
    for (std::uint32_t i : acts) {
      eval::EvaluatedNode x = s.nodes[i];
      std::uint32_t at = i;  // the group it acts on
      if (in_part[i]) {
        if (nodes[i]->part() == S::Part::Clip) x.opacity = x.properties[std::size_t(P::FillOpacity)][0] = 1;
        while (eval::takes_room(nodes[at]->part())) at = std::uint32_t(nodes[at]->parent());
        at = std::uint32_t(nodes[at]->parent());
      }
      effect[at] = mix(mix(effect[at], in_part[i] ? look(x) : std::uint64_t(0)), x[P::LayerOpacity][0]);
    }
    if (!effect.empty()) {  // on all it holds, and on what stands in it beside a node of its own
      const eval::Beside beside(ordered, [&](std::uint32_t i) -> const eval::EvaluatedNode& { return s.nodes[i]; });
      const std::vector<std::uint64_t> own = beside.empty() ? std::vector<std::uint64_t>{} : effect;
      const auto parent = [&](std::uint32_t i) { return nodes[i]->parent(); };
      for (std::uint32_t i = 0; i < n; ++i) {  // parents precede children
        if (beside.away(i)) {
          for (std::uint32_t a : eval::layers_over(i, parent, [&](std::uint32_t m) { return beside.host(m); }))
            if (a != i && own[a]) effect[i] = mix(effect[i], own[a]);
        } else if (parent(i) >= 0 && effect[std::size_t(parent(i))]) {
          effect[i] = mix(effect[i], effect[std::size_t(parent(i))]);
        }
      }
    }
    std::vector<std::pair<std::uint32_t, Box>> under;  // flat nodes painted so far
    for (std::uint32_t i : paint_order(children, roots, ordered, s)) {
      const eval::EvaluatedNode& x = s.nodes[i];
      if (nodes[i]->kind_as_Copies() && x.visible && eval::opacity_shows(x.opacity)) {  // by its rows, and what they copy
        std::uint64_t w[4], h = mix(std::uint64_t(1), x.opacity);
        const ir::Hash rows = evaluator.copied_rows(i, s);
        static_assert(sizeof rows.bytes == sizeof w);
        std::memcpy(w, rows.bytes.data(), sizeof w);
        for (std::uint64_t v : w) h = mix(h, v);
        for (double v : x.world) h = mix(h, v);
        for (const std::uint32_t m : eval::may_hold(i, below, {})) h = mix(h, look(s.nodes[m]));
        if (!effect.empty()) h = mix(h, effect[i]);
        out[i] = h | 1;
        continue;
      }
      std::uint64_t h = look(x);
      if (!h) continue;
      if (!effect.empty() && effect[i]) h = mix(h, effect[i]) | 1;
      if (x.paints)
        for (const auto* use : {&x.paints->fill, &x.paints->stroke})
          if (*use && (*use)->kind == eval::EvaluatedPaint::Kind::Soft) {  // and what the picture is of
            for (const std::uint32_t m : eval::may_hold((*use)->source, below, ordered)) h = mix(h, look(s.nodes[m])) | 1;
          }
      if (whole(x)) {
        out[i] = h;
        continue;
      }
      if (!flat(x)) {
        if (x.geometry.kind == K::Kernel || x.geometry.kind == K::Shape)
          for (double v : evaluator.surface_inputs(i, s)) h = mix(h, v);
        out[i] = mix(h, seen_from) | 1;
        continue;
      }
      if (framed && ink.off_frame(s, i)) continue;
      out[i] = h;
      const Box b = ink.box(s, i);
      if (b.empty()) continue;
      // An opaque fill over an element: from here it is another picture, or none.
      for (std::uint32_t u : ink.cover(s, i, under)) out[u] = 0;
      under.emplace_back(i, b);
    }
    std::vector<std::pair<std::uint32_t, std::uint64_t>> told;
    for (const auto& [node, g] : given) {
      if (std::none_of(g.effects.begin(), g.effects.end(), [&](std::uint32_t e) { return s.nodes[e].visible; }) &&
          std::none_of(g.wearers.begin(), g.wearers.end(), [&](std::uint32_t w) { return out[w]; }))
        continue;
      std::uint64_t h = 1;
      for (double v : s.nodes[node][g.what]) h = mix(h, v);
      told.emplace_back(node, h | 1);
    }
    take(k, std::move(out), told);
  });
}

}  // namespace

std::vector<Stretch> stills(const ir::Container& package, const eval::SceneEvaluator& evaluator, const Stretch& within,
                            double least, bool told) {
  const S::Composition* c = package.package()->composition();
  if (!c || !c->nodes()) return {};
  std::vector<std::uint64_t> shaders;  // what they are told in the pictures last taken
  auto pictures = [&](std::size_t count, const auto& frame) {
    std::vector<std::uint64_t> out(count);
    shaders.assign(count, 0);
    each_look(*c, evaluator, count, frame, true, [&](std::size_t k, const std::vector<std::uint64_t>& looks, const auto& given) {
      for (std::uint64_t h : looks) out[k] = mix(out[k], h);
      for (const auto& [node, h] : given) shaders[k] = mix(mix(shaders[k], std::uint64_t(node)), h);
      if (told) out[k] = mix(out[k], shaders[k]);
    });
    return out;
  };
  // A rest of `least` seconds holds that many instants wherever it starts: only where so many in a
  // row are one picture is every frame looked at, out to the instants that are not.
  const Instants instants(evaluator.grid(), within.last + 1);
  std::size_t skip = 0;
  while (skip < instants.count() && instants.frame(skip) < within.first) ++skip;
  auto instant = [&](std::size_t k) { return instants.frame(skip + k); };
  const std::vector<std::uint64_t> coarse = pictures(instants.count() - skip, instant);
  std::vector<Stretch> out;
  for (std::size_t k = 0, end; k < coarse.size(); k = end) {
    end = k + 1;
    while (end < coarse.size() && coarse[end] == coarse[k]) ++end;
    if (end - k < instants.in(least)) continue;
    const std::int64_t first = k ? instant(k - 1) + 1 : within.first, last = end < coarse.size() ? instant(end) - 1 : within.last;
    const std::vector<std::uint64_t> every =
        pictures(std::size_t(last - first + 1), [&](std::size_t f) { return first + std::int64_t(f); });
    for (std::size_t f = 0, to; f < every.size(); f = to) {
      to = f + 1;
      while (to < every.size() && every[to] == every[f]) ++to;
      out.push_back({first + std::int64_t(f), first + std::int64_t(to) - 1,
                     std::any_of(shaders.begin() + std::ptrdiff_t(f), shaders.begin() + std::ptrdiff_t(to), [&](std::uint64_t h) { return h != shaders[f]; })});
    }
  }
  return out;
}

std::vector<std::int64_t> settled_frames(const ir::Container& package, const eval::SceneEvaluator& evaluator,
                                         const Moments& options) {
  const S::Composition* c = package.package()->composition();
  if (evaluator.duration() <= 0 || !c || !c->nodes()) return {};
  const std::uint32_t n = c->nodes()->size();
  // The instants, then the last frame where none falls on it.
  const Instants instants(evaluator.grid(), evaluator.duration());
  const std::size_t tenths = instants.count();
  auto frame = [&](std::size_t k) { return k < tenths ? instants.frame(k) : instants.frames - 1; };
  const std::size_t samples = tenths + (instants.frame(tenths - 1) != instants.frames - 1);
  std::vector<std::vector<std::uint64_t>> looks(samples);  // by instant, by node; last, the picture with nothing in it
  each_look(*c, evaluator, samples, frame, false, [&](std::size_t k, std::vector<std::uint64_t>&& seen, const auto& told) {
    for (const auto& [node, h] : told) seen[node] = h;  // a definition has no look of its own
    seen.push_back(std::none_of(seen.begin(), seen.end(), [](std::uint64_t h) { return h; }));
    looks[k] = std::move(seen);
  });

  // Each rest, as samples [first, last]. The frames between two samples are not looked at, so a rest
  // is known to hold from its first sample to its last, and its last sample is the frame taken.
  struct Rest {
    std::size_t first, last;
  };
  const std::size_t least = instants.in(options.rest);
  std::vector<Rest> rests;
  std::vector<char> changed(samples);  // since the sample before
  for (std::uint32_t i = 0; i <= n; ++i)
    for (std::size_t k = 0; k < samples;) {
      std::size_t end = k + 1;
      while (end < samples && looks[end][i] == looks[k][i]) ++end;
      if (end < samples) changed[end] = 1;
      if (looks[k][i] && std::min(end, tenths) - std::min(k, tenths) >= least) rests.push_back({k, end - 1});
      k = end;
    }
  std::sort(rests.begin(), rests.end(), [](const Rest& a, const Rest& b) { return a.last < b.last; });

  std::vector<std::size_t> taken;
  for (const Rest& r : rests)
    if (taken.empty() || taken.back() < r.first) taken.push_back(r.last);
  if (taken.empty() || taken.back() != samples - 1) taken.push_back(samples - 1);

  // Between two frames taken, the changing part, looked at every `gap` seconds.
  const std::size_t gap = instants.in(options.gap);
  std::vector<std::int64_t> out;
  std::size_t from = 0;
  for (std::size_t t : taken) {
    std::vector<std::size_t> moving;
    for (std::size_t k = from + 1; k <= t; ++k)
      if (changed[k]) moving.push_back(k);
    const std::size_t parts = moving.size() / gap + 1;
    for (std::size_t p = 1; p < parts; ++p) out.push_back(frame(moving[moving.size() * p / parts]));
    out.push_back(frame(t));
    from = t;
  }
  return out;
}

}  // namespace palladion::daemon::lint
