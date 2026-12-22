#include "palladion/daemon/lint/moments.h"

#include <algorithm>
#include <cmath>
#include <cstring>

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

Box box_of(const eval::EvaluatedNode& n) {
  Box b;
  b.add(n.bounds.min[0], n.bounds.min[1]);
  b.add(n.bounds.max[0], n.bounds.max[1]);
  return b;
}

}  // namespace

std::vector<std::int64_t> settled_frames(const ir::Container& package, const eval::SceneEvaluator& evaluator,
                                         const Moments& options) {
  const std::int64_t frames = evaluator.duration();
  const S::Composition* c = package.package()->composition();
  if (frames <= 0 || !c || !c->nodes()) return {};
  const auto& nodes = *c->nodes();
  const std::uint32_t n = nodes.size();
  std::vector<std::vector<std::uint32_t>> children(n);
  std::vector<std::uint32_t> roots, view;  // `view`: what every solid's picture depends on
  for (std::uint32_t i = 0; i < n; ++i) {
    nodes[i]->parent() < 0 ? roots.push_back(i) : children[std::size_t(nodes[i]->parent())].push_back(i);
    if (nodes[i]->kind_type() == S::NodeKind::Camera || nodes[i]->kind_type() == S::NodeKind::Light) view.push_back(i);
  }

  const eval::FrameGrid& grid = evaluator.grid();
  const std::int64_t step = sample_step(grid);
  const std::size_t samples = std::size_t((frames + step - 1) / step);
  // The last frame of sample k's tenth of a second is not looked at, so a rest is known to hold
  // from its first sample to its last, and its last sample is the frame taken.
  std::vector<std::vector<std::uint64_t>> looks(samples);
  in_parallel(samples, [] { return 0; }, [&](std::size_t k, int) {
    const eval::EvaluatedScene s = evaluator.evaluate(grid.frame_start(std::int64_t(k) * step));
    std::vector<std::uint64_t>& out = looks[k];
    out.resize(n);
    std::uint64_t seen_from = 0;
    for (std::uint32_t i : view) {
      for (double v : s.nodes[i].world) seen_from = mix(seen_from, v);
      for (P p : {P::VerticalFov, P::OrthoHeight, P::ExposureEv100, P::LightColor, P::Illuminance})
        for (double v : s.nodes[i][p]) seen_from = mix(seen_from, v);
    }
    std::vector<std::uint32_t> under;  // flat nodes painted so far
    for (std::uint32_t i : paint_order(children, roots, s)) {
      const eval::EvaluatedNode& x = s.nodes[i];
      std::uint64_t h = look(x);
      if (!h) continue;
      if (!flat(x)) {
        out[i] = mix(h, seen_from) | 1;
        continue;
      }
      out[i] = h;
      if (x.bounds.empty()) continue;
      const Box b = box_of(x);
      // An opaque fill over an element: from here it is another picture, or none.
      if (x.opacity * x[P::FillOpacity][0] >= 0.8 && b.width() > 0 && b.height() > 0)
        for (std::uint32_t u : under)
          if (out[u] && b.holds(box_of(s.nodes[u]))) out[u] = 0;
      under.push_back(i);
    }
  });

  // Each rest, as samples [first, last].
  struct Rest {
    std::size_t first, last;
  };
  const std::size_t least = std::max<std::size_t>(1, std::size_t(std::llround(options.rest / kSample)));
  std::vector<Rest> rests;
  std::vector<char> changed(samples);  // since the sample before
  for (std::uint32_t i = 0; i < n; ++i)
    for (std::size_t k = 0; k < samples;) {
      std::size_t end = k + 1;
      while (end < samples && looks[end][i] == looks[k][i]) ++end;
      if (end < samples) changed[end] = 1;
      if (looks[k][i] && end - k >= least) rests.push_back({k, end - 1});
      k = end;
    }
  std::sort(rests.begin(), rests.end(), [](const Rest& a, const Rest& b) { return a.last < b.last; });

  std::vector<std::size_t> taken;
  for (const Rest& r : rests)
    if (taken.empty() || taken.back() < r.first) taken.push_back(r.last);
  if (taken.empty() || taken.back() != samples - 1) taken.push_back(samples - 1);

  // Between two frames taken, the changing part, looked at every `gap` seconds.
  const std::size_t gap = std::max<std::size_t>(1, std::size_t(std::llround(options.gap / kSample)));
  std::vector<std::int64_t> out;
  std::size_t from = 0;
  for (std::size_t t : taken) {
    std::vector<std::size_t> moving;
    for (std::size_t k = from + 1; k <= t; ++k)
      if (changed[k]) moving.push_back(k);
    const std::size_t parts = moving.size() / gap + 1;
    for (std::size_t p = 1; p < parts; ++p) out.push_back(std::int64_t(moving[moving.size() * p / parts]) * step);
    out.push_back(std::int64_t(t) * step);
    from = t;
  }
  out.back() = frames - 1;
  out.erase(std::unique(out.begin(), out.end()), out.end());
  return out;
}

}  // namespace palladion::daemon::lint
