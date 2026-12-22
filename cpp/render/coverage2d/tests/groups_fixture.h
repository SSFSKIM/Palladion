// Scenes with groups for the tests, and their judge: every sample of a pixel
// walks the description by itself in binary64, by the compositing document's
// formulas. It takes from the reference only which samples a path alone covers.
#pragma once
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <deque>
#include <random>
#include <set>
#include <string>

#include "palladion/render/coverage2d/groups.h"
#include "palladion/render/coverage2d/oracle.h"
#include "palladion/render/coverage2d/transfer.h"
#include "palladion/render/tier0/fixed.h"
#include "palladion/render/tier0/pattern.h"

namespace palladion::render::coverage2d::testing {

using Colour = std::array<float, 4>;  // straight
using Wide = std::array<double, 4>;   // premultiplied

inline curve::Path poly(const std::vector<curve::Point>& points) {
  curve::Path p;
  p.move_to(points.at(0));
  for (size_t i = 1; i < points.size(); ++i) p.line_to(points[i]);
  p.close();
  return p;
}
inline curve::Path box(float l, float t, float r, float b) { return poly({{l, t}, {r, t}, {r, b}, {l, b}}); }

inline std::array<double, 8> value(const Y5& v) {  // the colour, then the four point alphas
  std::array<double, 8> out;
  for (size_t k = 0; k < 8; ++k) out[k] = from_half(uint16_t(v[k / 2] >> (16 * (k % 2))));
  return out;
}

inline Wide judge_blend(uint32_t mode, const Wide& d, const Wide& s) {
  Wide r;
  if (mode == BLEND_PLUS) {
    for (size_t k = 0; k < 3; ++k) r[k] = std::min(1., d[k] + s[k]);
    r[3] = d[3];
    return r;
  }
  const double as = s[3], ab = d[3];
  for (size_t k = 0; k < 3; ++k) {
    const double cs = as ? s[k] / as : 0, cb = ab ? d[k] / ab : 0;
    double b = cs;
    const auto hard = [](double x, double y) { return x <= .5 ? 2 * x * y : 1 - 2 * (1 - x) * (1 - y); };
    if (mode == BLEND_SCREEN) b = cs + cb - cs * cb;
    if (mode == BLEND_MULTIPLY) b = cs * cb;
    if (mode == BLEND_DARKEN) b = std::min(cs, cb);
    if (mode == BLEND_LIGHTEN) b = std::max(cs, cb);
    if (mode == BLEND_OVERLAY) b = hard(cb, cs);
    if (mode == BLEND_SOFT_LIGHT) {
      const double up = cb <= .25 ? ((16 * cb - 12) * cb + 4) * cb : std::sqrt(cb);
      b = cs <= .5 ? cb - (1 - 2 * cs) * cb * (1 - cb) : cb + (2 * cs - 1) * (up - cb);
    }
    r[k] = std::min(1., s[k] * (1 - ab) + d[k] * (1 - as) + as * ab * b);
  }
  r[3] = as + ab * (1 - as);
  return r;
}

struct Scene {
  int width, height;
  std::deque<curve::Path> paths;
  t0::DisplayList list;
  std::vector<Paint> paints;
  std::vector<Group> groups;
  GroupTable table;
  std::optional<C4> base;
  bool lights = false;  // some blend adds light, which leaves colours without alpha
  // of the last check(): complex pixels, those of them judged closely, and the most levels held in a tile
  size_t complex = 0, judged = 0, deepest = 0;

  Scene(int w, int h) : width(w), height(h), list{w, h, {}} {}
  void draw(curve::Path path, Colour c, uint32_t blend = BLEND_NORMAL) {
    const auto& p = paths.emplace_back(std::move(path));
    const float a = c[3];
    Paint paint{{c[0] * a, c[1] * a, c[2] * a, a}, uint32_t(paints.size()) + 1, blend << 4, 0};
    list.draws.push_back({&p, {}, paint.color, t0::FillRule::NonZero, paint.entity});
    paints.push_back(paint);
    lights |= blend == BLEND_PLUS;
  }
  void open(Group g, curve::Path clip = {}) {
    g.first = uint32_t(paints.size());
    lights |= g.blend == BLEND_PLUS;
    open_.push_back(groups.size());
    groups.push_back(g);
    if (g.clipped) draw(std::move(clip), {0, 0, 0, 1});
  }
  void masks() { groups[open_.back()].mask_first = uint32_t(paints.size()); }
  void close() { groups[open_.back()].last = uint32_t(paints.size()), open_.pop_back(); }

  Paints painted() {
    table = group_table(groups, uint32_t(paints.size()));
    return {paints, {}, base, &table};
  }
  // The picture, whose record must replay to the same bytes.
  Output render(Folding folding = Folding::On) {
    const Paints p = painted();
    t0::ThreadPool pool(1);
    Output out;
    Model(pool).render(list, out, {}, .05f, {}, &p, folding);
    const auto again = replay(out.view(), p);
    EXPECT_EQ(again.pixels, out.pixels);
    EXPECT_EQ(again.entity, out.entity);
    return out;
  }

