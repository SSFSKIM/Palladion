// The paint that a form gives under its lights, at a pixel: the same bits as coverage2d_form.slang, in its order.
#include <algorithm>
#include <bit>
#include <cmath>

#include "form.h"
#include "palladion/render/coverage2d/image.h"
#include "reads.h"

namespace palladion::render::coverage2d {
namespace {
using namespace reads;

struct Bump {  // a height, its slope and what that gains along x and y
  float h, x, y, xx, xy, yy;
};

struct Reader {
  const PlacedForm& form;
  std::span<const PlacedPicture> pictures;
  const uint32_t* w;
  std::array<float, 4> frame;  // what a place in the pictures' frame gains along the form's x, then y

  float real(size_t at) const { return std::bit_cast<float>(w[at]); }

  Bump capsule(const uint32_t* q, float px, float py) const {
    const auto v = [&](size_t at) { return std::bit_cast<float>(q[at]); };
    const float ex = v(PIECE_BY), ey = v(PIECE_BY + 1), tx = v(PIECE_ALONG), ty = v(PIECE_ALONG + 1), dz = v(PIECE_BY + 2), dr = v(PIECE_BY + 3), f = v(PIECE_FLAT);
    const float ax = px - v(PIECE_FROM), ay = py - v(PIECE_FROM + 1), raw = ax * tx + ay * ty, t = std::clamp(raw, 0.f, 1.f);
    const float dx = ax - t * ex, dy = ay - t * ey, dd = dx * dx + dy * dy;
    const bool inside = raw > 0.f && raw < 1.f;
    const float kxx = inside ? 1.f - ex * tx : 1.f, kxy = inside ? -(ex * ty) : 0.f, kyy = inside ? 1.f - ey * ty : 1.f;
    // The share of the way along which z and r go, and its two derivatives.
    const float round = v(PIECE_ROUND), per = v(PIECE_ROUND_PER), past = raw - 1.f;
    const float a = std::clamp((raw + round) * per, 0.f, 1.f), b = std::clamp((past + round) * per, 0.f, 1.f);
    const float s = (round * (a * a) + std::max(raw - round, 0.f)) - (round * (b * b) + std::max(past - round, 0.f)), s1 = a - b;
    const float s2 = (a > 0.f && a < 1.f ? per : 0.f) - (b > 0.f && b < 1.f ? per : 0.f);
    const float z = v(PIECE_FROM + 2) + s * dz, r = v(PIECE_FROM + 3) + s * dr, r1 = dr * s1, z1 = dz * s1;
    float h, along, away, bend, ux, uy;
    if (FORM_STEEP_OUT * dd <= FORM_STEEP_IN * (r * r)) {
      const float q2 = r * r - dd, per_root = inverse_root(q2 + 0x1p-60f);
      h = z + f * (q2 * per_root), along = r * per_root, away = f * per_root, bend = -(away * (per_root * per_root));
      ux = (r * r1) * tx - dx, uy = (r * r1) * ty - dy;
    } else {
      const float per_d = inverse_root(dd + 0x1p-60f);
      h = z + f * (FORM_STEEP_AT * r - FORM_STEEP * (dd * per_d)), along = FORM_STEEP_AT, away = (FORM_STEEP * f) * per_d, bend = away * (per_d * per_d);
      ux = dx, uy = dy;
    }
    const float g = z1 + (f * along) * r1;
    // Along the way: what the rounding bends, and inside the dome the radius's own.
    const float on = s2 * (dz + (f * along) * dr) + (bend < 0.f ? away * (r1 * r1) : 0.f);
    return {h, g * tx - away * dx, g * ty - away * dy, ((on * tx) * tx - away * kxx) + (bend * ux) * ux,
            ((on * tx) * ty - away * kxy) + (bend * ux) * uy, ((on * ty) * ty - away * kyy) + (bend * uy) * uy};
  }

