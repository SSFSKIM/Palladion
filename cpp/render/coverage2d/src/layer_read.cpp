#include "palladion/render/coverage2d/layer_read.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace palladion::render::coverage2d {
namespace {
using Four = std::array<float, 4>;
// What the values at 0, 1 and 2 count at x.
std::array<float, 3> parabola(float x) { return {(.5f * (x - 1.f)) * (x - 2.f), x * (2.f - x), (.5f * x) * (x - 1.f)}; }
Four wide(const uint32_t* w) { return {float(w[0] & 0xffff), float(w[0] >> 16), float(w[1] & 0xffff), float(w[1] >> 16)}; }
}  // namespace

std::vector<uint32_t> LayerView::table() const {
  std::vector<uint32_t> out(place.begin(), place.end());
  out.resize(LAYER_PLACE_WORDS + parts.size() * LAYER_PART_WORDS);
  for (size_t k = 0; k < parts.size(); ++k) {
    uint32_t* w = &out[LAYER_PLACE_WORDS + k * LAYER_PART_WORDS];
    const Part& p = parts[k];
    w[PART_FIRST] = uint32_t(p.x), w[PART_FIRST + 1] = uint32_t(p.y), w[PART_ACROSS] = p.at.across, w[PART_ACROSS + 1] = p.at.down, w[PART_PRODUCT] = p.product;
  }
  return out;
}

namespace {
// The cells' weights from cell `first` on, for the mean over [a, a + r), 2 <= r < 3: 5 or 6 of them.
struct Taps {
  std::array<float, 6> w;
  int first, count;
};
Taps taps(float a, float r, float per) {
  const float b = a + r, c0 = std::floor(a), c1 = std::floor(b), s = a - c0, e = b - c1;
  const float ja = (.25f * s) * (1.f - s), jb = (.25f * e) * (1.f - e);  // what a slope adds to a cell that is covered in part
  const bool wide = c1 - c0 > 2.5f;
  return {{-ja * per, (1.f - s) * per, wide ? (1.f + ja) * per : ((1.f + ja) + jb) * per, wide ? (1.f + jb) * per : e * per, wide ? e * per : -jb * per, wide ? -jb * per : 0.f},
          int(c0) - 1, wide ? 6 : 5};
}
// The weight of a cell whose middle lies d from the pixel's, by half of the pixel's side.
float under(float x) {  // the integral up to x of what the cell at 0 counts
  const auto in = [](float v) { return std::clamp(v, 0.f, 1.f); };
  const auto line = [](float t) { return .25f * (t * t - t); };
  return (in(x + .5f) + line(in(x + 1.5f))) - line(in(x - .5f));
}
float weight(float d, float half) { return under(half - d) - under(-half - d); }

// 1 / v as the kernels take it.
float over(float v) {
  float y = std::bit_cast<float>(0x7EF311C7u - std::bit_cast<uint32_t>(v));
  for (int i = 0; i < 3; ++i) y = y * (2.f - v * y);
  return y;
}
}  // namespace

std::array<float, 4> LayerView::at(int x, int y) const {
  const auto real = [&](size_t k) { return std::bit_cast<float>(place[k]); };
  constexpr float kPer = 1.f / 65535.f;
  std::array<float, 2> p;
  std::array<uint32_t, 2> tile;
  for (size_t i = 0; i < 2; ++i) {
    p[i] = (real(LAYER_TURN + i) * float(x) + real(LAYER_TURN + 2 + i) * float(y)) + real(LAYER_FROM + i);
    if (!(p[i] >= 0)) return {};
    tile[i] = uint32_t(p[i]) / LAYER_TILE;
  }
  const uint32_t across = place[LAYER_ACROSS], px = tile[0] / LAYER_PART, py = tile[1] / LAYER_PART;
  if (px >= across || py >= place[LAYER_ACROSS + 1]) return {};
  const uint32_t which = py * across + px;
  const Part& part = parts[which];
  const uint32_t tx = tile[0] - uint32_t(part.x), ty = tile[1] - uint32_t(part.y);
  if (tx >= part.at.across || ty >= part.at.down) return {};
  Held& own = held[which];
  std::call_once(own.once, [&] { own.words = words(which); });
  const uint32_t word = (*own.words)[ty * part.at.across + tx], kind = word & 7;
  if (kind == LAYER_EMPTY) return {};
  const uint32_t* w = own.words->data() + (word >> 4);
  const float qx = p[0] - float(tile[0] * LAYER_TILE), qy = p[1] - float(tile[1] * LAYER_TILE);
  Four v{};
  if (kind == LAYER_ONE) v = wide(w);
  else if (kind == LAYER_EIGHTH) {
    const auto wx = parabola((qx - .5f) * .125f), wy = parabola((qy - .5f) * .125f);
    for (size_t b = 0; b < 3; ++b)
      for (size_t a = 0; a < 3; ++a) {
        const Four c = wide(w + 2 * (3 * b + a));
        for (size_t i = 0; i < 4; ++i) v[i] += (wx[a] * wy[b]) * c[i];
      }
  } else {
    const auto cell = [&](int cx, int cy, size_t i) { return float(w[4 + (cy + LAYER_BORDER) * LAYER_PITCH + cx + LAYER_BORDER] >> (8 * i) & 255); };
    const float r = real(LAYER_WIDE);
    if (!place[LAYER_TURNED]) {
      const Taps u = taps(qx - .5f * r, r, real(LAYER_PER)), n = taps(qy - .5f * real(LAYER_REACH), real(LAYER_REACH), real(LAYER_REACH + 1));
      for (int b = 0; b < n.count; ++b) {
        Four line{};
        for (int a = 0; a < u.count; ++a)
          for (size_t i = 0; i < 4; ++i) line[i] += u.w[size_t(a)] * cell(u.first + a, n.first + b, i);
        for (size_t i = 0; i < 4; ++i) v[i] += n.w[size_t(b)] * line[i];
      }
    } else {
      const float c = real(LAYER_AXES), s = real(LAYER_AXES + 1), half = .5f * r, du = real(LAYER_REACH), dv = real(LAYER_REACH + 1);
      const auto from = [](float q, float d) { return std::max(int(std::ceil((q - d) - .5f)), -LAYER_BORDER); };
      const auto to = [](float q, float d) { return std::min(int(std::floor((q + d) - .5f)), LAYER_TILE + LAYER_BORDER - 1); };
      float sum = 0;
      for (int b = from(qy, dv); b <= to(qy, dv); ++b)
        for (int a = from(qx, du); a <= to(qx, du); ++a) {
          const float ou = (float(a) + .5f) - qx, ov = (float(b) + .5f) - qy;
          const float one = weight(c * ou + s * ov, half) * weight(c * ov - s * ou, half);
          sum += one;
          for (size_t i = 0; i < 4; ++i) v[i] += one * cell(a, b, i);
        }
      const float per = over(sum);
      for (float& f : v) f *= per;
    }
    const Four least = wide(w), span = wide(w + 2);
    for (size_t i = 0; i < 4; ++i) v[i] = least[i] + (v[i] * span[i]) * (1.f / 255.f);
  }
  const float alpha = word & LAYER_OPAQUE ? 1.f : std::clamp(v[3] * kPer, 0.f, 1.f);
  for (size_t i = 0; i < 3; ++i) v[i] = std::clamp(v[i] * kPer, 0.f, alpha);
  v[3] = alpha;
  return v;
}

}  // namespace palladion::render::coverage2d
