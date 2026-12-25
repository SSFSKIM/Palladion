// The paint that a form gives under its lights (scene/description.h FormUse), placed.
#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>

#include "form.h"
#include "palladion/render/coverage2d/maps.h"
#include "palladion/render/coverage2d/image.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/scene/rest.h"

namespace palladion::render::coverage2d {
namespace {
using namespace maps;
using Shape = scene::FormPiece::Shape;
constexpr double kWholeCell = 65536. / 65535;

struct Span {
  double lo, hi;
};

// ------------------------------------------------------------------ which pieces count in a cell
struct Bounds {
  const scene::FormPiece& p;
  std::array<double, 4> from, to;
  double ex, ey, l, round;  // the way from mark to mark, over its length squared; PIECE_ROUND
  explicit Bounds(const scene::FormPiece& of) : p(of), from(of.from), to(of.to), ex(0), ey(0), l(0), round(.5) {
    if (p.shape != Shape::Capsule) return;
    ex = to[0] - from[0], ey = to[1] - from[1];
    const double square = ex * ex + ey * ey;
    if (!(square > 1e-12 * std::max({1e-12, from[3] * from[3], to[3] * to[3]}))) {
      ex = ey = 0;  // seen from its end, where the nearer mark hides the other
      if (to[2] + p.flat * to[3] > from[2] + p.flat * from[3]) from = to;
      to = from;
      return;
    }
    l = 1 / square, round = std::clamp(std::max(from[3], to[3]) * std::sqrt(l), 1e-3, .5);
  }
  double rounded(double t) const {
    const auto up = [&](double x) {
      const double y = std::clamp((x + round) / (2 * round), 0., 1.);
      return round * y * y + std::max(x - round, 0.);
    };
    return up(t) - up(t - 1);
  }
  // What it is within `by` of (x, y): its height, or a swell's part of the height.
  Span within(double x, double y, double by) const {
    if (p.shape == Shape::Picture) return {p.from[2] + std::min(p.low, p.high), p.from[2] + std::max(p.low, p.high)};
    const double dx = x - from[0], dy = y - from[1], raw = (dx * ex + dy * ey) * l, t = std::clamp(raw, 0., 1.);
    const double d = std::hypot(dx - t * ex, dy - t * ey), near = std::max(d - by, 0.), far = d + by;
    if (p.shape == Shape::Swell) {
      if (near >= from[3]) return {0, 0};
      const double left = 1 - near * near / (from[3] * from[3]), most = from[2] * left * left * left;
      return {std::min(most, 0.), std::max(most, 0.)};
    }
    const double some = by * std::sqrt(l), s0 = rounded(raw - some), s1 = rounded(raw + some);
    const auto along = [&](size_t k) {
      const double a = from[k] + s0 * (to[k] - from[k]), b = from[k] + s1 * (to[k] - from[k]);
      return Span{std::min(a, b), std::max(a, b)};
    };
    const auto over = [&](double r, double at) {
      constexpr double k = FORM_STEEP;
      return (1 + k * k) * at * at <= k * k * r * r ? std::sqrt(r * r - at * at) : std::sqrt(1 + k * k) * r - k * at;
    };
    const Span z = along(2), r = along(3);
    return {z.lo + p.flat * over(r.lo, far), z.hi + p.flat * over(r.hi, near)};
  }
};

uint32_t word(double v) { return std::bit_cast<uint32_t>(float(v)); }
bool fits(uint32_t w) { return std::fabs(std::bit_cast<float>(w)) < 0x1p30f; }
}  // namespace

Paint paint_form(const scene::Draw2& d, const Affine2d& px, int width, int height, const CpuResources& resources, SoftStore& store,
                 Placed& to, const PlacedNet* net) {
  if (!d.form || d.paint != scene::PaintKind::Form || !d.form->form) throw std::invalid_argument("coverage2d: a form's draw without one");
  if (!(d.color[3] >= 0 && d.color[3] <= 1 && d.opacity >= 0 && d.opacity <= 1)) throw std::invalid_argument("coverage2d: color or opacity outside [0, 1]");
  if (d.blend > schema::BlendMode::MAX) throw std::invalid_argument("coverage2d: an unknown blend mode");
  const scene::FormUse& f = *d.form;
  const float a = d.color[3] * d.opacity;
  Paint p{{a, a, a, a}, d.entity, uint32_t(d.blend) << 4};
  const auto nothing = [&] {  // it stays in the records, and paints nothing
    p.color = {}, p.what = BLEND_PLUS << 4;
    return p;
  };
  if (!(f.base[3] >= 0 && f.base[3] <= 1)) throw std::invalid_argument("coverage2d: a form's base with an alpha outside [0, 1]");
  if (a == 0 || (!f.surface && f.base[3] == 0 && f.lights.empty())) return nothing();
  const auto box = shown_box(d, px, width, height, resources);
  if (!box) return nothing();
  const Affine2d placed = after(px, f.place);
  const auto back = inverse(placed);
  if (!back) return nothing();
  if (f.lights.empty() && !f.surface) {
    for (size_t k = 0; k < 4; ++k) p.color[k] = (k < 3 ? f.base[k] * f.base[3] : f.base[3]) * a;
    return p;
  }

  PlacedForm out;
  auto& w = out.words;
  w.assign(FORM_HEADER, 0);
  bool fine = true;  // else its numbers are too large to be read with, as where it is almost edge-on
  const auto real = [&](size_t at, double v) { w[at] = word(v), fine = fine && fits(w[at]); };
  const Affine2d& t = *back;
  for (size_t k = 0; k < 4; ++k) real(FORM_TURN + k, t[k]), real(FORM_BACK + k, placed[k]);
  for (size_t k = 0; k < 2; ++k) real(FORM_FROM + k, .5 * (t[k] + t[k + 2]) + t[k + 4]);
  const double melt = f.form->melt;
  if (melt > 0 && fits(word(.5 / melt))) real(FORM_MELT, melt), real(FORM_MELT_PER, .5 / melt);  // else too narrow to see
  for (size_t k = 0; k < 4; ++k) real(FORM_BASE + k, k < 3 ? double(f.base[k]) * f.base[3] : f.base[3]);

  if (f.surface) {
    if (f.surface->at_rest && !net) throw std::invalid_argument("coverage2d: a form's surface at rest without a net");
    const scene::Draw2 under = scene::surface_draw(*f.surface, d);
    if (under.shader) {  // it makes all that the draw shows, its soft edge too
      out.under = paint_shader(d, *under.shader, px, width, height, resources, to.pictures);
      for (float& c : out.under->color) c = under.color[3];
    } else {
      out.under = paint_draw(under, px, width, height, resources, store, to);
    }
    out.under->what &= ~(15u << 4);
    w[FORM_UNDER] = 1;
    for (size_t k = 0; k < 3; ++k) real(FORM_SHADE + k, f.shade[k]);
    real(FORM_SHADE + 3, f.shade_sheen);
  }
  const size_t first = to.pictures.size();
  const auto fail = [&] {
    to.pictures.resize(first);
    return nothing();
  };
  double far = 0;  // the longest way to a stroke's middle, in pixels
  if (!f.strokes.is_zero() && f.stroke_reach > 0) {
    if (!store.images().extent({f.strokes, f.strokes_u, f.strokes_v}, resources).opaque) throw std::invalid_argument("coverage2d: strokes' numbers in an image with alpha");
    if (auto of = place_image({f.strokes, f.strokes_u, f.strokes_v}, false, after(net ? net->frame : px, f.strokes_place), resources, store.images())) {
      w[FORM_STROKES] = 1 + uint32_t(to.pictures.size() * (PICTURE_WORDS / 4));
      to.pictures.push_back(std::move(*of));
      const Affine2d& m = net ? net->frame : px;
      for (size_t k = 0; k < 4; ++k) real(FORM_WAY + k, m[k] * f.stroke_reach * 255 / 127);
      far = widths(m[0], m[1], m[2], m[3])[0] * f.stroke_reach * (net ? 1.5 : 1.01);
      real(FORM_SHARE, f.stroke_share);
    }
  }
  far = std::min(far, 4096.);
  real(FORM_FAR, far);

  // The pieces that count, by cells over what the draw shows.
  const auto& pieces = f.form->pieces;
  std::vector<Bounds> all(pieces.begin(), pieces.end());
  // Pictures of heights are alike everywhere: one cell for all.
  int shift = std::ranges::all_of(pieces, [](const auto& p) { return p.shape == Shape::Picture; }) ? 16 : 4;
  const auto cells_over = [&](int s) {
    return std::array{int((*box)[0]) >> s, int((*box)[1]) >> s, int((*box)[2]) >> s, int((*box)[3]) >> s};
  };
  const auto reach_of = [&](int s) { return far > 0 ? (int(std::ceil(far)) >> s) + 1 : 0; };
  const auto many = [&](int s, int more) {
    const auto [x0, y0, x1, y1] = cells_over(s);
    return size_t(x1 - x0 + 1 + 2 * more) * size_t(y1 - y0 + 1 + 2 * more) * std::max<size_t>(pieces.size(), 1);
  };
  while (shift < 8 && (many(shift, 0) > 16384 || many(shift, reach_of(shift)) > 1 << 17)) ++shift;
  const auto [x0, y0, x1, y1] = cells_over(shift);
  const int reach = reach_of(shift), cell = 1 << shift;
  const int columns = x1 - x0 + 1, rows = y1 - y0 + 1, wide = columns + 2 * reach, tall = rows + 2 * reach;
  const size_t groups = (pieces.size() + 63) / 64;
  std::vector<uint64_t> in(size_t(wide) * tall * groups);
  const double by = widths(t[0], t[1], t[2], t[3])[0] * (.7072 * cell + 1);
  for (int cy = 0; cy < tall; ++cy)
    for (int cx = 0; cx < wide; ++cx) {
      const double mx = (x0 - reach + cx + .5) * cell, my = (y0 - reach + cy + .5) * cell;
      const double x = t[0] * mx + t[2] * my + t[4], y = t[1] * mx + t[3] * my + t[5];
      uint64_t* bits = in.data() + (size_t(cy) * wide + cx) * groups;
      double lo = -INFINITY, hi = -INFINITY;  // of the height so far
      for (size_t i = 0; i < all.size(); ++i) {
        const Span v = all[i].within(x, y, by);
        const auto keep = [&] { bits[i / 64] |= uint64_t(1) << (i % 64); };
        if (pieces[i].shape == Shape::Swell) {
          if (v.lo == 0 && v.hi == 0) continue;
          keep();
          lo += v.lo, hi += v.hi;
          continue;
        }
        const double some = 1e-4 * (std::fabs(v.lo) + std::fabs(v.hi) + melt) + 1e-9;  // what binary32 may differ by
        if (v.hi + melt + some < lo) continue;            // under all there is
        if (v.lo > hi + melt + some) {                    // over all there is
          std::fill(bits, bits + groups, 0);
          keep();
          lo = v.lo, hi = v.hi;
          continue;
        }
        keep();
        lo = std::max(lo, v.lo), hi = std::max(hi, v.hi) + .25 * melt;
      }
    }
  if (reach) {  // a stroke's middle may lie in a cell near by
    const auto spread = [&](size_t step, int count, size_t other, int others) {
      std::vector<uint64_t> from(size_t(count) * groups);
      for (int o = 0; o < others; ++o) {
        const auto at = [&](int k) { return in.data() + (o * other + k * step) * groups; };
        for (int k = 0; k < count; ++k) std::copy_n(at(k), groups, from.data() + size_t(k) * groups);
        for (int k = 0; k < count; ++k)
          for (int n = std::max(k - reach, 0); n <= std::min(k + reach, count - 1); ++n)
            for (size_t g = 0; g < groups; ++g) at(k)[g] |= from[size_t(n) * groups + g];
      }
    };
    spread(1, wide, size_t(wide), tall);
    spread(size_t(wide), tall, 1, wide);
  }
  w[FORM_CORNER] = uint32_t(x0 * cell), w[FORM_CORNER + 1] = uint32_t(y0 * cell), w[FORM_COLUMNS] = uint32_t(columns), w[FORM_ROWS] = uint32_t(rows), w[FORM_SHIFT] = uint32_t(shift);
  w.resize(FORM_HEADER + 2 * size_t(columns) * rows);
  w[FORM_LIST] = uint32_t(w.size());
  std::vector<uint32_t> list;
  const uint64_t* before = nullptr;
  for (int cy = 0; cy < rows; ++cy)
    for (int cx = 0; cx < columns; ++cx) {
      const uint64_t* bits = in.data() + (size_t(cy + reach) * wide + cx + reach) * groups;
      uint32_t* c = w.data() + FORM_HEADER + 2 * (size_t(cy) * columns + cx);
      if (before && std::equal(bits, bits + groups, before)) c[0] = c[-2], c[1] = c[-1];  // often the same as the one before
      else {
        c[0] = uint32_t(list.size());
        for (uint32_t i = 0; i < pieces.size(); ++i)
          if (bits[i / 64] >> (i % 64) & 1) list.push_back(i);
        c[1] = uint32_t(list.size()) - c[0];
      }
      before = bits;
    }
  w.insert(w.end(), list.begin(), list.end());
  w.resize((w.size() + 3) / 4 * 4);

  w[FORM_PIECES] = uint32_t(w.size());
  for (const Bounds& b : all) {
    const scene::FormPiece& s = b.p;
    const size_t at = w.size();
    w.resize(at + PIECE_WORDS);
    w[at + PIECE_SHAPE] = uint32_t(s.shape);
    if (s.shape == Shape::Picture) {
      auto of = place_numbers(s.picture, s.channel, scene::FieldSet::kNone, s.width, s.height, after(net ? net->frame : placed, s.place), resources);
      if (!of) return fail();
      w[at + PIECE_FROM] = uint32_t(to.pictures.size() * (PICTURE_WORDS / 4));
      real(at + PIECE_FROM + 2, s.from[2] + s.low), real(at + PIECE_FROM + 3, (s.high - s.low) * kWholeCell);
      to.pictures.push_back(std::move(*of));
      continue;
    }
    for (size_t k = 0; k < 4; ++k) real(at + PIECE_FROM + k, b.from[k]);
    real(at + PIECE_FLAT, s.flat);
    if (s.shape == Shape::Swell) {
      const double per = 1 / (s.from[3] * s.from[3]);
      if (per < 0x1p30) real(at + PIECE_SWELL_PER, per);
      else real(at + PIECE_FROM + 2, 0);  // too small to see
      continue;
    }
    real(at + PIECE_BY, b.ex), real(at + PIECE_BY + 1, b.ey);
    if (b.l > 0) real(at + PIECE_BY + 2, b.to[2] - b.from[2]), real(at + PIECE_BY + 3, b.to[3] - b.from[3]);
    real(at + PIECE_ALONG, b.ex * b.l), real(at + PIECE_ALONG + 1, b.ey * b.l);
    real(at + PIECE_ROUND, b.round), real(at + PIECE_ROUND_PER, .5 / b.round);
  }

  w[FORM_LIGHTS] = uint32_t(w.size()), w[FORM_COUNT] = uint32_t(f.lights.size());
  for (const scene::FormLight& l : f.lights) {
    if (!l.stops || !(l.from < l.to)) throw std::invalid_argument("coverage2d: a light without stops, or with ends out of order");
    const size_t at = w.size();
    w.resize(at + LIGHT_WORDS);
    const auto stops = colour_list(*l.stops, schema::Spread::Pad);
    for (size_t k = 0; k < 3; ++k) real(at + LIGHT_LAMP + k, l.lamp[k]);
    real(at + LIGHT_AT, l.at), real(at + LIGHT_SOFTNESS, l.softness), real(at + LIGHT_GRAIN, w[FORM_STROKES] ? l.grain : 0);
    real(at + LIGHT_GAIN, l.gain), real(at + LIGHT_CUT, l.cut);
    if (l.reach > 0 && !l.far) {
      if (const double per = 1 / (l.reach * l.reach); per < 0x1p30) real(at + LIGHT_REACH_PER, per);
      else real(at + LIGHT_GAIN, 0);  // it reaches nowhere
    }
    if (l.rim_from < l.rim_to) real(at + LIGHT_RIM, l.rim_from), real(at + LIGHT_RIM_PER, 1 / (l.rim_to - l.rim_from));
    const double per = 1 / (l.to - l.from);
    real(at + LIGHT_PER, per), real(at + LIGHT_START, -l.from * per);
    real(at + LIGHT_PLAIN, std::min(2. * double(stops->fine), std::ldexp(1, -int(stops->bits))));
    w[at + LIGHT_WHAT] = (l.far ? LIGHT_FAR : 0) | (l.add ? LIGHT_ADD : 0) | (l.on_base ? LIGHT_ON_BASE : 0) | stops->bits << 8;
    if (l.on_base) {
      if (!f.surface) throw std::invalid_argument("coverage2d: a light on a surface that a form hasn't");
      for (size_t k = 0; k < 3; ++k) real(at + LIGHT_FACTOR + k, l.factor[k]);
      real(at + LIGHT_FACTOR + 3, l.sheen);
    }
    out.lists.push_back(stops);
  }
  if (!fine) return fail();
  p.gradient = uint32_t(to.forms.size());
  p.what |= PAINT_FORM | PAINT_RARE | ((out.under ? out.under->opaque() : f.base[3] == 1) && a == 1 && p.blend() == BLEND_NORMAL ? PAINT_OPAQUE : 0);
  to.forms.push_back(std::move(out));
  return p;
}

}  // namespace palladion::render::coverage2d
