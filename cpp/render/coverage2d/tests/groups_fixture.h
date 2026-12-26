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
#include <numbers>
#include <random>
#include <set>
#include <string>

#include "palladion/render/coverage2d/groups.h"
#include "palladion/render/coverage2d/oracle.h"
#include "palladion/render/coverage2d/transfer.h"
#include "palladion/render/tier0/fixed.h"
#include "palladion/render/tier0/pattern.h"
#include "palladion/scene/description.h"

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
  if (mode == BLEND_PLUS_LIGHTER) {
    for (size_t k = 0; k < 4; ++k) r[k] = std::min(1., d[k] + s[k]);
    return r;
  }
  if (mode == BLEND_ATOP) {
    for (size_t k = 0; k < 3; ++k) r[k] = s[k] * d[3] + d[k] * (1 - s[3]);
    r[3] = d[3];
    return r;
  }
  // The three channels together, white being as ab.
  std::array<double, 3> all{};
  if (mode >= BLEND_HUE && s[3] > 0 && d[3] > 0) {
    const auto lum = [](const auto& c) { return .3 * c[0] + .59 * c[1] + .11 * c[2]; };
    const auto range = [](const auto& c) { return std::pair(std::min({c[0], c[1], c[2]}), std::max({c[0], c[1], c[2]})); };
    std::array<double, 3> above, below;
    for (size_t k = 0; k < 3; ++k) above[k] = std::min(s[k], s[3]) * d[3], below[k] = std::min(d[k], d[3]) * s[3];
    const bool of_below = mode == BLEND_SATURATION || mode == BLEND_LUMINOSITY;
    all = of_below ? below : above;
    if (mode == BLEND_HUE || mode == BLEND_SATURATION) {
      const auto [n, x] = range(all);
      const auto [on, ox] = range(of_below ? above : below);
      for (double& v : all) v = x > n ? (v - n) * (ox - on) / (x - n) : 0;
    }
    const double l = lum(mode == BLEND_LUMINOSITY ? above : below), by = l - lum(all), white = s[3] * d[3];
    for (double& v : all) v += by;
    const auto [n, x] = range(all);
    for (double& v : all) v = n < 0 ? l + (v - l) * l / (l - n) : x > white ? l + (v - l) * (white - l) / (x - l) : v;
  }
  // t is as ab B(cb, cs), of premultiplied colours s and d. Added light has more
  // colour than alpha: paint.h says what the modes make of it.
  const double as = s[3], ab = d[3];
  for (size_t k = 0; k < 3; ++k) {
    const double own = std::min(s[k], as), in = std::min(d[k], ab), x = ab ? in / ab : 0;
    double t = 0;
    if (mode == BLEND_NORMAL) t = s[k] * ab;
    if (mode == BLEND_SCREEN) t = s[k] * ab + d[k] * as - std::min(s[k] * d[k], d[k] * as);
    if (mode == BLEND_MULTIPLY) t = s[k] * d[k];
    if (mode == BLEND_DARKEN) t = std::min(s[k] * ab, d[k] * as);
    if (mode == BLEND_LIGHTEN) t = std::max(s[k] * ab, d[k] * as);
    if (mode == BLEND_OVERLAY) t = 2 * in <= ab ? 2 * own * in : as * ab - 2 * (ab - in) * (as - own);
    if (mode == BLEND_SOFT_LIGHT) {
      const double up = x <= .25 ? ((16 * x - 12) * x + 4) * x : std::sqrt(x);
      t = ab * (as * x + (2 * own - as) * (2 * own <= as ? x * (1 - x) : up - x));
    }
    if (mode == BLEND_HARD_LIGHT) t = 2 * own <= as ? 2 * own * in : as * ab - 2 * (ab - in) * (as - own);
    if (mode == BLEND_COLOR_DODGE) t = in == 0 ? 0 : in * as >= ab * (as - own) ? as * ab : as * as * in / (as - own);
    if (mode == BLEND_COLOR_BURN) t = in == ab ? as * ab : (ab - in) * as >= ab * own ? 0 : as * ab - as * as * (ab - in) / own;
    if (mode == BLEND_DIFFERENCE) t = std::abs(s[k] * ab - d[k] * as);
    if (mode == BLEND_EXCLUSION) t = s[k] * ab + d[k] * as - 2 * s[k] * d[k];
    if (mode >= BLEND_HUE) t = all[k];
    r[k] = std::min(1., t + s[k] * (1 - ab) + d[k] * (1 - as));
  }
  r[3] = as + ab * (1 - as);
  return r;
}

