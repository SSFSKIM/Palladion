#include "palladion/render/coverage2d/paint.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <list>
#include <map>
#include <mutex>
#include <numeric>
#include <stdexcept>

#include "palladion/render/tier0/fixed.h"
#include "palladion/scene/compose.h"

namespace palladion::render::coverage2d {
namespace {
// The kernels read four words at a time.
static_assert(PAINT_WORDS == 8 && PLACE_WORDS % 4 == 0 && LIST_HEADER % 4 == 0 && LIST_MEAN % 4 == 0 && LIST_FINE == 1 && ENTRY_WORDS == 8 &&
              ENTRY_PLACE == 0 && ENTRY_PER == 1 && ENTRY_LEFT == 2 && ENTRY_RIGHT == 3 && ENTRY_COLOR == 4 && ENTRY_SUM_WORDS == 8);

constexpr uint32_t kOne = tier0::kFixedOne;
constexpr int64_t kEnd = int64_t(1) << 30;  // t = 1
using tier0::mul_fixed;

// ------------------------------------------------------------------ colours between two stops
using D4 = std::array<double, 4>;  // premultiplied unless said otherwise

double decoded(double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); }
double encoded(double v) { return v <= .0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - .055; }

using D3 = std::array<double, 3>;
D3 times(const double (&m)[3][3], const D3& v) {
  D3 r{};
  for (int i = 0; i < 3; ++i)
    for (int k = 0; k < 3; ++k) r[size_t(i)] += m[i][k] * v[size_t(k)];
  return r;
}
// Björn Ottosson's matrices, from linear sRGB and back.
D3 oklab(const D3& rgb) {
  static constexpr double a[3][3] = {{.4122214708, .5363325363, .0514459929}, {.2119034982, .6806995451, .1073969566}, {.0883024619, .2817188376, .6299787005}};
  static constexpr double b[3][3] = {{.2104542553, .7936177850, -.0040720468}, {1.9779984951, -2.4285922050, .4505937099}, {.0259040371, .7827717662, -.8086757660}};
  D3 v = times(a, rgb);
  for (double& x : v) x = std::cbrt(x);
  return times(b, v);
}
D3 from_oklab(const D3& lab) {
  static constexpr double a[3][3] = {{1, .3963377774, .2158037573}, {1, -.1055613458, -.0638541728}, {1, -.0894841775, -1.2914855480}};
  static constexpr double b[3][3] = {{4.0767416621, -3.3077115913, .2309699292}, {-1.2684380046, 2.6097574011, -.3413193965}, {-.0041960863, -.7034186147, 1.7076147010}};
  D3 v = times(a, lab);
  for (double& x : v) x = x * x * x;
  return times(b, v);
}

struct Between {
  schema::Interpolation space;
  bool premultiplied;
  D4 a, b;  // in the space, premultiplied where that is asked for

