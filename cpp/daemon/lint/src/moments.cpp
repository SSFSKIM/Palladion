#include "palladion/daemon/lint/moments.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

#include "ink.h"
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

// What a node looks like at an instant, 0 when it is not drawn: equal values are one picture of it.
std::uint64_t look(const eval::EvaluatedNode& n) {
  if (n.geometry.kind == K::None || !n.visible || !eval::opacity_shows(n.opacity)) return 0;
  if (n.geometry.kind == K::Trail && !n.geometry.last) return 0;  // nothing traced yet
  const bool solid = n.geometry.kind == K::Mesh || n.geometry.kind == K::Kernel;
  const double width = eval::stroke_width(n);
  if (!solid && !eval::fill_shows(n[P::FillOpacity][0]) && !eval::stroke_shows(width, n[P::StrokeOpacity][0])) return 0;
  std::uint64_t h = mix(mix(std::uint64_t(n.geometry.kind), n.opacity), width);
  for (double v : n.world) h = mix(h, v);
  for (P p : solid ? std::initializer_list<P>{P::BaseColor, P::Emission, P::Metalness, P::Roughness}
                   : std::initializer_list<P>{P::FillColor, P::FillOpacity, P::StrokeColor, P::StrokeOpacity})
    for (double v : n[p]) h = mix(h, v);
  if (n.geometry.path) {
    for (double v : n.geometry.path->points) h = mix(h, v);
  } else {
    std::uint64_t w[4];
    static_assert(sizeof n.geometry.resource.bytes == sizeof w);
    std::memcpy(w, n.geometry.resource.bytes.data(), sizeof w);
    for (std::uint64_t v : w) h = mix(h, v);
    h = mix(mix(h, n.geometry.first), n.geometry.last);
    if (n.geometry.head) h = mix(mix(h, n.geometry.head_point[0]), n.geometry.head_point[1]);
  }
  return h | 1;
}

// What a surface's points are computed from beside its own parameters: the time, and the reads its
// graph takes. One per thread, each graph walked once.
class Inputs {
 public:
  explicit Inputs(const eval::SceneEvaluator& evaluator) : evaluator_(evaluator) {}
  std::uint64_t mixed(std::uint64_t h, const eval::EvaluatedNode& n, const eval::EvaluatedScene& s) {
    const auto [it, fresh] = leaves_.try_emplace(n.geometry.resource);
    if (fresh)
      if (const auto bytes = evaluator_.resource(n.geometry.resource))
        for (const S::ExprNode* x : *flatbuffers::GetRoot<S::ExprGraph>(bytes->data())->nodes()) {
          if (x->op() == S::ExprOp::Time) it->second.push_back(kTime);
          if (x->op() == S::ExprOp::Read) it->second.push_back(x->index());
        }
    for (std::uint32_t leaf : it->second) h = mix(h, leaf == kTime ? eval::FrameGrid::seconds(s.time) : s.reads[leaf]);
    return h;
  }

 private:
  static constexpr std::uint32_t kTime = 0xFFFFFFFF;
  const eval::SceneEvaluator& evaluator_;
  std::map<ir::Hash, std::vector<std::uint32_t>> leaves_;
};

// What each node looks like at each instant, then at the last frame where no instant falls on it.
struct Looks {
  Instants instants;
  std::size_t tenths;                         // the instants; `at` may hold the last frame besides
  std::vector<std::vector<std::uint64_t>> at;  // by instant, by node: 0 when it is not seen

  std::int64_t frame(std::size_t k) const { return k < tenths ? instants.frame(k) : instants.frames - 1; }
};

