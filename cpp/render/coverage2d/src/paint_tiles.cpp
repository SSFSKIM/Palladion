#include "palladion/render/coverage2d/paint_tiles.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace palladion::render::coverage2d {

namespace {
uint8_t joined(uint8_t a, uint8_t b) {
  constexpr uint8_t kEach = AlphaMap::kAllSeen | AlphaMap::kAllClear;
  return uint8_t(((a | b) & ~kEach) | (a & b & kEach));
}
}  // namespace

void AlphaMap::start() { levels_ = {{(width_ + 7) / 8, (height_ + 7) / 8, std::vector<uint8_t>(size_t((width_ + 7) / 8) * ((height_ + 7) / 8))}}; }
void AlphaMap::finish() {
  for (uint8_t& b : levels_[0].blocks) b |= uint8_t((b & (kSeen | kClear)) << 2);
  while (levels_.back().blocks.size() > 1) {
    const Level& from = levels_.back();
    Level to{(from.columns + 1) / 2, (from.rows + 1) / 2, {}};
    to.blocks.resize(size_t(to.columns) * to.rows, kAllSeen | kAllClear);
    for (uint32_t y = 0; y < from.rows; ++y)
      for (uint32_t x = 0; x < from.columns; ++x) {
        uint8_t& t = to.blocks[size_t(y / 2) * to.columns + x / 2];
        t = joined(t, from.blocks[size_t(y) * from.columns + x]);
      }
    levels_.push_back(std::move(to));
  }
}
AlphaMap::AlphaMap(uint32_t width, uint32_t height, std::span<const std::array<double, 4>> boxes) : width_(width), height_(height) {
  start();
  Level& to = levels_[0];
  std::ranges::fill(to.blocks, uint8_t(kClear));
  for (const auto& b : boxes) {
    if (!(b[0] < width && b[1] < height && b[2] > 0 && b[3] > 0)) continue;
    const auto block = [](double v, uint32_t side) { return uint32_t(std::clamp(std::floor(v / 8), 0., double(side - 1))); };
    for (uint32_t y = block(b[1], to.rows); y <= block(b[3], to.rows); ++y)
      for (uint32_t x = block(b[0], to.columns); x <= block(b[2], to.columns); ++x) to.blocks[size_t(y) * to.columns + x] = kSeen | kClear;
  }
  finish();
}
uint8_t AlphaMap::in(double x0, double y0, double x1, double y1) const {
  const auto within = [](double v, uint32_t side) { return uint32_t(std::clamp(std::floor(v), 0., double(side - 1))); };
  const uint32_t a = within(x0, width_), b = within(y0, height_), c = within(x1, width_), d = within(y1, height_);
  // Blocks of which at most three lie along a side.
  const size_t k = std::min(levels_.size() - 1, size_t(std::max(0, int(std::bit_width(std::max(c - a, d - b))) - 4)));
  const Level& l = levels_[k];
  uint8_t all = kAllSeen | kAllClear;
  for (uint32_t y = b >> (k + 3); y <= d >> (k + 3); ++y)
    for (uint32_t x = a >> (k + 3); x <= c >> (k + 3); ++x) all = joined(all, l.blocks[size_t(y) * l.columns + x]);
  return uint8_t(all | (a >> 3 == c >> 3 && b >> 3 == d >> 3 ? kOneBlock : 0));
}

