#include "palladion/render/coverage2d/layer_read.h"
#include "palladion/render/coverage2d/paint.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <list>
#include <map>
#include <mutex>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <unordered_map>

#include "palladion/render/coverage2d/image.h"
#include "palladion/render/coverage2d/transfer.h"
#include "palladion/render/tier0/fixed.h"
#include "palladion/scene/compose.h"
#include "palladion/scene/stop_colours.h"
#include "form.h"
#include "wide.h"
#include "reads.h"

namespace palladion::render::coverage2d {
namespace {
// The kernels read four words at a time.
static_assert(PAINT_WORDS == 8 && PLACE_WORDS % 4 == 0 && PICTURE_WORDS % 4 == 0 && LIST_HEADER % 4 == 0 && LIST_MEAN % 4 == 0 && ENTRY_WORDS == 8 && ENTRY_PLACE == 0 &&
              ENTRY_PER == 1 && ENTRY_COLOR == 2 && ENTRY_SUM == 4 && NET_HEADER % 4 == 0 && FORM_HEADER % 4 == 0 && PIECE_WORDS % 4 == 0 && LIGHT_WORDS % 4 == 0);
constexpr std::array<uint32_t, PLACE_ADDRESSES> kAddresses PLACE_ADDRESS;
static_assert(kAddresses[0] + 2 == PICTURE_FROM && kAddresses[0] + 2 == IMAGE_PITCH && kAddresses[1] + 2 == PICTURE_CORNER &&
              kAddresses[1] + 2 == IMAGE_COARSER && kAddresses[2] - 1 == PICTURE_SHARE && kAddresses[2] - 1 == IMAGE_PER);

constexpr uint32_t kOne = tier0::kFixedOne;
using namespace reads;
using tier0::mul_fixed;

// ------------------------------------------------------------------ colours between two stops
using D4 = std::array<double, 4>;  // premultiplied unless said otherwise
using Between = scene::StopColours;

struct Entry {
  float place;
  D4 color;
};

C4 fixed_of(const D4& c) {
  C4 r;
  const double a = std::clamp(c[3], 0., 1.);
  for (size_t k = 0; k < 4; ++k) r[k] = uint32_t(std::floor(std::clamp(c[k], 0., a) * kOne + .5));
  return r;
}

void piece(const Between& f, double from, double to, double s0, const D4& c0, double s1, const D4& c1, int depth, std::vector<Entry>& out) {
  double off = 0;
  for (const double u : {.25, .5, .75}) {
    const D4 c = f.at(s0 + (s1 - s0) * u);
    for (size_t k = 0; k < 4; ++k) off = std::max(off, std::fabs(c[k] - (c0[k] + (c1[k] - c0[k]) * u)));
  }
  const double mid = .5 * (s0 + s1);
  const float place = float(from + (to - from) * mid);
  if (off > .24 / 1023 && depth < 12 && place > out.back().place && place < float(to)) {
    const D4 c = f.at(mid);
    piece(f, from, to, s0, c0, mid, c, depth + 1, out);
    piece(f, from, to, mid, c, s1, c1, depth + 1, out);
  } else out.push_back({s1 == 1 ? float(to) : float(from + (to - from) * s1), c1});
}

// The colour at any place of [0, 1], straight from the stops.
struct Stops {
  std::vector<std::pair<double, Between>> pieces;  // each up to its place, from the one before
  std::vector<double> places;                      // 0, then the stops'
  D4 first, last;
  D4 at(double t) const {
    if (t <= places[1]) return first;
    for (size_t i = 0; i < pieces.size(); ++i)
      if (t <= pieces[i].first) {
        const double from = places[i + 1];
        return pieces[i].first > from ? pieces[i].second.at((t - from) / (pieces[i].first - from)) : pieces[i].second.at(1);
      }
    return last;
  }
};

std::array<uint32_t, 2> cell_of(const D4& c) {
  std::array<uint32_t, 4> v;
  const double a = std::clamp(c[3], 0., 1.);
  for (size_t k = 0; k < 4; ++k) v[k] = uint32_t(std::floor(std::clamp(c[k], 0., a) * 65535 + .5));
  return {v[0] | v[1] << 16, v[2] | v[3] << 16};
}

std::shared_ptr<const ColourList> make_list(const scene::StopList& stops, schema::Spread spread) {
  if (stops.stops.empty()) throw std::invalid_argument("coverage2d: a gradient without stops");
  std::vector<Entry> e;
  Stops all;
  all.places.push_back(0);
  double last = 0;
  const scene::GradientStop* before = nullptr;
  for (const auto& s : stops.stops) {
    for (const float v : {s.place, s.color[0], s.color[1], s.color[2], s.color[3]})
      if (!(v >= 0 && v <= 1)) throw std::invalid_argument("coverage2d: a gradient's stop outside [0, 1]");
    const double place = s.place;
    if (place < last) throw std::invalid_argument("coverage2d: a gradient's stops out of order");
    const Between f{stops.interpolation, stops.premultiplied,
                    Between::into(before ? before->color : s.color, stops.interpolation, stops.premultiplied),
                    Between::into(s.color, stops.interpolation, stops.premultiplied)};
    if (!before) {
      all.first = f.at(1);
      if (place > 0) e.push_back({0, f.at(1)});
      e.push_back({s.place, f.at(1)});
    } else {
      all.pieces.push_back({place, f});
      if (place == last) e.push_back({s.place, f.at(1)});
      // The stop itself is entered at its own colour, which a colour of no alpha lacks beside its neighbour.
      else {
        const D4 c0 = f.at(0), c1 = f.at(1);
        piece(f, last, place, 0, c0, 1, c1, 0, e);
      }
    }
    all.places.push_back(place);
    all.last = f.at(1);
    before = &s;
    last = place;
  }
  if (last < 1) e.push_back({1, e.back().color});
  // Of several at one place the first and the last count.
  std::vector<Entry> kept;
  for (size_t i = 0; i < e.size(); ++i) {
    const bool inner = i > 0 && i + 1 < e.size() && e[i - 1].place == e[i].place && e[i + 1].place == e[i].place;
    if (inner || (!kept.empty() && kept.back().place == e[i].place && kept.back().color == e[i].color)) continue;
    kept.push_back(e[i]);
  }
  e = std::move(kept);
  const size_t n = e.size();

  // Hard stops, over the ends too.
  std::vector<double> hard;
  for (size_t i = 0; i + 1 < n; ++i)
    if (e[i].place == e[i + 1].place) hard.push_back(e[i].place);
  if (spread == schema::Spread::Repeat && e.front().color != e.back().color) hard.push_back(0), hard.push_back(1);
  if (const size_t own = hard.size(); spread != schema::Spread::Pad)
    for (size_t i = 0; i < own; ++i) {
      const double h = hard[i];
      if (spread == schema::Spread::Repeat) hard.push_back(h - 1), hard.push_back(h + 1);
      else hard.push_back(-h), hard.push_back(2 - h);
    }

  // The least reach at which the mean over a pixel leaves a corner by more than a code of 255: a quarter of the change of
  // slope there times the reach.
  double bend = 0;
  const auto slope = [&](size_t i, size_t k) {  // of the piece that starts at i
    const double length = double(e[i + 1].place) - e[i].place;
    return length > 0 ? (e[i + 1].color[k] - e[i].color[k]) / length : 0;
  };
  for (size_t k = 0; k < 4; ++k) {
    for (size_t i = 0; i + 2 < n; ++i) bend = std::max(bend, std::fabs(slope(i + 1, k) - slope(i, k)));
    const double first = slope(0, k), end = slope(n - 2, k);
    if (spread == schema::Spread::Repeat) bend = std::max(bend, std::fabs(first - end));
    else bend = std::max(bend, std::max(std::fabs(first), std::fabs(end)) * (spread == schema::Spread::Reflect ? 2 : 1));
  }

  // The cells: as few as hold the colours, but for one in 32 where a hard stop needs the entries. A corner that no cell's
  // end meets is cut by the straight line of its cell, by a code of 1023 at most, or by half of one of 255 in the finest.
  constexpr uint32_t kMostBits = 10, kSteps = 4u << kMostBits;
  std::vector<std::optional<D4>> made(kSteps + 1);
  const auto colour = [&](size_t i) -> const D4& {  // at i / kSteps
    if (!made[i]) made[i] = all.at(double(i) / kSteps);
    return *made[i];
  };
  std::vector<char> plain;
  uint32_t bits = 0;
  size_t others = 0;
  for (;; ++bits) {
    const size_t cells = size_t(1) << bits, each = kSteps / cells;
    others = 0;
    plain.assign(cells, 1);
    bool bent = false;
    for (size_t i = 0; i < cells; ++i) {
      const double step = 1 / double(cells), from = double(i) * step;
      for (const double h : hard) plain[i] = plain[i] && !(h > from - step && h < from + 2 * step);
      if (!plain[i]) {
        ++others;
        continue;
      }
      const D4 &c0 = colour(i * each), &c1 = colour((i + 1) * each);
      double off = 0, cut = 0;
      const auto far = [&](double u, const D4& c) {
        double d = 0;
        for (size_t k = 0; k < 4; ++k) d = std::max(d, std::fabs(c[k] - (c0[k] + (c1[k] - c0[k]) * u)));
        return d;
      };
      bool corner = false;
      for (const double s : all.places)
        if (s > from && s < from + step) corner = true, cut = std::max(cut, far((s - from) / step, all.at(s)));
      for (size_t k = 1; k < 4; ++k) off = std::max(off, far(.25 * double(k), colour(i * each + k * each / 4)));
      off = std::max(off, cut);
      if (off <= (corner ? 1 : .24) / 1023) continue;
      if (bits < kMostBits || off > .5 / 255) bent = true, plain[i] = 0, ++others;
    }
    if (bits == kMostBits || (!bent && others * 32 <= cells)) break;
  }

  auto out = std::make_shared<ColourList>();
  out->stops = stops.hash;
  out->spread = spread;
  out->opaque = std::ranges::all_of(e, [](const Entry& x) { return fixed_of(x.color)[3] == kOne; });
  out->first = fixed_of(e.front().color), out->last = fixed_of(e.back().color);
  out->bits = bits;
  out->fine = float(std::min(1., 4 / (255 * std::max(bend, 1e-9))));
  out->hard = !hard.empty();
  out->plain = others == 0;
  const size_t cells = size_t(1) << bits, words = LIST_HEADER + 4 * cells + n * ENTRY_WORDS + cells;
  out->words.assign((words + 3) / 4 * 4, 0);
  uint32_t* w = out->words.data();
  w[LIST_ENTRIES] = uint32_t(n);
  float narrow = 1;
  for (size_t i = 0; i + 1 < n; ++i)
    if (const float way = e[i + 1].place - e[i].place; way > 0) narrow = std::min(narrow, way);
  w[LIST_NARROW] = std::bit_cast<uint32_t>(narrow);
  w[LIST_BEND] = std::bit_cast<uint32_t>(hard.empty() ? float(bend) : INFINITY);
  for (size_t i = 0; i < cells; ++i) {
    uint32_t* c = w + LIST_HEADER + 4 * i;
    if (!plain[i]) {
      c[0] = CELL_NOT_PLAIN;
      continue;
    }
    const auto c0 = cell_of(colour(i * (kSteps / cells))), c1 = cell_of(colour((i + 1) * (kSteps / cells)));
    c[0] = c0[0], c[1] = c0[1], c[2] = c1[0], c[3] = c1[1];
  }
  uint32_t* const entries = w + LIST_HEADER + 4 * cells;
  D4 sum{};
  for (size_t i = 0; i < n; ++i) {
    uint32_t* x = entries + i * ENTRY_WORDS;
    const double length = i + 1 < n ? double(e[i + 1].place) - e[i].place : 0;
    x[ENTRY_PLACE] = std::bit_cast<uint32_t>(e[i].place);
    x[ENTRY_PER] = std::bit_cast<uint32_t>(length > 0 ? float(1 / length) : 0.f);
    const auto c = cell_of(e[i].color);
    x[ENTRY_COLOR] = c[0], x[ENTRY_COLOR + 1] = c[1];
    for (size_t k = 0; k < 4; ++k) {
      x[ENTRY_SUM + k] = std::bit_cast<uint32_t>(float(sum[k]));
      if (length > 0) sum[k] += .5 * (e[i].color[k] + e[i + 1].color[k]) * length;
    }
  }
  uint32_t* const find = entries + n * ENTRY_WORDS;
  for (size_t i = 0, at = 0; i < cells; ++i) {
    while (at + 1 < n && double(e[at + 1].place) * double(cells) <= double(i)) ++at;
    find[i] = uint32_t(at);
  }
  for (size_t k = 0; k < 4; ++k) w[LIST_MEAN + k] = std::bit_cast<uint32_t>(float(sum[k]));
  out->mean = fixed_of(sum);
  return out;
}

// ------------------------------------------------------------------ a gradient at a pixel
// The colour at t, a pixel covering `extent` of it, `light` being the grain's there: between its two stops t goes over in grain.
F4 grained_at(const List& list, const PlacedGradient& g, uint32_t spread, float t, float extent, float strength, float light) {
  float q = std::clamp(t, 0.f, 1.f);
  if (spread == SPREAD_REPEAT) q = t - std::floor(t);
  if (spread == SPREAD_REFLECT) {
    q = t - 2.f * std::floor(.5f * t);
    if (q > 1.f) q = 2.f - q;
  }
  uint32_t i = 0;
  const uint32_t n = uint32_t(g.stops.size());
  while (i < n && !(q < g.stops[i])) ++i;
  const float from = i == 0 ? 1.f : g.stops[i - 1], to = i == n ? 0.f : g.stops[i], half = .5f * extent;
  if (!(q - half >= from && q + half <= to)) return list.mean(spread, t, extent);  // over a stop, where it may jump
  const float wide = to - from, per = inverse(wide), part = extent * per;
  const float much = strength * (1.f - part), over = inverse(std::max(1.f - much, part));
  const float f = std::clamp(.5f + (((q - from) * per - .5f) + much * (light - .5f)) * over, 0.f, 1.f);
  List::Piece p;
  const float at = std::min(from + f * wide, std::bit_cast<float>(std::bit_cast<uint32_t>(to) - 1));  // short of what may begin there
  list.find(at, p);
  return p.at(at);
}

C4 gradient_at(uint32_t what, const PlacedGradient& g, std::span<const PlacedPicture> pictures, float opacity, const PixelPlace& place) {
  const auto [x, y, turn] = place.at;
  const auto real = [&](size_t at) { return std::bit_cast<float>(g.place[at]); };
  const auto form = [&](float a, float b, float c) { return (a * x + b * y) + c; };
  const uint32_t spread = PAINT_SPREAD(what);
  const bool radial = (what & 15u) == PAINT_RADIAL, outside = what & PLACE_OUTSIDE, minus = what & PLACE_MINUS;
  float t = form(g.form[0], g.form[1], g.form[2]), u = 0, v = 0, square = 0;
  if (radial) {
    u = form(real(PLACE_U), real(PLACE_U + 1), real(PLACE_U + 2)), v = form(real(PLACE_V), real(PLACE_V + 1), real(PLACE_V + 2));
    square = outside ? (u - v) * (u + v) : u * u + v * v;
    if (square < 0.f) return kClear;
    square = square + 0x1p-60f;
    const float root = square * inverse_root(square);
    t = minus ? t - root : t + root;
    if ((what & PLACE_BELOW && t > real(PLACE_LIMIT)) || (what & PLACE_ABOVE && t < real(PLACE_LIMIT))) return kClear;
  }
  const List list{g.list->words.data(), g.list->entries(), PAINT_BITS(what)};
  F4 c;
  bool plain = false;
  if (what & PLACE_PLAIN && g.stops.empty()) {
    float q = std::clamp(t, 0.f, 1.f);
    if (spread == SPREAD_REPEAT) q = t - std::floor(t);
    if (spread == SPREAD_REFLECT) {
      q = t - 2.f * std::floor(.5f * t);
      if (q > 1.f) q = 2.f - q;
    }
    const uint32_t i = list.cell_at(q);
    const uint32_t* at = list.w + LIST_HEADER + 4 * size_t(i);
    plain = at[0] != CELL_NOT_PLAIN || at[1] != 0;
    if (plain) {
      const F4 c0 = List::cells(at[0], at[1]), c1 = List::cells(at[2], at[3]);
      const float f = q * float(1u << list.bits) - float(i);
      for (size_t k = 0; k < 4; ++k) c[k] = c0[k] + f * (c1[k] - c0[k]);
    }
  }
  if (!plain) {
    float extent = 2.f * g.reach;
    // On a plane by what a pixel gains there, and up to any length.
    const auto slope_of = [&](float a, float b) { return place.leans ? std::array{a * turn[0] + b * turn[1], a * turn[2] + b * turn[3]} : std::array{a, b}; };
    const auto along = slope_of(g.form[0], g.form[1]);
    if (place.leans) extent = radial ? 0x1p60f : length(along[0], along[1]);
    if (radial) {
      // How much t changes over a pixel along x and y, from its slope. Beside the edge of what is painted, where the
      // root's slope has no bound, from the root half a pixel to either side, or to the one side where there is one.
      const float sign = outside ? -1.f : 1.f;
      const auto du = slope_of(real(PLACE_U), real(PLACE_U + 1)), dv = slope_of(real(PLACE_V), real(PLACE_V + 1));
      const float dx = u * du[0] + sign * (v * dv[0]), dy = u * du[1] + sign * (v * dv[1]);
      const auto root = [](float w) { return w * inverse_root(w); };
      const auto per = [&](float by) {
        const float r = outside ? 2.f * inverse(root(square + std::fabs(by)) + root(square < std::fabs(by) ? square : square - std::fabs(by)))
                                : inverse_root(square);
        return minus ? -r : r;
      };
      const float ex = along[0] + per(dx) * dx, ey = along[1] + per(dy) * dy, slope = (ex * ex + ey * ey) + 0x1p-60f;
      extent = std::min(slope * inverse_root(slope), extent);
    }
    extent = std::max(extent, 0x1p-20f);
    if (!g.stops.empty()) {
      const auto [light, left] = grain_at(pictures[g.grain], place);
      c = grained_at(list, g, spread, t, extent, g.strength * left, light);
    } else c = list.mean(spread, t, extent);
  }
  const float alpha = what & PAINT_OPAQUE ? 1.f : std::clamp(c[3] * kWhole, 0.f, 1.f);
  C4 r;
  const float lit = opacity * g.light;
  for (size_t k = 0; k < 3; ++k) r[k] = fixed(std::clamp(c[k] * kWhole, 0.f, alpha) * lit);
  r[3] = fixed(alpha * opacity);
  return r;
}

// ------------------------------------------------------------------ placing one
using Box = std::array<double, 4>;
struct Form {  // a X + b Y + c, of twice a pixel's number and one
  double a = 0, b = 0, c = 0;
  Form operator+(const Form& o) const { return {a + o.a, b + o.b, c + o.c}; }
  Form operator*(double k) const { return {a * k, b * k, c * k}; }
  Form plus(double k) const { return {a, b, c + k}; }
  double slope() const { return 2 * std::hypot(a, b); }  // over a pixel
  // Its range over a box: of a frame's pixels and those that share its last tiles, and their neighbours.
  std::array<double, 2> range(const Box& over) const {
    double lo = INFINITY, hi = -INFINITY;
    for (const double X : {over[0], over[2]})
      for (const double Y : {over[1], over[3]}) {
        const double v = a * X + b * Y + c;
        lo = std::min(lo, v), hi = std::max(hi, v);
      }
    return {lo, hi};
  }
  double most(const Box& over) const {
    const auto r = range(over);
    return std::max(std::fabs(r[0]), std::fabs(r[1]));
  }
  std::array<float, 3> put() const { return {float(2 * a), float(2 * b), float(a + b + c)}; }  // by the pixel's own numbers
};

constexpr double kSteepest = 1024;  // the most that t may change over a pixel

enum class Shows { Gradient, First, Last, Mean, Nothing };

Shows place_linear(Form t, const scene::Gradient& g, const Box& over, PlacedGradient& to) {
  const bool pad = g.spread == schema::Spread::Pad;
  if (!(t.slope() <= kSteepest)) {
    if (!pad || !std::isfinite(t.slope())) return pad ? Shows::Last : Shows::Mean;
    t = t.plus(-.5) * (kSteepest / t.slope());  // an edge it stays
    t = t.plus(.5);
  }
  if (!std::isfinite(t.c)) return Shows::Last;
  if (pad) {
    const auto [lo, hi] = t.range(over);
    if (lo > 1 + t.slope()) return Shows::Last;
    if (hi < -t.slope()) return Shows::First;
  } else t.c = std::fmod(t.c, 2);
  to.form = t.put(), to.reach = float(.5 * t.slope());
  return Shows::Gradient;
}

// The largest t whose circle, between the two, passes through the point and has a radius that is not negative.
// `flags`: PLACE_*.
Shows place_radial(const Form& x, const Form& y, const scene::Gradient& g, const Box& over, PlacedGradient& to, uint32_t& flags) {
  const double r0 = g.from_radius, r1 = g.to_radius, dr = r1 - r0;
  const std::array<double, 2> cd{g.to[0] - g.from[0], g.to[1] - g.from[1]};
  const double far = std::hypot(cd[0], cd[1]), size = std::max({r0, r1, far});
  const bool pad = g.spread == schema::Spread::Pad;
  if (!(size > 0) || !(r0 >= 0 && r1 >= 0) || !std::isfinite(size)) return Shows::Last;
  Form u, v, l;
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
  const double root = std::hypot(u.most(over), v.most(over)), most = l.most(over) + root;
  if (!(steep <= kSteepest) || !(most < 0x1p26)) {
    if (!pad) return Shows::Mean;
    return flags & PLACE_MINUS ? Shows::First : Shows::Last;
  }
  to.form = l.put(), to.reach = float(flags & PLACE_OUTSIDE ? kSteepest : .5 * steep);
  const auto put = [&](size_t at, const std::array<float, 3>& f, float more) {
    for (size_t k = 0; k < 4; ++k) to.place[at + k] = std::bit_cast<uint32_t>(k < 3 ? f[k] : more);
  };
  static_assert(PLACE_REACH == PLACE_U + 3 && PLACE_LIMIT == PLACE_V + 3);
  put(PLACE_U, u.put(), to.reach), put(PLACE_V, v.put(), float(limit));
  return Shows::Gradient;
}

}  // namespace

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
  return !base && !above && std::ranges::all_of(draws, &Paint::plain);
}

