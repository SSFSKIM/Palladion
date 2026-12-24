#include "random_picture.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace palladion::reference::testing {
namespace {

struct Random {  // splitmix64
  std::uint64_t s;
  std::uint64_t next() {
    std::uint64_t z = (s += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
  }
  double unit() { return double(next() >> 11) * 0x1p-53; }
  double in(double a, double b) { return a + (b - a) * unit(); }
  int below(int n) { return int(next() % std::uint64_t(n)); }
  bool one_in(int n) { return below(n) == 0; }
};

P2 place(Random& r, const Picture& f, bool grid) {
  P2 p{r.in(-0.2 * f.width, 1.2 * f.width), r.in(-0.2 * f.height, 1.2 * f.height)};
  return grid ? P2{std::round(p.x), std::round(p.y)} : p;
}

Contour contour(Random& r, const Picture& f, bool stroke) {
  const bool grid = r.one_in(5);
  Contour c;
  c.start = place(r, f, grid);
  c.closed = stroke && r.one_in(2);
  P2 at = c.start;
  const int n = stroke ? 1 + r.below(4) : 2 + r.below(4);
  for (int i = 0; i < n; ++i) {
    Segment s{1 + r.below(3), {}};
    for (int k = 0; k < s.degree; ++k) s.p[std::size_t(k)] = place(r, f, grid);
    if (r.one_in(6)) s.p[0] = at;                                                     // a handle on its anchor, or no length
    if (s.degree == 3 && r.one_in(6)) s.p[1] = s.p[2];
    if (r.one_in(12)) s.p[std::size_t(s.degree - 1)] = c.start;                       // comes back
    if (s.degree == 3 && r.one_in(10)) {                                              // small and tight
      for (P2& p : s.p) p = at + P2{r.in(-2, 2), r.in(-2, 2)};
    }
    at = s.end();
    c.segments.push_back(s);
  }
  // Closed: it ends where it starts, as the picture's maker sees to.
  if (c.closed && !(at == c.start)) c.segments.push_back({1, {c.start}});
  return c;
}

Paint paint(Random& r, const Picture& f, bool gradients) {
  const auto color = [&] {
    std::array<double, 4> c{r.unit(), r.unit(), r.unit(), r.one_in(2) ? 1.0 : r.unit()};
    for (int q = 0; q < 3; ++q)
      if (r.one_in(5)) c[std::size_t(q)] = double(r.below(2));
    return c;
  };
  Paint p;
  p.color = color();
  if (!gradients || r.one_in(3)) return p;
  p.kind = r.one_in(2) ? Paint::Kind::Linear : Paint::Kind::Radial;
  p.spread = Paint::Spread(r.below(3));
  p.space = Paint::Space(r.below(3));
  p.premultiplied = r.one_in(2);
  const int n = 2 + r.below(3);
  for (int i = 0; i < n; ++i) p.stops.push_back({r.unit(), color()});
  std::sort(p.stops.begin(), p.stops.end(), [](const auto& a, const auto& b) { return a.place < b.place; });
  if (r.one_in(3)) p.stops[1].place = p.stops[0].place;
  if (r.one_in(2)) p.stops.front().place = 0;
  if (r.one_in(2)) p.stops.back().place = 1;
  const double turn = r.in(0, 6.3), k = std::exp(r.in(-1, 1)), l = std::exp(r.in(-1, 1));
  p.to_gradient = {k * std::cos(turn), k * std::sin(turn), -l * std::sin(turn), l * std::cos(turn), r.in(-3, 3), r.in(-3, 3)};
  const double w = f.width, h = f.height;
  p.from = {r.in(-w, w), r.in(-h, h), 0};
  p.to = {r.in(-w, w), r.in(-h, h), 0};
  // Stripes finer than a pixel take minutes; a few pictures have them.
  const double far = std::hypot(p.to[0] - p.from[0], p.to[1] - p.from[1]), least = r.one_in(20) ? 0.5 : 12;
  if (far < least) p.to[0] += p.to[0] < p.from[0] ? -least : least;
  if (p.kind == Paint::Kind::Radial) {
    p.to[2] = r.in(6, w);
    if (r.one_in(2)) p.from[2] = r.in(0, 6);
    if (r.one_in(2)) p.to = {p.from[0], p.from[1], p.from[2] + r.in(6, w)};  // about one centre
  }
  return p;
}

// A small image, drawn from six times its size down to a sixth of it, turned, mirrored and leaning.
Paint image(Random& r) {
  auto made = std::make_shared<Pixels>();
  made->width = 1 + r.below(9);
  made->height = 1 + r.below(9);
  const bool solid = r.one_in(3);
  for (int k = 0; k < made->width * made->height * 4; ++k)
    made->rgba.push_back(std::uint8_t(k % 4 == 3 && solid ? 255 : r.one_in(3) ? 255 * r.below(2) : r.below(256)));
  Paint p;
  p.kind = Paint::Kind::Image;
  p.color = {r.unit(), r.unit(), r.unit(), 1};
  p.image = made;
  p.pixelated = r.one_in(3);
  p.tinted = r.one_in(4);
  p.wrap = {Paint::Spread(r.below(3)), Paint::Spread(r.below(3))};
  const double turn = r.one_in(3) ? 0 : r.in(0, 6.3), large = p.pixelated ? 1.1 : 1.8, k = std::exp(r.in(-1.8, large)),
               l = r.one_in(2) ? k : std::exp(r.in(-1.8, large));
  const double lean = r.one_in(3) ? r.in(-1, 1) : 0;
  p.to_gradient = {k * std::cos(turn), k * std::sin(turn), l * (lean * std::cos(turn) - std::sin(turn)),
                   l * (lean * std::sin(turn) + std::cos(turn)), 0, 0};
  // Somewhere in the picture its first corner.
  const double x = r.in(-4, 20), y = r.in(-4, 12);
  p.to_gradient[4] = -(p.to_gradient[0] * x + p.to_gradient[2] * y);
  p.to_gradient[5] = -(p.to_gradient[1] * x + p.to_gradient[3] * y);
  return p;
}

}  // namespace

Picture random_picture(std::uint64_t seed, const Wants& wants) {
  Random r{seed * 7919 + 17};
  Picture f;
  f.width = 24;
  f.height = 16;
  f.background = {r.unit(), r.unit(), r.unit()};
  const auto region = [&](bool stroke) {
    Region g;
    g.stroke = stroke;
    g.even_odd = r.one_in(3);
    if (stroke) {
      g.half_width = 0.5 * std::exp(r.in(std::log(0.1), std::log(9.0)));
      g.join = Join(r.below(3));
      g.cap = Cap(r.below(3));
      g.miter_limit = r.one_in(3) ? r.in(0, 2) : r.in(1, 12);
    }
    const int n = 1 + r.below(2);
    for (int i = 0; i < n; ++i) g.contours.push_back(contour(r, f, stroke));
    f.regions.push_back(g);
    return std::uint32_t(f.regions.size() - 1);
  };
  const auto draw = [&](std::uint32_t group, std::vector<std::uint32_t> clips) {
    Draw d;
    d.region = region(wants.strokes && r.below(5) < 3);
    d.group = group;
    d.paint = paint(r, f, wants.gradients);
    if (wants.images && r.one_in(2)) d.paint = image(r);
    if (wants.blurs && r.one_in(2)) {
      // Another picture, turned and scaled, blurred by half a pixel to a dozen of the frame's.
      Paint& p = d.paint;
      p.kind = Paint::Kind::Soft;
      p.source = std::make_shared<const Picture>(random_picture(r.next(), {.strokes = true, .gradients = false, .groups = false, .images = wants.images}));
      const double turn = r.in(0, 6.3), k = std::exp(r.in(-0.5, 0.5)), blur = std::exp(r.in(std::log(0.5), std::log(12.0)));
      p.to_gradient = {k * std::cos(turn), k * std::sin(turn), -k * std::sin(turn), k * std::cos(turn), r.in(-3, 12), r.in(-3, 8)};
      p.sigma = {k * blur, k * blur * (r.one_in(2) ? 1 : r.in(0.5, 2))};
      p.fade = r.one_in(2) ? 1 : r.unit();
      p.tinted = r.one_in(3);
      p.inverse = p.tinted && r.one_in(2);
    }
    d.alpha = r.one_in(2) ? 1 : r.in(0.05, 1);
    d.clips = std::move(clips);
    f.draws.push_back(d);
  };
  std::function<void(std::uint32_t, std::vector<std::uint32_t>, int)> fill = [&](std::uint32_t group,
                                                                                std::vector<std::uint32_t> clips, int depth) {
    const int n = 1 + r.below(depth == 0 ? 4 : 3);
    for (int i = 0; i < n; ++i) {
      if (!wants.groups || depth >= 2 || r.one_in(2)) {
        draw(group, clips);
        continue;
      }
      std::vector<std::uint32_t> inner = clips;
      if (r.one_in(2)) inner.push_back(region(false));
      std::uint32_t g = group;
      if (!r.one_in(4)) {
        g = std::uint32_t(f.groups.size());
        Group made;
        made.parent = group;
        made.opacity = r.one_in(2) ? 1 : r.unit();
        made.blend = Blend(r.below(9));
        made.masked = r.one_in(3);
        f.groups.push_back(made);
      }
      fill(g, inner, depth + 1);
      if (g != group && f.groups[g].masked) {
        const std::uint32_t m = std::uint32_t(f.groups.size());
        Group mask;
        mask.parent = g;
        mask.is_mask = true;
        mask.luminance = r.one_in(2);
        f.groups.push_back(mask);
        fill(m, clips, depth + 2);
      }
    }
  };
  fill(0, {}, 0);
  return f;
}

}  // namespace palladion::reference::testing
