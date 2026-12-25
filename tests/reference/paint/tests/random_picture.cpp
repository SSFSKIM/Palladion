#include "random_picture.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <utility>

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

// The width's shares along it: often alike beside one another, now and then none; one that comes back as wide as it began.
void widen(Random& r, Contour& c) {
  if (r.one_in(6)) return;
  const bool gentle = r.one_in(3);
  c.widths.push_back(r.one_in(8) ? 0 : r.in(0, 2));
  for (const Segment& s : c.segments)
    for (int k = 0; k < s.degree; ++k) {
      const double before = c.widths.back();
      c.widths.push_back(r.one_in(5) ? before : r.one_in(10) ? 0 : gentle ? std::max(0.0, before + r.in(-0.3, 0.3)) : r.in(0, 2));
    }
  if (c.closed) c.widths.back() = c.widths.front();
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

// A net over the picture whose corners were moved about, so that some of its triangles lie over others, a few of them
// anywhere on top; and its places at rest.
std::shared_ptr<const Net> net(Random& r, const Picture& f) {
  auto made = std::make_shared<Net>();
  const int across = 1 + r.below(4), down = 1 + r.below(3);
  const double wild = r.one_in(3) ? 0 : r.in(0, 0.9), side = r.in(0.5, 2);
  std::vector<P2> now, rest;
  for (int y = 0; y <= down; ++y)
    for (int x = 0; x <= across; ++x) {
      const P2 cell{f.width * 1.2 / across, f.height * 1.2 / down}, p{(x - 0.08 * across) * cell.x, (y - 0.08 * down) * cell.y};
      now.push_back({p.x + wild * r.in(-1, 1) * cell.x, p.y + wild * r.in(-1, 1) * cell.y});
      rest.push_back({side * p.x + r.in(-3, 3), p.y / side + r.in(-3, 3)});
    }
  const auto add = [&](int a, int b, int c) {
    const auto at = [&](int k) { return std::size_t(k); };
    made->triangles.push_back({{now[at(a)], now[at(b)], now[at(c)]}, {rest[at(a)], rest[at(b)], rest[at(c)]}});
  };
  for (int y = 0; y < down; ++y)
    for (int x = 0; x < across; ++x) {
      const int a = y * (across + 1) + x;
      add(a, a + 1, a + across + 2);
      add(a, a + across + 2, a + across + 1);
    }
  for (int k = r.below(3); k > 0; --k) {
    const int first = int(now.size());
    for (int q = 0; q < 3; ++q) now.push_back(place(r, f, false)), rest.push_back(place(r, f, false));
    add(first, first + 1, first + 2);
  }
  return made;
}

std::vector<Paint::Stop> stops(Random& r) {
  std::vector<Paint::Stop> made;
  const int n = 2 + r.below(3);
  for (int i = 0; i < n; ++i) made.push_back({i == 0 ? 0 : i == n - 1 ? 1 : r.unit(), {r.unit(), r.unit(), r.unit(), r.one_in(3) ? r.unit() : 1}});
  std::sort(made.begin(), made.end(), [](const auto& a, const auto& b) { return a.place < b.place; });
  if (n > 2 && r.one_in(4)) made[1].place = made[2].place;
  return made;
}
// Smooth heights or distances, over so many cells.
std::shared_ptr<const Numbers> numbers(Random& r, int channels) {
  auto made = std::make_shared<Numbers>();
  made->width = 3 + r.below(10);
  made->height = 3 + r.below(8);
  made->channels = channels;
  std::vector<std::array<double, 4>> waves;
  for (int c = 0; c < channels; ++c) waves.push_back({r.in(-1, 1), r.in(-1, 1), r.in(0, 6), r.in(0.2, 0.5)});
  for (int y = 0; y < made->height; ++y)
    for (int x = 0; x < made->width; ++x)
      for (const auto& w : waves) made->v.push_back(std::uint16_t(65535 * (0.5 + w[3] * std::sin(w[0] * x + w[1] * y + w[2]))));
  return made;
}
std::shared_ptr<const Pixels> strokes(Random& r) {
  auto made = std::make_shared<Pixels>();
  made->width = 2 + r.below(8);
  made->height = 2 + r.below(8);
  for (int k = 0; k < made->width * made->height * 4; ++k) made->rgba.push_back(std::uint8_t(k % 4 == 3 ? 255 : r.below(256)));
  return made;
}
std::array<double, 6> turned(Random& r, double most);
// Strokes of many of the image's pixels each, all of which lead to one middle and have one blue, as an author's have.
void brushed(Random& r, Paint& p, Paint::Form& form) {
  auto made = std::make_shared<Pixels>();
  const int size = 3 + r.below(10), across = 2 + r.below(3), down = 2 + r.below(3);
  made->width = size * across, made->height = size * down;
  const double k = size / r.in(0.5, 6);  // of the image's pixels to a unit
  p.to_image = {k, 0, 0, k, r.in(-9, 9), r.in(-9, 9)};
  form.stroke_reach = 0.8 * size / k, form.stroke_share = r.one_in(3) ? 0 : r.unit();
  for (auto& l : form.lights) l.grain = r.one_in(4) ? 0 : r.unit();
  std::vector<std::uint8_t> blue;
  for (int s = 0; s < across * down; ++s) blue.push_back(std::uint8_t(r.below(256)));
  const auto way = [&](int at) { return std::uint8_t(std::lround(128 + 127 * (0.5 * size - (at % size + 0.5)) / k / form.stroke_reach)); };
  for (int y = 0; y < made->height; ++y)
    for (int x = 0; x < made->width; ++x)
      for (const std::uint8_t c : {way(x), way(y), blue[std::size_t(y / size * across + x / size)], std::uint8_t(255)}) made->rgba.push_back(c);
  p.image = made;
  p.wrap = {Paint::Spread(2 * r.below(2)), Paint::Spread(2 * r.below(2))};  // turned round, a way would lead off
}
std::array<double, 6> turned(Random& r, double most) {
  const double turn = r.in(0, 6.3), k = std::exp(r.in(-most, most)), l = std::exp(r.in(-most, most));
  return {k * std::cos(turn), k * std::sin(turn), -l * std::sin(turn), l * std::cos(turn), r.in(-3, 3), r.in(-3, 3)};
}

Paint field(Random& r, const Picture& f) {
  auto made = std::make_shared<Paint::Field>();
  made->width = f.width * r.in(0.8, 1.5);
  made->height = f.height * r.in(0.8, 1.5);
  made->offset = r.in(-1, 1);
  made->softness = r.one_in(3) ? 0 : r.in(0, 6);
  made->keeps_width = !r.one_in(4);
  if (r.one_in(3)) made->from = r.in(-1, -0.2), made->to = r.in(0.2, 1);
  for (int k = r.one_in(8) ? 0 : 1 + r.below(3); k > 0; --k) {
    const bool soft = r.one_in(2);
    const double low = -r.in(3, 12);
    made->sets.push_back({numbers(r, soft ? 2 : 1), soft ? 1 : 0, soft ? 0 : -1, r.in(-0.3, 1), low, r.in(3, 12), r.in(0, 5)});
  }
  Paint p;
  p.kind = Paint::Kind::Field;
  p.stops = stops(r);
  p.space = Paint::Space(r.below(3));
  p.premultiplied = r.one_in(2);
  p.to_gradient = turned(r, 0.3);
  p.from_rest = turned(r, 0.2);
  if (r.one_in(2)) p.image = strokes(r), p.to_image = turned(r, 1), made->grain = r.in(-2, 2), p.wrap = {Paint::Spread(r.below(3)), Paint::Spread(r.below(3))};
  p.field = std::move(made);
  return p;
}

Paint form(Random& r, const Picture& f) {
  using Piece = Paint::Form::Piece;
  auto made = std::make_shared<Paint::Form>();
  const auto mark = [&] { return std::array<double, 4>{r.in(0, f.width), r.in(0, f.height), r.in(-3, 3), r.one_in(8) ? 0 : r.in(1, 8)}; };
  made->melt = r.one_in(3) ? 0 : r.in(0, 4);
  std::array<double, 4> last = mark();
  for (int k = r.one_in(10) ? 0 : 1 + r.below(5); k > 0; --k) {
    Piece c;
    c.from = last;
    c.to = last = mark();
    if (r.one_in(5)) c.to[0] = c.from[0], c.to[1] = c.from[1];
    if (r.one_in(4)) c.from[3] *= 0.05, c.to[3] *= 0.05;  // far thinner than a pixel
    c.flat = r.in(0.3, 1.5);
    if (r.one_in(4)) c.shape = Piece::Shape::Swell, c.from[3] += r.one_in(3) ? 0.1 : 1;
    if (r.one_in(4)) {
      c.shape = Piece::Shape::Picture;
      c.channel = r.below(2);
      c.picture = numbers(r, 2);
      c.to_picture = turned(r, 0.2);
      for (double& v : c.to_picture) v *= 0.4;
      c.low = -r.in(0, 5), c.high = r.in(0, 5);
    }
    made->pieces.push_back(std::move(c));
  }
  for (int k = r.one_in(10) ? 0 : 1 + r.below(3); k > 0; --k) {
    Paint::Form::Light l;
    l.stops = stops(r);
    l.space = Paint::Space(r.below(3));
    l.premultiplied = r.one_in(2);
    l.far = r.one_in(3);
    l.add = r.one_in(4);
    l.lamp = {r.in(-10, 34), r.in(-10, 26), r.in(3, 20)};
    if (l.far) l.lamp = {r.in(-1, 1), r.in(-1, 1), r.in(-0.3, 1)};
    l.at = r.in(-0.3, 0.9);
    l.softness = r.one_in(4) ? 0 : r.in(0, 0.6);
    l.gain = r.in(0.4, 2);
    l.reach = r.one_in(2) ? 0 : r.in(5, 40);
    l.cut = r.one_in(2) ? 0 : r.in(0, 0.4);
    if (r.one_in(4)) l.rim_from = r.in(0, 0.3), l.rim_to = l.rim_from + r.in(0.1, 0.5);
    l.grain = r.one_in(2) ? 0 : r.in(-1.5, 1.5);
    made->lights.push_back(std::move(l));
  }
  Paint p;
  p.kind = Paint::Kind::Form;
  p.color = {r.unit(), r.unit(), r.unit(), r.one_in(3) ? r.unit() : 1};
  p.to_gradient = turned(r, 0.2);
  p.from_rest = turned(r, 0.2);
  if (r.one_in(2)) p.image = strokes(r), p.to_image = turned(r, 1.6), made->stroke_reach = r.in(0, 6), made->stroke_share = r.unit(), p.wrap = {Paint::Spread(r.below(3)), Paint::Spread(r.below(3))};
  p.form = std::move(made);
  return p;
}

// What takes the lamps from a form's lights: capsules over it, in a space that is turned, mirrored and squashed.
void cast(Random& r, const Picture& f, Paint::Form& form) {
  for (int k = 1 + r.below(3); k > 0; --k) {
    Paint::Form::Caster c;
    c.place = turned(r, 0.2);
    const double x = r.in(0.4, 2) * (r.one_in(4) ? -1 : 1), y = r.one_in(2) ? std::fabs(x) : r.in(0.4, 2), size = std::sqrt(std::fabs(x * y));
    c.place = {c.place[0] * x, c.place[1] * x, c.place[2] * y, c.place[3] * y, c.place[4], c.place[5]};
    c.rise = r.one_in(3) ? 0 : r.in(0, 8), c.alpha = r.one_in(2) ? 1 : r.unit();
    const auto mark = [&] { return std::array<double, 4>{r.in(0, f.width) / x, r.in(0, f.height) / y, r.in(-1, 8) / size, (r.one_in(8) ? 0 : r.in(0.5, 5)) / size}; };
    std::array<double, 4> last = mark();
    for (int q = 1 + r.below(3); q > 0; --q) {
      Paint::Form::Piece p;
      p.from = last, p.to = last = r.one_in(4) ? last : mark();
      if (r.one_in(4)) p.to[3] = p.from[3];
      if (r.one_in(8)) p.from[3] *= 0.05, p.to[3] *= 0.05;
      p.flat = r.in(0.3, 1.5);
      c.capsules.push_back(std::move(p));
    }
    form.casters.push_back(std::move(c));
  }
  form.shadow_reach = r.one_in(3) ? 0 : r.in(3, 25);
  form.shadow_softness = r.one_in(4) ? 0 : r.in(0.05, 4);
  form.shadow_lift = r.one_in(2) ? 0 : r.unit();
  for (std::size_t l = 0; l < form.lights.size(); ++l) {
    if (l > 0 && r.one_in(2)) form.lights[l].far = form.lights[0].far, form.lights[l].lamp = form.lights[0].lamp;
    form.lights[l].shadowed = r.one_in(4) ? 0 : r.one_in(2) ? 1 : r.unit();
  }
  if (!r.one_in(3)) form.shadow_spread = r.in(0, 1);
}

// The grain's image, some ten of its pixels to one of the picture's or one to ten of them.
std::shared_ptr<const Pixels> grain(Random& r) {
  auto made = std::make_shared<Pixels>(*strokes(r));
  if (r.one_in(3))  // black and white
    for (std::size_t k = 0; k < made->rgba.size(); ++k)
      if (k % 4 != 3) made->rgba[k] = made->rgba[k] < 128 ? 0 : 255;
  return made;
}
double strength(Random& r) { return r.one_in(4) ? 1 : r.unit(); }

// `outline`'s, from hard to wider than the picture; what it reaches is all of that.
std::shared_ptr<const SoftEdge> edge(Random& r, const Picture& f, Region outline, bool nets, std::array<double, 6>& to_edge) {
  auto made = std::make_shared<SoftEdge>();
  if (r.one_in(3)) {  // said in other coordinates
    to_edge = turned(r, 0.3);
    const auto in = [&](P2 p) { return P2{to_edge[0] * p.x + to_edge[2] * p.y + to_edge[4], to_edge[1] * p.x + to_edge[3] * p.y + to_edge[5]}; };
    for (Contour& c : outline.contours) {
      c.start = in(c.start);
      for (Segment& s : c.segments)
        for (P2& p : s.p) p = in(p);
    }
  }
  made->outline = std::move(outline);
  made->softness = r.one_in(12) ? 0 : std::exp(r.in(std::log(0.05), std::log(30.0)));
  for (int k = r.one_in(2) ? 0 : 1 + r.below(3); k > 0; --k) made->places.push_back({place(r, f, false), r.one_in(3) ? 0 : r.in(0, 2)});
  if (r.one_in(2)) {
    made->stops = stops(r);
    made->space = Paint::Space(r.below(3));
    made->premultiplied = r.one_in(2);
    if (r.one_in(3)) made->from = r.in(-0.5, 0), made->to = r.in(0.1, 0.6);
  }
  if (r.one_in(2)) {
    made->image = grain(r);
    made->grain = strength(r);
    made->wrap = {Paint::Spread(r.below(3)), Paint::Spread(r.below(3))};
    made->to_image = turned(r, 0.9);
    if (nets && !r.one_in(3)) made->net = net(r, f);
  }
  return made;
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
    for (int i = 0; i < n; ++i) {
      g.contours.push_back(contour(r, f, stroke));
      if (stroke && wants.widths) widen(r, g.contours.back());
    }
    f.regions.push_back(g);
    return std::uint32_t(f.regions.size() - 1);
  };
  if (wants.tilts)
    for (int k = 0; k < 2; ++k) {
      // Turned, scaled and made a perspective about a point near the middle, now and then with its horizon in the frame.
      const auto m = turned(r, 0.5);
      const double steep = r.one_in(3) ? 0.12 : 0.03, g = r.in(-steep, steep), h = r.in(-steep, steep), size = std::exp(r.in(-1, 1));
      const P2 c{r.in(6, 18), r.in(4, 12)}, o{m[0] * c.x + m[2] * c.y, m[1] * c.x + m[3] * c.y}, to{r.in(8, 16), r.in(5, 11)};
      const double w = 1 - g * c.x - h * c.y;
      std::array<double, 9> t{m[0] + to.x * g, m[2] + to.x * h, to.x * w - o.x, m[1] + to.y * g, m[3] + to.y * h, to.y * w - o.y, g, h, w};
      for (double& v : t) v *= size;  // it says the same
      f.tilts.push_back(t);
    }
  const auto tilt = [&] { return wants.tilts && !r.one_in(5) ? r.below(2) : -1; };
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
      p.source = std::make_shared<const Picture>(random_picture(r.next(), {.strokes = true, .gradients = false, .groups = false, .images = wants.images, .lit = wants.lit, .edges = wants.edges, .based = wants.based, .cast = wants.cast, .torn = wants.torn}));
      const double turn = r.in(0, 6.3), k = std::exp(r.in(-0.5, 0.5)), blur = std::exp(r.in(std::log(0.5), std::log(12.0)));
      p.to_gradient = {k * std::cos(turn), k * std::sin(turn), -k * std::sin(turn), k * std::cos(turn), r.in(-3, 12), r.in(-3, 8)};
      p.sigma = {k * blur, k * blur * (r.one_in(2) ? 1 : r.in(0.5, 2))};
      if (wants.streaks) p.sigma[std::size_t(r.below(2))] = 0;
      p.fade = r.one_in(2) ? 1 : r.unit();
      p.tinted = r.one_in(3);
      p.inverse = p.tinted && r.one_in(2);
    }
    if (wants.lit && !r.one_in(4)) d.paint = r.one_in(2) ? field(r, f) : form(r, f);
    if (wants.nets && d.paint.kind != Paint::Kind::Solid && !r.one_in(4)) {
      Paint& p = d.paint;
      // What led to its own coordinates leads there from the rest; the picture's lie on the drawing now, turned a little.
      if (!p.field && !p.form) p.from_rest = std::exchange(p.to_gradient, turned(r, 0.2));
      Picture bent;
      const auto& m = p.to_gradient;
      bent.width = f.width, bent.height = f.height;
      auto n = *net(r, bent);
      for (auto& t : n.triangles)
        for (P2& q : t.now) q = {m[0] * q.x + m[2] * q.y + m[4], m[1] * q.x + m[3] * q.y + m[5]};
      p.net = std::make_shared<const Net>(std::move(n));
    }
    if (wants.based && d.paint.form) {
      // A paint under the lights, on the same net or beside it.
      auto made = std::make_shared<Paint::Form>(*d.paint.form);
      Paint b = r.one_in(3) ? image(r) : r.one_in(3) ? field(r, f) : paint(r, f, true);
      if (d.paint.net && b.kind != Paint::Kind::Solid && r.one_in(2)) {
        const std::array<double, 6> same{1, 0, 0, 1, 0, 0};
        if (b.field) b.to_gradient = same;
        else b.from_rest = std::exchange(b.to_gradient, same);
        b.net = d.paint.net;
      }
      if ((b.kind == Paint::Kind::Linear || b.kind == Paint::Kind::Radial) && r.one_in(4)) {
        if (!b.net) b.from_rest = turned(r, 0.2);
        b.image = grain(r), b.grain = strength(r), b.to_image = turned(r, 0.9);
      }
      const auto color = [&](double most) { return std::array<double, 3>{r.in(0, most), r.in(0, most), r.in(0, most)}; };
      made->shade = color(1), made->shade_sheen = r.one_in(2) ? 0 : r.in(0, 0.3);
      for (auto& l : made->lights)
        if (!r.one_in(3)) l.on_base = true, l.factor = color(2), l.sheen = r.one_in(2) ? 0 : r.in(0, 0.3);
      d.paint.base = std::make_shared<const Paint>(std::move(b));
      d.paint.form = std::move(made);
    }
    if (wants.cast && d.paint.form) {
      auto made = std::make_shared<Paint::Form>(*d.paint.form);
      cast(r, f, *made);
      d.paint.form = std::move(made);
    }
    if (wants.torn && d.paint.form) {
      auto made = std::make_shared<Paint::Form>(*d.paint.form);
      if (r.one_in(3)) {
        brushed(r, d.paint, *made);
      } else if (!d.paint.image) {
        d.paint.image = strokes(r), d.paint.to_image = turned(r, r.one_in(5) ? 3 : 0.9);  // some with hundreds to a pixel
        d.paint.wrap = {Paint::Spread(r.below(3)), Paint::Spread(r.below(3))};
        made->stroke_reach = r.in(0.2, 4), made->stroke_share = r.one_in(3) ? 0 : r.unit();
        for (auto& l : made->lights) l.grain = r.one_in(4) ? 0 : r.unit();
      }
      made->torn = r.one_in(3) ? 1 : r.unit();
      d.paint.form = std::move(made);
    }
    if (wants.edges) {
      if (Paint& p = d.paint; (p.kind == Paint::Kind::Linear || p.kind == Paint::Kind::Radial) && r.one_in(2)) {
        if (!p.net) p.from_rest = turned(r, 0.2);
        p.image = grain(r);
        p.grain = strength(r);
        p.wrap = {Paint::Spread(r.below(3)), Paint::Spread(r.below(3))};
        p.to_image = turned(r, 0.9);
        if (r.one_in(2)) p.stops.back().place = p.stops[p.stops.size() - 2].place;  // a way that ends at a hard stop
      }
      if (Region& g = f.regions[d.region]; !g.stroke && !r.one_in(4)) {
        d.edge = edge(r, f, g, wants.nets, d.to_edge);
        const double w = f.width + 1, h = f.height + 1;
        g = {{{{-1, -1}, {{1, {P2{w, -1}}}, {1, {P2{w, h}}}, {1, {P2{-1, h}}}}, true}}};
      }
    }
    if (wants.tilts) d.tilt = f.regions[d.region].tilt = tilt();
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
      if (r.one_in(2)) {
        inner.push_back(region(false));
        if (wants.tilts) f.regions[inner.back()].tilt = tilt();
      }
      std::uint32_t g = group;
      if (!r.one_in(4)) {
        g = std::uint32_t(f.groups.size());
        Group made;
        made.parent = group;
        made.opacity = r.one_in(2) ? 1 : r.unit();
        made.blend = Blend(r.below(18));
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