  static D4 into(const scene::Vec4& c, schema::Interpolation space, bool premultiplied) {
    D3 v{c[0], c[1], c[2]};
    if (space != schema::Interpolation::Encoded)
      for (double& x : v) x = decoded(x);
    if (space == schema::Interpolation::OkLab) v = oklab(v);
    const double k = premultiplied ? double(c[3]) : 1;
    return {v[0] * k, v[1] * k, v[2] * k, c[3]};
  }
  D4 at(double s) const {
    D4 c;
    for (size_t k = 0; k < 4; ++k) c[k] = a[k] + (b[k] - a[k]) * s;
    if (premultiplied && space == schema::Interpolation::Encoded) return c;
    if (c[3] <= 0) return {};
    D3 v{c[0], c[1], c[2]};
    if (premultiplied)
      for (double& x : v) x /= c[3];
    if (space == schema::Interpolation::OkLab) v = from_oklab(v);
    if (space != schema::Interpolation::Encoded)
      for (double& x : v) x = encoded(std::clamp(x, 0., 1.));
    return {std::clamp(v[0], 0., 1.) * c[3], std::clamp(v[1], 0., 1.) * c[3], std::clamp(v[2], 0., 1.) * c[3], c[3]};
  }
};

struct Entry {
  int64_t place;
  C4 color;
};

C4 fixed_of(const D4& c) {
  C4 r;
  const double a = std::clamp(c[3], 0., 1.);
  for (size_t k = 0; k < 4; ++k) r[k] = uint32_t(std::floor(std::clamp(c[k], 0., a) * kOne + .5));
  return r;
}

void piece(const Between& f, int64_t from, int64_t to, double s0, const D4& c0, double s1, const D4& c1, int depth, std::vector<Entry>& out) {
  double off = 0;
  for (const double u : {.25, .5, .75}) {
    const D4 c = f.at(s0 + (s1 - s0) * u);
    for (size_t k = 0; k < 4; ++k) off = std::max(off, std::fabs(c[k] - (c0[k] + (c1[k] - c0[k]) * u)));
  }
  const double mid = .5 * (s0 + s1);
  const int64_t place = from + std::llround(double(to - from) * mid);
  if (off > .24 / 1023 && depth < 12 && place > out.back().place && place < to) {
    const D4 c = f.at(mid);
    piece(f, from, to, s0, c0, mid, c, depth + 1, out);
    piece(f, from, to, mid, c, s1, c1, depth + 1, out);
  } else out.push_back({from + std::llround(double(to - from) * s1), fixed_of(c1)});
}

void put64(uint32_t* to, uint64_t v) { to[0] = uint32_t(v), to[1] = uint32_t(v >> 32); }
int64_t get64(const uint32_t* from) { return int64_t(uint64_t(from[0]) | uint64_t(from[1]) << 32); }

std::shared_ptr<const ColourList> make_list(const scene::StopList& stops, schema::Spread spread) {
  if (stops.stops.empty()) throw std::invalid_argument("coverage2d: a gradient without stops");
  std::vector<Entry> e;
  int64_t last = 0;
  const scene::GradientStop* before = nullptr;
  for (const auto& s : stops.stops) {
    for (const float v : {s.place, s.color[0], s.color[1], s.color[2], s.color[3]})
      if (!(v >= 0 && v <= 1)) throw std::invalid_argument("coverage2d: a gradient's stop outside [0, 1]");
    const int64_t place = std::llround(double(s.place) * double(kEnd));
    if (place < last) throw std::invalid_argument("coverage2d: a gradient's stops out of order");
    const Between f{stops.interpolation, stops.premultiplied,
                    Between::into(before ? before->color : s.color, stops.interpolation, stops.premultiplied),
                    Between::into(s.color, stops.interpolation, stops.premultiplied)};
    if (!before) {
      if (place > 0) e.push_back({0, fixed_of(f.at(1))});
      e.push_back({place, fixed_of(f.at(1))});
    } else if (place == last) e.push_back({place, fixed_of(f.at(1))});
    // The stop itself is entered at its own colour, which a colour of no alpha lacks beside its neighbour.
    else {
      const D4 c0 = f.at(0), c1 = f.at(1);
      piece(f, last, place, 0, c0, 1, c1, 0, e);
    }
    before = &s;
    last = place;
  }
  if (last < kEnd) e.push_back({kEnd, e.back().color});
  // Of several at one place the first and the last count.
  std::vector<Entry> kept;
  for (size_t i = 0; i < e.size(); ++i) {
    const bool inner = i > 0 && i + 1 < e.size() && e[i - 1].place == e[i].place && e[i + 1].place == e[i].place;
    if (inner || (!kept.empty() && kept.back().place == e[i].place && kept.back().color == e[i].color)) continue;
    kept.push_back(e[i]);
  }
  e = std::move(kept);
  const size_t n = e.size();

  auto out = std::make_shared<ColourList>();
  out->stops = stops.hash;
  out->spread = spread;
  out->opaque = std::ranges::all_of(e, [](const Entry& x) { return x.color[3] == kOne; });
  out->words.assign(LIST_HEADER + n * (ENTRY_WORDS + ENTRY_SUM_WORDS), 0);

  // Hard stops, over the ends too.
  std::vector<int64_t> hard;
  for (size_t i = 0; i + 1 < n; ++i)
    if (e[i].place == e[i + 1].place) hard.push_back(e[i].place);
  if (spread == schema::Spread::Repeat && e.front().color != e.back().color) hard.push_back(0), hard.push_back(kEnd);
  if (const size_t own = hard.size(); spread != schema::Spread::Pad)
    for (size_t i = 0; i < own; ++i) {
      const int64_t h = hard[i];
      if (spread == schema::Spread::Repeat) hard.push_back(h - kEnd), hard.push_back(h + kEnd);
      else hard.push_back(-h), hard.push_back(2 * kEnd - h);
    }

  // The least reach at which the mean over a pixel leaves a corner by more than a quarter of a code of 255: a quarter
  // of the change of slope there times the reach.
  double bend = 0;
  const auto slope = [&](size_t i, size_t k) {  // of the piece that starts at i
    const int64_t length = e[i + 1].place - e[i].place;
    return length ? (double(e[i + 1].color[k]) - double(e[i].color[k])) / kOne * double(kEnd) / double(length) : 0;
  };
  for (size_t k = 0; k < 4; ++k) {
    for (size_t i = 0; i + 2 < n; ++i) bend = std::max(bend, std::fabs(slope(i + 1, k) - slope(i, k)));
    const double first = slope(0, k), end = slope(n - 2, k);
    if (spread == schema::Spread::Repeat) bend = std::max(bend, std::fabs(first - end));
    else bend = std::max({bend, std::fabs(first), std::fabs(end)}) * (spread == schema::Spread::Reflect ? 2 : 1);
  }
  uint32_t* w = out->words.data();
  w[LIST_ENTRIES] = uint32_t(n);
  w[LIST_FINE] = uint32_t(std::min(double(kEnd), double(kEnd) / (255 * std::max(bend, 1e-9))));

  uint32_t* const sums = w + LIST_HEADER + n * ENTRY_WORDS;
  std::array<uint64_t, 4> sum{};
  for (size_t i = 0; i < n; ++i) {
    uint32_t* x = w + LIST_HEADER + i * ENTRY_WORDS;
    x[ENTRY_PLACE] = uint32_t(e[i].place);
    const uint64_t length = i + 1 < n ? uint64_t(e[i + 1].place - e[i].place) : 0;
    if (length) {
      const uint32_t shift = uint32_t(31 - std::bit_width(length));
      x[ENTRY_PER] = shift << 26 | uint32_t(((uint64_t(1) << 56) - 1) / (length << shift));
    }
    int64_t left = 2 * kEnd, right = 2 * kEnd;
    for (const int64_t h : hard) {
      if (h <= e[i].place) left = std::min(left, e[i].place - h);
      if (h >= e[i].place) right = std::min(right, h - e[i].place);
    }
    x[ENTRY_LEFT] = uint32_t(left), x[ENTRY_RIGHT] = uint32_t(right);
    for (size_t k = 0; k < 4; ++k) {
      x[ENTRY_COLOR + k] = e[i].color[k];
      put64(sums + i * ENTRY_SUM_WORDS + 2 * k, sum[k]);
      if (length) sum[k] += (uint64_t(e[i].color[k]) + e[i + 1].color[k]) * length;
    }
  }
  for (size_t k = 0; k < 4; ++k) w[LIST_MEAN + k] = uint32_t((sum[k] + uint64_t(kEnd)) >> 31);
  return out;
}

// ------------------------------------------------------------------ where a pixel lies in the list
struct List {
  const uint32_t* w;
  uint32_t n, spread;
  const uint32_t* entry(uint32_t i) const { return w + LIST_HEADER + size_t(i) * ENTRY_WORDS; }
  C4 color(uint32_t i) const { return {entry(i)[4], entry(i)[5], entry(i)[6], entry(i)[7]}; }
  // The last entry at or before q, in [0, 2^30].
  uint32_t find(uint32_t q) const {
    uint32_t lo = 0, hi = n - 1;
    while (lo < hi) {
      const uint32_t mid = (lo + hi + 1) >> 1;
      if (entry(mid)[ENTRY_PLACE] <= q) lo = mid;
      else hi = mid - 1;
    }
    return lo;
  }
  C4 at(uint32_t i, uint32_t q) const {
    const uint32_t* x = entry(i);
    const uint32_t per = x[ENTRY_PER];
    const uint32_t f = uint32_t((uint64_t((q - x[ENTRY_PLACE]) << (per >> 26)) * (per & 0x3FFFFFFu)) >> 32);
    if (!f) return color(i);
    const C4 a = color(i), b = color(i + 1);
    C4 r;
    for (size_t k = 0; k < 4; ++k) r[k] = uint32_t((uint64_t(a[k]) * (kOne - f) + uint64_t(b[k]) * f + kOne / 2) >> 24);
    return r;
  }
  using Sum = std::array<uint64_t, 4>;
  uint64_t whole(uint32_t i, size_t k) const {
    return uint64_t(get64(w + LIST_HEADER + size_t(n) * ENTRY_WORDS + size_t(i) * ENTRY_SUM_WORDS + 2 * k));
  }
  // 2^31 times the integral of the colour from q0 to q1. Every colour that is rounded here is multiplied by a length
  // inside the range, so that a narrow one is as exact as a wide one.
  void add(Sum& to, uint32_t q0, uint32_t q1) const {
    const uint32_t i = find(q0), j = find(q1);
    const C4 a = at(i, q0), b = at(j, q1);
    if (i == j) {
      for (size_t k = 0; k < 4; ++k) to[k] += (uint64_t(a[k]) + b[k]) * (q1 - q0);
      return;
    }
    const C4 c = color(i + 1), d = color(j);
    const uint64_t first = entry(i + 1)[ENTRY_PLACE] - q0, last = q1 - entry(j)[ENTRY_PLACE];
    for (size_t k = 0; k < 4; ++k)
      to[k] += (uint64_t(a[k]) + c[k]) * first + (whole(j, k) - whole(i + 1, k)) + (uint64_t(d[k]) + b[k]) * last;
  }
  // The same between two places of one period, which `reflect` may run through backwards.
  void add(Sum& to, int64_t period, uint32_t f0, uint32_t f1) const {
    if (spread == SPREAD_REFLECT && period & 1) add(to, uint32_t(kEnd) - f1, uint32_t(kEnd) - f0);
    else add(to, f0, f1);
  }
  C4 mean(int64_t t, uint64_t extent) const {
    const int64_t a = t - int64_t(extent >> 1), b = a + int64_t(extent);
    C4 r;
    if (spread == SPREAD_PAD) {
      const int64_t lo = std::clamp<int64_t>(a, 0, kEnd), hi = std::clamp<int64_t>(b, 0, kEnd);
      const uint32_t shift = extent >> 36 ? 8 : 0;
      const uint64_t before = uint64_t(std::max<int64_t>(std::min<int64_t>(b, 0) - a, 0)) >> shift,
                     after = uint64_t(std::max<int64_t>(b - std::max(a, kEnd), 0)) >> shift, inner = uint64_t(hi - lo),
                     in = inner >> shift, all = before + in + after;
      C4 c{};
      if (in) {
        Sum s{};
        add(s, uint32_t(lo), uint32_t(hi));
        for (size_t k = 0; k < 4; ++k) c[k] = uint32_t((s[k] + inner) / (2 * inner));
      }
      const C4 first = color(0), last = color(n - 1);
      for (size_t k = 0; k < 4; ++k) r[k] = uint32_t((first[k] * before + c[k] * in + last[k] * after + (all >> 1)) / all);
      return r;
    }
    if (extent >> 34) return {w[LIST_MEAN], w[LIST_MEAN + 1], w[LIST_MEAN + 2], w[LIST_MEAN + 3]};
    const int64_t p0 = a >> 30, p1 = b >> 30;
    const uint32_t f0 = uint32_t(a & (kEnd - 1)), f1 = uint32_t(b & (kEnd - 1));
    Sum s{};
    if (p0 == p1) add(s, p0, f0, f1);
    else {
      add(s, p0, f0, uint32_t(kEnd));
      add(s, p1, 0, f1);
      for (size_t k = 0; k < 4; ++k) s[k] += uint64_t(p1 - p0 - 1) * whole(n - 1, k);
    }
    for (size_t k = 0; k < 4; ++k) r[k] = uint32_t((s[k] + extent) / (2 * extent));
    return r;
  }
};

uint32_t isqrt(uint64_t v) {
  uint64_t r = uint64_t(std::sqrt(double(v)));
  while (r * r > v) --r;
  while ((r + 1) * (r + 1) <= v) ++r;
  return uint32_t(r);
}

struct Place {
  const uint32_t* w;
  int64_t form(int at, uint32_t guard, int64_t X, int64_t Y) const {
    return (get64(w + at) * X + get64(w + at + 2) * Y + get64(w + at + 4) + (int64_t(1) << (guard - 1))) >> guard;
  }
  bool coordinate(bool radial, int64_t X, int64_t Y, int64_t& t) const {
    const uint32_t flags = w[PLACE_FLAGS];
    t = form(PLACE_L, flags & 255u, X, Y);
    if (!radial) return true;
    const int64_t u = form(PLACE_U, 16, X, Y), v = form(PLACE_V, 16, X, Y);
    const int64_t square = flags & PLACE_OUTSIDE ? u * u - v * v : u * u + v * v;
    if (square < 0) return false;
    const int64_t root = int64_t(isqrt(uint64_t(square))) << (flags >> 8 & 255u);
    t += flags & PLACE_MINUS ? -root : root;
    const int64_t limit = get64(w + PLACE_LIMIT);
    return !((flags & PLACE_BELOW && t > limit) || (flags & PLACE_ABOVE && t < limit));
  }
  uint64_t extent(int64_t X, int64_t Y, int64_t t) const {
    if (const int64_t e = get64(w + PLACE_EXTENT)) return uint64_t(e);
    const auto across = [&](int64_t dx, int64_t dy) {
      int64_t a, b;
      const bool has = coordinate(true, X + dx, Y + dy, a), had = coordinate(true, X - dx, Y - dy, b);
      const int64_t d = has && had ? a - b : has ? 2 * (a - t) : had ? 2 * (t - b) : 0;
      return uint64_t(d < 0 ? -d : d);
    };
    uint64_t dx = across(1, 0), dy = across(0, 1);
    const int shift = std::max(std::bit_width(std::max(dx, dy)) - 31, 0);
    dx >>= shift, dy >>= shift;
    return std::max<uint64_t>(uint64_t(isqrt(dx * dx + dy * dy)) << shift, 1);
  }
};

C4 gradient_at(uint32_t kind, uint32_t spread, const PlacedGradient& g, int x, int y) {
  const Place place{g.place.data()};
  const List list{g.list->words.data(), g.list->entries(), spread};
  const int64_t X = 2 * int64_t(x) + 1, Y = 2 * int64_t(y) + 1;
  int64_t t;
  if (!place.coordinate(kind == PAINT_RADIAL, X, Y, t)) return kClear;
  const int64_t reach = get64(g.place.data() + PLACE_REACH);
  const bool every = reach > int64_t(list.w[LIST_FINE]);
  const auto left = [&](uint32_t i) { return every ? 0 : int64_t(list.entry(i)[ENTRY_LEFT]); };
  const auto right = [&](uint32_t i) { return every ? 0 : int64_t(list.entry(i)[ENTRY_RIGHT]); };
  C4 c;
  bool near;
  if (spread == SPREAD_PAD && t < 0) c = list.color(0), near = right(0) - t < reach;
  else if (spread == SPREAD_PAD && t >= kEnd) c = list.color(list.n - 1), near = t - kEnd + left(list.n - 1) < reach;
  else {
    int64_t q = t & (spread == SPREAD_REFLECT ? 2 * kEnd - 1 : kEnd - 1);
    if (q > kEnd) q = 2 * kEnd - q;
    const uint32_t i = list.find(uint32_t(q)), next = std::min(i + 1, list.n - 1);
    near = q - int64_t(list.entry(i)[ENTRY_PLACE]) + left(i) < reach || int64_t(list.entry(next)[ENTRY_PLACE]) - q + right(next) < reach;
    c = list.at(i, uint32_t(q));
  }
  return near ? list.mean(t, place.extent(X, Y, t)) : c;
}

// ------------------------------------------------------------------ placing one
struct Form {  // a X + b Y + c
  double a = 0, b = 0, c = 0;
  Form operator+(const Form& o) const { return {a + o.a, b + o.b, c + o.c}; }
  Form operator*(double k) const { return {a * k, b * k, c * k}; }
  Form plus(double k) const { return {a, b, c + k}; }
  double slope() const { return 2 * std::hypot(a, b); }  // over a pixel
  // Its range over the pixels of a frame and those that share its last tiles, and their neighbours.
  std::array<double, 2> range(int width, int height) const {
    double lo = INFINITY, hi = -INFINITY;
    for (const double X : {-2., 2. * width + 34})
      for (const double Y : {-2., 2. * height + 34}) {
        const double v = a * X + b * Y + c;
        lo = std::min(lo, v), hi = std::max(hi, v);
      }
    return {lo, hi};
  }
  double most(int width, int height) const {
    const auto r = range(width, height);
    return std::max(std::fabs(r[0]), std::fabs(r[1]));
  }
  void put(uint32_t* to, double unit) const {
    put64(to, uint64_t(std::llround(a * unit)));
    put64(to + 2, uint64_t(std::llround(b * unit)));
    put64(to + 4, uint64_t(std::llround(c * unit)));
  }
};

constexpr double kSteepest = 1024;  // the most that t may change over a pixel

enum class Shows { Gradient, First, Last, Mean, Nothing };

// The guard bits that `most` leaves to L.
uint32_t guard_for(double most) {
  int e;
  std::frexp(most + 1, &e);
  return uint32_t(std::clamp(31 - e, 1, 16));
}

Shows place_linear(Form t, const scene::Gradient& g, int width, int height, std::array<uint32_t, PLACE_WORDS>& w) {
  const bool pad = g.spread == schema::Spread::Pad;
  if (!(t.slope() <= kSteepest)) {
    if (!pad || !std::isfinite(t.slope())) return pad ? Shows::Last : Shows::Mean;
    t = t.plus(-.5) * (kSteepest / t.slope());  // an edge it stays
    t = t.plus(.5);
  }
  if (!std::isfinite(t.c)) return Shows::Last;
  if (pad) {
    const auto [lo, hi] = t.range(width, height);
    if (lo > 1 + t.slope()) return Shows::Last;
    if (hi < -t.slope()) return Shows::First;
  } else t.c = std::fmod(t.c, 2);
  const uint32_t guard = guard_for(t.most(width, height));
  w[PLACE_FLAGS] = guard;
  const int64_t extent = std::max<int64_t>(std::llround(t.slope() * double(kEnd)), 1);
  put64(&w[PLACE_EXTENT], uint64_t(extent));
  put64(&w[PLACE_REACH], uint64_t(extent / 2 + 1));
  t.put(&w[PLACE_L], std::ldexp(1, int(30 + guard)));
  return Shows::Gradient;
}

// The largest t whose circle, between the two, passes through the point and has a radius that is not negative.
Shows place_radial(const Form& x, const Form& y, const scene::Gradient& g, int width, int height, std::array<uint32_t, PLACE_WORDS>& w) {
  const double r0 = g.from_radius, r1 = g.to_radius, dr = r1 - r0;
  const std::array<double, 2> cd{g.to[0] - g.from[0], g.to[1] - g.from[1]};
  const double far = std::hypot(cd[0], cd[1]), size = std::max({r0, r1, far});
  const bool pad = g.spread == schema::Spread::Pad;
  if (!(size > 0) || !(r0 >= 0 && r1 >= 0) || !std::isfinite(size)) return Shows::Last;
  Form u, v, l;
  uint32_t flags = 0;
  double limit = 0;
  const Form px = x.plus(-g.from[0]), py = y.plus(-g.from[1]);  // from the first circle's centre
  if (far <= 1e-9 * size) {
    if (std::fabs(dr) <= 1e-9 * size) return Shows::Nothing;  // one circle twice: no point is between them
    double width = std::fabs(dr), first = r0;
    if (const double steep = std::hypot(px.slope(), py.slope()) / width; pad && steep > kSteepest) {
      width *= steep / kSteepest * (1 + 1e-12);  // about the ring's middle: an edge it stays
      first = .5 * (r0 + r1) - std::copysign(.5 * width, dr);
    }
    u = px * (1 / width), v = py * (1 / width);
    l.c = -first / std::copysign(width, dr);
    if (dr < 0) flags |= PLACE_MINUS;
  } else {
    // Along the centres' line, in its length, and across.
    const Form along = px * (cd[0] / (far * far)) + py * (cd[1] / (far * far)),
               across = px * (-cd[1] / (far * far)) + py * (cd[0] / (far * far));
    if (std::fabs(dr) <= 1e-9 * size) {
      if (r0 == 0) return Shows::Nothing;
      u.c = r0 / far, v = across, l = along;
      flags |= PLACE_OUTSIDE;
    } else {
      // From the point where the radius is none: s = t - none, circles of radius ratio |s| about s.
      const double none = -r0 / dr, ratio = std::fabs(dr) / far;
      const Form a = along.plus(-none);
      double k = ratio * ratio - 1;
      const bool level = std::fabs(k) < 0x1p-10;  // a circle through that point leaves no root to take there
      if (level) k = 0x1p-10;
      u = a * ((level ? std::sqrt(k + 1) : ratio) / std::fabs(k)), v = across * (1 / std::sqrt(std::fabs(k)));
      l = (a * (-1 / k)).plus(none);
      if (k > 0) flags |= dr < 0 ? PLACE_MINUS : 0;
      else {
        flags |= PLACE_OUTSIDE | (dr > 0 ? PLACE_ABOVE : PLACE_BELOW);
        limit = none;
      }
    }
  }
  const double steep = std::hypot(u.slope(), v.slope()) + l.slope();
  const double root = std::hypot(u.most(width, height), v.most(width, height)), most = l.most(width, height) + root;
  if (!(steep <= kSteepest) || !(most < 0x1p26)) {
    if (!pad) return Shows::Mean;
    return flags & PLACE_MINUS ? Shows::First : Shows::Last;
  }
  int e;
  std::frexp(root, &e);
  const int unit = std::clamp(31 - e, 0, 30);
  const uint32_t guard = guard_for(most);
  w[PLACE_FLAGS] = flags | guard | uint32_t(30 - unit) << 8;
  put64(&w[PLACE_LIMIT], uint64_t(std::llround(limit * double(kEnd))));
  put64(&w[PLACE_REACH], flags & PLACE_OUTSIDE ? uint64_t(1) << 60 : uint64_t(std::llround(steep * double(kEnd) / 2)) + 1);
  l.put(&w[PLACE_L], std::ldexp(1, int(30 + guard)));
  u.put(&w[PLACE_U], std::ldexp(1, unit + 16));
  v.put(&w[PLACE_V], std::ldexp(1, unit + 16));
  return Shows::Gradient;
}

}  // namespace