C4 base_colour(const scene::Vec3& encoded, bool above) {
  C4 c;
  for (size_t k = 0; k < 3; ++k) {
    if (!(encoded[k] >= 0 && encoded[k] <= 1)) throw std::invalid_argument("coverage2d: a background outside [0, 1]");
    c[k] = tier0::to_fixed(above ? encoded[k] / kAboveWhite : encoded[k]);
  }
  c[3] = kOne;
  return c;
}

scene::Affine2d to_pixels(const scene::Draw2& d, const std::optional<scene::OverlayHeader>& header, float px, int width, int height,
                          const std::array<double, 2>& aside) {
  scene::Affine2d m;
  if (d.place == scene::Place::InView && header) m = scene::composed_affine(header->transform, d.placement);
  else if (d.place == scene::Place::InView) m = d.placement;
  else std::ranges::copy(d.transform, m.begin());
  const double s = px;
  return {s * m[0], -s * m[1], s * m[2], -s * m[3], .5 * width + aside[0] + s * m[4], .5 * height + aside[1] - s * m[5]};
}

Paint paint_of(const scene::Draw2& d, const scene::Affine2d& px, int width, int height, std::vector<PlacedGradient>& gradients,
               const PlacedNet* net) {
  const auto& c = d.color;
  for (const float v : {c[0], c[1], c[2], c[3], d.opacity})  // false for NaN; to_fixed needs the range
    if (!(v >= 0 && v <= 1)) throw std::invalid_argument("coverage2d: color or opacity outside [0, 1]");
  if (d.blend > schema::BlendMode::MAX) throw std::invalid_argument("coverage2d: an unknown blend mode");
  const float a = c[3] * d.opacity;
  Paint p{{c[0] * a, c[1] * a, c[2] * a, a}, d.entity, PAINT_BLENDS(uint32_t(d.blend))};
  if (d.picture || d.paint == scene::PaintKind::Picture || d.field || d.paint == scene::PaintKind::Field || d.form || d.paint == scene::PaintKind::Form || d.shader || d.paint == scene::PaintKind::Shader)
    throw std::invalid_argument("coverage2d: a picture or a field as paint is placed by paint_draw");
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
  if (det == 0 || !std::isfinite(1 / det) || !std::isfinite(e) || !std::isfinite(f)) return solid(list->last);
  const Form x{.5 * m[3] / det, -.5 * m[2] / det, (m[2] * f - m[3] * e) / det}, y{-.5 * m[1] / det, .5 * m[0] / det, (m[1] * e - m[0] * f) / det};
  // In twice a pixel's number and one, as a Form's: x' = (X - 1) / 2.
  const Box over = net ? Box{2 * net->box[0] - 2, 2 * net->box[1] - 2, 2 * net->box[2] + 2, 2 * net->box[3] + 2} : Box{-2., -2., 2. * width + 34, 2. * height + 34};
  PlacedGradient placed;
  uint32_t flags = 0;
  Shows shows;
  if (d.paint == scene::PaintKind::Linear) {
    const double dx = g.to[0] - g.from[0], dy = g.to[1] - g.from[1], dd = dx * dx + dy * dy;
    shows = !(dd > 0) ? Shows::Last
                      : place_linear(x.plus(-g.from[0]) * (dx / dd) + y.plus(-g.from[1]) * (dy / dd), g, over, placed);
  } else shows = place_radial(x, y, g, over, placed, flags);
  switch (shows) {
    case Shows::First: return solid(list->first);
    case Shows::Last: return solid(list->last);
    case Shows::Mean: return solid(list->mean);
    case Shows::Nothing: return solid(kClear);
    case Shows::Gradient: break;
  }
  p.color = {0, 0, 0, a};
  if (!(net && net->leans) && placed.reach <= list->fine && (!list->hard || placed.reach * float(1u << list->bits) <= 1)) flags |= PLACE_PLAIN;
  p.what |= uint32_t(d.paint) | uint32_t(g.spread) << 8 | list->bits << 12 | flags;
  if (!list->plain || (flags & (PLACE_PLAIN | PLACE_OUTSIDE)) != PLACE_PLAIN) p.what |= PAINT_RARE;
  if (list->opaque && a == 1 && p.blend() == BLEND_NORMAL && !(flags & PLACE_OUTSIDE)) p.what |= PAINT_OPAQUE;
  p.gradient = uint32_t(gradients.size());
  placed.list = list;
  gradients.push_back(std::move(placed));
  return p;
}