namespace {
using Pixels = std::array<double, 4>;  // the numbers of the first pixel, x and y, and of the last
constexpr InTile kNever = InTile(3);  // of some tiles: none of them is Nothing or Whole

double real(uint32_t w) { return double(std::bit_cast<float>(w)); }

// The tiles from x0, y0 and up to x1, y1: all at once where they are one, else by quarters, down to squares of `least` tiles a side,
// which lie at multiples of it wherever the box begins.
struct Teller {
  PaintTiles to;
  bool any = false;
  int least = 1;
  void tell(const auto& of, int x0, int y0, int x1, int y1) {
    const InTile is = of(Pixels{16. * x0, 16. * y0, 16. * x1 - 1, 16. * y1 - 1});
    if (is == kNever) return;
    if (is != InTile::Some) {
      any = true;
      for (int y = std::max(y0, to.box[1]); y < std::min(y1, to.box[3]); ++y)
        for (int x = std::max(x0, to.box[0]); x < std::min(x1, to.box[2]); ++x) to.words[size_t(y - to.box[1]) * to.pitch() + size_t(x - to.box[0]) / 16] |= uint32_t(is) << 2 * ((x - to.box[0]) & 15);
      return;
    }
    if (x1 - x0 <= least && y1 - y0 <= least) return;
    const int x = x1 - x0 > least ? (x0 + x1) / 2 & -least : x1, y = y1 - y0 > least ? (y0 + y1) / 2 & -least : y1;
    tell(of, x0, y0, x, y);
    if (x < x1) tell(of, x, y0, x1, y);
    if (y < y1) tell(of, x0, y, x, y1);
    if (x < x1 && y < y1) tell(of, x, y, x1, y1);
  }
  void tell(const auto& of) { tell(of, to.box[0] & -least, to.box[1] & -least, (to.box[2] + least - 1) & -least, (to.box[3] + least - 1) & -least); }
};

// Of an image: from the pixels of it that are read for any of those, in the image's own size.
void tell_image(const Paint& p, const PlacedPicture& picture, Teller& to) {
  const auto& w = picture.place;
  const AlphaMap* map = picture.alphas.get();
  const uint32_t flags = w[IMAGE_FLAGS];
  if (!map) return;
  const auto whole = [&](size_t at) { return double(int32_t(w[at])); };
  const auto wide = [&](size_t at) { return double(int64_t(uint64_t(w[at + 1]) << 32 | w[at])); };
  const double sides[2] = {double(map->width()), double(map->height())};
  // The copies are made of eight pixels a step, and read by four.
  const double unit = std::ldexp(sides[0], int(IMAGE_BITS(flags))) / wide(IMAGE_END);  // a pixel of the finer copy, in the image's
  const double pixel = real(w[IMAGE_SHARE]) != 0 ? 2 * unit : unit, margin = pixel > 1.5 ? 6 * pixel : 3;
  std::array<double, 4> turn;
  std::array<double, 2> from, on;
  for (size_t i = 0; i < 2; ++i) {
    const double per = sides[i] / wide(IMAGE_END + 2 * i);
    turn[i] = whole(IMAGE_TURN + i) * per, turn[2 + i] = whole(IMAGE_TURN + 2 + i) * per, from[i] = wide(IMAGE_FROM + 2 * i) * per;
    on[i] = whole(IMAGE_STEP + i) * per * double(w[IMAGE_READS] - 1);
  }
  const std::array<bool, 2> wraps{IMAGE_WRAP_U(flags) != 0, IMAGE_WRAP_V(flags) != 0};
  const bool inverse = (flags & IMAGE_TINTED) && (flags & IMAGE_INVERSE), solid = p.color[3] == 1 && p.blend() == BLEND_NORMAL;
  to.tell([&](const Pixels& q) {
    std::array<double, 2> low, high;
    for (size_t i = 0; i < 2; ++i) {
      const double ax = turn[i] * q[0], bx = turn[i] * q[2], ay = turn[2 + i] * q[1], by = turn[2 + i] * q[3];
      low[i] = from[i] + std::min(ax, bx) + std::min(ay, by) + std::min(on[i], 0.);
      high[i] = from[i] + std::max(ax, bx) + std::max(ay, by) + std::max(on[i], 0.);
      // Past an edge a copy goes on as its outermost pixel, which is of many of the image's.
      if (!wraps[i]) low[i] = std::clamp(low[i], 0., sides[i]), high[i] = std::clamp(high[i], 0., sides[i]);
      low[i] -= margin, high[i] += margin;
      if (wraps[i] && (low[i] < 0 || high[i] > sides[i])) return InTile::Some;
    }
    const uint8_t all = map->in(low[0], low[1], high[0], high[1]), seen = inverse ? all >> 1 : all, clear = inverse ? all : all >> 1;
    if (!(seen & AlphaMap::kSeen)) return InTile::Nothing;
    if (solid && !(clear & AlphaMap::kSeen)) return InTile::Whole;
    return all & AlphaMap::kOneBlock || (seen & AlphaMap::kAllSeen && (!solid || clear & AlphaMap::kAllSeen)) ? kNever : InTile::Some;
  });
}

// Of a blurred picture: whether any of the cells that are read has something.
struct ToldPicture {
  const PlacedPicture& picture;
  bool kept, own;
  std::array<double, 4> turn{};
  std::array<double, 2> from{}, on{}, corner;
  ToldPicture(const PlacedPicture& p, uint32_t what) : picture(p), kept(what & PICTURE_KEPT), own(what & PICTURE_OWN && p.place[PICTURE_EXTENT]) {
    const auto& w = p.place;
    if (kept) {
      for (size_t i = 0; i < 4; ++i) turn[i] = real(w[PICTURE_TURN + i]);
      for (size_t i = 0; i < 2; ++i) from[i] = real(w[PICTURE_FROM + i]), on[i] = real(w[PICTURE_STEP + i]) * double(w[PICTURE_READS] - 1);
    }
    corner = {double(int32_t(w[PICTURE_CORNER])), double(int32_t(w[PICTURE_CORNER + 1]))};
  }
  bool known() const { return (!kept || picture.alphas) && (!own || picture.own_alphas); }
  InTile operator()(const Pixels& q) const {
    uint8_t all = AlphaMap::kAllSeen | AlphaMap::kOneBlock;
    bool seen = false;
    if (kept) {  // three cells from the place on, and one more for its rounding
      std::array<double, 2> low, high;
      for (size_t i = 0; i < 2; ++i) {
        const double ax = turn[i] * q[0], bx = turn[i] * q[2], ay = turn[2 + i] * q[1], by = turn[2 + i] * q[3];
        low[i] = from[i] + std::min(ax, bx) + std::min(ay, by) + std::min(on[i], 0.) - 1, high[i] = from[i] + std::max(ax, bx) + std::max(ay, by) + std::max(on[i], 0.) + 3;
      }
      const uint8_t in = picture.alphas->in(low[0], low[1], high[0], high[1]);
      seen = in & AlphaMap::kSeen, all &= in;
    }
    if (own) {
      const uint8_t in = picture.own_alphas->in(q[0] - corner[0], q[1] - corner[1], q[2] - corner[0], q[3] - corner[1]);
      const bool out = q[0] < corner[0] || q[1] < corner[1] || q[2] - corner[0] >= picture.own_alphas->width() || q[3] - corner[1] >= picture.own_alphas->height();
      const bool past = q[2] < corner[0] || q[3] < corner[1] || q[0] - corner[0] >= picture.own_alphas->width() || q[1] - corner[1] >= picture.own_alphas->height();
      seen = seen || (!past && in & AlphaMap::kSeen), all = out ? 0 : all & in;
    }
    return !seen ? InTile::Nothing : all & (AlphaMap::kAllSeen | AlphaMap::kOneBlock) ? kNever : InTile::Some;
  }
};
void tell_picture(const Paint& p, const PlacedPicture& picture, Teller& to) {
  if (p.what & (PICTURE_POINTS | PICTURE_INVERSE)) return;
  const ToldPicture of(picture, p.what);
  if (of.known()) to.tell(of);
}

// Of one whose blur grows: where none of the steps that are read has anything. By squares of tiles, each of which asks several steps.
void tell_grown(const Paint& p, std::span<const PlacedPicture> at, Teller& to) {
  if (p.what & (PICTURE_POINTS | PICTURE_INVERSE)) return;
  to.least = 2;
  const auto& head = at[0].place;
  const int sharp = int(head[GROWN_SHARP]), last = int(head[GROWN_COUNT]) - 1;
  const std::array<double, 3> over{real(head[GROWN_OVER]), real(head[GROWN_OVER + 1]), real(head[GROWN_OVER + 2])},
      under{real(head[GROWN_UNDER]), real(head[GROWN_UNDER + 1]), real(head[GROWN_UNDER + 2])};
  std::vector<ToldPicture> steps;
  for (int k = 0; k <= last; ++k)
    if (!steps.emplace_back(at[size_t(1 + k)], at[size_t(1 + k)].place[PICTURE_WHAT]).known()) return;
  to.tell([&](const Pixels& q) {
    // The ratio of two straight lines is the most and the least at the corners, where the lower one is above 0 at all.
    double least = INFINITY, most = 0;
    for (const double x : {q[0], q[2]})
      for (const double y : {q[1], q[3]}) {
        const double above = over[0] * x + over[1] * y + over[2], below = under[0] * x + under[1] * y + under[2];
        const double wide = below > 0 ? std::max(above / below, 0.) : INFINITY;
        least = std::min(least, wide), most = std::max(most, wide);
      }
    if (most == INFINITY) least = 0;
    const auto step = [&](double wide) { return wide > 0 ? std::clamp(sharp + std::ilogb(std::clamp(wide * wide, 0x1p-60, 0x1p60)), 0, last) : 0; };  // the steps' squares are the powers of two
    const int from = step(least * (1 - 1e-5)), upto = std::min(step(most * (1 + 1e-5)) + 1, last);
    bool some = false, never = true;
    for (int k = from; k <= upto; ++k) {
      const InTile is = steps[size_t(k)](q);
      some = some || is != InTile::Nothing, never = never && is == kNever;
    }
    return !some ? InTile::Nothing : never ? kNever : InTile::Some;
  });
}

// Of a gradient that has no colour up to a place, or from one on.
void tell_gradient(const Paint& p, const PlacedGradient& g, Teller& to) {
  if (PAINT_SPREAD(p.what) != SPREAD_PAD || (p.kind() == PAINT_RADIAL && p.what & PLACE_OUTSIDE)) return;
  const uint32_t n = g.list->entries();
  const auto entry = [&](uint32_t i) { return g.list->words.data() + LIST_HEADER + 4 * (size_t(1) << g.list->bits) + size_t(ENTRY_WORDS) * i; };
  // Its colour, and what lies between it and that end, is none, not only to the nearest.
  const auto clear = [&](uint32_t i, uint32_t end) {
    return !entry(i)[ENTRY_COLOR] && !entry(i)[ENTRY_COLOR + 1] && std::equal(entry(i) + ENTRY_SUM, entry(i) + ENTRY_SUM + 4, entry(end) + ENTRY_SUM);
  };
  uint32_t first = 0, last = n;
  while (first < n && clear(first, 0)) ++first;
  while (last > first && clear(last - 1, n - 1)) --last;
  if (!first && last == n) return;
  const double steep = p.kind() == PAINT_RADIAL ? 2 * real(g.place[PLACE_REACH]) : 2 * double(g.reach);  // what t changes by over a pixel
  const double margin = std::ldexp(1, -int(g.list->bits)) + steep + 1e-5;
  const double before = first ? real(entry(first - 1)[ENTRY_PLACE]) - margin : -INFINITY, after = last < n ? real(entry(last)[ENTRY_PLACE]) + margin : INFINITY;
  std::array<double, 3> t, u{}, v{};
  for (size_t i = 0; i < 3; ++i) t[i] = double(g.form[i]);
  if (p.kind() == PAINT_RADIAL)
    for (size_t i = 0; i < 3; ++i) u[i] = real(g.place[PLACE_U + i]), v[i] = real(g.place[PLACE_V + i]);
  const bool radial = p.kind() == PAINT_RADIAL, minus = p.what & PLACE_MINUS;
  to.tell([&](const Pixels& q) {
    const double x = .5 * (q[0] + q[2]), y = .5 * (q[1] + q[3]), w = .5 * (q[2] - q[0]), h = .5 * (q[3] - q[1]);
    const auto at = [&](const auto& f) { return f[0] * x + f[1] * y + f[2]; };
    double middle = at(t), most = std::fabs(t[0]) * w + std::fabs(t[1]) * h;
    if (radial) middle += (minus ? -1 : 1) * std::sqrt(at(u) * at(u) + at(v) * at(v)), most = steep * std::sqrt(w * w + h * h);
    if (middle + most < before || middle - most > after) return InTile::Nothing;
    return middle - most >= before && middle + most <= after ? kNever : InTile::Some;
  });
}

}  // namespace

std::optional<PaintTiles> paint_tiles(const Paint& p, const Paints& of, std::array<int, 4> box) {
  if (box[2] <= box[0] || box[3] <= box[1] || p.edge || p.net) return std::nullopt;
  if (p.kind() != PAINT_IMAGE && p.kind() != PAINT_PICTURE && p.kind() != PAINT_LINEAR && p.kind() != PAINT_RADIAL) return std::nullopt;
  Teller out{{box, {}}};
  out.to.words.resize(size_t(out.to.pitch()) * size_t(box[3] - box[1]));
  if (p.kind() == PAINT_IMAGE) tell_image(p, of.pictures[p.gradient], out);
  else if (p.kind() == PAINT_PICTURE && p.what & PICTURE_GROWN) tell_grown(p, of.pictures.subspan(p.gradient), out);
  else if (p.kind() == PAINT_PICTURE) tell_picture(p, of.pictures[p.gradient], out);
  else tell_gradient(p, of.gradients[p.gradient], out);
  if (!out.any) return std::nullopt;
  return std::move(out.to);
}

}  // namespace palladion::render::coverage2d