  // Folded and not, against each other and the judge. `exact`: folding may not change a bit.
  void check(bool exact = false) {
    const Output on = render(), off = render(Folding::Off);
    const auto covered = samples();
    const auto is_complex = [&](const Output& o, int x, int y) {
      const auto r = o.view().tile(size_t(y / 16 * ((width + 15) / 16) + x / 16));
      const int q = y % 16 * 16 + x % 16;
      return !r.empty() && (r[1] & kHasComplex) && ((r[2 + size_t(q) / 32] >> (q % 32)) & 1);
    };
    complex = judged = deepest = 0;
    for (size_t t = 0; t < on.index.size(); ++t) {
      const auto r = on.view().tile(t);
      size_t depth = 1, now = 1;
      for (size_t j = 0; !r.empty() && j < r[0]; ++j) {
        const uint32_t e = r[(r[1] & kHasComplex ? 10 : 2) + j];
        if (e < kBorder) continue;
        const uint32_t kind = (e & ~kBorder) >> kBorderShift;
        if (kind < 2) depth = std::max(depth, ++now);
        else now -= table.groups[e & kGroupMask].mask == MaskKind::None ? 1 : 2;
      }
      deepest = std::max(deepest, depth);
    }
    const auto& pos = t0::standard_pattern().bits;
    double worst_close = 0, worst_loose = 0, worst_fold = 0;
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < width; ++x) {
        const size_t at = size_t(y) * size_t(width) + size_t(x);
        if (exact) ASSERT_EQ(on.pixels[at], off.pixels[at]) << x << ' ' << y;
        ASSERT_EQ(on.entity[at], off.entity[at]) << x << ' ' << y;
        const bool close = is_complex(on, x, y);
        // As many kinds of sample as there can be fragments: none are merged.
        std::set<std::vector<bool>> kinds;
        Wide mean{};
        std::array<double, 4> alphas{};
        for (int k = 0; k < 64; ++k) {
          std::vector<bool> in(paints.size());
          for (size_t d = 0; d < paints.size(); ++d) in[d] = (covered[d][at] >> k) & 1;
          const Wide v = sample(in);
          for (size_t c = 0; c < 4; ++c) mean[c] += v[c] / 64;
          for (size_t j = 0; j < 4; ++j)
            if (pos[j] == k) alphas[j] = v[3];
          kinds.insert(std::move(in));
        }
        complex += close;
        const bool few = kinds.size() <= kFragments;
        judged += close && few;
        const auto a = value(on.pixels[at]), b = value(off.pixels[at]);
        for (size_t c = 0; c < 8; ++c) {
          const double truth = c < 4 ? mean[c] : alphas[c - 4];
          // The alphas at the points are exact in every pixel, but where a luminance mask's fragments merged.
          double& worst = (c >= 4 && few) || (close && few) ? worst_close : few ? worst_loose : worst_merged;
          worst = std::max(worst, std::fabs(a[c] - truth));
          double& fold = (c >= 4 && few) || (few && close == is_complex(off, x, y)) ? worst_fold : few ? worst_loose : worst_merged;
          fold = std::max(fold, std::fabs(a[c] - b[c]));
        }
      }
    EXPECT_LT(worst_close, 0x1p-10);  // half a step of binary16 below one, and rounding
    EXPECT_LT(worst_fold, 0x1p-10);
    EXPECT_LT(worst_loose, .05);  // areas against their samples
    EXPECT_LT(worst_merged, .5);
  }
  double worst_merged = 0;

 private:
  std::vector<size_t> open_;