// coverage2d_fold.slang's `evenGradient`, in its order.
bool even_gradient(uint32_t what, const PlacedGradient& g, uint32_t tile_x, uint32_t tile_y) {
  if ((what & (EVEN_NEEDS | EVEN_BUT)) != EVEN_NEEDS) return false;
  const auto real = [&](size_t at) { return std::bit_cast<float>(g.place[at]); };
  const float x = float(16 * tile_x) + 7.5f, y = float(16 * tile_y) + 7.5f;
  float t = (g.form[0] * x + g.form[1] * y) + g.form[2];
  if ((what & 15u) == PAINT_RADIAL) {
    const float u = (real(PLACE_U) * x + real(PLACE_U + 1) * y) + real(PLACE_U + 2), v = (real(PLACE_V) * x + real(PLACE_V + 1) * y) + real(PLACE_V + 2);
    const float square = (u * u + v * v) + 0x1p-60f, root = square * inverse_root(square);
    t = what & PLACE_MINUS ? t - root : t + root;
  }
  const uint32_t spread = PAINT_SPREAD(what), bits = PAINT_BITS(what);
  const List list{g.list->words.data(), 0, bits};
  float lo = t - EVEN_REACH * g.reach, hi = t + EVEN_REACH * g.reach;
  if (spread == SPREAD_PAD) lo = std::clamp(lo, 0.f, 1.f), hi = std::clamp(hi, 0.f, 1.f);
  else {
    const float period = std::floor(lo);
    if (std::floor(hi) != period) return false;
    lo = lo - period, hi = hi - period;
    if (spread == SPREAD_REFLECT && period - 2.f * std::floor(.5f * period) != 0.f) {
      const float was = lo;
      lo = 1.f - hi, hi = 1.f - was;
    }
  }
  const uint32_t first = list.cell_at(lo), last = list.cell_at(hi);
  if (last - first > EVEN_CELLS) return false;
  for (uint32_t i = first; i <= last; ++i)
    if (const uint32_t* c = list.w + LIST_HEADER + 4 * size_t(i); c[0] == CELL_NOT_PLAIN && c[1] == 0) return false;
  return true;
}

