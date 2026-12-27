// How much of a pixel lies inside a soft edge (paint_layout.h EDGE_*): the same bits as coverage2d_soft_edge.slang.
//
// The softness is the kernel (1 - r^2)^2 on a disc of the radius R, R being half of the softness at the pixel. What of it
// lies inside the outline is the winding less a term for each piece in the disc: the piece's line, h away, is seen from the
// pixel under an angle, and past it lies the share (1 - q)^3 of what the kernel has there, q = (h^2 + v^2) / R^2 for a place
// v along the line. So with p = 1 / R^2
//   term = 1 / 2 pi  integral (1 - q)^3 h / (h^2 + v^2) dv = 1 / 2 pi (angle + h p integral -3 + 3 q - q^2 dv).
#include <algorithm>
#include <bit>

#include "palladion/render/coverage2d/image.h"
#include "palladion/render/coverage2d/paint.h"
#include "reads.h"

namespace palladion::render::coverage2d {
namespace {
using namespace reads;

// The angle of (x, y), y >= 0, over 2 pi.
float turn_of(float x, float y) {
  const float ax = std::fabs(x), most = std::max(ax, y), a = std::min(ax, y) * inverse(most + 0x1p-60f), s = a * a;
  float r = .159151319f + s * (-.0529386049f + s * (.0308031618f + s * (-.0185304953f + s * (.00837978952f + s * -.00186543346f))));
  r = r * a;
  if (y > ax) r = .25f - r;
  return x < 0.f ? .5f - r : r;
}

// The share of a straight edge at the depth x from -1, all inside, to 1, and the depth of a share.
float share_at(float x) {
  const float q = x * x;
  return .5f - .5f * (x * (1.f + (1.f - q) * (1.0369949f + q * (-.6574193f + q * (.09123444f + q * .02826383f)))));
}
float depth_of(float share) {
  const float part = std::min(share, 1.f - share);
  if (!(part > 0.f)) return share > .5f ? -1.f : 1.f;
  const float root = (2.f * part) * inverse_root(2.f * part), z = root * inverse_root(root);
  const float x = (1.f - z) * (1.f + z * (.60061914f + z * (-.88853264f + z * (3.0883722f + z * (-3.9341006f + z * 2.106125f)))));
  return share > .5f ? -x : x;
}
}  // namespace

namespace {
struct Cell {
  int x, y;
  const uint32_t* list;
  uint32_t count;
  int turns;
};
// That of the pixel of the number (px, py).
Cell cell_of(const uint32_t* w, int px, int py) {
  const int cx = std::clamp((px - int(w[EDGE_CORNER])) >> w[EDGE_SHIFT], 0, int(w[EDGE_COLUMNS]) - 1);
  const int cy = std::clamp((py - int(w[EDGE_CORNER + 1])) >> w[EDGE_SHIFT], 0, int(w[EDGE_ROWS]) - 1);
  const uint32_t* c = w + EDGE_HEADER + 2 * (size_t(cy) * w[EDGE_COLUMNS] + size_t(cx));
  return {cx, cy, w + w[EDGE_LIST] + c[0], c[1] >> 8, int(c[1] & 255u) - 128};
}
// The share of the outline that a kernel of the radius `half` about (x, y) has.
float inside(const uint32_t* w, const Cell& c, float x, float y, float half) {
  int turns = c.turns;
  const float per = inverse(half), p = per * per, square = half * half;
  // The winding here is the cell's middle's, changed by each piece between the two.
  const float mx = float(int(w[EDGE_CORNER]) + (((2 * c.x + 1) << w[EDGE_SHIFT]) >> 1)) + EDGE_MIDDLE_X, my = float(int(w[EDGE_CORNER + 1]) + (((2 * c.y + 1) << w[EDGE_SHIFT]) >> 1)) + EDGE_MIDDLE_Y;
  const float ox = mx - x, oy = my - y;
  float terms = 0;
  for (uint32_t i = 0; i < c.count; ++i) {
    const uint32_t* s = w + w[EDGE_PIECES] + size_t(4) * c.list[i];
    const float ax = std::bit_cast<float>(s[0]), ay = std::bit_cast<float>(s[1]), bx = std::bit_cast<float>(s[2]), by = std::bit_cast<float>(s[3]);
    const float ex = bx - ax, ey = by - ay, vx = ax - x, vy = ay - y;
    const float side = ey * vx - ex * vy;  // over 0 left of it
    const bool left = side > 0.f;
    if ((ox * vy - oy * vx > 0.f) != (ox * (by - y) - oy * (bx - x) > 0.f) && left != (ex * (my - ay) - ey * (mx - ax) > 0.f)) turns += left ? 1 : -1;
    const float length2 = ex * ex + ey * ey, one = inverse_root(length2), ux = ex * one, uy = ey * one;
    const float h = std::fabs(side) * one, rest = square - h * h;
    if (!(rest > 0.f)) continue;
    const float wide = rest * inverse_root(rest), from = vx * ux + vy * uy;
    const float v0 = std::clamp(from, -wide, wide), v1 = std::clamp(from + length2 * one, -wide, wide);
    if (!(v1 > v0)) continue;
    const float q = (h * h) * p, k0 = -3.f + q * (3.f - q), k1 = (3.f - 2.f * q) * .333333343f;
    const float s0 = (v0 * v0) * p, s1 = (v1 * v1) * p;
    const float g0 = v0 * (k0 + s0 * (k1 - .2f * s0)), g1 = v1 * (k0 + s1 * (k1 - .2f * s1));
    const float term = turn_of(h * h + v0 * v1, h * (v1 - v0)) + ((h * p) * (g1 - g0)) * 0x1.45f306p-3f;
    terms = left ? terms + term : terms - term;
  }
  float share = std::fabs(float(turns) - terms);
  if (w[EDGE_FLAGS] & EDGE_EVEN_ODD) {
    share = share - 2.f * std::floor(.5f * share);
    share = share > 1.f ? 2.f - share : share;
  }
  return std::clamp(share, 0.f, 1.f);
}
}  // namespace

C4 edge_at(const PlacedEdge& edge, std::span<const PlacedPicture> pictures, float fine, const PixelPlace& place) {
  const uint32_t* w = edge.words.data();
  const auto real = [&](size_t at) { return std::bit_cast<float>(w[at]); };
  const float x = place.on.x + EDGE_AT_X, y = place.on.y + EDGE_AT_Y;
  const Cell c = cell_of(w, int(std::floor(place.on.x)), int(std::floor(place.on.y)));

  float half = real(EDGE_HALF);
  if (w[EDGE_COUNT] && (c.count || place.leans)) {
    float sum = 0, all = 0;
    for (uint32_t i = 0; i < w[EDGE_COUNT]; ++i) {
      const uint32_t* p = w + w[EDGE_PLACES] + size_t(EDGE_PLACE_WORDS) * i;
      const float dx = x - std::bit_cast<float>(p[0]), dy = y - std::bit_cast<float>(p[1]);
      const float k = inverse((dx * dx + dy * dy) + 0x1p-20f);
      sum = sum + k * std::bit_cast<float>(p[2]), all = all + k;
    }
    half = sum * inverse(all);
  }
  const bool stops = w[EDGE_FLAGS] & EDGE_STOPS;
  float hard = EDGE_LEAST, least = 1, along = 1, share = 0;  // `least`: the pixel's shorter side
  Ellipse e{};
  float reads = 1;
  if (place.leans) {
    // As soft as the pixel's shorter side, and read along the longer.
    e = ellipse_of(place.on.turn);
    least = std::clamp(e.least, 1.f, fine), hard = EDGE_LEAST * least;
  }
  half = std::max(half, hard);
  const float per = inverse(half);
  if (place.leans) {
    reads = std::clamp((e.most * .666666687f) * per, 1.f, EDGE_ALONG);
    if (!stops) reads = std::ceil(reads);
    along = e.most * inverse(reads);
  }
  float own = .5f * per, offset = 0, over = 1;  // the depths that a pixel sees which is as wide as it is high
  if (place.leans) own = own * least;
  float stretch = own;
  if (place.leans) stretch = .5f * per * std::max(along, least);
  if (w[EDGE_GRAIN]) {
    const auto [light, left] = grain_at(pictures[(w[EDGE_GRAIN] - 1) / (PICTURE_WORDS / 4)], place);
    // The more grain, the harder the edge that it moves about. An edge that is hard already has none.
    const float much = (real(EDGE_STRENGTH) * left) * (1.f - hard * per);
    over = inverse(std::max(1.f - much, stretch)), offset = much * (light - .5f);
    own = own * over, stretch = stretch * over;
  }
  const auto depth = [&](float part) {
    const float t = .5f * depth_of(part);
    return t > -.5f && t < .5f ? std::clamp((t + offset) * over, -.5f, .5f) : t;
  };
  const auto colour = [&](float t) {
    if (!(t < .5f)) return F4{};  // past the edge's end, whatever its last colour is
    const List colours{edge.list->words.data(), edge.list->entries(), w[EDGE_BITS]};
    // Past the softness a depth no longer says how far the rim lies: there a long pixel sees no more of it than a flat one.
    const float span = std::max(own, std::min(stretch, 4.f - 8.f * std::fabs(t)));
    F4 of = edge_colour(colours, {real(EDGE_PER), real(EDGE_START), real(EDGE_PLAIN)}, t, span, 0);
    of[3] = std::clamp(of[3] * kWhole, 0.f, 1.f);
    for (size_t k = 0; k < 3; ++k) of[k] = std::clamp(of[k] * kWhole, 0.f, of[3]);
    return of;
  };
  F4 sum{};
  if (!place.leans) share = inside(w, c, x, y, half);
  else {
    for (uint32_t k = 0; float(k) < reads; ++k) {
      // The last read grows from nothing, so that the others keep their places as it begins.
      const float weight = std::min(1.f, reads - float(k));
      const float to = (float(k) - .5f * (reads - weight)) * along, u = place.on.x + to * e.x, v = place.on.y + to * e.y;
      const float cu = std::floor(u) - float(int(w[EDGE_CORNER])), cv = std::floor(v) - float(int(w[EDGE_CORNER + 1]));
      if (!(cu >= 0.f && cv >= 0.f && cu < float(w[EDGE_COLUMNS] << w[EDGE_SHIFT]) && cv < float(w[EDGE_ROWS] << w[EDGE_SHIFT]))) continue;
      const float part = inside(w, cell_of(w, int(std::floor(u)), int(std::floor(v))), u + EDGE_AT_X, v + EDGE_AT_Y, half);
      if (!stops || reads == 1) share = share + part;
      else {
        const F4 of = colour(depth(part));
        if (!(of[3] > 0)) continue;
        const float by = weight * of[3], unit = inverse(of[3]);
        for (size_t j = 0; j < 3; ++j) sum[j] = sum[j] + by * light_of(std::min(1.f, of[j] * unit));
        sum[3] = sum[3] + by;
      }
    }
    if (stops && reads > 1) {
      if (!(sum[3] > 0)) return kClear;
      const float unit = inverse(sum[3]), alpha = std::min(1.f, sum[3] * inverse(reads));
      for (size_t j = 0; j < 3; ++j) sum[j] = code_of(std::clamp(sum[j] * unit, 0.f, 1.f)) * alpha;
      sum[3] = alpha;
    } else if (!stops) share = std::clamp(share * inverse(reads), 0.f, 1.f);
  }
  if (!stops) {
    const uint32_t v = fixed(w[EDGE_GRAIN] ? std::clamp(share_at(2.f * depth(share)), 0.f, 1.f) : share);
    return {v, v, v, v};
  }
  if (reads == 1) sum = colour(depth(share));
  return {fixed(sum[0]), fixed(sum[1]), fixed(sum[2]), fixed(sum[3])};
}

}  // namespace palladion::render::coverage2d