  Bump picture(const uint32_t* q, float fx, float fy) const {
    const PlacedPicture& at = pictures[q[PIECE_FROM] / (PICTURE_WORDS / 4)];
    const FieldCells& cells = **at.cells;
    const auto turn = [&](size_t k) { return std::bit_cast<float>(at.place[PICTURE_TURN + k]); };
    const std::array<uint32_t, 2> size{cells.width, cells.height};
    std::array<uint32_t, 2> first;
    std::array<float, 2> part, held;
    for (size_t i = 0; i < 2; ++i) {
      const float to = (turn(i) * fx + turn(2 + i) * fy) + std::bit_cast<float>(at.place[PICTURE_FROM + i]);
      const float in = std::clamp(to, 0.f, float(size[i] - 2)), whole = std::min(std::floor(in), float(size[i] - 3));
      first[i] = uint32_t(whole), part[i] = in - whole, held[i] = in == to ? 1.f : 0.f;  // level outside of it
    }
    const float a = part[0], b = part[1], e = 1.f - a, f = 1.f - b;
    const float p0 = .5f * (e * e), p2 = .5f * (a * a), p1 = (1.f - p0) - p2, q0 = .5f * (f * f), q2 = .5f * (b * b);
    const std::array m0{q0, (1.f - q0) - q2, q2}, m1{-f, f - b, b}, m2{1.f, -2.f, 1.f};
    float h = 0, u = 0, v = 0, uu = 0, uv = 0, vv = 0;
    for (uint32_t m = 0; m < 3; ++m) {
      const uint32_t* c = cells.words.data() + size_t(first[1] + m) * size[0] + first[0];
      const float c0 = cell(c[0] & 0xffffu), c1 = cell(c[1] & 0xffffu), c2 = cell(c[2] & 0xffffu);
      const float along = (p0 * c0 + p1 * c1) + p2 * c2, by = (a * c2 - e * c0) + (e - a) * c1, bend = (c0 - 2.f * c1) + c2;
      h = h + m0[m] * along, u = u + m0[m] * by, v = v + m1[m] * along;
      uu = uu + m0[m] * bend, uv = uv + m1[m] * by, vv = vv + m2[m] * along;
    }
    const float base = std::bit_cast<float>(q[PIECE_FROM + 2]), by = std::bit_cast<float>(q[PIECE_FROM + 3]);
    // What a cell's place gains along the form's axes.
    const float ux = (turn(0) * frame[0] + turn(2) * frame[1]) * held[0], vx = (turn(1) * frame[0] + turn(3) * frame[1]) * held[1];
    const float uy = (turn(0) * frame[2] + turn(2) * frame[3]) * held[0], vy = (turn(1) * frame[2] + turn(3) * frame[3]) * held[1];
    const float ax = uu * ux + uv * vx, bx = uv * ux + vv * vx, ay = uu * uy + uv * vy, by_ = uv * uy + vv * vy;
    return {base + by * h, by * (u * ux + v * vx), by * (u * uy + v * vy), by * (ax * ux + bx * vx), by * (ay * ux + by_ * vx), by * (ay * uy + by_ * vy)};
  }

