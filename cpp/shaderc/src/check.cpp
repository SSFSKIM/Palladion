#include "check.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include <utility>

#include "modules.h"
#include "palladion/shaderc/passes.h"
#include "palladion/shaderc/spirv.h"
#include "wrapper.h"

namespace palladion::shaderc {
namespace {

// An invocation this long could be drawn by no GPU: at 1920 x 1080 it is 8e12 steps a frame. And all of a check's, with
// those of the textures it reads: a shader that takes them all is tried at fewer places and on less of its ranges.
constexpr std::uint64_t kMostSteps = 4'000'000, kAllSteps = 40'000'000;
// Of a shader with several passes, whose last stands on all before it, the same; and of a texture such a shader makes, for one that reads it.
constexpr std::uint64_t kPassesSteps = 15'000'000, kMakerSteps = 2'000'000;
constexpr std::uint32_t kDeepest = 100;  // passes that stand on one another in one try, each a run inside the next's

/// The steps a pixel of a late pass may take, with all it stands on, are spent, or it stands on too many: it is not tried.
struct Enough {};
/// An earlier pass went wrong where a later one reads it.
struct Below {
  Fault fault;
  std::uint32_t pass, x, y;
};

/// The same numbers on every machine.
struct Random {
  std::uint64_t s;
  std::uint32_t next() {
    s += 0x9e3779b97f4a7c15ull;
    std::uint64_t z = s;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return std::uint32_t((z ^ (z >> 31)) >> 32);
  }
  float unit() { return float(next() >> 8) * 0x1p-24f; }
  std::uint32_t below(std::uint32_t n) { return std::uint32_t(std::uint64_t(next()) * n >> 32); }
};
std::uint32_t hashed(std::uint32_t a, std::uint32_t b, std::uint32_t c) { return Random{std::uint64_t(a) << 40 ^ std::uint64_t(b) << 20 ^ c}.next(); }
std::uint32_t bits(float v) { return std::bit_cast<std::uint32_t>(v); }
float real(std::uint32_t v) { return std::bit_cast<float>(v); }

std::string shown(double v) {
  char s[32];
  std::snprintf(s, sizeof s, "%.4g", v);
  return s;
}

using Bits = std::array<std::uint32_t, 4>;

/// A colour of a frame: black, white, clear, brighter than white, outside sRGB (a negative part), and all between.
Bits frame_colour(std::uint32_t x, std::uint32_t y, std::uint32_t kind) {
  static const float fixed[][4] = {{0, 0, 0, 1}, {1, 1, 1, 1}, {0, 0, 0, 0}, {12, 9, 4, 1}, {-0.05f, 0.8f, 0.2f, 1}, {0.2f, 0.1f, 0, 0.25f}};
  Bits o;
  if (kind < std::size(fixed)) {
    for (int k = 0; k < 4; ++k) o[std::size_t(k)] = bits(fixed[kind][k]);
    return o;
  }
  Random r{hashed(x, y, kind)};
  const float alpha = r.below(4) ? 1.0f : r.unit();
  for (std::size_t k = 0; k < 3; ++k) o[k] = bits(r.unit() * alpha);
  o[3] = bits(alpha);
  return o;
}
constexpr std::uint32_t kColours = 6;

/// A point of some surface: on one of a hand's size or a mountain's, in the scene's middle or far from it, flat or bent, seen from
/// before or nearly from its edge, from close by or so far that a pixel covers much of it.
struct Point3 {
  std::array<std::uint32_t, kPointWords> words{};
  std::string where;
};
Point3 surface_point(std::uint32_t k, std::uint32_t reads) {
  using V = std::array<float, 3>;
  Random r{hashed(k, 3, 9)};
  const auto side = [&] { return 2 * r.unit() - 1; };
  const auto unit = [&]() -> V {
    for (;;) {
      const V v = {side(), side(), side()};
      if (const float n = std::hypot(v[0], v[1], v[2]); n > 0.1f && n < 1) return {v[0] / n, v[1] / n, v[2] / n};
    }
  };
  const auto dot = [](V a, V b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
  const auto times = [](V a, float s) { return V{a[0] * s, a[1] * s, a[2] * s}; };
  const auto plus = [](V a, V b) { return V{a[0] + b[0], a[1] + b[1], a[2] + b[2]}; };
  const auto made_unit = [&](V v) { return times(v, 1 / std::sqrt(dot(v, v))); };
  const auto across = [&](V v, V n) { return plus(v, times(n, -dot(v, n))); };  // the part of it square to n
  static constexpr float kSizes[] = {1, 0.05f, 10, 1000}, kSteps[] = {0.002f, 0.05f, 0.0001f, 0.7f};
  const float size = kSizes[k % 4], step = size * kSteps[(k / 4) % 4];
  Point3 p;
  std::uint32_t at = 0;
  const auto put = [&](std::initializer_list<float> v) { for (const float x : v) p.words[at++] = bits(x); };
  const auto put3 = [&](V v) { put({v[0], v[1], v[2]}); };
  V flat = unit();
  if (k % 3 == 0) flat = {0, 0, k % 2 ? -1.0f : 1.0f};
  const V x = times(across(unit(), flat), step), y = times(across(unit(), flat), step), bent = k % 3 == 1 ? made_unit(plus(flat, times(unit(), 0.2f))) : flat;
  const V eye = k % 7 == 6 ? made_unit(plus(across(unit(), flat), times(flat, 1e-3f))) : made_unit(plus(flat, times(unit(), 0.9f)));
  const V near = {1e-3f, 2e-3f, 1e-3f};  // not 0 itself: normalize(at.position) is a planet's, and none has a surface at its middle
  const V own = k ? V{side() * size, side() * size, side() * size} : near;
  put3(k ? V{side() * size, side() * size, side() * size} : near), put3(x), put3(y);
  put3(own), put3(x), put3(y);
  const float turn = k % 3 == 1 ? 0.05f : 0;
  put3(bent), put3(times(across(unit(), bent), turn)), put3(times(across(unit(), bent), turn));
  put3(flat), put3(eye);
  p.words[at++] = k % 4 != 3;
  const bool cut = k % 5 == 3;  // on a cut face, which has nothing of the mesh
  p.words[kPointCut] = cut, p.words[kPointInsideGiven] = cut && k % 2;
  if (cut) reads = 0;
  if (reads & 1) {
    const float u = k == 1 ? 1 : k ? 3 * r.unit() - 1 : 0, v = k == 1 ? 1 : k ? 3 * r.unit() - 1 : 0, s = k % 7 == 5 ? 0 : kSteps[(k / 4) % 4];
    put({u, v, side() * s, side() * s, side() * s, side() * s});
  }
  at = kPointUv2;
  if (reads & 2) put({k == 1 ? 1 : r.unit(), k == 1 ? 1 : r.unit(), side() * step, side() * step, side() * step, side() * step});
  at = kPointColor;
  if (reads & 4) put({r.unit(), r.unit(), r.unit(), k % 2 ? 1 : r.unit()});
  at = kPointValue;
  if (reads & 8) put({k ? 10 * side() : 0});
  at = kPointTangent;
  if (reads & 1 && k % 2) {
    put3(made_unit(across(unit(), bent)));
    put({k % 4 == 1 ? 1.0f : -1.0f});
  }
  at = kPointBase;
  put({k ? r.unit() : 0, k ? r.unit() : 0, k ? r.unit() : 0});
  put({k ? 0.01f + 20 * r.unit() : 1});
  p.words[kPointOne] = 1;
  p.where = "at (" + shown(own[0]) + ", " + shown(own[1]) + ", " + shown(own[2]) + ") of a surface's own space";
  if (reads & 1) p.where += ", (u, v) (" + shown(real(p.words[kPointUv])) + ", " + shown(real(p.words[kPointUv + 1])) + ")";
  return p;
}
/// What arrives at point `k`: nothing, all of everything, a sun alone, lamps from before and behind, and all between, with slopes
/// from none to a shadow's edge in one pixel.
std::array<std::uint32_t, kArrivingWords> arriving(std::uint32_t k, std::uint32_t lamps) {
  Random r{hashed(k, 5, 11)};
  std::array<std::uint32_t, kArrivingWords> words{};
  std::uint32_t at = 0;
  const auto put = [&](float v) { words[at++] = bits(v); };
  const std::uint32_t kind = k % 5;  // 0: dark, 1: full light, else between
  const auto slopes = [&] { for (int s = 0; s < 2; ++s) put(kind < 2 || k % 3 == 0 ? 0 : (2 * r.unit() - 1) * (k % 3 == 1 ? 0.02f : 1.0f)); };
  const auto light = [&] {
    const float scale = kind == 0 ? 0 : kind == 1 ? 1 : r.below(4) ? 1000 * r.unit() : 40000;
    for (int c = 0; c < 3; ++c) put(scale * (kind == 1 ? 1 : 0.2f + 0.8f * r.unit()));
  };
  for (std::uint32_t l = 0; l < kMostLamps; ++l) {
    if (l >= lamps) {
      at += kLampWords;
      continue;
    }
    put(kind == 0 ? 0 : kind == 1 ? 1 : r.unit()), slopes();
    put(kind == 1 ? 1 : 2 * r.unit() - 1), slopes();
    light();
    const float z = 2 * r.unit() - 1, a = 6.2831853f * r.unit(), s = std::sqrt(1 - z * z);
    put(s * std::cos(a)), put(s * std::sin(a)), put(z);
  }
  put(kind == 0 ? 0 : kind == 1 ? 1 : 2 * r.unit()), slopes();
  put(kind == 0 ? 0 : kind == 1 ? 1 : r.unit()), slopes();
  light(), light(), light(), light();
  put(kind == 0 ? 0 : kind == 1 ? 1 : 40 * r.unit() * r.unit()), slopes();
  return words;
}
/// A ray that something in space is asked for: from outside its box to a place in it, from inside, past it and along its sides;
/// for the whole of its way in the box or a part; the pixel nothing or wide, the lens closed or open.
struct RayAsked {
  std::array<std::uint32_t, kRayWords> words{};
  std::string where;
};
RayAsked ray_asked(std::uint32_t k, const std::vector<float>& box) {
  Random r{hashed(k, 3, 17)};
  const bool all = box.size() != 6;
  std::array<float, 3> low{-10, -10, -10}, high{10, 10, 10}, from, to;
  if (!all) std::copy_n(box.begin(), 3, low.begin()), std::copy_n(box.begin() + 3, 3, high.begin());
  const bool within = k % 3 == 2;
  for (std::size_t a = 0; a < 3; ++a) {
    const float middle = low[a] + (high[a] - low[a]) / 2, wide = high[a] - low[a];
    to[a] = k ? low[a] + wide * r.unit() : middle;
    from[a] = within ? low[a] + wide * r.unit() : middle + wide * (4 * r.unit() - 2);
  }
  if (k % 7 == 3)  // along an axis
    for (std::size_t a = 0; a < 3; ++a)
      if (a != k % 3) from[a] = to[a];
  std::array<float, 3> way;
  float size = 0;
  for (std::size_t a = 0; a < 3; ++a) way[a] = to[a] - from[a], size += way[a] * way[a];
  size = std::sqrt(size);
  if (!(size > 0)) way = {0, 0, 1}, size = 1;
  float near = 0, far = INFINITY;
  for (std::size_t a = 0; a < 3; ++a) {
    way[a] /= size;
    if (all || way[a] == 0) continue;
    const float x = (low[a] - from[a]) / way[a], y = (high[a] - from[a]) / way[a];
    near = std::max(near, std::min(x, y)), far = std::min(far, std::max(x, y));
  }
  if (k % 4 == 3) {  // what lies before a solid, or behind it
    const float cut = near + (std::isfinite(far) ? far - near : 20.0f) * r.unit();
    (k % 8 == 3 ? far : near) = cut;
  }
  RayAsked o;
  const float pixel = k % 5 == 0 ? 0 : k % 5 == 1 ? 0.2f : 0.002f;
  const float words[] = {from[0], from[1], from[2], way[0], way[1], way[2], near, std::max(near, far), k % 2 ? pixel : 0, k % 2 ? 0 : pixel, k % 6 == 5 ? 0.1f : 0, size, k % 4 ? r.unit() : 0.5f};
  for (std::size_t i = 0; i < std::size(words); ++i) o.words[i] = bits(words[i]);
  o.where = "along a ray from (" + shown(from[0]) + ", " + shown(from[1]) + ", " + shown(from[2]) + ") towards (" + shown(way[0]) + ", " + shown(way[1]) + ", " + shown(way[2]) + "), between the distances " + shown(words[6]) + " and " + shown(words[7]);
  return o;
}
/// A place in a body that what it is made of is asked at: one of `places` (CheckValues), or where there are none any in cubes of
/// several sizes; for the exact line, a pixel or a wide step. `inside`: the time and what holds for the whole body, as the scene gives them.
struct PlaceAsked {
  std::array<std::uint32_t, kInsideWords> words{};
  std::string where;
};
PlaceAsked place_asked(std::uint32_t k, const std::vector<float>& places, const std::vector<float>& inside) {
  Random r{hashed(k, 3, 23)};
  static constexpr float kSizes[] = {1, 0.05f, 10, 1000}, kSteps[] = {0.002f, 0, 0.05f, 0.0001f, 0.7f};
  PlaceAsked o;
  std::array<float, 3> at;
  float depth, size = kSizes[k % 4];
  const std::size_t count = places.size() / 4;
  if (count) {
    std::array<float, 3> low, high;
    low.fill(INFINITY), high.fill(-INFINITY);
    for (std::size_t i = 0; i < 4 * count; ++i)
      if (i % 4 < 3) low[i % 4] = std::min(low[i % 4], places[i]), high[i % 4] = std::max(high[i % 4], places[i]);
    size = std::max({high[0] - low[0], high[1] - low[1], high[2] - low[2]});
    std::copy_n(places.begin() + std::ptrdiff_t(4 * (k % count)), 3, at.begin()), depth = places[4 * (k % count) + 3];
  } else {
    for (float& x : at) x = size * (r.unit() - 0.5f);
    depth = k % 4 == 1 ? 0 : size / 2 * r.unit() * r.unit();
  }
  for (std::size_t a = 0; a < 3; ++a) o.words[kInPlace + a] = bits(at[a]);
  o.words[kInWidth] = bits(size * kSteps[k % 5]), o.words[kInDepth] = bits(depth), o.words[kInOne] = 1;
  std::size_t from = 0;
  for (std::uint32_t c = 0; c < 3; ++c) o.words[kInColor + c] = bits(0.5f);
  for (const auto& f : kInsideFields)
    for (std::uint32_t c = 0; c < f.size; ++c, ++from)
      if (from < inside.size()) o.words[f.word + c] = bits(inside[from]);
  o.where = "at (" + shown(at[0]) + ", " + shown(at[1]) + ", " + shown(at[2]) + ") in a body, " + shown(depth) + " below its skin, after " + shown(real(o.words[kInSeconds])) + " s" + (count ? "" : "; how far the body reaches was not known");
  return o;
}

/// A place that a shape's paint is asked for: in the middle of its box, at its corners, in it and round it; the shape as large as a
/// letter or as the frame, near the scene's middle or far from it, upright, turned or mirrored, seen from so close by that a
/// pixel is nothing of it or so far that it is within one.
struct PlaceOfPaint {
  std::array<std::uint32_t, kPaintWords> words{};
  std::string where;
};
PlaceOfPaint paint_place(std::uint32_t k) {
  Random r{hashed(k, 7, 13)};
  static constexpr float kSides[] = {2, 0.3f, 8, 0.05f, 100}, kSteps[] = {0.003f, 0.05f, 1e-5f, 0.5f, 2};
  static constexpr float kFixed[][2] = {{0.5f, 0.5f}, {0, 0}, {1, 1}, {1, 0}, {0, 1}};
  const float wide = kSides[k % 5], high = k % 3 ? wide * (0.2f + r.unit()) : wide, turn = k % 4 < 2 ? 0 : 6.2831853f * r.unit(), flip = k % 7 == 6 ? -1.0f : 1.0f;
  const float x0 = k % 3 == 0 ? -wide / 2 : 20 * r.unit() - 10, y0 = k % 3 == 0 ? -high / 2 : 10 * r.unit() - 5;
  const float u = k < 5 ? kFixed[k][0] : k % 2 ? r.unit() : 2 * r.unit() - 0.5f, v = k < 5 ? kFixed[k][1] : k % 2 ? r.unit() : 2 * r.unit() - 0.5f;
  const float step = wide * kSteps[(k / 5 + k) % 5], c = std::cos(turn), s = std::sin(turn);
  const std::array<float, 2> x = {flip * step * c, flip * step * s}, y = {step * s, -step * c};
  const float all[kPaintSeed] = {x0 + u * wide, y0 + v * high, x[0], x[1], y[0], y[1], u, v, x[0] / wide, x[1] / high, y[0] / wide, y[1] / high};
  PlaceOfPaint p;
  for (std::size_t i = 0; i < std::size(all); ++i) p.words[i] = bits(all[i]);
  p.where = "at (" + shown(all[0]) + ", " + shown(all[1]) + "), which is (" + shown(u) + ", " + shown(v) + ") of the shape's box, with pixels " + shown(step) + " wide";
  return p;
}
constexpr std::uint32_t kLeastFilm = 360;  // rows of the smallest film

class Shader {
 public:
  /// `whole`: the question it is part of, which has the tables.
  explicit Shader(const wire::CheckT& q, const wire::CheckT* whole = nullptr, std::shared_ptr<bool> absent = std::make_shared<bool>(false))
      : q_(q), whole_(whole ? *whole : q), absent_(std::move(absent)), block_(block_of(q.fields, !q.passes.empty(), q.point)) {
    std::vector<std::uint32_t> words(q.examined.size() / 4);
    std::memcpy(words.data(), q.examined.data(), words.size() * 4);
    Fault why;
    module_ = parse(words, why);
    if (!module_) return;
    given_ = {block_.handles_from(), block_.leaves(), {}, {}};
    for (const EngineModule& m : modules()) given_.engine_files.emplace_back(m.path);
    runner_ = std::make_unique<Runner>(*module_, given_);
    if (block_.repeats) {
      std::vector<std::uint32_t> rule(q.passes.size() / 4);
      std::memcpy(rule.data(), q.passes.data(), rule.size() * 4);
      rule_ = PassRule::open(rule, block_.words, given_, why);
      if (!rule_) runner_ = nullptr;
    }
    // Its resources, by its handles, then the frame.
    frame_ = block_.handles;
    resources_.resize(frame_);
    resources_.push_back({RunTexture{q.width, q.height, 1,
                                     [this](std::uint32_t, std::uint32_t x, std::uint32_t y) {
                                       far_x_ = std::max(far_x_, std::abs(std::int64_t(x) - at_[0]));
                                       far_y_ = std::max(far_y_, std::abs(std::int64_t(y) - at_[1]));
                                       return frame_colour(x, y, colour_);
                                     }},
                          {}});
  }
  explicit operator bool() const { return runner_ != nullptr; }
  bool effect() const { return q_.point == kFrameEffect || q_.point == kFrameFilter; }

  /// The textures and samplers of one moment, for what runs after.
  void give(const wire::CheckValuesT& moment) {
    if (&moment == given_from_ || !runner_) return;
    given_from_ = &moment;
    std::size_t texture = 0, sampler = 0, k = 0;
    for (const auto& f : q_.fields) {
      if (f->type <= kBool) continue;
      RunResource r;
      if (f->type == kSampler) {
        if (sampler < moment.samplers.size()) r.sampler = {moment.samplers[sampler]->smooth, moment.samplers[sampler]->wrap_u, moment.samplers[sampler]->wrap_v};
        ++sampler;
      } else if (grid_axes(f->type)) {
        for (std::uint32_t t = 0; t < kGridTextures; ++t, ++texture)
          resources_[k++].texture = texture < moment.textures.size() ? grid(*moment.textures[texture], std::uint32_t(texture)) : image(std::uint32_t(texture));
        continue;
      } else {
        const wire::CheckTextureT* t = texture < moment.textures.size() ? moment.textures[texture].get() : nullptr;
        r.texture = t && t->maker ? made(*t->maker) : t && t->table && t->table <= whole_.tables.size() ? table(*whole_.tables[t->table - 1]) : image(std::uint32_t(texture));
        ++texture;
      }
      resources_[k++] = std::move(r);
    }
    passes_.clear();
  }

  /// How the passes stand for these numbers at this size, by the author's own rule.
  std::optional<PassExtents> passes_of(const std::vector<std::uint32_t>& words, std::uint32_t width, std::uint32_t height, Fault& why) const {
    return rule_->run(words, width, height, effect() ? float(q_.frame_height / height) : 0.0f, why);
  }

  /// Of a shader with several passes: the numbers it is tried on next, and the picture under it. Null with `why`.
  const std::vector<std::array<std::uint32_t, 2>>* begin(const std::vector<std::uint32_t>& words, std::uint32_t colour, Fault& why) {
    if (!passes_.empty() && words == words_ && colour == colour_) return &extents_.each;
    auto all = passes_of(words, wide_, high_, why);
    if (!all) return nullptr;
    words_ = words, colour_ = colour, extents_ = std::move(*all);
    passes_.assign(extents_.each.size(), {});
    return &extents_.each;
  }
  /// Of a frame shader with several passes: the size of the frame it is tried on, the question's until then.
  void sized(std::uint32_t width, std::uint32_t height) {
    if (width == wide_ && height == high_) return;
    wide_ = width, high_ = height;
    resources_[frame_].texture->width = width, resources_[frame_].texture->height = height;
    passes_.clear();
  }
  /// One texel of a pass, and of those before it what it reads, each once. Throws Enough past `most` steps in all, and Below.
  Outcome pass(std::uint32_t k, std::uint32_t x, std::uint32_t y, std::uint64_t most) {
    most_ = most;
    spent_ = 0;
    Outcome o = one_of(k, x, y);
    o.steps = spent_;
    return o;
  }
  std::uint64_t spent() const { return spent_; }

  /// Its steps are with those of the textures it had made. `x` of what is on a surface, or a shape's paint: which point.
  Outcome at(const std::vector<std::uint32_t>& words, std::uint32_t reach, std::uint32_t x, std::uint32_t y, std::uint32_t colour) {
    std::vector<std::uint32_t> push(block_.leaves());
    if (block_.surface) {
      std::ranges::copy(surface_point(x, q_.reads).words, push.begin());
      if (block_.painted) std::ranges::copy(arriving(x, q_.lamps), push.begin() + kPointWords);
      x = y = 0;
    } else if (block_.space) {
      std::ranges::copy(ray_asked(x, q_.box).words, push.begin());
      push[kRaySeed] = q_.seed;
      x = y = 0;
    } else if (block_.inside) {
      std::ranges::copy(place_asked(x, given_from_ ? given_from_->places : std::vector<float>(), given_from_ ? given_from_->inside : std::vector<float>()).words, push.begin());
      x = y = 0;
    } else if (block_.paint) {
      std::ranges::copy(paint_place(x).words, push.begin());
      push[kPaintSeed] = q_.seed;
      x = y = 0;
    } else {
      push[2] = q_.width;  // the region: the whole
      push[3] = q_.height;
      push[4] = q_.width;
      push[5] = q_.height;
      push[6] = q_.seed;
      push[7] = reach;
    }
    std::copy_n(words.begin(), std::min<std::size_t>(words.size(), block_.words), push.begin() + block_.wrapper_words());
    for (std::uint32_t k = 0; k < block_.handles; ++k) push[block_.handles_from() + 2 * k] = k;
    push[block_.handles_to()] = 0xffffu;
    push[block_.handles_to() + 2] = frame_;
    at_ = {x, y};
    colour_ = colour;
    far_x_ = far_y_ = 0;
    Outcome o = runner_->run(push, {x, y, 0}, resources_, kMostSteps);
    o.steps += std::exchange(*making_, 0);
    return o;
  }
  const wire::CheckValuesT& moment() const { return *given_from_; }
  /// Whether what ran since the last asking read a number of a table that the question does not hold.
  bool absent() const { return std::exchange(*absent_, false); }
  std::int64_t farthest() const { return std::max(far_x_, far_y_); }

 private:
  Outcome one_of(std::uint32_t k, std::uint32_t x, std::uint32_t y) {
    std::vector<RunResource>& with = passes_[k].resources;
    if (with.empty()) {
      with = resources_;
      if (k)  // what the pass before wrote; what its texels lack reads as 0, and as 1 in alpha
        with.push_back({RunTexture{extents_.each[k - 1][0], extents_.each[k - 1][1], 1,
                                   [this, k](std::uint32_t, std::uint32_t u, std::uint32_t v) {
                                     const std::uint64_t at = std::uint64_t(v) << 32 | u;
                                     auto& had = passes_[k - 1].texels;
                                     if (const auto t = had.find(at); t != had.end()) return known(t->second);
                                     const bool before = std::exchange(*absent_, false);
                                     Outcome o = one_of(k - 1, u, v);
                                     const Texel now{stored(o.bits), *absent_};
                                     *absent_ |= before;
                                     if (o.fault) throw Below{*o.fault, k - 1, u, v};
                                     for (const auto& odd : o.odd)
                                       if (odd) throw Below{{odd->at, "returns what is no finite number, from " + odd->what}, k - 1, u, v};
                                     return had.emplace(at, now).first->second.bits;
                                   }},
                        {}});
    }
    std::vector<std::uint32_t> push(block_.leaves());
    const auto both = [](const std::array<std::uint32_t, 2>& e) { return e[0] | e[1] << 16; };
    push[2] = extents_.each[k][0], push[3] = extents_.each[k][1];
    push[kOwnExtent] = both(extents_.each[k]);
    push[kResultExtent] = both({wide_, high_});
    push[kRepeatSeed] = q_.seed;
    push[kBeforeExtent] = k ? both(extents_.each[k - 1]) : effect() ? push[kResultExtent] : 0;
    push[kPassIndex] = k, push[kPassCount] = std::uint32_t(extents_.each.size());
    std::copy_n(words_.begin(), std::min<std::size_t>(words_.size(), block_.words), push.begin() + kRepeatWords);
    for (std::uint32_t h = 0; h < block_.handles; ++h) push[block_.handles_from() + 2 * h] = h;
    push[block_.handles_to()] = 0xffffu;
    push[block_.handles_to() + 2] = frame_;
    push[block_.handles_to() + 4] = k ? frame_ + 1 : frame_;
    if (spent_ > most_ || deep_ == kDeepest) throw Enough{};
    struct Deeper {
      std::uint32_t& n;
      ~Deeper() { --n; }
    } deeper{++deep_};
    Outcome o = runner_->run(push, {x, y, 0}, with, kMostSteps);
    spent_ += o.steps + std::exchange(*making_, 0);
    return o;
  }
  Bits stored(Bits b) const {
    if (effect()) return b;
    for (std::size_t k = std::size_t(1) << q_.format % 3; k < 4; ++k) b[k] = k < 3 ? 0 : q_.format >= 6 ? 1u : bits(1.0f);
    return b;
  }

  // An image: 8 bits a number, whatever the scene's holds.
  static RunTexture image(std::uint32_t which) {
    return {64, 64, 7, [which](std::uint32_t level, std::uint32_t x, std::uint32_t y) {
              Bits o;
              Random r{hashed(x, y, which * 8 + level)};
              for (std::size_t k = 0; k < 4; ++k) o[k] = bits(float(k == 3 && r.below(4) ? 255u : r.below(256)) / 255.0f);
              return o;
            }};
  }
  // A sample of numbers on a grid: any that its least and its greatest leave, and often those themselves.
  static RunTexture grid(const wire::CheckTextureT& t, std::uint32_t which) {
    return {t.width, t.height, 1, [&t, which](std::uint32_t, std::uint32_t x, std::uint32_t y) {
              Bits o{0, 0, 0, bits(1.0f)};
              Random r{hashed(x, y, which + 500)};
              for (std::size_t k = 0; k < std::min<std::size_t>(t.least.size(), 4); ++k) {
                const std::uint32_t pick = r.below(8);
                o[k] = bits(pick == 0 ? t.least[k] : pick == 1 ? t.greatest[k] : t.least[k] + (t.greatest[k] - t.least[k]) * r.unit());
              }
              return o;
            }};
  }
  // A table of the scene's, with its own numbers; past the rows that are here, others of them, and that is told (absent).
  RunTexture table(const wire::CheckTableT& t) const {
    RunTexture r = {t.width, t.height, 1, nullptr};
    r.single = t.single;
    r.texel = [&t, absent = absent_](std::uint32_t, std::uint32_t x, std::uint32_t y) {
      const std::size_t band = std::size_t(std::ranges::upper_bound(t.bands, y) - t.bands.begin()) - 1;
      std::uint32_t row = y - t.bands[band];
      if (row >= t.deep) *absent = true, row = t.deep - 1;
      Bits o{0, 0, 0, bits(1.0f)};
      for (std::size_t k = 0; k < t.parts; ++k) o[k] = bits(t.numbers[((band * t.deep + row) * t.width + x) * t.parts + k]);
      return o;
    };
    return r;
  }
  // A texture another shader makes: that shader, where it is read, once for each texel. What its format lacks reads as 0,
  // and as 1 in alpha.
  RunTexture made(const wire::CheckT& q) {
    auto from = std::make_shared<Shader>(q, &whole_, absent_);
    if (!*from || q.scene.empty()) return {q.width, q.height, 1, [](std::uint32_t, std::uint32_t, std::uint32_t) { return Bits{}; }};
    from->give(*q.scene[0]);
    if (from->rule_) return made_in_passes(q, from);
    auto had = std::make_shared<std::unordered_map<std::uint64_t, Texel>>();
    const std::size_t parts = std::size_t(1) << q.format % 3;
    const std::uint32_t one = q.format >= 6 ? 1u : bits(1.0f);
    return {q.width, q.height, 1, [from, &q, had, parts, one, making = making_, absent = absent_](std::uint32_t, std::uint32_t x, std::uint32_t y) {
              const auto [t, fresh] = had->try_emplace(std::uint64_t(y) << 32 | x);
              if (fresh) {
                const bool before = std::exchange(*absent, false);
                const Outcome o = from->at(q.scene[0]->words, 0, x, y, 0);
                *making += o.steps;
                t->second = {o.bits, *absent};
                *absent = before;
                for (std::size_t k = parts; k < 4; ++k) t->second.bits[k] = k == 3 ? one : 0;
              }
              return from->known(t->second);
            }};
  }

  // By a shader with several passes: its own texels as far as they are not too dear, and any past that, as of an image.
  RunTexture made_in_passes(const wire::CheckT& q, std::shared_ptr<Shader> from) {
    Fault why;
    const auto* all = from->begin(q.scene[0]->words, 0, why);
    const std::uint32_t last = all ? std::uint32_t(all->size()) - 1 : 0;
    const bool whole = q.format >= 6;
    struct Texels {
      std::uint64_t left;
      std::unordered_map<std::uint64_t, Texel> had;
    };
    const auto texels = std::make_shared<Texels>(Texels{all ? kMakerSteps : 0, {}});
    return {q.width, q.height, 1, [from, last, whole, texels, making = making_, absent = absent_](std::uint32_t, std::uint32_t x, std::uint32_t y) {
              std::uint64_t& left = texels->left;
              const auto [t, fresh] = texels->had.try_emplace(std::uint64_t(y) << 32 | x);
              if (!fresh) return from->known(t->second);
              Random r{hashed(x, y, 77)};
              Bits& now = t->second.bits;
              for (std::uint32_t& b : now) b = whole ? r.below(4) : bits(r.unit());
              now = from->stored(now);
              if (!left) return now;
              const bool before = std::exchange(*absent, false);
              try {
                const Outcome o = from->pass(last, x, y, left);
                *making += o.steps;
                left -= std::min(left, o.steps);
                if (!o.fault) now = from->stored(o.bits);
              } catch (const Enough&) {
                *making += std::exchange(left, 0);
              } catch (const Below&) {  // told where that shader is tried itself
              }
              t->second.absent = *absent, *absent |= before;
              return now;
            }};
  }

  // A texel that was worked out, and whether from a number that the question does not hold.
  struct Texel {
    Bits bits{};
    bool absent = false;
  };
  Bits known(const Texel& t) const { return *absent_ |= t.absent, t.bits; }

  const wire::CheckT &q_, &whole_;
  std::shared_ptr<bool> absent_;  // one for all that a try runs
  Block block_;
  std::optional<Module> module_;
  Given given_;
  std::unique_ptr<Runner> runner_;
  std::vector<RunResource> resources_;
  const wire::CheckValuesT* given_from_ = nullptr;
  std::shared_ptr<std::uint64_t> making_ = std::make_shared<std::uint64_t>(0);  // the steps of textures made for this run
  std::uint32_t frame_ = 0, colour_ = 0;
  std::array<std::int64_t, 2> at_{};
  std::int64_t far_x_ = 0, far_y_ = 0;
  // Of several passes, by the pass: what it is given, and the texels of it that were read.
  struct Pass {
    std::vector<RunResource> resources;
    std::unordered_map<std::uint64_t, Texel> texels;
  };
  std::unique_ptr<PassRule> rule_;
  std::uint32_t wide_ = q_.width, high_ = q_.height;
  std::vector<std::uint32_t> words_;
  PassExtents extents_;
  std::vector<Pass> passes_;
  std::uint64_t most_ = 0, spent_ = 0;
  std::uint32_t deep_ = 0;
};

class Check {
 public:
  /// `place`: the question is of where a surface's light is asked (place_wrapper).
  explicit Check(const wire::CheckT& q, bool place = false) : q_(q), shader_(q), out_(std::make_unique<wire::CheckedT>()), random_{q.seed}, place_(place) {}

  std::unique_ptr<wire::CheckedT> run() {
    if (!shader_ || q_.scene.empty()) {
      say({{}, "the check could not read its code"}, "");
      return std::move(out_);
    }
    if (!q_.passes.empty()) {
      in_passes();
      return std::move(out_);
    }
    // The corners and the middle, then anywhere; each on another colour.
    std::vector<std::array<std::uint32_t, 2>> places = {{q_.width / 2, q_.height / 2}, {0, 0}, {q_.width - 1, q_.height - 1}, {q_.width - 1, 0}, {0, q_.height - 1}};
    while (places.size() < 64) places.push_back({random_.below(q_.width), random_.below(q_.height)});
    if (on_surface(q_.point) || space() || paint() || inside())
      for (std::uint32_t k = 0; k < places.size(); ++k) places[k] = {k, 0};
    const bool any = std::any_of(q_.fields.begin(), q_.fields.end(), [](const auto& f) { return f->ranged; });
    // Every moment at a few places before any at more, and the ranges have a part of the steps for themselves. The more moments,
    // the fewer places each: they come with those first that differ most, and share the places among them.
    most_ = any ? kAllSteps / 4 * 3 : kAllSteps;
    constexpr std::uint32_t kFirst = 5, kEach = 40, kTries = 320;
    const std::uint32_t moments = std::uint32_t(q_.scene.size()), each = std::clamp(kTries / moments, kFirst, kEach);
    for (const std::uint32_t from : {0u, kFirst})
      for (std::uint32_t m = 0; m < moments; ++m) {
        const auto& moment = *q_.scene[m];
        shader_.give(moment);
        for (std::uint32_t k = from; k < (from ? each : kFirst); ++k) {
          const std::uint32_t p = m < kTries / kEach || !k ? k : (m * each + k) % std::uint32_t(places.size());
          one(moment.words, moment.reach, places[p], shader_.effect() ? p % 10 : 0, "");
        }
        if (!from && q_.point == kFrameFilter) reach(moment);
      }
    most_ = kAllSteps;
    std::vector<std::uint32_t> words;
    for (std::uint32_t round = 0; any && round < 64; ++round) {
      const auto& moment = *q_.scene[round % q_.scene.size()];
      shader_.give(moment);
      words = moment.words;
      const std::string with = ranged(words, round);
      for (std::uint32_t k = 0; k < 6; ++k) {
        const std::uint32_t p = round * 6 + k;
        one(words, moment.reach, places[p % places.size()], shader_.effect() ? p % 10 : 0, with);
      }
    }
    return std::move(out_);
  }

 private:
  // Every pass at some places and the last at many, for each moment, then for numbers from the ranges; a pixel stands on all
  // that the passes before it did for it, so a share of the steps is held for each. Its count at each size a film is drawn at.
  void in_passes() {
    const bool any = std::any_of(q_.fields.begin(), q_.fields.end(), [](const auto& f) { return f->ranged; });
    // Of many moments the first, which differ most: a round of it is dear.
    const std::uint32_t moments = std::min(std::uint32_t(q_.scene.size()), 12u), rounds = moments + (any ? 16 : 0);
    static constexpr std::uint32_t kPictures[] = {6, 3, 7, 4, 8, 1};
    std::vector<std::uint32_t> words;
    for (std::uint32_t round = 0; round < rounds && out_->messages.size() < 8; ++round) {
      const bool own = round < moments;
      const auto& moment = *q_.scene[round % q_.scene.size()];
      shader_.give(moment);
      words = moment.words;
      const std::string with = own ? "" : ranged(words, round - moments);
      if (!counted(words, with)) continue;
      Fault why;
      const std::uint32_t colour = shader_.effect() ? kPictures[round % std::size(kPictures)] : 0;
      // A rule that holds at every size a film is drawn at may give no passes in a frame as small as this one: a larger one, then.
      const std::vector<std::array<std::uint32_t, 2>>* extents = nullptr;
      for (std::uint32_t height = q_.height; !extents; height = std::min(2 * height, kLeastFilm)) {
        if (shader_.effect()) shader_.sized(std::uint32_t(std::lround(height * double(q_.width) / q_.height)), height);
        extents = shader_.begin(words, colour, why);
        if (!shader_.effect() || height >= kLeastFilm) break;
      }
      if (!extents) {
        say(why, with.empty() ? "" : "with " + with);
        continue;
      }
      std::uint64_t left = (kPassesSteps - std::min(kPassesSteps, out_->steps)) / (rounds - round);
      const std::uint32_t last = std::uint32_t(extents->size()) - 1;
      for (std::uint32_t k = 0; k <= last && left; ++k) {
        const auto [w, h] = (*extents)[k];
        for (std::uint32_t p = 0; p < (k == last ? 24u : 3u) && left; ++p) {
          const std::array<std::uint32_t, 2> at = p ? std::array{random_.below(w), random_.below(h)} : std::array{w / 2, h / 2};
          const std::uint64_t took = at_pass(k, last, at, {w, h}, left, with);
          left -= std::min(left, took);
        }
      }
    }
  }
  std::uint64_t at_pass(std::uint32_t k, std::uint32_t last, std::array<std::uint32_t, 2> p, std::array<std::uint32_t, 2> extent, std::uint64_t most, const std::string& with) {
    const auto where = [&](std::uint32_t pass, std::uint32_t x, std::uint32_t y) {
      return "in pass " + std::to_string(pass) + " of " + std::to_string(last + 1) + ", at " + std::to_string(x) + ", " + std::to_string(y) + (pass == k ? " of " + std::to_string(extent[0]) + " x " + std::to_string(extent[1]) : "") +
             (with.empty() ? "" : ", with " + with);
    };
    try {
      const Outcome o = shader_.pass(k, p[0], p[1], most);
      out_->steps += o.steps;
      ++out_->runs;
      if (!shader_.absent()) judge(o, where(k, p[0], p[1]), shader_.effect() && k == last);
      return o.steps;
    } catch (const Enough&) {
      shader_.absent();
      out_->steps += most;
      return most;
    } catch (const Below& b) {
      if (!shader_.absent()) say(b.fault, where(b.pass, b.x, b.y));
    }
    out_->steps += shader_.spent();
    return std::max<std::uint64_t>(shader_.spent(), 1);
  }
  /// Whether the author's rule gives a count of passes at each size; and what they take in all.
  bool counted(const std::vector<std::uint32_t>& words, const std::string& with) {
    const double shape = double(q_.width) / q_.height;
    for (const std::uint32_t height : {kLeastFilm, 720u, 1080u, 2160u, 4320u}) {
      const std::uint32_t h = shader_.effect() ? height : q_.height, w = shader_.effect() ? std::uint32_t(std::lround(height * shape)) : q_.width;
      Fault why;
      const auto all = shader_.passes_of(words, w, h, why);
      if (!all) return say(why, with.empty() ? "" : "with " + with), false;
      if (h != (shader_.effect() ? 1080 : q_.height)) continue;
      double texels = 0;
      for (const auto& e : all->each) texels += double(e[0]) * e[1];
      constexpr double kFull = 1920.0 * 1080;
      const double each = texels / kFull * double(q_.operations);
      if (each > Work::kAdvised) {
        char took[16];
        std::snprintf(took, sizeof took, "%.2g", each);
        say({{}, "takes up to " + std::string(took) + " operations for each pixel of a 1920 x 1080 frame in its " + std::to_string(all->each.size()) + " passes, " +
                     (each > Work::kMost ? "which no GPU draws in a time worth waiting for" : "with each loop at its limit. What a frame takes is not known from that: it goes by how far the loops do run, often a small part") + "; fewer passes, or smaller ones, take less"},
            with.empty() ? "" : "with " + with, each > Work::kMost);
        if (each > Work::kMost) return false;
      }
      if (!shader_.effect()) break;
    }
    return true;
  }

  // Every ranged field somewhere in its range: all at the low end, all at the high, then each at either or between.
  std::string ranged(std::vector<std::uint32_t>& words, std::uint32_t round) {
    std::string with;
    std::uint32_t at = 0;
    for (const auto& f : q_.fields) {
      if (f->type > kBool) continue;
      const std::uint32_t n = std::uint32_t(f->size) * f->elements;
      for (std::uint32_t k = 0; f->ranged && k < n; ++k) {
        const std::uint32_t pick = round < 2 ? round : random_.below(4);
        const double v = pick == 0 ? f->low : pick == 1 ? f->high : f->low + (f->high - f->low) * double(random_.unit());
        const double whole = std::nearbyint(std::clamp(v, std::ceil(f->low), std::max(std::ceil(f->low), std::floor(f->high))));
        words[at + k] = f->type == kFloat ? bits(float(v)) : f->type == kInt ? std::uint32_t(std::int32_t(whole)) : std::uint32_t(whole);
        if (k < 4) with += (with.empty() ? "" : ", ") + f->name + (n > 1 ? "[" + std::to_string(k) + "]" : "") + " = " + shown(f->type == kFloat ? v : whole);
      }
      at += n;
    }
    return with;
  }

  void one(const std::vector<std::uint32_t>& words, std::uint32_t reach, std::array<std::uint32_t, 2> p, std::uint32_t colour, const std::string& with) {
    if (out_->steps > most_ || out_->messages.size() >= 8) return;
    guessed_ = inside() && shader_.moment().places.empty();
    const Outcome o = shader_.at(words, reach, p[0], p[1], colour);
    out_->steps += o.steps;
    ++out_->runs;
    if (shader_.absent()) return;
    const std::string where = inside() ? place_asked(p[0], shader_.moment().places, shader_.moment().inside).where + (with.empty() ? "" : ", with " + with) : on_surface(q_.point) || space() || paint() ? (space() ? ray_asked(p[0], q_.box).where : paint() ? paint_place(p[0]).where : surface_point(p[0], q_.reads).where) + (with.empty() ? "" : ", with " + with) : "at " + std::string(shader_.effect() ? "pixel " : "texel ") + std::to_string(p[0]) + ", " + std::to_string(p[1]) + " of " + std::to_string(q_.width) + " x " +
                              std::to_string(q_.height) + (shader_.effect() && colour < kColours ? ", on the colour " + colour_text(p, colour) : "") + (with.empty() ? "" : ", with " + with);
    judge(o, where, shader_.effect() || paint());
  }
  bool space() const { return q_.point == kAlongRay; }
  bool inside() const { return q_.point == kMatter; }
  bool paint() const { return q_.point == kPaint; }
  void judge(const Outcome& o, const std::string& where, bool colour) {
    if (o.fault) return say(*o.fault, where);
    for (const auto& odd : o.odd)
      if (odd) return say({odd->at, "returns what is no finite number, from " + odd->what}, where);
    if (!o.stored) return say({{}, "returns nothing"}, where);
    if (place_) {
      if (!(real(o.bits[kSaidLength]) > 0)) say({{}, "says in `place` a normal without a length"}, where);
      else if (!(real(o.bits[kSaidClear]) >= 0)) say({{}, "says in `place` a `clear` of " + shown(real(o.bits[kSaidClear])) + "; it is a length, 0 or more"}, where);
      return;
    }
    if (const float way = real(o.bits[kSaidWay]); inside() && way < 0)
      return say({{}, "says a `way` of " + shown(way) + "; it is how far light goes there before it meets something, 0 for what is opaque"}, where);
    if (const float light = real(o.bits[kSaidLight]); inside() && light < 0)
      return say({{}, "says a `light` of " + shown(light) + "; what is dark sends none, 0"}, where);
    if (const float share = real(o.bits[3]); space() && share < 0)
      return say({{}, share < -1.5f ? "sends light below 0; what is dark lets less through" : "lets a share through that is not between 0, a wall, and 1, nothing there"}, where);
    if (const float alpha = real(o.bits[3]); colour && !(alpha >= -0.002f && alpha <= 1.002f))
      say({{}, "returns an alpha of " + shown(alpha) + "; it is 0 to 1"}, where);
  }
  static std::string colour_text(std::array<std::uint32_t, 2> p, std::uint32_t colour) {
    std::string s = "(";
    for (const std::uint32_t b : frame_colour(p[0], p[1], colour)) s += (s.size() > 1 ? ", " : "") + shown(real(b));
    return s + ")";
  }

  // From the middle of the frame with nothing to stop it: how far it reads.
  void reach(const wire::CheckValuesT& moment) {
    const std::array<std::uint32_t, 2> middle = {q_.width / 2, q_.height / 2};
    const Outcome o = shader_.at(moment.words, 1u << 20, middle[0], middle[1], kColours);
    out_->steps += o.steps;
    if (!shader_.absent() && !o.fault && shader_.farthest() > moment.reach)
      say({{}, "reads a pixel " + std::to_string(shader_.farthest()) + " away, and its reach there is " + std::to_string(moment.reach) + ": what lies further is not read"},
          "in a frame of " + std::to_string(q_.width) + " x " + std::to_string(q_.height));
  }

  void say(const Fault& f, const std::string& where, bool error = true) {
    error = error && !guessed_;
    // The first example of each; a refusal takes the place of the advice on the same.
    const auto same = std::find_if(out_->messages.begin(), out_->messages.end(), [&](const auto& m) {
      return m->line == (f.at.line ? f.at.line : q_.type_line) && m->text.starts_with(f.what.substr(0, f.what.find_first_of("0123456789")));
    });
    if (same != out_->messages.end()) {
      if ((*same)->error || !error) return;
      out_->messages.erase(same);
    }
    auto m = std::make_unique<wire::MessageT>();
    m->error = error;
    m->file = f.at.line ? f.at.file : q_.type_file;
    m->line = f.at.line ? f.at.line : q_.type_line;
    m->text = f.what + (where.empty() ? "" : " (" + where + ")");
    out_->messages.push_back(std::move(m));
  }

  const wire::CheckT& q_;
  Shader shader_;
  std::unique_ptr<wire::CheckedT> out_;
  std::uint64_t most_ = kAllSteps;
  Random random_;
  bool place_ = false;
  bool guessed_ = false;  // asked at a place that no body is known to have: a fault there is one that may never be met
};

}  // namespace

std::unique_ptr<wire::CheckedT> check(const wire::CheckT& q) {
  auto out = Check(q).run();
  if (q.examined_place.empty()) return out;
  wire::CheckT place(q);
  place.examined = std::exchange(place.examined_place, {});
  place.point = kMaterial;  // it is told no light
  auto more = Check(place, true).run();
  out->steps += more->steps, out->runs += more->runs;
  std::ranges::move(more->messages, std::back_inserter(out->messages));
  return out;
}

}  // namespace palladion::shaderc