C4 ColourList::end(bool last) const {
  return List{words.data(), entries(), 0}.color(last ? entries() - 1 : 0);
}
C4 ColourList::mean() const { return {words[LIST_MEAN], words[LIST_MEAN + 1], words[LIST_MEAN + 2], words[LIST_MEAN + 3]}; }

std::shared_ptr<const ColourList> colour_list(const scene::StopList& stops, schema::Spread spread) {
  constexpr size_t kMostWords = size_t(4) << 20;  // some thousands of lists: far more than a frame has
  using Lists = std::list<std::shared_ptr<const ColourList>>;
  static std::mutex mutex;
  static Lists lists;  // the last used first
  static std::map<std::pair<std::array<uint8_t, 32>, schema::Spread>, Lists::iterator> known;
  static size_t words = 0;
  const std::pair key{stops.hash.bytes, spread};
  const auto find = [&]() -> std::shared_ptr<const ColourList> {
    const auto at = known.find(key);
    if (at == known.end()) return nullptr;
    lists.splice(lists.begin(), lists, at->second);
    return lists.front();
  };
  {
    std::lock_guard lock(mutex);
    if (auto kept = find()) return kept;
  }
  auto made = make_list(stops, spread);
  std::lock_guard lock(mutex);
  if (auto kept = find()) return kept;
  lists.push_front(made);
  known.emplace(key, lists.begin());
  words += made->words.size();
  while (words > kMostWords && lists.size() > 1) {
    const ColourList& old = *lists.back();
    words -= old.words.size();
    known.erase({old.stops.bytes, old.spread});
    lists.pop_back();
  }
  return made;
}

