#include "palladion/render/coverage2d/layer_read.h"

#include <algorithm>
#include <bit>
#include <cmath>

#include "layer_words.h"

namespace palladion::render::coverage2d {
namespace {
using Four = std::array<float, 4>;
// What the values at 0, 1 and 2 count at x.
std::array<float, 3> parabola(float x) { return {(.5f * (x - 1.f)) * (x - 2.f), x * (2.f - x), (.5f * x) * (x - 1.f)}; }
Four wide(const uint32_t* w) { return {float(w[0] & 0xffff), float(w[0] >> 16), float(w[1] & 0xffff), float(w[1] >> 16)}; }
}  // namespace

uint32_t layer_cell(uint32_t word, const uint32_t* w, uint32_t col, uint32_t row) {
  const uint32_t* cells = w + 4;
  if ((word & 7) == LAYER_FULL) return cells[row * LAYER_PITCH + col];
  const uint32_t* block = cells + 4 * (row / 4 * LAYER_BLOCKS + col / 4);
  const uint32_t k = 4 * (row % 4) + col % 4;
  if (block[0] < block[1]) return cells[block[1] + k];
  const uint32_t at = block[2 + k / 8] >> (4 * (k % 8)) & 15;
  return layer_between(block[0], block[1], at + (at >> 3));
}
uint32_t layer_tile_words(uint32_t word, const uint32_t* w) {
  switch (word & 7) {
    case LAYER_EMPTY: return 0;
    case LAYER_ONE: return LAYER_ONE_WORDS;
    case LAYER_EIGHTH: return LAYER_EIGHTH_WORDS;
    case LAYER_FULL: return LAYER_FULL_WORDS;
  }
  uint32_t words = LAYER_PAIRS_WORDS;
  for (uint32_t b = 0; b < LAYER_BLOCKS * LAYER_BLOCKS; ++b) words += w[4 + 4 * b] < w[5 + 4 * b] ? LAYER_CELLS_WORDS : 0;
  return words;
}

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
// Which cells of a line [a, a + r) lies in, 1 < r < 3: up to four from `first` on, by their shares of it in 256ths.
struct Span {
  int first, more;  // cells after the first
  float s, e;       // where it begins in the first, and ends in the last
  std::array<uint32_t, 4> w;
};
Span span_of(float a, float r, float per) {
  const float b = a + r, c0 = std::floor(a), c1 = std::min(std::floor(b), c0 + 3.f), s = a - c0;
  const auto until = [&](float cells) { return std::min(uint32_t(((cells - s) * per) * 256.f + .5f), 256u); };
  const uint32_t one = until(1), two = until(2), three = until(3);
  return {int(c0), int(c1 - c0), s, b - c1, {one, two - one, three - two, 256 - three}};
}
float dot4(const Four& a, const Four& b) { return ((a[0] * b[0] + a[1] * b[1]) + a[2] * b[2]) + a[3] * b[3]; }
Four less(const Four& a, const Four& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2], a[3] - b[3]}; }
// How much more the cell c[2] holds up to t than its mean times t, by the two before it and the two behind. Between cells
// that hold still on both sides it holds an edge, which lies where the mean says; along a ramp it has a slope; and what is
// between the two is some of each. A cell that is as one beside it is flat. All channels have one edge.
Four held_to(const Four* c, float t) {
  const Four d = less(c[3], c[1]), up = less(c[2], c[1]), before = less(c[1], c[0]), behind = less(c[4], c[3]);
  const float by = over(dot4(d, d) + LAYER_STILL), along = dot4(up, d), far = dot4(up, up), way = along * by;
  const float both = (along - far) * by, beside = far - along * way;  // how far its colour is off those between the two
  const float moves = ((dot4(before, before) + dot4(behind, behind)) + beside) * by;
  const float slope = std::min(8.f * std::fabs(both), 1.f) * (.25f * (t * t - t));
  const float edge = both >= 0.f ? std::clamp(1.f - 4.f * moves, 0.f, 1.f) : 0.f;
  // Of the line between the two beside it alone: so it is none at both ends, where the next cell's begins.
  const float rest = std::clamp(way, 0.f, 1.f), rise = std::max(t - (1.f - rest), 0.f) - rest * t;
  Four out;
  for (size_t i = 0; i < 4; ++i) out[i] = d[i] * (slope + edge * (rise - slope));
  return out;
}
// The weight of a cell whose middle lies d from the pixel's, by half of the pixel's side.
float under(float x) {  // the integral up to x of what the cell at 0 counts
  const auto in = [](float v) { return std::clamp(v, 0.f, 1.f); };
  const auto line = [](float t) { return .25f * (t * t - t); };
  return (in(x + .5f) + line(in(x + 1.5f))) - line(in(x - .5f));
}
float weight(float d, float half) { return under(half - d) - under(-half - d); }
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
    std::array<uint32_t, LAYER_PITCH * LAYER_PITCH> held;
    const uint32_t* cells = kind == LAYER_FULL ? w + 4 : held.data();
    if (kind != LAYER_FULL) {  // those that a pixel here can read
      const auto place = [](float q, int by) { return uint32_t(std::clamp(int(q) + by + LAYER_BORDER, 0, LAYER_PITCH - 1)); };
      for (uint32_t row = place(qy, -5); row <= place(qy, 5); ++row)
        for (uint32_t col = place(qx, -5); col <= place(qx, 5); ++col) held[row * LAYER_PITCH + col] = layer_cell(word, w, col, row);
    }
    const auto cell = [&](int cx, int cy, size_t i) { return cells[size_t((cy + LAYER_BORDER) * LAYER_PITCH + cx + LAYER_BORDER)] >> (8 * i) & 255; };
    const float r = real(LAYER_WIDE);
    if (!place[LAYER_TURNED]) {
      // The cells by their shares; and what the pixel's four sides cut off other than that, each by the line of cells across
      // it that the pixel sees: so an edge along one side is as exact as one that is read by itself.
      const float r2 = real(LAYER_REACH), per[2] = {real(LAYER_PER), real(LAYER_REACH + 1)};
      const Span side[2] = {span_of(qx - .5f * r, r, per[0]), span_of(qy - .5f * r2, r2, per[1])};
      const Four spans = wide(w + 2);
      std::array<Four, 8> lines[2];
      for (size_t axis = 0; axis < 2; ++axis)
        for (int k = 0; k < 8; ++k) {
          const int along = std::clamp(side[axis].first - 2 + k, -LAYER_BORDER, LAYER_TILE + LAYER_BORDER - 1);
          for (size_t i = 0; i < 4; ++i) {
            uint32_t sum = 0;
            for (int o = 0; o < 4; ++o) {
              const int across_ = side[1 - axis].first + o;
              sum += side[1 - axis].w[size_t(o)] * (axis ? cell(across_, along, i) : cell(along, across_, i));
            }
            lines[axis][size_t(k)][i] = float(sum) * (spans[i] * (1.f / 65280.f));
          }
        }
      const Four x0 = held_to(&lines[0][0], side[0].s), x1 = held_to(&lines[0][size_t(side[0].more)], side[0].e);
      const Four y0 = held_to(&lines[1][0], side[1].s), y1 = held_to(&lines[1][size_t(side[1].more)], side[1].e);
      const Four least = wide(w);
      for (size_t i = 0; i < 4; ++i) {
        const auto part = [&](size_t k) { return float(side[0].w[k]) * lines[0][k + 2][i]; };
        const float mean = (((part(0) + part(1)) + part(2)) + part(3)) * (1.f / 256.f);
        v[i] = least[i] + (mean + ((x1[i] - x0[i]) * per[0] + (y1[i] - y0[i]) * per[1]));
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
          for (size_t i = 0; i < 4; ++i) v[i] += one * float(cell(a, b, i));
        }
      const float per = over(sum);
      const Four least = wide(w), span = wide(w + 2);
      for (size_t i = 0; i < 4; ++i) v[i] = least[i] + ((v[i] * per) * span[i]) * (1.f / 255.f);
    }
  }
  for (float& f : v) f = std::clamp(f * kPer, 0.f, 1.f);  // a colour may be more than its alpha: light that was added
  if (word & LAYER_OPAQUE) v[3] = 1;
  return v;
}

}  // namespace palladion::render::coverage2d
