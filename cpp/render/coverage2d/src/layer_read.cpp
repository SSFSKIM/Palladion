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
// The mean over [a, a + r) of a line of cells, 1 < r < 3: which cells it lies in, and of the last how much.
struct Span {
  int first, last;
  float s, e;  // where it begins in the first, and ends in the last
};
Span span_of(float a, float r) {
  const float b = a + r, c0 = std::floor(a), c1 = std::min(std::floor(b), c0 + 3.f);
  return {int(c0), int(c1), a - c0, b - c1};
}
float over(float v);
// What the cell of mean v holds up to t, by the two before it and the two behind. Between cells that hold still on both
// sides it holds an edge, which lies where the mean says; along a ramp it has a slope; and what is between the two is some
// of each. A cell that is as one beside it is flat.
float held_to(float l2, float l, float v, float r, float r2, float t) {
  const float d = r - l, up = v - l, on = r - v, both = up * on, by = over(std::fabs(d) + .001f);
  const float slope = (.5f * d) * std::min((8.f * std::fabs(both)) * (by * by), 1.f);
  const float edge = both >= 0.f ? std::clamp(1.f - (1.5f * (std::fabs(l - l2) + std::fabs(r2 - r))) * by, 0.f, 1.f) : 0.f;
  const float share = std::min(std::fabs(on) * by, 1.f);
  const float ramp = v * t + (.5f * slope) * (t * t - t), step = l * std::min(t, share) + r * std::max(t - share, 0.f);
  return ramp + edge * (step - ramp);
}
// `c`: the cells from two before the first up to two behind the last.
Four mean_of(const Four* c, const Span& in, float per) {
  const int n = in.last - in.first;
  Four out;
  for (size_t i = 0; i < 4; ++i) {
    const float head = c[2][i] - held_to(c[0][i], c[1][i], c[2][i], c[3][i], c[4][i], in.s);
    const float tail = held_to(c[n][i], c[n + 1][i], c[n + 2][i], c[n + 3][i], c[n + 4][i], in.e);
    out[i] = ((n > 1 ? n > 2 ? (head + c[3][i]) + c[4][i] : head + c[3][i] : head) + tail) * per;
  }
  return out;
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
      const auto inside = [](int c) { return std::clamp(c, -LAYER_BORDER, LAYER_TILE + LAYER_BORDER - 1); };
      const Span u = span_of(qx - .5f * r, r), n = span_of(qy - .5f * real(LAYER_REACH), real(LAYER_REACH));
      std::array<Four, 8> rows, row;
      for (int b = n.first - 2; b <= n.last + 2; ++b) {
        for (int a = u.first - 2; a <= u.last + 2; ++a)
          for (size_t i = 0; i < 4; ++i) row[size_t(a - u.first + 2)][i] = cell(inside(a), inside(b), i);
        rows[size_t(b - n.first + 2)] = mean_of(row.data(), u, real(LAYER_PER));
      }
      v = mean_of(rows.data(), n, real(LAYER_REACH + 1));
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
  for (float& f : v) f = std::clamp(f * kPer, 0.f, 1.f);  // a colour may be more than its alpha: light that was added
  if (word & LAYER_OPAQUE) v[3] = 1;
  return v;
}

}  // namespace palladion::render::coverage2d