bool Paints::plain() const {
  return !base && std::ranges::all_of(draws, &Paint::plain);
}

C4 base_colour(const scene::Vec3& encoded) {
  C4 c;
  for (size_t k = 0; k < 3; ++k) {
    if (!(encoded[k] >= 0 && encoded[k] <= 1)) throw std::invalid_argument("coverage2d: a background outside [0, 1]");
    c[k] = tier0::to_fixed(encoded[k]);
  }
  c[3] = kOne;
  return c;
}

scene::Affine2d to_pixels(const scene::Draw2& d, const std::optional<scene::OverlayHeader>& header, float px, int width, int height) {
  scene::Affine2d m;
  if (d.place == scene::Place::InView && header) m = scene::composed_affine(header->transform, d.placement);
  else if (d.place == scene::Place::InView) m = d.placement;
  else std::ranges::copy(d.transform, m.begin());
  const double s = px;
  return {s * m[0], -s * m[1], s * m[2], -s * m[3], .5 * width + s * m[4], .5 * height - s * m[5]};
}

Paint paint_of(const scene::Draw2& d, const scene::Affine2d& px, int width, int height, std::vector<PlacedGradient>& gradients) {
  const auto& c = d.color;
  for (const float v : {c[0], c[1], c[2], c[3], d.opacity})  // false for NaN; to_fixed needs the range
    if (!(v >= 0 && v <= 1)) throw std::invalid_argument("coverage2d: color or opacity outside [0, 1]");
  if (d.blend > schema::BlendMode::MAX) throw std::invalid_argument("coverage2d: an unknown blend mode");
  const float a = c[3] * d.opacity;
  Paint p{{c[0] * a, c[1] * a, c[2] * a, a}, d.entity, uint32_t(d.blend) << 4};
  if (d.picture || d.paint == scene::PaintKind::Picture) throw std::invalid_argument("coverage2d: a picture as paint is placed by paint_picture");
  if ((d.paint == scene::PaintKind::Solid) != !d.gradient) throw std::invalid_argument("coverage2d: a gradient's draw without one");
  if (!d.gradient || a == 0) return p;
  const auto& g = *d.gradient;
  if (!g.stops) throw std::invalid_argument("coverage2d: a gradient without stops");
  const auto list = colour_list(*g.stops, g.spread);
  const auto solid = [&](const C4& of) {
    for (size_t k = 0; k < 4; ++k) p.color[k] = float(of[k]) * 0x1p-24f * a;
    if (p.color[3] == 0) p.color = {}, p.what = BLEND_PLUS << 4;  // it stays in the records, and paints nothing
    return p;
  };
  // The gradient's own coordinates to pixels, and back.
  const auto& q = g.place;
  const double m[4] = {px[0] * q[0] + px[2] * q[1], px[1] * q[0] + px[3] * q[1], px[0] * q[2] + px[2] * q[3], px[1] * q[2] + px[3] * q[3]};
  const double e = px[0] * q[4] + px[2] * q[5] + px[4], f = px[1] * q[4] + px[3] * q[5] + px[5], det = m[0] * m[3] - m[1] * m[2];
  if (det == 0 || !std::isfinite(1 / det) || !std::isfinite(e) || !std::isfinite(f)) return solid(list->end(true));
  const Form x{.5 * m[3] / det, -.5 * m[2] / det, (m[2] * f - m[3] * e) / det}, y{-.5 * m[1] / det, .5 * m[0] / det, (m[1] * e - m[0] * f) / det};
  PlacedGradient placed;
  Shows shows;
  if (d.paint == scene::PaintKind::Linear) {
    const double dx = g.to[0] - g.from[0], dy = g.to[1] - g.from[1], dd = dx * dx + dy * dy;
    shows = !(dd > 0) ? Shows::Last
                      : place_linear(x.plus(-g.from[0]) * (dx / dd) + y.plus(-g.from[1]) * (dy / dd), g, width, height, placed.place);
  } else shows = place_radial(x, y, g, width, height, placed.place);
  switch (shows) {
    case Shows::First: return solid(list->end(false));
    case Shows::Last: return solid(list->end(true));
    case Shows::Mean: return solid(list->mean());
    case Shows::Nothing: return solid(kClear);
    case Shows::Gradient: break;
  }
  p.color = {0, 0, 0, a};
  p.what |= uint32_t(d.paint) | uint32_t(g.spread) << 8;
  if (list->opaque && a == 1 && p.blend() == BLEND_NORMAL && !(placed.place[PLACE_FLAGS] & PLACE_OUTSIDE)) p.what |= PAINT_OPAQUE;
  p.gradient = uint32_t(gradients.size());
  placed.list = list;
  gradients.push_back(std::move(placed));
  return p;
}