  // By draw and pixel, the samples that its path alone covers.
  std::vector<std::vector<uint64_t>> samples() const {
    std::vector<std::vector<uint64_t>> out;
    t0::ThreadPool pool(1);
    const int cols = (width + 15) / 16;
    const std::vector<uint8_t> all(size_t(cols) * size_t((height + 15) / 16), 1);
    for (const auto& d : list.draws) {
      t0::DisplayList one{width, height, {d}};
      one.draws[0].color = {0, 0, 0, 1};
      Output o;
      Model(pool).render(one, o, all);
      auto& to = out.emplace_back(size_t(width) * size_t(height));
      for (size_t t = 0; t < all.size(); ++t) {
        const auto& words = o.masks[t].words;
        size_t read = 8;
        const auto put = [&](int q, uint64_t m) {
          const int x = int(t) % cols * 16 + q % 16, y = int(t) / cols * 16 + q / 16;
          if (x < width && y < height) to[size_t(y) * size_t(width) + size_t(x)] = m;
        };
        for (int q = 0; q < 256; ++q)
          if ((words[size_t(q) / 32] >> (q % 32)) & 1) put(q, words[read] | uint64_t(words[read + 1]) << 32), read += 2;
        const auto r = canonical(o.view().tile(t));
        if (r.empty()) continue;
        for (int q = 0; q < 256; ++q)
          if (!(r[2] & kEdged) || ((r[3 + size_t(q) / 16] >> (q % 16)) & 1)) put(q, ~0ull);
      }
    }
    return out;
  }
  Wide sample(const std::vector<bool>& in) const {
    Wide start{};
    if (base)
      for (size_t c = 0; c < 4; ++c) start[c] = (*base)[c] * 0x1p-24;
    size_t g = 0;
    return walk(in, 0, uint32_t(paints.size()), start, g);
  }
  // Draws [i, last) over `below`; `g` is the next group.
  Wide walk(const std::vector<bool>& in, uint32_t i, uint32_t last, Wide below, size_t& g) const {
    while (i < last) {
      if (g < groups.size() && groups[g].first == i && groups[g].last <= last) {
        const Group& it = groups[g++];
        const bool shows = !it.clipped || in[i];
        const Wide from = it.isolated() ? Wide{} : below;
        Wide c = walk(in, it.content_first(), it.mask == MaskKind::None ? it.last : it.mask_first, from, g);
        double m = 1;
        if (it.mask != MaskKind::None) {
          const Wide v = walk(in, it.mask_first, it.last, {}, g);
          m = it.mask == MaskKind::Alpha ? v[3] : .2126 * v[0] + .7152 * v[1] + .0722 * v[2];
        }
        i = it.last;
        if (!shows) continue;
        if (!it.isolated()) {
          below = c;
          continue;
        }
        for (double& v : c) v *= m * it.opacity;
        below = judge_blend_light(it.blend, below, c);
        continue;
      }
      if (in[i]) {
        Wide c;
        for (size_t k = 0; k < 4; ++k) c[k] = paints[i].color[k];
        below = judge_blend_light(paints[i].blend(), below, c);
      }
      ++i;
    }
    return below;
  }
  static Wide judge_blend_light(uint32_t mode, const Wide& d, const Wide& s) {
    if (mode != BLEND_NORMAL) return judge_blend(mode, d, s);
    Wide r;
    for (size_t k = 0; k < 4; ++k) r[k] = std::min(1., s[k] + d[k] * (1 - s[3]));
    return r;
  }
};

inline Scene random_scene(uint32_t seed) {
  std::mt19937 rng(seed);
  const auto f = [&](double a, double b) { return float(std::uniform_real_distribution<double>(a, b)(rng)); };
  const auto n = [&](int k) { return int(rng() % uint32_t(k)); };
  Scene s(40, 34);
  if (n(4) == 0) s.base = C4{t0::kFixedOne / 3, t0::kFixedOne / 2, t0::kFixedOne / 5, t0::kFixedOne};
  const auto shape = [&] {
    if (n(3) == 0) return box(-9, -9, 60, 60);
    if (n(3) == 0) {
      const float x = float(n(30)), y = float(n(26));
      return box(x, y, x + 4 + float(n(20)), y + 4 + float(n(20)));
    }
    if (n(2) == 0) {
      const float x = f(-6, 30), y = f(-6, 26);
      return box(x, y, x + f(3, 30), y + f(3, 30));
    }
    return poly({{f(-6, 46), f(-6, 40)}, {f(-6, 46), f(-6, 40)}, {f(-6, 46), f(-6, 40)}});
  };
  // Half of the scenes blend linearly alone, so that some tiles keep areas.
  const bool any = n(2);
  const auto mode = [&]() -> uint32_t {
    if (n(3)) return BLEND_NORMAL;
    return any ? uint32_t(n(8)) : n(2) ? BLEND_SCREEN : BLEND_MULTIPLY;
  };
  int left = 3 + n(9);
  const auto fill = [&](auto&& self, int depth) -> void {
    const int here = 1 + n(3);
    for (int k = 0; k < here && left > 0; ++k) {
      if (depth < 6 && n(5) < 3) {
        Group g{.clipped = n(3) == 0, .isolate = n(3) == 0, .blend = n(2) ? mode() : BLEND_NORMAL, .opacity = n(2) ? 1.f : f(0, 1)};
        if (n(4) == 0) g.mask = n(2) ? MaskKind::Alpha : MaskKind::Luminance;
        s.open(g, g.clipped ? shape() : curve::Path{});
        self(self, depth + 1);
        if (g.mask != MaskKind::None) s.masks(), self(self, depth + 1);
        s.close();
        continue;
      }
      --left;
      s.draw(shape(), n(6) ? Colour{f(0, 1), f(0, 1), f(0, 1), n(2) ? 1.f : f(.01, 1)} : Colour{1, 1, 1, 1}, mode());
    }
  };
  while (left > 0) fill(fill, 0);
  return s;
}

}  // namespace palladion::render::coverage2d::testing
