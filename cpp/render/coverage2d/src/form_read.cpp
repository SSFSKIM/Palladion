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
#include "ground.h"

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

<<<<<<< HEAD
  // How much of a light from (lx, ly, lz), or along that where it is `far`, what stands before the place takes (package.fbs
  // FormPaint). `there`: how much of that is there. `hard`: form_at's.
  float shadow(const uint32_t* cell, float x, float y, float z, float lx, float ly, float lz, bool far, float hard, float& there) const {
    const float per = real(FORM_CAST) * hard, left = real(FORM_CAST + 1), less = real(FORM_CAST + 2), end = far ? 1.0e30f : 1.f;
||||||| merged common ancestors
  // How much of a light from (lx, ly, lz), or along that where it is `far`, what stands before the place takes (package.fbs
  // FormPaint). `there`: how much of that is there.
  float shadow(const uint32_t* cell, float x, float y, float z, float lx, float ly, float lz, bool far, float& there) const {
    const float per = real(FORM_CAST), left = real(FORM_CAST + 1), less = real(FORM_CAST + 2), end = far ? 1.0e30f : 1.f;
=======
  // How much of a light what stands before a place takes, and how much of that is there.
  struct Shade {
    float taken = 0, there = 1;
  };
  struct Behind {  // one thing after another
    float left = 1, all = 0, whole = 0;
    std::array<float, 3> through{1, 1, 1};  // what the colours of glass leave of it, encoded
    void take(float takes, float alpha) { left = left * (1.f - takes), all = all + takes, whole = whole + takes * alpha; }
    Shade shade() const {
      const float taken = 1.f - left;
      return {taken, std::max(all > 0.f ? whole * inverse(all) : 1.f, taken)};
    }
  };
  float4 four(size_t at) const { return {real(at), real(at + 1), real(at + 2), real(at + 3)}; }

  F4 sheet_colour(const SheetRead& at, size_t level, bool colour) const {
    const PlacedPicture& p = pictures[w[level + LEVEL_PICTURE] / (PICTURE_WORDS / 4)];
    const float4 m = four(level);
    const float u = (m.x * at.x + m.z * at.y) + real(level + 4), v = (m.y * at.x + m.w * at.y) + real(level + 5);
    const auto sample = [&](float x, float y) { return colour ? colours_at(p, x, y) : F4{0, 0, 0, coverage_at(p, x, y)}; };
    if (at.taps == 1) return sample(u, v);
    const float du = m.x * at.dx + m.z * at.dy, dv = m.y * at.dx + m.w * at.dy;
    F4 sum{};
    for (int k = 0; k < at.taps; ++k) {
      const float by = float(k) - .5f * float(at.taps - 1);
      const auto s = sample(u + by * du, v + by * dv);
      for (size_t i = 0; i < 4; ++i) sum[i] += s[i];
    }
    for (float& v : sum) v *= inverse(float(at.taps));
    return sum;
  }

  void sheet(const uint32_t* c, GroundPoint p, float3 v, bool far, Behind& to) const {
    const uint32_t which = c[FLAT_PICTURE];
    const bool colour = which & FLAT_COLOUR;
    const size_t s = c[0];
    const float4 edge = four(s + 16);
    const SheetRead at = onSheet(p, v, far, which & FLAT_OVER_ALL, four(s), four(s + 4), four(s + 8), four(s + 12), edge, four(FORM_TURN));
    const float a = std::bit_cast<float>(c[FLAT_ALPHA]) * edge.x;
    const bool back = c[FLAT_INVERSE] != 0;
    if (at.taps <= 0) {
      if (at.taps < 0 && back) to.take(a, a);
      return;
    }
    size_t level = s + FORM_SHEET_WORDS, end = level + (c[1] - 1) * LEVEL_WORDS;
    while (level < end && at.blur >= real(level + LEVEL_WORDS + LEVEL_WIDTH)) level += LEVEL_WORDS;
    F4 has = sheet_colour(at, level, colour);
    const float low = real(level + LEVEL_WIDTH);
    if (level < end && at.blur > low) {
      const float mix = std::min(1.f, (at.blur - low) * inverse(real(level + LEVEL_WORDS + LEVEL_WIDTH) - low));
      const F4 next = sheet_colour(at, level + LEVEL_WORDS, colour);
      for (size_t i = 0; i < 4; ++i) has[i] += mix * (next[i] - has[i]);
    }
    if (colour && !back) {
      for (size_t i = 0; i < 3; ++i) to.through[i] *= 1.f - a * (has[3] - edge.w * std::min(has[i], has[3]));
      return;
    }
    to.take(a * (back ? 1.f - has[3] : has[3]), a);
    if (colour && has[3] > 0.f) {
      const float with = a * has[3], share = with * inverse(((1.f - a) + with) + 0x1p-60f), per = inverse(has[3]);
      for (size_t i = 0; i < 3; ++i) to.through[i] *= 1.f - share * (1.f - std::min(has[i] * per, 1.f));
    }
  }

  // Of the one from (lx, ly, lz), or along that where it is `far`: by what takes every lamp, and by the `own_count` flat things from
  // `own` on that take this one alone (package.fbs FormPaint, FormCaster), and what colours these leave of it.
  struct Shades {
    Shade every, alone;
    std::array<float, 3> through{1, 1, 1};
  };
  Shades shadow(const uint32_t* cell, GroundPoint p, float lx, float ly, float lz, bool far, uint32_t own, uint32_t own_count) const {
    const auto [x, y, z] = p.p;
    const float per = real(FORM_CAST), left = real(FORM_CAST + 1), less = real(FORM_CAST + 2), end = far ? 1.0e30f : 1.f;
>>>>>>> d7780de4f5bce207f539a3547509991009eb2beb
    const float vx = far ? lx : lx - x, vy = far ? ly : ly - y, vz = far ? lz : lz - z, across = length(vx, vy);
    std::array<Behind, 2> behind;
    for (uint32_t k = 0; k < cell[1]; ++k) {
      const uint32_t* c = w + w[FORM_CASTERS] + size_t(CAST_WORDS) * w[w[FORM_CAST_LIST] + cell[0] + k];
      const auto v = [&](size_t at) { return std::bit_cast<float>(c[at]); };
      const float high = v(CAST_HIGH);
      const float ux = v(CAST_TURN) * vx + v(CAST_TURN + 2) * vy, uy = v(CAST_TURN + 1) * vx + v(CAST_TURN + 3) * vy, uz = vz * high;
      const float ox = v(CAST_FROM) - (v(CAST_TURN) * x + v(CAST_TURN + 2) * y), oy = v(CAST_FROM + 1) - (v(CAST_TURN + 1) * x + v(CAST_TURN + 3) * y), oz = v(CAST_FROM + 2) - z * high;
      const float bx = v(CAST_BY), by = v(CAST_BY + 1), bz = v(CAST_BY + 2);
      const float square = ((ux * ux + uy * uy) + uz * uz) + 0x1p-60f, root = inverse_root(square), one = root * root, long_ = square * root, flat = across * root;
      const float along = ((ox * ux + oy * uy) + oz * uz) * one, turn = (bx * ux + by * uy) + bz * uz;
      // The ball that is the share `s` of the axis on.
      const auto ball = [&](float s) {
        const float r = v(CAST_FROM + 3) + s * v(CAST_BY + 3), t = std::clamp(along + s * (turn * one), 0.f, end);
        const float dx = t * ux - (ox + s * bx), dy = t * uy - (oy + s * by), dz = t * uz - (oz + s * bz), dd = (dx * dx + dy * dy) + dz * dz;
        const float lx = ux - (ox + s * bx), ly = uy - (oy + s * by), lz = uz - (oz + s * bz), rr = r * r;
        const float free = far ? 1.f : std::clamp((((lx * lx + ly * ly) + lz * lz) - rr) * inverse(8.f * rr + 0x1p-60f), 0.f, 1.f);
        const float in = rr - dd, back = in > 0.f ? in * inverse_root(in + 0x1p-60f) : 0.f, way = t * long_, wide = per * inverse(1.f + (way * flat) * (v(CAST_SPREAD) * hard));
        const float share = (std::clamp((r - dd * inverse_root(dd + 0x1p-60f)) * wide + .5f, 0.f, 1.f) * std::clamp((2.f * r) * wide, 0.f, 1.f)) * std::clamp(way * per, 0.f, 1.f);
        return (share * free) * std::clamp(left - ((way - back) * flat) * less, 0.f, 1.f);
      };
      float much = ball(0.f);
      if (const float per_axis = v(CAST_PER); per_axis != 0.f) {
        const float with = turn * per_axis, level = std::max(1.f - (with * with) * one, 0x1p-12f);  // its lean to the lamp's line, never quite along it
        const float s = std::clamp(((with * along - ((ox * bx + oy * by) + oz * bz) * per_axis) * per_axis) * inverse(level), 0.f, 1.f);
        much = std::max(std::max(much, ball(1.f)), ball(s));
      }
      behind[0].take(v(CAST_ALPHA) * much, v(CAST_ALPHA));
    }
    // `whole`: 1 where neither the reach nor how near it is makes it less.
    const auto flat = [&](uint32_t k, float whole, Behind& to) {
      const uint32_t* c = w + w[FORM_FLATS] + size_t(FLAT_WORDS) * k;
      const auto v = [&](size_t at) { return std::bit_cast<float>(c[at]); };
      const uint32_t which = c[FLAT_PICTURE];
      if (which & FLAT_SHEET) {
        sheet(c, p, {vx, vy, vz}, far, which & FLAT_SHADOW ? behind[0] : to);
        return;
      }
      const float over_it = v(FLAT_HIGH) - v(FLAT_STANDS) * z, high = which & FLAT_OVER_ALL ? std::max(over_it, 0x1p-20f) : over_it, back = v(FLAT_INVERSE);  // over the place
      const bool through = vz > high * 0x1p-12f || v(FLAT_FAR) > 0.f;  // else the way there never comes to it
      if (!(high > 0.f && (through || back > 0.f))) return;
      const float up = std::max(vz, 0.f) * inverse(high), side = across * v(FLAT_FAR);
      const float t = inverse_root((up * up + side * side) + 0x1p-60f), px = x + t * vx, py = y + t * vy;
      const float free = far ? 1.f : std::clamp(2.f - 2.f * t, 0.f, 1.f);  // less where the lamp comes down to it
      const PlacedPicture& picture = pictures[(which & FLAT_AT) / (PICTURE_WORDS / 4)];
      const float pu = (v(FLAT_TURN) * px + v(FLAT_TURN + 2) * py) + v(FLAT_FROM), pv = (v(FLAT_TURN + 1) * px + v(FLAT_TURN + 3) * py) + v(FLAT_FROM + 1);
      const std::array<float, 4> has = which & FLAT_COLOUR ? colours_at(picture, pu, pv) : std::array{0.f, 0.f, 0.f, coverage_at(picture, pu, pv)};
      const float shows = has[3];
      const float seen = back + (1.f - 2.f * back) * (through ? shows : 0.f);
      const float over = std::max(std::min(high * per, 1.f), whole);  // from nothing where it touches the place
      const float reaches = std::max(std::clamp(left - (t * across) * less, 0.f, 1.f), std::max(back, whole));
      to.take(v(FLAT_ALPHA) * (((seen * free) * over) * reaches), v(FLAT_ALPHA));
      if (which & FLAT_COLOUR && through && shows > 0.f) {  // of all that comes, the share that its colours are in
        const float there = v(FLAT_ALPHA) * free, with = there * shows, share = with * inverse(((1.f - there) + with) + 0x1p-60f), per_shows = inverse(shows);
        for (size_t i = 0; i < 3; ++i) to.through[i] = to.through[i] * (1.f - share * (1.f - std::min(has[i] * per_shows, 1.f)));
      }
    };
    for (uint32_t k = 0; k < w[FORM_FLAT_COUNT]; ++k) flat(k, 0, behind[0]);
    for (uint32_t k = own; k < own + own_count; ++k) flat(k, 1, behind[1]);
    return {behind[0].shade(), behind[1].shade(), behind[1].through};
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
  const uint32_t plane = w[FORM_PLANE];
  const Bump own = plane ? Bump{} : reader.at(c[0], c[1], x, y, at_rest.x, at_rest.y);
  const auto surface = [&](float a, float b) {
    return plane ? onGround(reader.four(plane), reader.four(plane + PIECE_BY), a, b)
                 : GroundPoint{{a, b, own.h}, {1, 0, own.x}, {0, 1, own.y}};
  };
  const GroundPoint here = surface(x, y);
  const float per = inverse_root((own.x * own.x + own.y * own.y) + 1.f);
  const float torn = real(FORM_TORN), torn_per = real(FORM_TORN_PER);
  // Back through the net to the output's pixels.
  const float det = turn[0] * turn[3] - turn[1] * turn[2], size = std::fabs(det);
  // On a plane a pixel of the output covers so much of the drawing's frame, and so much of that of the strokes' picture. A shadow's
  // edge, of which `edge_pixel` lies in the pixel, is no narrower than that: `hard` is its softness as form.cpp has it over that which it
  // needs there.
  float covers = 1, spans = size, hard = 1, edge_pixel = real(FORM_CAST_PIXEL);
  if (place.leans) {
    const auto &on = place.on.turn, &all = place.at.turn;
    covers = std::fabs(on[0] * on[3] - on[1] * on[2]), spans = std::max(std::fabs(all[0] * all[3] - all[1] * all[2]), 0x1p-20f);
    edge_pixel = edge_pixel * (covers * inverse_root(covers + 0x1p-60f));
    hard = inverse(std::max(edge_pixel, 1.f)), edge_pixel = edge_pixel * hard;
  }
  // The strokes in the pixel, as numbers of their picture, and for what is torn how far their hairs are apart, and their middles, in
  // pixels and one, where they are read as one. Two of them are told apart, for between their middles may lie another light than at
  // either: then `first` is how much of the pixel the first takes.
  struct Read {
    float red = 0, green = 0, blue = 0, mixed = 0, apart = 1;
  };
  std::array<Read, 2> read;
  uint32_t many = 1;
  float first = 1;
  if (w[FORM_STROKES]) {
    const PlacedPicture& strokes = pictures[(w[FORM_STROKES] - 1) / (PICTURE_WORDS / 4)];
    const auto s = image_spread(strokes, place);
    const float square = std::max(s[3] - s[2] * s[2], 0.f), spread = std::max(s[4] - (s[0] * s[0] + s[1] * s[1]), 0.f);
    read[0] = {s[0], s[1], s[2], 3.f * (square * inverse_root(square + 0x1p-60f)), 1};
    if (size > 0x1p-20f) {
      const float middles = ((9.f * (real(FORM_WAY_WIDE) * real(FORM_WAY_WIDE))) * spread) * inverse(spans);
      const float over = 1.f + std::max(middles - 1.5f, 0.f);  // a stroke's own way is not even over a pixel: 1.5 is its share
      read[0].apart = over * inverse_root(over);
      const float far = real(FORM_FAR);
      if (middles > FORM_TWO_APART && (place.leans ? far * far > (FORM_TWO_FAR * FORM_TWO_FAR) * covers : far > FORM_TWO_FAR)) {
        const TwoStrokes two = image_two(strokes, place, s[0], s[1]);
        read[0].apart = 1.f;  // it is of the one alone, or of two that are
        if (two.share > 1.f - FORM_TWO_MOST && two.share < FORM_TWO_MOST) {
          many = 2, first = two.share;
          read[0] = {two.first[0], two.first[1], two.first[2], 0, 1};
          read[1] = {two.second[0], two.second[1], two.second[2], 0, 1};
        }
      }
    }
  }
  // What the own normal gains along the form's axes, less its part along itself.
  const float bx = ((own.x * own.xx + own.y * own.xy) * per) * per, by = ((own.x * own.xy + own.y * own.yy) * per) * per;
  const Surface own_colour(under ? *under : C4{});
  F4 shown{};
  for (uint32_t i = 0; i < many; ++i) {
    const auto& [red, green, blue, mixed, apart] = read[i];
    float sx_ = x, sy_ = y, sz = own.h;  // where shadows are read
    float nx = -(own.x * per), ny = -(own.y * per), nz = per, grain = 0, kept = 1;
    if (plane) nx = real(plane), ny = real(plane + 1), nz = real(plane + 2);
    if (w[FORM_STROKES]) {
      const float r = red - 128.f / 255, g = green - 128.f / 255;
      grain = blue - .5f;
      const float gx = real(FORM_WAY) * r + real(FORM_WAY + 2) * g, gy = real(FORM_WAY + 1) * r + real(FORM_WAY + 3) * g;
      if (size > 0x1p-20f) {
        const float by = det < 0.f ? -inverse(size) : inverse(size), far = real(FORM_FAR);
        const float sx = std::clamp((gx * turn[3] - gy * turn[2]) * by, -far, far), sy = std::clamp((gy * turn[0] - gx * turn[1]) * by, -far, far);
        const float mx = real(FORM_TURN) * sx + real(FORM_TURN + 2) * sy, my = real(FORM_TURN + 1) * sx + real(FORM_TURN + 3) * sy;
        const float share = real(FORM_SHARE);
        sx_ = x + share * mx, sy_ = y + share * my;
        if (!plane) {
          const Bump other = reader.at(c[0], c[1], x + mx, y + my, at_rest.x + gx, at_rest.y + gy);
          sz = own.h + share * (other.h - own.h);
          const float one = inverse_root((other.x * other.x + other.y * other.y) + 1.f) * share;
          kept = 1.f - share;
          nx = kept * nx - other.x * one, ny = kept * ny - other.y * one, nz = kept * nz + one;
        }
      }
    }
    F4 sum{real(FORM_BASE), real(FORM_BASE + 1), real(FORM_BASE + 2), real(FORM_BASE + 3)};
    if (w[FORM_UNDER]) {
      sum[3] = own_colour.alpha;
      for (size_t i = 0; i < 3; ++i) sum[i] = own_colour.times(real(FORM_SHADE + i), real(FORM_SHADE + 3), i) * own_colour.alpha;
    }
    const float turns = torn_per != 0.f ? 1.f : kept;  // what is torn has the form's own slope between its strokes
    GroundPoint seen = here;
    if (w[FORM_STROKES]) {
      if (plane) seen = surface(sx_, sy_);
      else seen.p = {sx_, sy_, sz};
    }
    seen.p.z += real(FORM_CAST + 3);
    uint32_t cast = 0;  // the cells that `shade` is by
    Reader::Shades shade;
    for (uint32_t k = 0; k < w[FORM_COUNT]; ++k) {
      const uint32_t* l = w + w[FORM_LIGHTS] + size_t(LIGHT_WORDS) * k;
      const auto v = [&](size_t at) { return std::bit_cast<float>(l[at]); };
      float lx = v(LIGHT_LAMP), ly = v(LIGHT_LAMP + 1), lz = v(LIGHT_LAMP + 2), fall = 1, near = 0;
      if (!(l[LIGHT_WHAT] & LIGHT_FAR)) {
        lx = lx - here.p.x, ly = ly - here.p.y, lz = lz - here.p.z;
        const float square = ((lx * lx + ly * ly) + lz * lz) + 0x1p-60f;
        near = inverse_root(square);
        lx = lx * near, ly = ly * near, lz = lz * near;
        fall = inverse(1.f + square * v(LIGHT_REACH_PER));
      }
      float share = std::clamp(v(LIGHT_GAIN) * fall - v(LIGHT_CUT), 0.f, 1.f);
      if (v(LIGHT_RIM_PER) != 0.f) share = share * std::clamp(((1.f - nz) - v(LIGHT_RIM)) * v(LIGHT_RIM_PER), 0.f, 1.f);
      std::array<float, 3> through{1, 1, 1};
      if ((l[LIGHT_WHAT] & LIGHT_SHADED) && share > 0.f) {
        if (l[LIGHT_CAST] != cast) {
          cast = l[LIGHT_CAST];
<<<<<<< HEAD
          taken = reader.shadow(w + cast + (c - (w + FORM_HEADER)), sx_, sy_, sz + real(FORM_CAST + 3), v(LIGHT_LAMP), v(LIGHT_LAMP + 1), v(LIGHT_LAMP + 2), (l[LIGHT_WHAT] & LIGHT_FAR) != 0, hard, there);
||||||| merged common ancestors
          taken = reader.shadow(w + cast + (c - (w + FORM_HEADER)), sx_, sy_, sz + real(FORM_CAST + 3), v(LIGHT_LAMP), v(LIGHT_LAMP + 1), v(LIGHT_LAMP + 2), (l[LIGHT_WHAT] & LIGHT_FAR) != 0, there);
=======
          shade = reader.shadow(w + cast + (c - (w + FORM_HEADER)), seen, v(LIGHT_LAMP), v(LIGHT_LAMP + 1), v(LIGHT_LAMP + 2), (l[LIGHT_WHAT] & LIGHT_FAR) != 0, l[LIGHT_OWN], l[LIGHT_OWN_COUNT]);
>>>>>>> d7780de4f5bce207f539a3547509991009eb2beb
        }
<<<<<<< HEAD
        float takes = taken;
        if (torn_per != 0.f) {
          const float t = std::min(taken * inverse(there), 1.f) - .5f, room = 1.f - (4.f * t) * t, rough = (torn * v(LIGHT_GRAIN)) * room;
          const float per_wide = std::max(std::min(torn_per, inverse(length((edge_pixel * apart) * room, rough * mixed) + 0x1p-20f)), 1.f);
          takes = there * std::clamp((t + rough * grain) * per_wide + .5f, 0.f, 1.f);
        }
        share = share * (1.f - v(LIGHT_SHADOWED) * takes);
||||||| merged common ancestors
        float takes = taken;
        if (torn_per != 0.f) {
          const float t = std::min(taken * inverse(there), 1.f) - .5f, room = 1.f - (4.f * t) * t, rough = (torn * v(LIGHT_GRAIN)) * room;
          const float per_wide = std::max(std::min(torn_per, inverse(length((real(FORM_CAST_PIXEL) * apart) * room, rough * mixed) + 0x1p-20f)), 1.f);
          takes = there * std::clamp((t + rough * grain) * per_wide + .5f, 0.f, 1.f);
        }
        share = share * (1.f - v(LIGHT_SHADOWED) * takes);
=======
        const auto takes = [&](const Reader::Shade& of) {
          if (torn_per == 0.f) return of.taken;
          const float t = std::min(of.taken * inverse(of.there), 1.f) - .5f, room = 1.f - (4.f * t) * t, rough = (torn * v(LIGHT_GRAIN)) * room;
          const float per_wide = std::max(std::min(torn_per, inverse(length((real(FORM_CAST_PIXEL) * apart) * room, rough * mixed) + 0x1p-20f)), 1.f);
          return of.there * std::clamp((t + rough * grain) * per_wide + .5f, 0.f, 1.f);
        };
        share = share * (1.f - v(LIGHT_SHADOWED) * takes(shade.every));
        if (l[LIGHT_OWN_COUNT]) share = share * (1.f - takes(shade.alone)), through = shade.through;
>>>>>>> d7780de4f5bce207f539a3547509991009eb2beb
      }
      if (!(share > 0.f)) continue;
      const float q = (nx * lx + ny * ly) + nz * lz, q0 = (-(own.x * per) * lx + -(own.y * per) * ly) + per * lz;
<<<<<<< HEAD
      const float gx = q * (near * (lx + own.x * lz)) - turns * (per * (own.xx * lx + own.xy * ly) + bx * q0);
      const float gy = q * (near * (ly + own.y * lz)) - turns * (per * (own.xy * lx + own.yy * ly) + by * q0);
      const float sx = real(FORM_TURN) * gx + real(FORM_TURN + 1) * gy, sy = real(FORM_TURN + 2) * gx + real(FORM_TURN + 3) * gy;
      const auto& on = place.on.turn;
      const float slope = place.leans ? length(on[0] * sx + on[1] * sy, on[2] * sx + on[3] * sy) : length(sx, sy);
||||||| merged common ancestors
      const float gx = q * (near * (lx + own.x * lz)) - turns * (per * (own.xx * lx + own.xy * ly) + bx * q0);
      const float gy = q * (near * (ly + own.y * lz)) - turns * (per * (own.xy * lx + own.yy * ly) + by * q0);
      const float slope = length(real(FORM_TURN) * gx + real(FORM_TURN + 1) * gy, real(FORM_TURN + 2) * gx + real(FORM_TURN + 3) * gy);
=======
      const float gx = plane ? q * (near * planeDot(here.dx, {lx, ly, lz})) : q * (near * (lx + own.x * lz)) - turns * (per * (own.xx * lx + own.xy * ly) + bx * q0);
      const float gy = plane ? q * (near * planeDot(here.dy, {lx, ly, lz})) : q * (near * (ly + own.y * lz)) - turns * (per * (own.xy * lx + own.yy * ly) + by * q0);
      const float slope = length(real(FORM_TURN) * gx + real(FORM_TURN + 1) * gy, real(FORM_TURN + 2) * gx + real(FORM_TURN + 3) * gy);
>>>>>>> d7780de4f5bce207f539a3547509991009eb2beb
      const float edge = inverse(std::max(std::max(v(LIGHT_SOFTNESS), 0.f), std::max(slope * 0x1p-10f, 0x1p-20f)));
      const ColourList& colours = *form.lists[k];
      const List list{colours.words.data(), colours.entries(), l[LIGHT_WHAT] >> 8};
      float t = std::clamp((v(LIGHT_AT) - q) * edge, -0x1p20f, 0x1p20f), wide = slope * edge, rough = v(LIGHT_GRAIN) * grain;
      if (torn_per != 0.f) {
        const float some = v(LIGHT_GRAIN) * std::max(1.f - (4.f * t) * t, 0.f);
        t = (t + some * grain) * torn_per, wide = length(wide * apart, some * mixed) * torn_per, rough = 0;
      }
      F4 one = edge_colour(list, {v(LIGHT_PER), v(LIGHT_START), v(LIGHT_PLAIN)}, t, wide, rough);
      if (l[LIGHT_WHAT] & LIGHT_ON_BASE)  // as far as what it lies on covers, whose alpha stays
        for (size_t i = 0; i < 3; ++i) one[i] = own_colour.times(v(LIGHT_FACTOR + i), v(LIGHT_FACTOR + 3), i) * (one[3] * sum[3]);
      const float much = share * kWhole;  // through glass each colour has its own
      for (size_t i = 0; i < 3; ++i) {
        const float of = much * through[i], less = l[LIGHT_WHAT] & LIGHT_ADD ? 1.f : 1.f - of * one[3];
        sum[i] = of * one[i] + less * sum[i];
      }
      if (!(l[LIGHT_WHAT] & (LIGHT_ADD | LIGHT_ON_BASE))) sum[3] = much * one[3] + (1.f - much * one[3]) * sum[3];
    }
    const float alpha = what & PAINT_OPAQUE ? 1.f : std::clamp(sum[3], 0.f, 1.f), counts = i ? 1.f - first : first;
    for (size_t k = 0; k < 4; ++k) {
      const float one = k == 3 ? alpha : std::clamp(sum[k], 0.f, alpha);
      shown[k] = many == 1 ? one : shown[k] + counts * one;
    }
  }
  C4 out;
  for (size_t k = 0; k < 4; ++k) out[k] = fixed(shown[k] * times[k]);
  return out;
}

}  // namespace palladion::render::coverage2d