namespace {

struct Transfer {
  std::vector<uint32_t> decode, encode;
  Transfer() {
    const auto put = [](std::vector<uint32_t>& to, double v) { to.push_back(uint32_t(std::floor(v * 0x1p24 + .5))); };
    for (int k = 0; k <= 1025; ++k) {
      const double v = std::min(k / 1024., 1.);
      put(decode, v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4));
    }
    const auto from = [&](double v) { put(encode, v <= .0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - .055); };
    for (uint32_t k = 0; k < ENCODE_FINE; k += 4) from(k * 0x1p-16);
    for (uint32_t k = ENCODE_FINE; k <= 65536 + 64; k += 64) from(std::min(k, 65536u) * 0x1p-16);
    encode.resize(ENCODE_WORDS);
  }
};
const Transfer& transfer() {
  static const Transfer t;
  return t;
}
uint32_t between(const std::vector<uint32_t>& t, uint32_t at, uint32_t part, uint32_t bits) {
  return t[at] + (((t[at + 1] - t[at]) * part + (1u << bits >> 1)) >> bits);
}
uint32_t light_of(uint32_t v) { return between(transfer().decode, v >> 6, v & 63, 6); }  // from 2^-16 to 2^-24
uint32_t code_of(uint32_t v) {
  return v < ENCODE_FINE ? between(transfer().encode, v >> 2, v & 3, 2)
                         : between(transfer().encode, ENCODE_FINE / 4 + ((v - ENCODE_FINE) >> 6), v & 63, 6);
}
template <class F>
C4 straight(const C4& c, F&& f) {
  C4 r{0, 0, 0, c[3]};
  const uint32_t a = c[3], less = std::max(a >> 9, 1u);
  for (size_t k = 0; k < 3; ++k) {
    const uint32_t in = std::min(c[k], a), over = c[k] - in;
    if (in) r[k] = mul_fixed(f(std::min(((in << 7) + (a >> 10)) / less, 65536u)), a);
    if (over) r[k] = std::min(r[k] + f((over + 128) >> 8), kOne);
  }
  return r;
}