void light_paint(Paint& p, std::vector<PlacedGradient>& gradients, float brightness, bool above) {
  if (!(brightness >= 0 && (above || brightness <= 1))) throw std::invalid_argument("coverage2d: a brightness that is below 0, or above 1 in a step that stops at white");
  float by = brightness == 1 ? 1.f : encode(brightness);
  if (above) by = std::min(by, kAboveWhite) / kAboveWhite, p.what = (p.what & ~PAINT_BLEND_BITS) | PAINT_BLENDS(BLEND_ABOVE(p.blend()));
  if (by == 1) return;
  if (p.kind() == PAINT_LINEAR || p.kind() == PAINT_RADIAL) gradients[p.gradient].light = by, p.what |= PAINT_PLACED | PAINT_RARE;
  else
    for (size_t k = 0; k < 3; ++k) p.color[k] *= by;
}

namespace {

// From linear light, 2^-16, to sRGB-encoded, 2^-24: every fourth value below kEncodeFine, then every 64th.
constexpr uint32_t kEncodeFine = 4096, kEncodeWords = 1988;
struct Transfer {
  std::vector<uint32_t> decode, encode;
  Transfer() {
    const auto put = [](std::vector<uint32_t>& to, double v) { to.push_back(uint32_t(std::floor(v * 0x1p24 + .5))); };
    for (int k = 0; k <= 1025; ++k) {
      const double v = std::min(k / 1024., 1.);
      put(decode, v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4));
    }
    const auto from = [&](double v) { put(encode, v <= .0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - .055); };
    for (uint32_t k = 0; k < kEncodeFine; k += 4) from(k * 0x1p-16);
    for (uint32_t k = kEncodeFine; k <= 65536 + 64; k += 64) from(std::min(k, 65536u) * 0x1p-16);
    encode.resize(kEncodeWords);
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
  return v < kEncodeFine ? between(transfer().encode, v >> 2, v & 3, 2)
                         : between(transfer().encode, kEncodeFine / 4 + ((v - kEncodeFine) >> 6), v & 63, 6);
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

// The spline over three by three cells from (x, y) on, (a, b) into the middle one, with its second derivatives by
// `spread`: along each axis as the weights' own, and across.
float spline(const Cells& cells, uint32_t x, uint32_t y, float a, float b, std::span<const float, 3> spread, uint32_t channel) {
  const float e = 1.f - a, f = 1.f - b;
  const float p0 = .5f * (e * e) + spread[0], p2 = .5f * (a * a) + spread[0], p1 = (1.f - p0) - p2;
  const float q0 = .5f * (f * f) + spread[1], q2 = .5f * (b * b) + spread[1], q1 = (1.f - q0) - q2;
  const std::array q{q0, q1, q2}, across{-f, f - b, b};
  float mean = 0;
  for (uint32_t m = 0; m < 3; ++m) {
    const float c0 = cell(cells.at(x, y + m, channel)), c1 = cell(cells.at(x + 1, y + m, channel)), c2 = cell(cells.at(x + 2, y + m, channel));
    const float t = spread[2] * across[m], w0 = q[m] * p0 - t * e, w1 = q[m] * p1 + t * (e - a), w2 = q[m] * p2 + t * a;
    mean = mean + ((w0 * c0 + w1 * c1) + w2 * c2);
  }
  return mean;
}

// Integral over a sheared box aligned with the long row of the map back from the pixel. Integrate each column by
// its exact overlap and read the short direction at that overlap's centre. Its area is the determinant, its slope
// the regression of the second coordinate on the first. As coverage2d_sheet.slang, all operations in binary32.
F4 sheet_at(std::span<const PlacedPicture> levels, bool colour, const RestPlace& p) {
  F4 out{};
  const uint32_t n = levels[0].place[SHEET_LEVELS];
  float left = 1;
  for (uint32_t j = 0; j < n && left > 0; ++j) {
    const PlacedPicture& level = levels[j];
    const auto real = [&](size_t at) { return std::bit_cast<float>(level.place[at]); };
    float middle[2], dx[2], dy[2];
    for (size_t i = 0; i < 2; ++i) {
      const float a = real(PICTURE_TURN + i), b = real(PICTURE_TURN + i + 2);
      middle[i] = (a * p.x + b * p.y) + real(PICTURE_FROM + i);
      dx[i] = a * p.turn[0] + b * p.turn[1], dy[i] = a * p.turn[2] + b * p.turn[3];
    }
    const float u = dx[0] * dx[0] + dy[0] * dy[0], v = dx[1] * dx[1] + dy[1] * dy[1];
    const size_t a = v > u ? 1 : 0, b = 1 - a;
    const float square = std::max(u, v) + 0x1p-60f, per = inverse_root(square), length = square * per;
    const float breadth = std::max(std::fabs(dx[0] * dy[1] - dx[1] * dy[0]) * per, length * (1.f / SHEET_RATIO));
    const float share = j + 1 == n ? left : left * std::clamp(2.f * breadth - 2.f, 0.f, 1.f);
    left -= share;
    if (!(share > 0)) continue;
    const float slope = (dx[0] * dx[1] + dy[0] * dy[1]) * inverse(square);
    const float w = std::clamp(length, 1.f, 3.f * SHEET_RATIO), h = std::clamp(breadth, 1.f, 3.f);
    const float low = middle[a] - .5f * w, high = middle[a] + .5f * w;
    const float factor = share * inverse(w * h);
    const Cells& cells = **level.kept;
    if (!(middle[0] >= -32 && middle[1] >= -32 && middle[0] <= float(cells.width) + 32 && middle[1] <= float(cells.height) + 32 && std::isfinite(slope))) continue;
    for (int x = int(std::floor(low)); float(x) < high; ++x) {
      const float l = std::max(low, float(x)), r = std::min(high, float(x + 1));
      const float y0 = middle[b] + slope * (.5f * (l + r) - middle[a]), lo = y0 - .5f * h, hi = y0 + .5f * h;
      for (int y = int(std::floor(lo)); float(y) < hi; ++y) {
        const uint32_t cx = uint32_t(a ? y : x), cy = uint32_t(a ? x : y);
        if (cx >= cells.width || cy >= cells.height) continue;
        const float weight = (factor * (r - l)) * (std::min(hi, float(y + 1)) - std::max(lo, float(y)));
        for (uint32_t k = colour ? 0 : 3; k < 4; ++k) out[k] += weight * cell(cells.at(cx, cy, k));
      }
    }
  }
  for (float& c : out) c = std::clamp(c * kWhole, 0.f, 1.f);
  return out;
}

// What a picture holds at a pixel, in its own light; an alpha alone in the fourth.
std::array<float, 4> read(const PlacedPicture& p, uint32_t what, float x, float y) {
  const std::span<const uint32_t> w = p.place;
  const auto real = [&](size_t at) { return std::bit_cast<float>(w[at]); };
  const float share = !(what & PICTURE_KEPT) ? 0.f : what & PICTURE_OWN ? real(PICTURE_SHARE) : 1.f;
  const bool colour = what & PICTURE_COLOUR;
  std::array<float, 4> out{};
  if (what & PICTURE_KEPT) {
    const Cells& cells = **p.kept;
    const uint32_t reads = w[PICTURE_READS];
    const std::array spread{real(PICTURE_SPREAD), real(PICTURE_SPREAD + 1), real(PICTURE_SPREAD + 2)};
    const std::array<uint32_t, 2> size{p.kept->width, p.kept->height};
    for (uint32_t k = 0; k < reads; ++k) {
      std::array<uint32_t, 2> first;
      std::array<float, 2> part;
      for (size_t i = 0; i < 2; ++i) {
        float at = (real(PICTURE_TURN + i) * x + real(PICTURE_TURN + 2 + i) * y) + real(PICTURE_FROM + i);
        if (reads != 1) at = at + float(k) * real(PICTURE_STEP + i);
        const float whole = std::floor(at);
        // The three outermost cells on each side are 0, so all that lies past them is.
        first[i] = uint32_t(std::clamp(whole, 0.f, float(size[i] - 3))), part[i] = at - whole;
      }
      const float weight = reads == 1 ? 1.f : std::clamp(real(PICTURE_HALF) - std::fabs(float(k) - .5f * float(reads - 1)), 0.f, real(PICTURE_FLAT));
      for (uint32_t i = colour ? 0 : 3; i < 4; ++i) out[i] += weight * spline(cells, first[0], first[1], part[0], part[1], spread, i);
    }
    if (reads != 1)
      for (float& c : out) c *= real(PICTURE_PER);
  }
  if (what & PICTURE_OWN) {
    const int64_t nx = int64_t(int(x)) - int32_t(w[PICTURE_CORNER]), ny = int64_t(int(y)) - int32_t(w[PICTURE_CORNER + 1]);
    const bool inside = p.narrow && nx >= 0 && ny >= 0 && nx < p.narrow->width && ny < p.narrow->height;
    for (uint32_t i = colour ? 0 : 3; i < 4; ++i) {
      const float own = inside ? cell((*p.narrow)->at(uint32_t(nx), uint32_t(ny), i)) : 0.f;
      out[i] = what & PICTURE_KEPT ? share * out[i] + (1.f - share) * own : own;
    }
  }
  return out;
}

// Of a picture whose blur grows: the step that a pixel reads, and how much of the next one. None: it is past the horizon.
struct Steps {
  uint32_t step = 0;
  float next = 0;
  bool any = false;
};
Steps steps_at(std::span<const uint32_t> head, float x, float y) {
  const auto real = [&](size_t at) { return std::bit_cast<float>(head[at]); };
  const float over = (real(GROWN_OVER) * x + real(GROWN_OVER + 1) * y) + real(GROWN_OVER + 2);
  const float under = (real(GROWN_UNDER) * x + real(GROWN_UNDER + 1) * y) + real(GROWN_UNDER + 2);
  if (!(under > 0.f)) return {};
  const float q = std::clamp(std::max(over, 0.f) * inverse(under), 0.f, 0x1p30f), square = q * q;
  const uint32_t sharp = head[GROWN_SHARP], last = head[GROWN_COUNT] - 1;
  if (square < 1.f) return {0, sharp && last ? square : 0.f, true};
  // The steps' squares are the powers of two, so the exponent says which, and the rest how far from it.
  const uint32_t bits = std::bit_cast<uint32_t>(square), step = sharp + (bits >> 23) - 127;
  const float x1 = std::bit_cast<float>((bits & 0x7fffffu) | 0x3f800000u) - 1.f;
  if (step >= last) return {last, 0, true};
  return {step, x1 * (1.f + GROWN_BEND * (1.f - x1)), true};
}

// `one` gives a step's values by its place and its bits.
std::array<float, 4> picture_shown(std::span<const PlacedPicture> at, uint32_t what, float x, float y, auto&& one) {
  std::array<float, 4> out{};
  if (what & PICTURE_GROWN) {
    const Steps of = steps_at(at[0].place, x, y);
    const auto step = [&](uint32_t k) { return one(at[1 + k], (what & ~PICTURE_GROWN) | at[1 + k].place[PICTURE_WHAT]); };
    if (of.any) out = step(of.step);
    if (of.next > 0.f) {
      const auto more = step(of.step + 1);
      for (size_t i = 0; i < 4; ++i) out[i] = (1.f - of.next) * out[i] + of.next * more[i];
    }
  } else {
    out = one(at[0], what);
  }
  for (float& c : out) c = std::clamp(c * kWhole, 0.f, 1.f);
  return out;
}

// The same of one on a plane: as many reads as a pixel's two sides are long, evenly over them.
std::array<float, 4> read_lean(const PlacedPicture& p, uint32_t what, const RestPlace& at) {
  std::array<float, 4> out{};
  if (!(what & PICTURE_KEPT)) return out;
  const std::span<const uint32_t> w = p.place;
  const auto real = [&](size_t k) { return std::bit_cast<float>(w[k]); };
  const Cells& cells = **p.kept;
  const std::array t{real(PICTURE_TURN), real(PICTURE_TURN + 1), real(PICTURE_TURN + 2), real(PICTURE_TURN + 3)};
  const Ellipse e = ellipse_of(through(at.turn, t));
  const float reads = what & PICTURE_SHEET ? .5f : .25f;
  const float n = std::clamp(std::ceil(e.most * reads), 1.f, PICTURE_ALONG), m = std::clamp(std::ceil(e.least * reads), 1.f, PICTURE_ACROSS);
  const float l = e.most * inverse(n), s = e.least * inverse(m);
  const float a = (l * l) * (1.f / 24), b = (s * s) * (1.f / 24), xx = e.x * e.x, yy = e.y * e.y;
  const auto held = [](float v) { return std::clamp(v, -.7f, .7f); };
  const std::array spread{held(a * xx + b * yy), held(a * yy + b * xx), held((2.f * (a - b)) * (e.x * e.y))};
  const std::array step{l * e.x, l * e.y}, across{-(s * e.y), s * e.x};
  const std::array<uint32_t, 2> size{p.kept->width, p.kept->height};
  const bool colour = what & PICTURE_COLOUR;
  for (uint32_t k = 0; k < uint32_t(n) * uint32_t(m); ++k) {
    const float i = float(k % uint32_t(n)) - .5f * (n - 1.f), j = float(k / uint32_t(n)) - .5f * (m - 1.f);
    std::array<uint32_t, 2> first;
    std::array<float, 2> part;
    for (size_t c = 0; c < 2; ++c) {
      const float to = (((t[c] * at.x + t[2 + c] * at.y) + real(PICTURE_FROM + c)) + i * step[c]) + j * across[c], whole = std::floor(to);
      first[c] = uint32_t(std::clamp(whole, 0.f, float(size[c] - 3))), part[c] = to - whole;
    }
    for (uint32_t c = colour ? 0 : 3; c < 4; ++c) out[c] = out[c] + spline(cells, first[0], first[1], part[0], part[1], spread, c);
  }
  const float per = inverse(n * m);
  for (float& c : out) c = c * per;
  return out;
}

}  // namespace

namespace {
float channel_at(const PlacedPicture& p, float u, float v, uint32_t channel) {
  constexpr std::array<float, 3> kPoint{};
  const float x = std::floor(u), y = std::floor(v);
  return std::clamp(spline(**p.kept, uint32_t(std::clamp(x, 0.f, float(p.kept->width - 3))), uint32_t(std::clamp(y, 0.f, float(p.kept->height - 3))), u - x, v - y, kPoint, channel) * kWhole, 0.f, 1.f);
}
}  // namespace
float coverage_at(const PlacedPicture& p, float u, float v) { return channel_at(p, u, v, 3); }
std::array<float, 4> colours_at(const PlacedPicture& p, float u, float v) { return {channel_at(p, u, v, 0), channel_at(p, u, v, 1), channel_at(p, u, v, 2), channel_at(p, u, v, 3)}; }

namespace {

// A picture's alphas at the four positions of 3D samples.
std::array<float, 4> alphas(const PlacedPicture& p, uint32_t what, float x, float y) {
  const std::span<const uint32_t> w = p.place;
  const auto real = [&](size_t at) { return std::bit_cast<float>(w[at]); };
  constexpr std::array<float, 4> kx POINTS_X, ky POINTS_Y;
  constexpr std::array<float, 3> kPoint{};
  const float share = !(what & PICTURE_KEPT) ? 0.f : what & PICTURE_OWN ? real(PICTURE_SHARE) : 1.f;
  std::array<float, 4> out{};
  if (what & PICTURE_KEPT) {
    const Cells& cells = **p.kept;
    const std::array<uint32_t, 2> size{p.kept->width, p.kept->height};
    const float middle = .5f * float(w[PICTURE_READS] - 1);
    std::array<float, 2> at;
    for (size_t i = 0; i < 2; ++i)
      at[i] = ((real(PICTURE_TURN + i) * x + real(PICTURE_TURN + 2 + i) * y) + real(PICTURE_FROM + i)) + middle * real(PICTURE_STEP + i);
    for (size_t j = 0; j < 4; ++j) {
      std::array<uint32_t, 2> first;
      std::array<float, 2> part;
      for (size_t i = 0; i < 2; ++i) {
        const float to = (at[i] + real(PICTURE_TURN + i) * kx[j]) + real(PICTURE_TURN + 2 + i) * ky[j], whole = std::floor(to);
        first[i] = uint32_t(std::clamp(whole, 0.f, float(size[i] - 3))), part[i] = to - whole;
      }
      out[j] = spline(cells, first[0], first[1], part[0], part[1], kPoint, 3);
    }
  }
  if (what & PICTURE_OWN) {
    const int64_t nx = int64_t(int(x)) - int32_t(w[PICTURE_CORNER]), ny = int64_t(int(y)) - int32_t(w[PICTURE_CORNER + 1]);
    const bool inside = p.points && nx >= 0 && ny >= 0 && nx < p.points->width && ny < p.points->height;
    for (uint32_t j = 0; j < 4; ++j) {
      const float own = inside ? cell((*p.points)->at(uint32_t(nx), uint32_t(ny), j)) : 0.f;
      out[j] = what & PICTURE_KEPT ? share * out[j] + (1.f - share) * own : own;
    }
  }
  return out;
}

// coverage2d_field.slang.
C4 field_at(uint32_t what, std::span<const PlacedPicture> sets, std::span<const PlacedPicture> all, const std::array<float, 4>& by, const PixelPlace& place) {
  const auto [x, y, turn] = place.at;
  const std::span<const uint32_t> head = sets[0].place;
  const auto real = [](std::span<const uint32_t> w, size_t at) { return std::bit_cast<float>(w[at]); };
  const uint32_t n = head[FIELD_SETS];
  float d = real(head, FIELD_OFFSET), s = real(head, FIELD_SOFTNESS), gx = 0, gy = 0, parts = 0;  // the slope along the paint's own axes
  // Past a picture's edge its distance is held. So where a pixel lies across one, it is in two parts along that axis: the one on the
  // pictures, as much of it as `on`, and the one past the edge. The distance changes by `over` in each, about a middle `off` farther.
  std::array<std::array<float, 2>, 2> over{}, off{};  // by the part and the axis
  std::array<float, 2> on{1, 1};
  for (uint32_t k = 0; k < n; ++k) {
    const std::span<const uint32_t> w = sets[k].place;
    const FieldCells& cells = **sets[k].cells;
    std::array<uint32_t, 2> first;
    std::array<float, 2> at, held, part;
    std::array<std::array<float, 2>, 2> met, to;
    const std::array<uint32_t, 2> size{cells.width, cells.height};
    for (size_t i = 0; i < 2; ++i) {
      at[i] = (real(w, PICTURE_TURN + i) * x + real(w, PICTURE_TURN + 2 + i) * y) + real(w, PICTURE_FROM + i);
      held[i] = std::clamp(at[i], 0.f, float(size[i] - 2));  // to a cell inside the picture's edge
      const float whole = std::min(std::floor(held[i]), float(size[i] - 3));
      first[i] = uint32_t(whole), part[i] = held[i] - whole;
    }
    const auto wide = through(turn, {real(w, PICTURE_TURN), real(w, PICTURE_TURN + 1), real(w, PICTURE_TURN + 2), real(w, PICTURE_TURN + 3)});
    for (size_t i = 0; i < 2; ++i) {
      const float most = float(size[i] - 2), width = length(wide[i], wide[i + 2]), half = .5f * width;
      const float from = std::clamp(at[i] - half, 0.f, most), until = std::clamp(at[i] + half, 0.f, most);
      const bool inside = at[i] - half >= 0.f && at[i] + half <= most, across = !inside && until > from;
      met[0][i] = inside ? 1.f : (until - from) * inverse(width), met[1][i] = across ? 0.f : met[0][i];
      to[0][i] = across ? .5f * (from + until) - held[i] : 0.f, to[1][i] = across ? (at[i] + at[i] < most ? 0.f : most) - held[i] : 0.f;
      if (across) on[i] = std::min(on[i], met[0][i]);
    }
    const float a = part[0], b = part[1], e = 1.f - a, f = 1.f - b;
    const float p0 = .5f * (e * e), p2 = .5f * (a * a), p1 = (1.f - p0) - p2;
    const float q0 = .5f * (f * f), q2 = .5f * (b * b);
    const std::array q{q0, (1.f - q0) - q2, q2}, r{-f, f - b, b};
    float distance = 0, soft = 0, du = 0, dv = 0;
    for (uint32_t m = 0; m < 3; ++m) {
      const uint32_t* row = cells.words.data() + size_t(first[1] + m) * size[0] + first[0];
      const float c0 = cell(row[0] & 0xffffu), c1 = cell(row[1] & 0xffffu), c2 = cell(row[2] & 0xffffu);
      const float along = (p0 * c0 + p1 * c1) + p2 * c2;
      distance = distance + q[m] * along;
      dv = dv + r[m] * along;
      du = du + q[m] * ((a * c2 - e * c0) + (e - a) * c1);
      soft = soft + q[m] * ((p0 * cell(row[0] >> 16) + p1 * cell(row[1] >> 16)) + p2 * cell(row[2] >> 16));
    }
    d = d + real(w, FIELD_DISTANCE) * distance;
    s = s + real(w, FIELD_SOFT) * soft;
    const float ex = real(w, FIELD_SLOPE) * du, ey = real(w, FIELD_SLOPE + 1) * dv;
    gx = gx + ex, gy = gy + ey;
    for (size_t j = 0; j < 2; ++j) {
      over[j][0] = over[j][0] + ex * met[j][0], over[j][1] = over[j][1] + ey * met[j][1];
      off[j][0] = off[j][0] + real(w, FIELD_DISTANCE) * (du * to[j][0]), off[j][1] = off[j][1] + real(w, FIELD_DISTANCE) * (dv * to[j][1]);
    }
    parts = parts + length(ex, ey);
  }
  // How much of its parts' slope the mix keeps: the edge is that much steeper than the distances have it.
  const float kept = std::clamp((length(gx, gy) + 0x1p-10f) * inverse(parts + 0x1p-10f), real(head, FIELD_LEAST), 1.f);
  float grain = 0;
  if (head[FIELD_GRAIN]) {
    grain = real(head, FIELD_STRENGTH) * (grain_at(all[head[FIELD_GRAIN] / (PICTURE_WORDS / 4)], place)[0] - .5f);
  }
  const ColourList& colours = *sets[0].list;
  const List list{colours.words.data(), colours.entries(), PAINT_BITS(what)};
  F4 c{};
  for (size_t k = 0; k < 4; ++k) {
    const size_t i = k & 1, j = k >> 1;
    const float much = (i ? 1.f - on[0] : on[0]) * (j ? 1.f - on[1] : on[1]);
    if (!(much > 0.f)) continue;
    // Its change over the part: through the frame it lies in, and that one's pixels.
    const float hx = over[i][0], hy = over[j][1];
    const float fx = real(head, FIELD_TURN) * hx + real(head, FIELD_TURN + 1) * hy, fy = real(head, FIELD_TURN + 2) * hx + real(head, FIELD_TURN + 3) * hy;
    const float slope = length(turn[0] * fx + turn[1] * fy, turn[2] * fx + turn[3] * fy);
    const float per = inverse(std::max(std::max(s, 0.f) * kept, std::max(slope * 0x1p-10f, 0x1p-20f)));
    const F4 its = edge_colour(list, {real(head, FIELD_PER), real(head, FIELD_START), real(head, FIELD_PLAIN)}, std::clamp(((d + off[i][0]) + off[j][1]) * per, -0x1p20f, 0x1p20f), slope * per, grain);
    for (size_t m = 0; m < 4; ++m) c[m] = c[m] + much * its[m];
  }
  const float alpha = std::clamp(c[3] * kWhole, 0.f, 1.f);
  C4 out;
  for (size_t k = 0; k < 3; ++k) out[k] = fixed(std::clamp(c[k] * kWhole, 0.f, alpha) * by[k]);
  out[3] = fixed(alpha * by[3]);
  return out;
}

}  // namespace

C4 list_colour(const ColourList& l, float at) {
  const F4 c = edge_colour({l.words.data(), l.entries(), l.bits}, {1, 0, 0}, at, 0, 0);
  C4 out;
  out[3] = fixed(std::clamp(c[3] * kWhole, 0.f, 1.f));
  for (size_t k = 0; k < 3; ++k) out[k] = std::min(fixed(std::clamp(c[k] * kWhole, 0.f, 1.f)), out[3]);
  return out;
}

C4 to_linear(const C4& c) { return straight(c, [](uint32_t v) { return light_of(v); }); }
C4 to_encoded(const C4& c) { return straight(c, [](uint32_t v) { return code_of(v); }); }

// The mean of `at(place)` over the places that a pixel's paint is read at in a part of a bent drawing.
static C4 over_places(const RestPlaces& places, uint32_t part, auto&& at) {
  C4 sum{32, 32, 32, 32};
  for (uint32_t i = 0; i < places.size(part); ++i) {
    uint32_t counts;
    const PixelPlace lies = places.at(part, i, counts);
    const C4 c = at(lies);
    for (size_t k = 0; k < 4; ++k) sum[k] += counts * c[k];
  }
  for (uint32_t& v : sum) v >>= 6;
  return sum;
}
// And of `at(part)` over the parts that the pixel shows, by how much of it each has.
static C4 over_parts(const RestPlaces& places, auto&& at) {
  C4 sum{32, 32, 32, 32};
  for (uint32_t part = 0; part < places.parts(); ++part) {
    const C4 c = at(part);
    for (size_t k = 0; k < 4; ++k) sum[k] += places.share(part) * c[k];
  }
  for (uint32_t& v : sum) v >>= 6;
  return sum;
}
// Where a pixel's number lies for the draw's paint.
static RestPlaces places_of(const Paint& p, const Paints& of, int x, int y) {
  RestPlace on{float(x), float(y)};
  if (!(p.what & PAINT_BENT)) return {on, false, {}};
  const PlacedNet& net = of.nets[p.net - 1];
  if (!net.leans) return {on, false, net.words};
  on = plane_at(net.words, on.x, on.y);
  if (!net.within) return {on, true, {}};
  return {on, true, of.nets[net.within - 1].words};
}

static C4 paint_at(const Paint& p, const Paints& of, int px, int py, const PixelPlace& place) {
  C4 c;
  const auto [x, y, turn] = place.at;
  if (p.kind() == PAINT_PICTURE) {
    auto v = p.what & PICTURE_SHEET && !place.leans
                 ? sheet_at(of.pictures.subspan(p.gradient), p.what & PICTURE_COLOUR, place.at)
                 : picture_shown(of.pictures.subspan(p.gradient), p.what, x, y, [&](const PlacedPicture& at, uint32_t what) { return place.leans ? read_lean(at, what, place.at) : read(at, what, x, y); });
    if (p.what & PICTURE_INVERSE) v[3] = 1.f - v[3];
    for (size_t k = 0; k < 4; ++k) c[k] = fixed(v[p.what & PICTURE_COLOUR ? k : 3] * p.color[k]);
    return c;
  }
  if (p.kind() == PAINT_LAYER) {
    const auto v = of.pictures[p.gradient].layer->at(x, y);
    for (size_t k = 0; k < 4; ++k) c[k] = fixed(v[p.what & PICTURE_COLOUR ? k : 3] * p.color[k]);
    return c;
  }
  if (p.kind() == PAINT_VIEW) throw std::invalid_argument("coverage2d: a view is drawn on the GPU alone");
  if (p.kind() == PAINT_FIELD) return field_at(p.what, of.pictures.subspan(p.gradient), of.pictures, p.color, place);
  if (p.kind() == PAINT_SHADER) throw std::invalid_argument("coverage2d: a shape is painted by a shader of the package, which only the frame loop draws, on a GPU");
  if (p.kind() == PAINT_IMAGE) return image_at(of.pictures[p.gradient], p.color, place);
  const auto gradients = of.gradients;
  if (p.kind() == PAINT_SOLID || p.kind() == PAINT_SOFT) {
    for (size_t k = 0; k < 4; ++k) c[k] = tier0::to_fixed(p.color[k]);
    return c;
  }
  return gradient_at(p.what, gradients[p.gradient], of.pictures, p.color[3], place);
}

// As coverage2d_paint.slang's drawnBy: the paint, or what lies under a form's lights, is read first; then those lights and the soft edge.
C4 colour_at(const Paint& p, const Paints& of, int px, int py) {
  const PlacedForm* form = p.kind() == PAINT_FORM ? &of.forms[p.gradient] : nullptr;
  const Paint* read = !form ? &p : form->under ? &*form->under : nullptr;
  const auto rest = [&](C4 c, const PixelPlace& at) {
    if (form) c = form_at(*form, of.pictures, p.what, p.color, at, read ? &c : nullptr);
    if (p.what & PAINT_EDGE) {
      const C4 by = edge_at(of.edges[p.edge - 1], of.pictures, at.leans ? float(of.nets[p.net - 1].fine) : 1.f, at);
      for (size_t k = 0; k < 4; ++k) c[k] = mul_fixed(c[k], by[k]);
    }
    return c;
  };
  if (!(p.what & PAINT_BENT)) {
    const RestPlace on{float(px), float(py)};
    return rest(read ? paint_at(*read, of, px, py, {on, on}) : C4{}, {on, on});
  }
  const RestPlaces places = places_of(p, of, px, py);
  // What lies under a form's lights is at rest by the same net, or by none.
  const std::optional<RestPlaces> own = form && read ? std::optional(places_of(*read, of, px, py)) : std::nullopt;
  const RestPlaces& reads = own && !own->bent() ? *own : places;
  return over_parts(places, [&](uint32_t part) {
    C4 c{};
    if (read && SHEET_READ(read->what)) c = paint_at(*read, of, px, py, reads.middle(reads.bent() ? part : 0));
    else if (read) c = over_places(reads, reads.bent() ? part : 0, [&](const PixelPlace& at) { return paint_at(*read, of, px, py, at); });
    return form || p.what & PAINT_EDGE ? rest(c, places.middle(part)) : c;
  });
}

std::array<float, 4> keep_of(const Paint& p, const Paints& of, const C4& c, int px, int py) {
  const auto all = [](float v) { return std::array{v, v, v, v}; };
  if (p.plain()) return all(1.f - p.color[3]);
  if (BLEND_KEEPS(p.blend())) return all(1);
  const auto rest = [](uint32_t alpha) { return float(kOne - alpha) * 0x1p-24f; };
  if (p.kind() != PAINT_PICTURE || !(p.what & PICTURE_POINTS)) return all(rest(c[3]));
  const RestPlaces places = places_of(p, of, px, py);
  const C4 through = over_parts(places, [&](uint32_t part) {
    return over_places(places, part, [&](const PixelPlace& place) {
      const float x = place.at.x, y = place.at.y;
      const auto a = picture_shown(of.pictures.subspan(p.gradient), p.what, x, y, [&](const PlacedPicture& at, uint32_t what) { return alphas(at, what, x, y); });
      C4 r;
      for (size_t k = 0; k < 4; ++k) r[k] = fixed((p.what & PICTURE_INVERSE ? 1.f - a[k] : a[k]) * p.color[3]);
      return r;
    });
  });
  return {rest(through[0]), rest(through[1]), rest(through[2]), rest(through[3])};
}

namespace {
uint32_t isqrt(uint64_t v) {
  uint64_t r = uint64_t(std::sqrt(double(v)));
  while (r * r > v) --r;
  while ((r + 1) * (r + 1) <= v) ++r;
  return uint32_t(r);
}
}  // namespace

namespace {
uint32_t part(uint64_t a, uint64_t b, uint64_t of) { return uint32_t((a * b + of / 2) / of); }  // a b / of, for b <= of < 2^32

// The modes from dodge on (BLEND_FURTHER): as ab B(cb/ab, cs/as) in whole numbers, with nothing divided by an alpha. `in`
// and `own` are the premultiplied colours below and above, no more than their alphas.
C4 further(uint32_t mode, const C4& in, const C4& own) {
  const uint32_t as = own[3], ab = in[3], both = mul_fixed(as, ab);
  C4 t{0, 0, 0, 0};
  if (mode < BLEND_HUE) {
    for (size_t k = 0; k < 3; ++k) {
      const uint32_t s = own[k], b = in[k];
      if (mode == BLEND_HARD_LIGHT) {
        t[k] = 2 * s <= as ? 2 * mul_fixed(s, b) : both - std::min(2 * mul_fixed(as - s, ab - b), both);
        continue;
      }
      // Dodge: b / (1 - s). Burn: 1 - (1 - b) / s.
      const bool dodge = mode == BLEND_COLOR_DODGE;
      const uint64_t up = uint64_t(as) * (dodge ? b : ab - b), by = dodge ? as - s : s;
      const uint32_t q = mul_fixed(as, !up ? 0 : up >= by * ab ? ab : uint32_t((up + by / 2) / by));
      t[k] = dodge ? q : both - q;
    }
    return t;
  }
  // The four that take the channels together. All their steps go with the unit, so white is `both` here.
  using I3 = std::array<int64_t, 3>;
  const auto lum = [](const I3& c) { return (c[0] * 5033165 + c[1] * 9898557 + c[2] * 1845494 + (1 << 23)) >> 24; };  // .3, .59, .11
  I3 above{}, below{};
  for (size_t k = 0; k < 3; ++k) above[k] = mul_fixed(own[k], ab), below[k] = mul_fixed(in[k], as);
  const bool keeps = mode == BLEND_SATURATION || mode == BLEND_LUMINOSITY;  // the hue below
  I3 c = keeps ? below : above;
  if (mode == BLEND_HUE || mode == BLEND_SATURATION) {
    const auto [low, high] = std::ranges::minmax(keeps ? above : below);
    const C4& of = keeps ? in : own;  // before any product is rounded: the way between its channels may be short
    const auto [least, most] = std::minmax({of[0], of[1], of[2]});
    for (size_t k = 0; k < 3; ++k) c[k] = most == least ? 0 : part(of[k] - least, uint64_t(high - low), most - least);
  }
  const int64_t l = lum(mode == BLEND_LUMINOSITY ? above : below), by = l - lum(c);
  for (int64_t& v : c) v += by;
  const auto [least, most] = std::ranges::minmax(c);
  // They span no more than white does, so at most one end lies outside.
  const int64_t room = least < 0 ? l : int64_t(both) - l, from = least < 0 ? l - least : most - l;
  for (size_t k = 0; k < 3; ++k) {
    if (least < 0 || most > both) c[k] = c[k] < l ? l - part(uint64_t(l - c[k]), uint64_t(room), uint64_t(from)) : l + part(uint64_t(c[k] - l), uint64_t(room), uint64_t(from));
    t[k] = uint32_t(c[k]);
  }
  return t;
}
}  // namespace

C4 blend(uint32_t named, const C4& d, const C4& s) {
  const bool above = BLEND_IS_ABOVE(named);
  const uint32_t mode = above ? named - 32 : named;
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
  if (mode == BLEND_ATOP) {
    for (size_t k = 0; k < 3; ++k) r[k] = std::min(mul_fixed(s[k], d[3]) + mul_fixed(d[k], kOne - s[3]), kOne);
    r[3] = d[3];
    return r;
  }
  const uint32_t as = s[3], ab = d[3], both = mul_fixed(as, ab);
  C4 more{};
  if (BLEND_FURTHER(mode) && mode != BLEND_DIFFERENCE && mode != BLEND_EXCLUSION && mode != BLEND_PLUS_LIGHTER) {
    // A colour held lower has fewer steps than its alpha, and a group's opacity rounds the two apart. So one that comes
    // within a step of its alpha is white: burnt by none it stays so, and a little less than white would turn black.
    const uint32_t up = above ? ABOVE_BITS : 0, step = above ? 1u << ABOVE_BITS : 0;
    const auto held = [&](uint32_t c, uint32_t a) { return (c << up) + step >= a ? a : c << up; };
    C4 in{0, 0, 0, ab}, own{0, 0, 0, as};
    for (size_t k = 0; k < 3; ++k) in[k] = held(d[k], ab), own[k] = held(s[k], as);
    more = further(mode, in, own);
  }
  for (size_t k = 0; k < 3; ++k) {
    uint32_t cs = s[k], cb = d[k], rest = 0, t = 0;
    if (above && mode != BLEND_MULTIPLY) {
      // The formulas are for what lies up to white. The rest of the colour is added to what they give, and the rest of the
      // one below too: under these two as far as the colour above leaves it, or is itself. Split where nothing is rounded,
      // so that what paints nothing leaves the colour below as it is.
      const uint32_t over = cs, under = cb;
      constexpr uint32_t kEven = ~((1u << ABOVE_BITS) - 1);
      cs = std::min(over << ABOVE_BITS, as & kEven), cb = std::min(under << ABOVE_BITS, ab & kEven);
      const uint32_t left = under - (cb >> ABOVE_BITS);
      rest = over - (cs >> ABOVE_BITS) + (mode == BLEND_SCREEN || mode == BLEND_PLUS_LIGHTER ? left : mul_fixed(left, kOne - as + cs));
    }
    // Below an added light the colour may be more than its alpha.
    const uint32_t in = std::min(cb, ab), own = std::min(cs, as);
    switch (mode) {
      case BLEND_SCREEN: t = mul_fixed(cs, ab) + mul_fixed(cb, as) - std::min(mul_fixed(cs, cb), mul_fixed(cb, as)); break;
      case BLEND_MULTIPLY: t = mul_fixed(above ? cs << ABOVE_BITS : cs, cb); break;
      case BLEND_DARKEN: t = std::min(mul_fixed(cs, ab), mul_fixed(cb, as)); break;
      case BLEND_LIGHTEN: t = std::max(mul_fixed(cs, ab), mul_fixed(cb, as)); break;
      case BLEND_OVERLAY:
        t = 2 * in <= ab ? 2 * mul_fixed(own, in) : both - std::min(2 * mul_fixed(ab - in, as - own), both);
        break;
      case BLEND_DIFFERENCE: {
        const uint32_t a = mul_fixed(cs, ab), b = mul_fixed(cb, as);
        t = std::max(a, b) - std::min(a, b);
        break;
      }
      case BLEND_EXCLUSION: t = mul_fixed(cs, ab) + mul_fixed(cb, as) - 2 * mul_fixed(cs, cb); break;  // the sum below is never less than none
      default: {  // soft light, on the colour below without its alpha
        if (mode != BLEND_SOFT_LIGHT) {
          t = more[k];
          break;
        }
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
    t = mode == BLEND_PLUS_LIGHTER ? std::min(cs + cb, kOne) : t + mul_fixed(cs, kOne - ab) + mul_fixed(cb, kOne - as);
    if (above && mode != BLEND_MULTIPLY) t = ((t + (1u << ABOVE_BITS >> 1)) >> ABOVE_BITS) + rest;
    r[k] = std::min(t, kOne);
  }
  r[3] = mode == BLEND_PLUS_LIGHTER ? std::min(as + ab, kOne) : as + mul_fixed(kOne - as, ab);
  return r;
}

std::array<const std::shared_ptr<const PictureWords>, PLACE_ADDRESSES> PlacedPicture::sources() const {
  if (copies[0]) return {copies[0], copies[1], nullptr};
  if (cells) return {cells, nullptr, nullptr};
  return {kept, narrow, points};
}

// A table whose probes come from graph products only needs to install
// their addresses. No room stream is uploaded again by its reader.
void PaintTable::field_products(std::span<const ir::Hash> names) {
  if (names.empty() || wide.empty()) return;
  for (const auto& job:wide) if (std::ranges::find(names,job.field->name)==names.end()) return;
  for (Source& source:sources) source.own-=wide_words;
  own_words-=wide_words;
  wide_words=0;
  // Keep the output offsets and their extent: the front stream already
  // holds FORM_WIDE in its draw tables. Only the input upload can shrink.
}
void PaintTable::put_pictures(std::byte* to) const {
  if (!places.empty()) std::memcpy(to, places.data(), places.size() * sizeof places[0]);
  to += places.size() * sizeof places[0];
  if (wide_words) for (const auto& job : wide) {
    const auto& f = *job.field;
    if (job.room + 4 * f.room->size() == job.input) std::memcpy(to + job.room*4, f.room->data(), f.room->size()*16);
    std::memcpy(to + job.input*4, f.header.data(), 32);
    std::memcpy(to + job.input*4 + 32, f.input.data(), f.input.size()*16);
  }
  for (const Source& s : sources) {
    if (s.resident) continue;
    const auto made = s.of->make();
    if (made->size() != s.of->words) throw std::logic_error("coverage2d: a picture is not as large as was said");
    std::memcpy(to + s.own * 4, made->data(), made->size() * 4);
  }
}
std::array<uint64_t, PLACE_ADDRESSES> PaintTable::addresses(size_t place, uint64_t own, std::span<const uint64_t> resident, std::span<const uint64_t> shaded) const {
  std::array<uint64_t, PLACE_ADDRESSES> out{};
  if (made[place]) out[0] = shaded[made[place] - 1];
  for (size_t k = 0; k < out.size(); ++k)
    if (const uint32_t n = reads[place][k]) {
      const Source& s = sources[n - 1];
      out[k] = s.resident ? resident[s.resident->range] + s.resident->offset : own + s.own * 4;
    }
  return out;
}

void PaintTable::reside(const ResidentPlaces& resident) {
  own_words = wide_words;
  for (Source& s : sources) {
    const auto at = resident.find(s.of->name);
    s.resident = at == resident.end() ? std::nullopt : std::optional(at->second);
    s.own = own_words;
    if (!s.resident) own_words += (s.of->words + 3) / 4 * 4;
  }
}

// A row's PAINT_MORE.
static uint32_t more_of(uint32_t kind, uint32_t gradient, uint32_t net, const PaintTable& t) {
  if (kind == PAINT_FIELD) return t.pictures[gradient];
  if (kind == PAINT_LINEAR || kind == PAINT_RADIAL) return t.at[gradient][0];
  return kind == PAINT_FORM || !net ? 0 : t.nets[net - 1];
}

PaintTable paint_table(const Paints& paints, size_t row_words, const ResidentPlaces* resident) {
  PaintTable t;
  std::map<const ColourList*, uint32_t> named;
  const auto place = [&](size_t words) {
    const size_t at = row_words + t.words.size();
    if (at + words > UINT32_MAX) throw std::length_error("coverage2d: too many gradients or pictures");
    t.words.resize(t.words.size() + (words + 3) / 4 * 4);
    return uint32_t(at);
  };
  const auto put = [&](std::span<const uint32_t> words) {
    const uint32_t at = place(words.size());
    std::ranges::copy(words, t.words.begin() + ptrdiff_t(at - row_words));
    return at;
  };
  const auto listed = [&](const ColourList& list) {
    auto [it, fresh] = named.try_emplace(&list, 0);
    if (fresh) it->second = put(list.words);
    return it->second;
  };
  for (const PlacedNet& n : paints.nets) {
    t.nets.push_back(put(n.words));
    if (n.within) t.words[t.nets.back() - row_words + NET_WITHIN] = t.nets[n.within - 1];
  }
  for (const auto& g : paints.gradients) {
    const uint32_t list = listed(*g.list);
    uint32_t at = std::bit_cast<uint32_t>(g.reach);
    const bool lit = g.light != 1 || !g.stops.empty();
    if (g.net || lit || std::ranges::any_of(g.place, [](uint32_t w) { return w != 0; })) {  // a radial one's
      std::vector<uint32_t> words(g.place.begin(), g.place.end());
      words[PLACE_REACH] = at;
      if (g.net || lit) words.resize(PLACE_WORDS + 4), words[PLACE_LIGHT] = std::bit_cast<uint32_t>(g.light);
      if (g.net) words[PLACE_NET] = t.nets[g.net - 1];
      if (!g.stops.empty()) {
        words[PLACE_GRAIN] = g.grain * (PICTURE_WORDS / 4), words[PLACE_STOPS] = uint32_t(g.stops.size());
        words.push_back(std::bit_cast<uint32_t>(g.strength));
        for (const float s : g.stops) words.push_back(std::bit_cast<uint32_t>(s));
      }
      at = put(words);
    }
    t.at.push_back({at, list});
  }
  std::unordered_map<ir::Hash, uint32_t, NameHash> known;
  for (const auto& p : paints.pictures) {
    // A layer has an empty place, so that a picture's place is where it stands among them (paint_field's and paint_form's words).
    auto& own = t.places.emplace_back(p.place);
    t.lists.push_back(p.list ? listed(*p.list) : 0);
    t.pictures.push_back(uint32_t((t.places.size() - 1) * (PICTURE_WORDS / 4)));
    if (p.list && p.net) own[FIELD_NET] = t.nets[p.net - 1];
    if (p.layer) {
      const auto w = p.layer->table();
      t.pictures.back() = place(w.size());
      std::ranges::copy(w, t.words.begin() + ptrdiff_t(t.pictures.back() - row_words));
    }
    uint32_t& made = t.made.emplace_back(0);
    if (p.shader) {
      made = 1 + uint32_t(std::ranges::find_if(t.shaders, [&](const ShaderPicture& s) { return s.same(*p.shader); }) - t.shaders.begin());
      if (made > t.shaders.size()) t.shaders.push_back(*p.shader);
    }
    if (p.view) {
      t.pictures.back() = place(VIEW_WORDS);
      std::ranges::copy(*p.view, t.words.begin() + ptrdiff_t(t.pictures.back() - row_words));
    }
    auto& reads = t.reads.emplace_back();
    for (size_t k = 0; const auto& of : p.sources()) {
      uint32_t& to = reads[k++];
      if (!of) continue;
      const auto [it, fresh] = known.try_emplace(of->name, uint32_t(t.sources.size() + 1));
      to = it->second;
      if (!fresh) continue;
      t.sources.push_back({of, std::nullopt, 0});
    }
  }
  std::map<const void*,size_t> rooms;
  for (const PlacedForm& f : paints.forms) {
    std::vector<uint32_t> words = f.words;
    if (f.wide) {
      const auto [r,fresh] = rooms.try_emplace(f.wide->room.get(), t.own_words);
      if (fresh) t.own_words += 4 * f.wide->room->size();
      const size_t output = t.places.size()*PICTURE_WORDS + t.probe_words;
      t.wide.push_back({f.wide,r->second,t.own_words,output,f.wide->sites()});
      t.own_words += 8 + 4 * f.wide->input.size();
      t.probe_words += f.wide->words();
      if (output + f.wide->words() > UINT32_MAX) throw std::length_error("coverage2d: too many light probes");
      words[FORM_WIDE] = 1 + uint32_t(output);
    }
    if (f.net) words[FORM_NET] = t.nets[f.net - 1];
    for (size_t k = 0; k < f.lists.size(); ++k) words[words[FORM_LIGHTS] + k * LIGHT_WORDS + LIGHT_LIST] = listed(*f.lists[k]);
    if (f.under) std::ranges::copy(paint_row(*f.under, paints, t), words.begin() + FORM_ROW);
    t.forms.push_back(put(words));
  }
  t.wide_words = t.own_words;
  t.reside(resident ? *resident : ResidentPlaces{});
  for (const PlacedEdge& e : paints.edges) {
    std::vector<uint32_t> words = e.words;
    words[EDGE_MORE] = more_of(e.kind, e.gradient, e.net, t);
    if (e.list) words[EDGE_COLOURS] = listed(*e.list);
    t.edges.push_back(put(words));
  }
  return t;
}

std::array<uint32_t, PAINT_WORDS> paint_row(const Paint& p, const Paints& of, const PaintTable& t) {
  std::array<uint32_t, PAINT_WORDS> r{};
  if (p.kind() == PAINT_SOLID || p.kind() == PAINT_SOFT) {
    for (size_t k = 0; k < 4; ++k) r[k] = tier0::to_fixed(p.color[k]);
    r[PAINT_KEEP] = std::bit_cast<uint32_t>(1.f - p.color[3]);
  } else if (p.pictured()) {
    for (size_t k = 0; k < 4; ++k) r[k] = std::bit_cast<uint32_t>(p.color[k]);
    r[PAINT_AT] = t.pictures[p.gradient];
  } else if (p.kind() == PAINT_FIELD) {
    for (size_t k = 0; k < 4; ++k) r[k] = std::bit_cast<uint32_t>(p.color[k]);
    r[PAINT_AT] = t.lists[p.gradient];
  } else if (p.kind() == PAINT_FORM) {
    for (size_t k = 0; k < 4; ++k) r[k] = std::bit_cast<uint32_t>(p.color[k]);
    r[PAINT_AT] = t.forms[p.gradient];
  } else {
    for (size_t k = 0; k < 4; ++k) r[k] = std::bit_cast<uint32_t>(k < 3 ? of.gradients[p.gradient].form[k] : p.color[3]);
    r[PAINT_AT] = t.at[p.gradient][1];
  }
  r[PAINT_MORE] = p.edge ? t.edges[p.edge - 1] : more_of(p.kind(), p.gradient, p.net, t);
  r[PAINT_ENTITY] = p.entity;
  r[PAINT_WHAT] = p.what;
  return r;
}

}  // namespace palladion::render::coverage2d