struct Scene {
  int width, height;
  std::deque<curve::Path> paths;
  t0::DisplayList list;
  std::vector<Paint> paints;
  std::vector<Colour> colours;  // the same, straight
  std::vector<Group> groups;
  GroupTable table;
  std::vector<Paint> rows;  // those of `paints`, then the further ones
  std::optional<C4> base;
  // of the last check(): complex pixels, those of them judged closely, and the most levels held in a tile
  size_t complex = 0, judged = 0, deepest = 0;

  Scene(int w, int h) : width(w), height(h), list{w, h, {}} {}
  void draw(curve::Path path, Colour c, uint32_t blend = BLEND_NORMAL) {
    const auto& p = paths.emplace_back(std::move(path));
    const float a = c[3];
    Paint paint{{c[0] * a, c[1] * a, c[2] * a, a}, uint32_t(paints.size()) + 1, PAINT_BLENDS(blend), 0};
    list.draws.push_back({&p, {}, paint.color, t0::FillRule::NonZero, paint.entity});
    paints.push_back(paint), colours.push_back(c);
  }
  void open(Group g, curve::Path clip = {}) {
    g.first = uint32_t(paints.size());
    open_.push_back(groups.size());
    groups.push_back(g);
    if (g.clipped) draw(std::move(clip), {0, 0, 0, 1});
  }
  void masks() { groups[open_.back()].mask_first = uint32_t(paints.size()); }
  void close() { groups[open_.back()].last = uint32_t(paints.size()), open_.pop_back(); }

  Paints painted() {
    table = group_table(groups, uint32_t(paints.size()));
    rows = paints;
    add_paints(table, rows);
    return {rows, {}, base, &table};
  }
  // The picture, whose record must replay to the same bytes.
  Output render(Folding folding = Folding::On) {
    const Paints p = painted();
    t0::ThreadPool pool(1);
    Output out;
    Model(pool).render(list, out, {}, kCurveTolerance, {}, &p, folding);
    const auto again = replay(out.view(), p);
    EXPECT_EQ(again.pixels, out.pixels);
    EXPECT_EQ(again.entity, out.entity);
    return out;
  }

  // Folded and not, against each other and the judge.
  void check() {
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
      std::vector<size_t> held;
      for (size_t j = 0; !r.empty() && j < r[0]; ++j) {
        const uint32_t e = r[(r[1] & kHasComplex ? 10 : 2) + j];
        if (e < kBorder) continue;
        const uint32_t kind = (e & ~kBorder) >> kBorderShift;
        if (kind == 0) held.push_back(now);
        if (kind < 2) depth = std::max(depth, ++now);
        else now = held.back(), held.pop_back();
      }
      deepest = std::max(deepest, depth);
    }
    const auto& pos = t0::standard_pattern().bits;
    double worst_close = 0, worst_loose = 0, worst_fold = 0, worst_merged = 0;
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < width; ++x) {
        const size_t at = size_t(y) * size_t(width) + size_t(x);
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
    EXPECT_LT(worst_loose, .08);  // areas against their samples
    EXPECT_LT(worst_merged, .5);
  }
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
        below = judge_blend(it.blend, below, c);
        continue;
      }
      if (in[i]) {
        Wide c;
        for (size_t k = 0; k < 4; ++k) c[k] = paints[i].color[k];
        below = judge_blend(paints[i].blend(), below, c);
      }
      ++i;
    }
    return below;
  }
};