Looks looks_of(const S::Composition& c, const eval::SceneEvaluator& evaluator) {
  const std::int64_t frames = evaluator.duration();
  const auto& nodes = *c.nodes();
  const std::uint32_t n = nodes.size();
  std::vector<std::vector<std::uint32_t>> children(n);
  std::vector<std::uint32_t> roots, view;  // `view`: what every solid's picture depends on
  for (std::uint32_t i = 0; i < n; ++i) {
    nodes[i]->parent() < 0 ? roots.push_back(i) : children[std::size_t(nodes[i]->parent())].push_back(i);
    if (nodes[i]->kind_type() == S::NodeKind::Camera || nodes[i]->kind_type() == S::NodeKind::Light) view.push_back(i);
  }

  const eval::FrameGrid& grid = evaluator.grid();
  const Instants instants(grid, frames);
  Looks looks{instants, instants.count(), {}};
  looks.at.resize(looks.tenths + (instants.frame(looks.tenths - 1) != frames - 1));
  struct Own {
    Ink ink;
    Inputs inputs;
  };
  in_parallel(looks.at.size(), [&] { return Own{Ink(evaluator, c), Inputs(evaluator)}; }, [&](std::size_t k, Own& own) {
    const eval::EvaluatedScene s = evaluator.evaluate(grid.frame_start(looks.frame(k)));
    std::vector<std::uint64_t>& out = looks.at[k];
    out.resize(n);
    std::uint64_t seen_from = 0;
    for (std::uint32_t i : view) {
      if (nodes[i]->kind_type() == S::NodeKind::Light && !s.nodes[i].visible) {  // an unlit lamp, whatever it does
        seen_from = mix(seen_from, std::uint64_t(0));
        continue;
      }
      for (double v : s.nodes[i].world) seen_from = mix(seen_from, v);
      for (P p : {P::VerticalFov, P::OrthoHeight, P::ExposureEv100, P::LightColor, P::Illuminance})
        for (double v : s.nodes[i][p]) seen_from = mix(seen_from, v);
    }
    std::vector<std::pair<std::uint32_t, Box>> under;  // flat nodes painted so far
    for (std::uint32_t i : paint_order(children, roots, s)) {
      const eval::EvaluatedNode& x = s.nodes[i];
      std::uint64_t h = look(x);
      if (!h) continue;
      if (!flat(x)) {
        if (x.geometry.kind == K::Kernel) h = own.inputs.mixed(h, x, s);
        out[i] = mix(h, seen_from) | 1;
        continue;
      }
      out[i] = h;
      const Box b = own.ink.box(s, i);
      if (b.empty()) continue;
      // An opaque fill over an element: from here it is another picture, or none.
      if (x.opacity * x[P::FillOpacity][0] >= 0.8 && b.width() > 0 && b.height() > 0) {
        std::optional<Outline> cover;
        for (const auto& [u, box] : under) {
          if (!out[u] || !b.holds(box)) continue;
          if (!cover) cover = own.ink.outline(s, i);
          if (hides(*cover, own.ink.outline(s, u))) out[u] = 0;
        }
      }
      under.emplace_back(i, b);
    }
  });
  return looks;
}

}  // namespace

std::vector<Stretch> stills(const ir::Container& package, const eval::SceneEvaluator& evaluator, double least) {
  const S::Composition* c = package.package()->composition();
  if (evaluator.duration() <= 0 || !c || !c->nodes()) return {};
  const Looks looks = looks_of(*c, evaluator);
  std::vector<Stretch> out;
  for (std::size_t k = 0, end; k < looks.at.size(); k = end) {
    end = k + 1;
    while (end < looks.at.size() && looks.at[end] == looks.at[k]) ++end;
    if (end - k >= looks.instants.in(least)) out.push_back({looks.frame(k), looks.frame(end - 1)});
  }
  return out;
}

std::vector<std::int64_t> settled_frames(const ir::Container& package, const eval::SceneEvaluator& evaluator,
                                         const Moments& options) {
  const S::Composition* c = package.package()->composition();
  if (evaluator.duration() <= 0 || !c || !c->nodes()) return {};
  const std::uint32_t n = c->nodes()->size();
  const Looks looked = looks_of(*c, evaluator);
  const auto& [instants, tenths, looks] = looked;
  const std::size_t samples = looks.size();

  // Each rest, as samples [first, last]. The frames between two samples are not looked at, so a rest
  // is known to hold from its first sample to its last, and its last sample is the frame taken.
  struct Rest {
    std::size_t first, last;
  };
  const std::size_t least = instants.in(options.rest);
  std::vector<Rest> rests;
  std::vector<char> changed(samples);  // since the sample before
  for (std::uint32_t i = 0; i < n; ++i)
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
    for (std::size_t p = 1; p < parts; ++p) out.push_back(looked.frame(moving[moving.size() * p / parts]));
    out.push_back(looked.frame(t));
    from = t;
  }
  return out;
}

}  // namespace palladion::daemon::lint