int64_t wide(std::span<const uint32_t> w, size_t at) { return int64_t(uint64_t(w[at + 1]) << 32 | w[at]); }

// Pictures are read in binary32, each operation rounded by itself and in the order that is written here: what a cell
// holds, a quadratic spline's weights and their sums. All values are 0 or far above the smallest normal one.
float cell(uint32_t v) { return std::bit_cast<float>(v << 7 | 0x3f800000u) - 1.f; }  // of 2^16
constexpr float kWhole = 0x1.0001p0f;  // a cell's 65535 to one
uint32_t fixed(float v) { return (std::bit_cast<uint32_t>(v + 1.f) - 0x3f800000u) << 1; }  // [0, 1] to 2^-24

// The spline over three by three cells from (x, y) on, (a, b) into the middle one, with its second derivatives by
// `spread`: along each axis as the weights' own, and across.
float spline(const Cells& cells, uint32_t x, uint32_t y, float a, float b, std::span<const float, 3> spread, uint32_t channel) {
  const float e = 1.f - a, f = 1.f - b;
  const float p0 = .5f * (e * e) + spread[0], p2 = .5f * (a * a) + spread[0], p1 = (1.f - p0) - p2;
  const float q0 = .5f * (f * f) + spread[1], q2 = .5f * (b * b) + spread[1], q1 = (1.f - q0) - q2;
  std::array<float, 3> along, slope;
  for (uint32_t m = 0; m < 3; ++m) {
    const float c0 = cell(cells.at(x, y + m, channel)), c1 = cell(cells.at(x + 1, y + m, channel)), c2 = cell(cells.at(x + 2, y + m, channel));
    along[m] = (p0 * c0 + p1 * c1) + p2 * c2;
    slope[m] = (a * c2 - e * c0) + (e - a) * c1;
  }
  const float mean = (q0 * along[0] + q1 * along[1]) + q2 * along[2];
  return spread[2] == 0 ? mean : mean + spread[2] * ((b * slope[2] - f * slope[0]) + (f - b) * slope[1]);
}