// The scene as a description, on its background if `based` and it needs that.
inline std::shared_ptr<const scene::FrameDescription> frame_of(const Scene& s, bool based = false) {
  scene::DescriptionBuilder db;
  scene::View view;
  view.background = {.4f, .2f, .3f};
  view.frame_size = {float(s.width), float(s.height)};
  db.view(view);
  std::vector<scene::Draw2> draws;
  for (size_t i = 0; i < s.paints.size(); ++i) {
    std::vector<uint8_t> verbs;
    std::vector<scene::Vec2> points;
    for (const auto v : s.list.draws[i].path->verbs()) verbs.push_back(uint8_t(v));
    for (const auto p : s.list.draws[i].path->points()) points.push_back({p.x, p.y});
    auto& d = draws.emplace_back();
    d.geometry = scene::GeometryRef::generated(scene::make_path32(std::move(verbs), std::move(points)));
    d.transform = {1, 0, 0, -1, -.5f * float(s.width), .5f * float(s.height)};
    d.color = s.colours[i], d.opacity = 1, d.entity = s.paints[i].entity;
    d.blend = schema::BlendMode(s.paints[i].blend());
  }
  std::vector<scene::DrawGroup> groups;
  for (const Group& g : s.groups)
    groups.push_back({g.first, g.last, g.mask == MaskKind::None ? 0 : g.mask_first, g.mask, g.clipped, g.isolate, schema::BlendMode(g.blend), g.opacity});
  auto last = db;  // needs_base reads a finished frame
  db.overlay_step(draws, std::nullopt, std::nullopt, groups);
  auto f = db.finish();
  if (!based || !scene::needs_base(*f)) return f;
  last.overlay_step(std::move(draws), std::nullopt, view.background, std::move(groups));
  return last.finish();
}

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
    return any ? uint32_t(n(BLEND_MODES)) : std::array{BLEND_SCREEN, BLEND_MULTIPLY, BLEND_ATOP, BLEND_EXCLUSION}[size_t(n(4))];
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

// More draws in a tile than the folds with room of their own take: blends as Illustrator writes them, each shape a
// little smaller and on top of the last, under clips, in groups that stay and in ones that vanish, and with a mask.
inline Scene stacked(int kind) {
  Scene s(90, 70);
  s.draw(box(-9, -9, 99, 80), {.2f, .4f, .9f, kind == 1 ? .5f : 1.f});
  for (int g = 0; g < 3; ++g) {
    if (kind) s.open({.mask = kind == 3 ? MaskKind::Luminance : MaskKind::None, .clipped = g != 1, .isolate = g == 1, .opacity = kind == 2 ? .8f : 1.f},
                     g != 1 ? poly({{3.f + g, 2.3f}, {88, 9.f + g}, {41.f - g, 68}}) : curve::Path{});
    for (int k = 0; k < 420; ++k) {
      const float in = .06f * float(k), x = 20.f * float(g);
      s.draw(poly({{1 + x + in, 4 + .7f * in}, {70 + .2f * x - in, 11 + in}, {38 + x, 66 - .8f * in}}),
             {.002f * float(k), .3f + .2f * float(g), .9f - .002f * float(k), kind == 1 && k % 3 ? .04f : 1.f}, k % 97 == 96 && kind == 2 ? BLEND_MULTIPLY : BLEND_NORMAL);
    }
    if (kind == 3) {
      s.masks();
      for (int k = 0; k < 40; ++k) s.draw(box(5 + .5f * k, 3 + .4f * k, 80 - .3f * k, 66 - .5f * k), {.025f * k, .025f * k, .025f * k, 1});
    }
    if (kind) s.close();
  }
  return s;
}

// Loops and arches of one curve, which end at the x or the y that they begin at.
inline Scene loops() {
  Scene s(48, 40);
  s.open({.opacity = .7f});
  for (int k = 0; k < 720; ++k) {
    const float x = 18.3f + .009f * k, y = 14.f - .004f * k, turn = float(k % 4) * .5f * float(std::numbers::pi);
    const auto at = [&](float u, float v) { return curve::Point{x + u * std::cos(turn) - v * std::sin(turn), y + u * std::sin(turn) + v * std::cos(turn)}; };
    curve::Path p;
    p.move_to(at(0, 0));
    if (k % 3) p.cubic_to(at(8, -12), at(-8, -12), at(0, 0));
    else p.cubic_to(at(.2f, -13), at(.3f, -13), at(0, 0));
    p.close();
    s.draw(std::move(p), {.0013f * k, .7f, .9f - .001f * k, .05f});
  }
  s.close();
  return s;
}

}  // namespace palladion::render::coverage2d::testing