  Bump at(uint32_t begin, uint32_t count, float x, float y, float fx, float fy) const {
    const float melt = real(FORM_MELT), per = real(FORM_MELT_PER);
    Bump g{-1.0e30f, 0, 0, 0, 0, 0};
    for (uint32_t k = 0; k < count; ++k) {
      const uint32_t* q = w + w[FORM_PIECES] + size_t(PIECE_WORDS) * w[w[FORM_LIST] + begin + k];
      const uint32_t shape = q[PIECE_SHAPE];
      if (shape == PIECE_IS_SWELL) {
        const float dx = x - std::bit_cast<float>(q[PIECE_FROM]), dy = y - std::bit_cast<float>(q[PIECE_FROM + 1]), r = std::bit_cast<float>(q[PIECE_SWELL_PER]);
        const float left = 1.f - (dx * dx + dy * dy) * r, high = std::bit_cast<float>(q[PIECE_FROM + 2]);
        if (left <= 0.f) continue;
        const float one = ((6.f * high) * r) * (left * left), two = ((24.f * high) * (r * r)) * left;
        g.h = g.h + high * ((left * left) * left);
        g.x = g.x - one * dx, g.y = g.y - one * dy;
        g.xx = g.xx + ((two * dx) * dx - one), g.xy = g.xy + (two * dx) * dy, g.yy = g.yy + ((two * dy) * dy - one);
        continue;
      }
      const Bump v = shape == PIECE_IS_CAPSULE ? capsule(q, x, y) : picture(q, fx, fy);
      const float over = v.h - g.h;
      if (over <= -melt) continue;
      if (over >= melt) {
        g = v;
        continue;
      }
      const float share = .5f + over * per, less = melt - std::fabs(over), sx = v.x - g.x, sy = v.y - g.y;
      const auto mix = [&](float a, float b) { return b + share * (a - b); };
      g.h = std::max(g.h, v.h) + (.5f * per) * (less * less);
      g.xx = mix(v.xx, g.xx) + (per * sx) * sx, g.xy = mix(v.xy, g.xy) + (per * sx) * sy, g.yy = mix(v.yy, g.yy) + (per * sy) * sy;
      g.x = mix(v.x, g.x), g.y = mix(v.y, g.y);
    }
    if (g.h < -1.0e29f) g = {};
    return g;
  }
};
}  // namespace

C4 form_at(const PlacedForm& form, std::span<const PlacedPicture> pictures, uint32_t what, const std::array<float, 4>& times, const PixelPlace& place,
           const C4* under) {
  const RestPlace& at_rest = place.at;
  const uint32_t* w = form.words.data();
  const auto real = [&](size_t at) { return std::bit_cast<float>(w[at]); };
  const float px = place.on.x, py = place.on.y;
  const int pixel_x = int(std::floor(px)), pixel_y = int(std::floor(py));
  const float x = (real(FORM_TURN) * px + real(FORM_TURN + 2) * py) + real(FORM_FROM), y = (real(FORM_TURN + 1) * px + real(FORM_TURN + 3) * py) + real(FORM_FROM + 1);
  const auto& turn = place.bent;
  const auto across = [&](size_t k) {
    return std::array{turn[0] * real(FORM_BACK + k) + turn[2] * real(FORM_BACK + k + 1), turn[1] * real(FORM_BACK + k) + turn[3] * real(FORM_BACK + k + 1)};
  };
  const auto fx = across(0), fy = across(2);
  const Reader reader{form, pictures, w, {fx[0], fx[1], fy[0], fy[1]}};
  const auto cell = [&](int at, uint32_t corner, uint32_t count) { return uint32_t(std::clamp((at - int32_t(corner)) >> w[FORM_SHIFT], 0, int32_t(count) - 1)); };
  const uint32_t* c = w + FORM_HEADER + 2 * (cell(pixel_y, w[FORM_CORNER + 1], w[FORM_ROWS]) * w[FORM_COLUMNS] + cell(pixel_x, w[FORM_CORNER], w[FORM_COLUMNS]));
  const Bump own = reader.at(c[0], c[1], x, y, at_rest.x, at_rest.y);
  const float per = inverse_root((own.x * own.x + own.y * own.y) + 1.f);
  float nx = -(own.x * per), ny = -(own.y * per), nz = per, grain = 0, kept = 1;
  if (w[FORM_STROKES]) {
    const C4 s = image_at(pictures[(w[FORM_STROKES] - 1) / (PICTURE_WORDS / 4)], {1, 1, 1, 1}, place);
    const auto part = [&](size_t k) { return float(s[k] >> 4) * 0x1p-20f; };
    const float red = part(0) - 128.f / 255, green = part(1) - 128.f / 255;
    grain = part(2) - .5f;
    const float gx = real(FORM_WAY) * red + real(FORM_WAY + 2) * green, gy = real(FORM_WAY + 1) * red + real(FORM_WAY + 3) * green;
    // Back through the net to the output's pixels.
    const float det = turn[0] * turn[3] - turn[1] * turn[2], size = std::fabs(det);
    if (size > 0x1p-20f) {
      const float by = det < 0.f ? -inverse(size) : inverse(size), far = real(FORM_FAR);
      const float sx = std::clamp((gx * turn[3] - gy * turn[2]) * by, -far, far), sy = std::clamp((gy * turn[0] - gx * turn[1]) * by, -far, far);
      const Bump other = reader.at(c[0], c[1], x + (real(FORM_TURN) * sx + real(FORM_TURN + 2) * sy), y + (real(FORM_TURN + 1) * sx + real(FORM_TURN + 3) * sy), at_rest.x + gx, at_rest.y + gy);
      const float share = real(FORM_SHARE), one = inverse_root((other.x * other.x + other.y * other.y) + 1.f) * share;
      kept = 1.f - share;
      nx = kept * nx - other.x * one, ny = kept * ny - other.y * one, nz = kept * nz + one;
    }
  }
  // What the own normal gains along the form's axes, less its part along itself.
  const float bx = ((own.x * own.xx + own.y * own.xy) * per) * per, by = ((own.x * own.xy + own.y * own.yy) * per) * per;
  F4 sum{real(FORM_BASE), real(FORM_BASE + 1), real(FORM_BASE + 2), real(FORM_BASE + 3)};
  const Surface own_colour(under ? *under : C4{});
  if (w[FORM_UNDER]) {
    sum[3] = own_colour.alpha;
    for (size_t i = 0; i < 3; ++i) sum[i] = own_colour.times(real(FORM_SHADE + i), real(FORM_SHADE + 3), i) * own_colour.alpha;
  }
  for (uint32_t k = 0; k < w[FORM_COUNT]; ++k) {
    const uint32_t* l = w + w[FORM_LIGHTS] + size_t(LIGHT_WORDS) * k;
    const auto v = [&](size_t at) { return std::bit_cast<float>(l[at]); };
    float lx = v(LIGHT_LAMP), ly = v(LIGHT_LAMP + 1), lz = v(LIGHT_LAMP + 2), fall = 1, near = 0;
    if (!(l[LIGHT_WHAT] & LIGHT_FAR)) {
      lx = lx - x, ly = ly - y, lz = lz - own.h;
      const float square = ((lx * lx + ly * ly) + lz * lz) + 0x1p-60f;
      near = inverse_root(square);
      lx = lx * near, ly = ly * near, lz = lz * near;
      fall = inverse(1.f + square * v(LIGHT_REACH_PER));
    }
    float share = std::clamp(v(LIGHT_GAIN) * fall - v(LIGHT_CUT), 0.f, 1.f);
    if (v(LIGHT_RIM_PER) != 0.f) share = share * std::clamp(((1.f - nz) - v(LIGHT_RIM)) * v(LIGHT_RIM_PER), 0.f, 1.f);
    if (!(share > 0.f)) continue;
    const float q = (nx * lx + ny * ly) + nz * lz, q0 = (-(own.x * per) * lx + -(own.y * per) * ly) + per * lz;
    const float gx = q * (near * (lx + own.x * lz)) - kept * (per * (own.xx * lx + own.xy * ly) + bx * q0);
    const float gy = q * (near * (ly + own.y * lz)) - kept * (per * (own.xy * lx + own.yy * ly) + by * q0);
    const float sx = real(FORM_TURN) * gx + real(FORM_TURN + 1) * gy, sy = real(FORM_TURN + 2) * gx + real(FORM_TURN + 3) * gy;
    const auto& on = place.on.turn;
    const float slope = place.leans ? length(on[0] * sx + on[1] * sy, on[2] * sx + on[3] * sy) : length(sx, sy);
    const float edge = inverse(std::max(std::max(v(LIGHT_SOFTNESS), 0.f), std::max(slope * 0x1p-10f, 0x1p-20f)));
    const ColourList& colours = *form.lists[k];
    const List list{colours.words.data(), colours.entries(), l[LIGHT_WHAT] >> 8};
    F4 one = edge_colour(list, {v(LIGHT_PER), v(LIGHT_START), v(LIGHT_PLAIN)}, std::clamp((v(LIGHT_AT) - q) * edge, -0x1p20f, 0x1p20f), slope * edge, v(LIGHT_GRAIN) * grain);
    if (l[LIGHT_WHAT] & LIGHT_ON_BASE)  // as far as what it lies on covers, whose alpha stays
      for (size_t i = 0; i < 3; ++i) one[i] = own_colour.times(v(LIGHT_FACTOR + i), v(LIGHT_FACTOR + 3), i) * (one[3] * sum[3]);
    const float much = share * kWhole, less = l[LIGHT_WHAT] & LIGHT_ADD ? 1.f : 1.f - much * one[3];
    for (size_t i = 0; i < 3; ++i) sum[i] = much * one[i] + less * sum[i];
    if (!(l[LIGHT_WHAT] & (LIGHT_ADD | LIGHT_ON_BASE))) sum[3] = much * one[3] + less * sum[3];
  }
  const float alpha = what & PAINT_OPAQUE ? 1.f : std::clamp(sum[3], 0.f, 1.f);
  C4 out;
  for (size_t k = 0; k < 3; ++k) out[k] = fixed(std::clamp(sum[k], 0.f, alpha) * times[k]);
  out[3] = fixed(alpha * times[3]);
  return out;
}

}  // namespace palladion::render::coverage2d