// What a picture holds at a pixel, in its own light; an alpha alone in the fourth.
std::array<float, 4> read(const PlacedPicture& p, int x, int y) {
  const std::span<const uint32_t> w = p.place;
  const auto real = [&](size_t at) { return std::bit_cast<float>(w[at]); };
  const float share = real(PICTURE_SHARE);
  const bool colour = w[PICTURE_FLAGS] & PICTURE_COLOUR;
  std::array<float, 4> out{};
  if (share != 0 && p.kept) {
    const uint32_t bits = PICTURE_BITS(w[PICTURE_FLAGS]), reads = w[PICTURE_READS];
    const auto gain = [&](size_t at, int by) { return int64_t(int32_t(w[at])) * by; };
    int64_t u = gain(PICTURE_TURN, x) + gain(PICTURE_TURN + 2, y) + wide(w, PICTURE_FROM);
    int64_t v = gain(PICTURE_TURN + 1, x) + gain(PICTURE_TURN + 3, y) + wide(w, PICTURE_FROM + 2);
    const std::array spread{real(PICTURE_SPREAD), real(PICTURE_SPREAD + 1), real(PICTURE_SPREAD + 2)};
    const auto part = [&](int64_t at) { return std::bit_cast<float>(uint32_t(at) << (32 - bits) >> 9 | 0x3f800000u) - 1.f; };
    // The three outermost cells on each side are 0, so all that lies past them is.
    const auto first = [&](int64_t at, uint32_t size) { return uint32_t(std::clamp(int32_t(at >> bits), 0, int32_t(size) - 3)); };
    for (uint32_t k = 0; k < reads; ++k, u += int32_t(w[PICTURE_STEP]), v += int32_t(w[PICTURE_STEP + 1]))
      for (uint32_t i = colour ? 0 : 3; i < 4; ++i)
        out[i] += spline(*p.kept, first(u, p.kept->width), first(v, p.kept->height), part(u), part(v), spread, i);
    if (reads != 1)
      for (float& c : out) c *= real(PICTURE_PER);
  }
  if (share != 1) {
    const int64_t nx = int64_t(x) - int32_t(w[PICTURE_CORNER]), ny = int64_t(y) - int32_t(w[PICTURE_CORNER + 1]);
    const bool inside = p.narrow && nx >= 0 && ny >= 0 && nx < p.narrow->width && ny < p.narrow->height;
    for (uint32_t i = colour ? 0 : 3; i < 4; ++i) {
      const float own = inside ? cell(p.narrow->at(uint32_t(nx), uint32_t(ny), i)) : 0.f;
      out[i] = share == 0 ? own : share * out[i] + (1.f - share) * own;
    }
  }
  for (float& c : out) c = std::clamp(c * kWhole, 0.f, 1.f);
  return out;
}

}  // namespace

C4 to_linear(const C4& c) { return straight(c, light_of); }
C4 to_encoded(const C4& c) { return straight(c, code_of); }
std::span<const uint32_t> encode_table() { return transfer().encode; }

C4 picture_at(const PlacedPicture& p, int x, int y) {
  const auto c = read(p, x, y);
  const C4 r{fixed(c[0]), fixed(c[1]), fixed(c[2]), fixed(c[3])};
  return p.place[PICTURE_FLAGS] & PICTURE_LINEAR ? to_encoded(r) : r;
}

C4 colour_at(const Paint& p, const Paints& of, int x, int y) {
  C4 c;
  if (p.kind() == PAINT_PICTURE) {
    const PlacedPicture& at = of.pictures[p.gradient];
    const uint32_t flags = at.place[PICTURE_FLAGS];
    const auto tint = [&](size_t k) { return std::bit_cast<float>(at.place[PICTURE_TINT + k]); };
    if (flags & PICTURE_LINEAR) {
      c = picture_at(at, x, y);
      for (size_t k = 0; k < 4; ++k) c[k] = mul_fixed(c[k], fixed(tint(k)));
      return c;
    }
    auto v = read(at, x, y);
    if (flags & PICTURE_INVERSE) v[3] = 1.f - v[3];
    for (size_t k = 0; k < 4; ++k) c[k] = fixed(v[flags & PICTURE_COLOUR ? k : 3] * tint(k));
    return c;
  }
  const auto gradients = of.gradients;
  if (p.kind() == PAINT_SOLID) {
    for (size_t k = 0; k < 4; ++k) c[k] = tier0::to_fixed(p.color[k]);
    return c;
  }
  c = gradient_at(p.kind(), PAINT_SPREAD(p.what), gradients[p.gradient], x, y);
  const uint32_t opacity = tier0::to_fixed(p.color[3]);
  for (uint32_t& v : c) v = mul_fixed(v, opacity);
  return c;
}

float keep_of(const Paint& p, const C4& c) {
  return p.plain() ? 1.f - p.color[3] : p.blend() == BLEND_PLUS ? 1.f : float(kOne - c[3]) * 0x1p-24f;
}

C4 blend(uint32_t mode, const C4& d, const C4& s) {
  C4 r;
  if (mode == BLEND_NORMAL) {
    tier0::blend_fixed(r.data(), d.data(), s.data());
    return r;
  }
  if (mode == BLEND_PLUS) {
    for (size_t k = 0; k < 3; ++k) r[k] = std::min(d[k] + s[k], kOne);
    r[3] = d[3];
    return r;
  }
  const uint32_t as = s[3], ab = d[3], both = mul_fixed(as, ab);
  for (size_t k = 0; k < 3; ++k) {
    // Below an added light the colour may be more than its alpha.
    const uint32_t cs = s[k], cb = d[k], in = std::min(cb, ab), own = std::min(cs, as);
    uint32_t t = 0;
    switch (mode) {
      case BLEND_SCREEN: t = mul_fixed(cs, ab) + mul_fixed(cb, as) - std::min(mul_fixed(cs, cb), mul_fixed(cb, as)); break;
      case BLEND_MULTIPLY: t = mul_fixed(cs, cb); break;
      case BLEND_DARKEN: t = std::min(mul_fixed(cs, ab), mul_fixed(cb, as)); break;
      case BLEND_LIGHTEN: t = std::max(mul_fixed(cs, ab), mul_fixed(cb, as)); break;
      case BLEND_OVERLAY:
        t = 2 * in <= ab ? 2 * mul_fixed(own, in) : both - std::min(2 * mul_fixed(ab - in, as - own), both);
        break;
      default: {  // soft light, on the colour below without its alpha
        if (!ab) break;
        const uint32_t x = ab == kOne ? in : uint32_t(((uint64_t(in) << 24) + ab / 2) / ab);
        if (2 * own <= as) t = mul_fixed(as, x) - std::min(mul_fixed(as - 2 * own, mul_fixed(x, kOne - x)), mul_fixed(as, x));
        else {
          const uint32_t xx = mul_fixed(x, x);
          const uint32_t up = x <= kOne / 4 ? 16 * mul_fixed(x, xx) + 4 * x - std::min(12 * xx, 4 * x) : isqrt(uint64_t(x) << 24);
          t = mul_fixed(as, x) + mul_fixed(2 * own - as, up - std::min(up, x));
        }
        t = mul_fixed(t, ab);
      }
    }
    r[k] = std::min(t + mul_fixed(cs, kOne - ab) + mul_fixed(cb, kOne - as), kOne);
  }
  r[3] = as + mul_fixed(kOne - as, ab);
  return r;
}

PaintTable paint_table(const Paints& paints, size_t row_words) {
  PaintTable t;
  std::map<const ColourList*, uint32_t> named;
  std::vector<std::pair<const ColourList*, uint32_t>> lists;
  const auto place = [&](size_t words) {
    const size_t at = row_words + t.words.size();
    if (at + words > UINT32_MAX) throw std::length_error("coverage2d: too many gradients or pictures");
    t.words.resize(t.words.size() + (words + 3) / 4 * 4);
    return uint32_t(at);
  };
  for (const auto& g : paints.gradients) {
    auto [it, fresh] = named.try_emplace(g.list.get(), 0);
    if (fresh) {
      it->second = place(g.list->words.size());
      std::ranges::copy(g.list->words, t.words.begin() + ptrdiff_t(it->second - row_words));
    }
    const uint32_t at = place(PLACE_WORDS);
    std::ranges::copy(g.place, t.words.begin() + ptrdiff_t(at - row_words));
    t.at.push_back({at, it->second});
  }
  std::map<const Cells*, uint32_t> cells;
  uint32_t encode = 0;
  for (const auto& p : paints.pictures) {
    auto w = p.place;
    const auto put = [&](const std::shared_ptr<const Cells>& c, size_t to) {
      if (!c) return;
      auto [it, fresh] = cells.try_emplace(c.get(), 0);
      if (fresh) {
        it->second = place(c->words.size());
        std::ranges::copy(c->words, t.words.begin() + ptrdiff_t(it->second - row_words));
      }
      const uint32_t less = to == PICTURE_KEPT ? 3 : 0;
      w[to] = it->second, w[to + 1] = c->width - less, w[to + 2] = c->height - less, w[to + 3] = c->pitch();
    };
    put(p.kept, PICTURE_KEPT), put(p.narrow, PICTURE_NARROW);
    if (w[PICTURE_FLAGS] & PICTURE_LINEAR) {
      if (!encode) {
        encode = place(ENCODE_WORDS);
        std::ranges::copy(encode_table(), t.words.begin() + ptrdiff_t(encode - row_words));
      }
      w[PICTURE_ENCODE] = encode;
    }
    t.pictures.push_back(place(PICTURE_WORDS));
    std::ranges::copy(w, t.words.begin() + ptrdiff_t(t.pictures.back() - row_words));
  }
  return t;
}

std::array<uint32_t, PAINT_WORDS> paint_row(const Paint& p, const Paints& of, const PaintTable& t) {
  std::array<uint32_t, PAINT_WORDS> r{};
  if (p.kind() == PAINT_SOLID) {
    for (size_t k = 0; k < 4; ++k) r[k] = tier0::to_fixed(p.color[k]);
    r[PAINT_KEEP] = std::bit_cast<uint32_t>(1.f - p.color[3]);
  } else if (p.kind() == PAINT_PICTURE)
    r = {t.pictures[p.gradient], 0, 0, kOne};
  else
    r = {t.at[p.gradient][0], t.at[p.gradient][1], of.gradients[p.gradient].list->entries(), tier0::to_fixed(p.color[3])};
  r[PAINT_ENTITY] = p.entity;
  r[PAINT_WHAT] = p.what;
  return r;
}

}  // namespace palladion::render::coverage2d
