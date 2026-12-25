#include "palladion/scene/clouds.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "palladion/scene/hashes.h"

namespace palladion::scene {
namespace {
constexpr float kPi = std::numbers::pi_v<float>;
struct V {
  float x = 0, y = 0, z = 0;
  V operator+(V b) const { return {x + b.x, y + b.y, z + b.z}; }
  V operator-(V b) const { return {x - b.x, y - b.y, z - b.z}; }
  V operator*(float s) const { return {x * s, y * s, z * s}; }
};
/// Numbers by lot, the same on every machine. Each statement below draws at most once, or in a list, whose order is given.
class Lot {
 public:
  explicit Lot(std::uint64_t seed) : s_(seed * 0x9E3779B97F4A7C15ull + 0x1234567) {
    for (int k = 0; k < 4; ++k) next();
  }
  float operator()(float a, float b) { return a + (b - a) * next(); }

 private:
  float next() {
    s_ ^= s_ >> 12, s_ ^= s_ << 25, s_ ^= s_ >> 27;
    return float((s_ * 0x2545F4914F6CDD1Dull) >> 40) * (1.f / 16777216.f);
  }
  std::uint64_t s_;
};
float mix(float a, float b, float t) { return a + (b - a) * t; }
float unit(float x) { return std::clamp(x, 0.f, 1.f); }

/// What all kinds are built from.
struct Builder {
  Cloud& c;
  Lot lot;
  V across{1, 0, 0}, along{0, 1, 0};  // the axes of the cloud's outline, which is no circle
  float slender = 1;

  void turn(float slender_) {
    const float a = lot(0, 2 * kPi);
    across = {std::cos(a), std::sin(a), 0}, along = {-std::sin(a), std::cos(a), 0}, slender = slender_;
  }
  V round(float angle, float far) const { return (across * std::cos(angle) + along * (std::sin(angle) * slender)) * far; }
  void ball(V at, float radius, float flat = 1, float lumps = 1, float torn = 0, float thin = 1, float sheet = 0) { c.balls.push_back({{at.x, at.y, at.z}, radius, flat, lumps, torn, thin, sheet}); }

  /// A stack of balls that rises from `at` to `top`, and leans, with bulges on it; widest above its middle.
  void turret(V at, float radius, float top, V lean, int bulges, float least) {
    float z = at.z + .25f * radius;
    V side{};
    for (bool last = false; !last;) {
      const float k = unit((z - at.z) / std::max(top - at.z, 1e-6f)), now = radius * (.85f + .3f * std::sin(2.6f * k)) * lot(.85f, 1.1f);
      last = z + now >= top * .97f;
      if (last) z = std::max(at.z + .1f * now, top - now);
      const V middle = V{at.x, at.y, z} + side + lean * (z - at.z);
      ball(middle, now);
      for (int k2 = 0; k2 < bulges; ++k2) {
        const float up = lot(-.15f, 1), a = lot(0, 2 * kPi), level = std::sqrt(std::max(0.f, 1 - up * up)), size = now * lot(least, .55f);
        const V p = middle + V{level * std::cos(a), level * std::sin(a), up} * (now * .85f);
        if (p.z - .6f * size > at.z) ball(p, size);
      }
      const float east = lot(-1, 1), north = lot(-1, 1);
      side = side + V{east, north, 0} * (.22f * now), z += now * lot(.55f, .8f);
    }
  }
};

void fair(Builder& b, float wide, float high) {
  b.turn(b.lot(.55f, .9f));
  const int n = 6 + int(b.lot(0, 4));
  const V lean{b.lot(-.15f, .25f), b.lot(-.1f, .1f), 0};
  for (int k = 0; k < n; ++k) {
    const float angle = 2 * kPi * (float(k) + b.lot(0, 1)) / float(n), far = k == 0 ? .1f : std::sqrt(b.lot(.05f, 1));
    const float radius = wide * b.lot(.13f, .2f) * (1.1f - .35f * far), top = k == 0 ? high : high * b.lot(.45f, .95f) * (1 - .45f * far * far);
    b.turret(b.round(angle, far * (.5f * wide - radius)), std::min(radius, .55f * top + .1f * radius), top, lean, 5, .3f);
  }
  for (int k = 0; k < 5; ++k) {  // torn bits beside it
    const float angle = b.lot(0, 2 * kPi), radius = wide * b.lot(.03f, .07f), far = .5f * wide * b.lot(.95f, 1.15f), up = high * b.lot(.1f, .4f);
    b.ball(b.round(angle, far) + V{0, 0, up}, radius, .6f, 1, 1, .1f);
  }
}

void towering(Builder& b, float wide, float high, V lean, float slim) {
  b.turn(b.lot(.6f, .9f));
  lean = lean + V{b.lot(-.12f, .12f), b.lot(-.08f, .08f), 0};
  constexpr int kTurrets = 13, kFeet = 16;
  for (int k = 0; k < kTurrets; ++k) {  // the tallest about its middle
    const float angle = 2.39996f * float(k) + b.lot(0, .7f), far = std::sqrt(float(k) / float(kTurrets)) * b.lot(.85f, 1.1f);
    const float radius = wide * mix(.19f, .10f, far) * b.lot(.85f, 1.2f), top = high * (k == 0 ? 1 : b.lot(.5f, .95f) * (1 - .72f * std::pow(far, 1.2f)));
    b.turret(b.round(angle, far * slim * (.5f * wide - .8f * radius)), std::min(radius, .7f * top), top, lean, 8, .2f);
  }
  for (int k = 0; k < kFeet; ++k) {  // a foot wider than what stands on it: low, flat, ragged at its rim
    const float angle = 2 * kPi * (float(k) + b.lot(0, .8f)) / float(kFeet), far = b.lot(.26f, .46f), radius = wide * b.lot(.09f, .15f) * (1.25f - far);
    const float up = .05f * high * b.lot(.2f, .6f), flat = b.lot(.4f, .7f), torn = b.lot(0, .55f);
    b.ball(b.round(angle, far * wide) + V{0, 0, up}, radius, flat, 1, torn);
  }
}

void storm(Builder& b, float wide, float high, std::array<float, 2> way) {
  const V wind{way[0], way[1], 0}, side{way[1], -way[0], 0};
  towering(b, wide, high * .97f, wind * .12f, .85f);
  Lot& lot = b.lot;
  const V head = wind * (.12f * high);  // where the tower goes through its sheet
  for (int k = 0; k < 5; ++k) {         // and still pushes up: a dome above it
    const float radius = wide * lot(.09f, .15f), x = lot(-.1f, .1f), y = lot(-.1f, .1f), up = lot(.98f, 1.05f);
    b.ball(head + V{x * wide, y * wide, high * up - .6f * radius}, radius);
  }
  const float length = wide * lot(1.3f, 1.9f), fan = lot(.3f, .5f), wave = lot(0, 2 * kPi);
  constexpr int kRim = 34, kSheet = 150, kBags = 46;
  for (int k = 0; k < 2 * kRim; ++k) {  // against the wind and to its sides the sheet has a thick, lumpy rim
    const float t = kPi * (.45f + 1.1f * (float(k / 2) + lot(0, 1)) / float(kRim)), far = wide * lot(.24f, .42f) * (1 + .15f * std::sin(3 * t + wave));
    const float radius = wide * lot(.05f, .1f), up = lot(.9f, .945f), flat = lot(.4f, .65f);
    b.ball(head + wind * (std::cos(t) * far * .8f) + side * ((k & 1 ? -1.15f : 1.15f) * std::sin(t) * far) + V{0, 0, high * up}, radius, flat, .9f, 0, .9f);
  }
  for (int k = 0; k < kSheet; ++k) {  // down the wind it grows thinner and smoother, and ends in threads
    const float on = float(k) / float(kSheet - 1), over = 2 * std::fmod(float(k) * .618034f + lot(0, .1f), 1.f) - 1, thick = std::sqrt(on);
    const float radius = wide * mix(.15f, .10f, on) * lot(.85f, 1.2f), tall = high * mix(.05f, .01f, thick) * lot(.8f, 1.15f);
    const float broad = wide * (.34f + fan * on) - .7f * radius, reach = 1 - .45f * over * over;
    const float up = high * (.955f + .02f * on) - tall * lot(1, 1.1f);
    b.ball(head + wind * (length * on * reach - .1f * wide) + side * (over * broad) + V{0, 0, up}, radius, tall / radius, mix(.6f, .25f, unit(3 * on)), mix(0, .9f, unit(1.4f * on + .5f * (std::abs(over) - .6f))),
           mix(.8f, .06f, thick), unit(4 * on));
  }
  for (int k = 0; k < kBags; ++k) {  // under it hang bags
    const float on = lot(.05f, .55f), over = lot(-.8f, .8f), radius = wide * lot(.025f, .05f) * (1 - .5f * on);
    b.ball(head + wind * (length * on) + side * (over * wide * (.3f + fan * on)) + V{0, 0, high * (.955f - mix(.095f, .03f, std::sqrt(on)))}, radius, .9f, .4f, .1f, mix(.6f, .15f, on));
  }
}
}  // namespace

NamedCloud named_cloud(const CloudWords& w) {
  NamedCloud out;
  Cloud& c = out.cloud;
  Builder b{c, Lot(std::uint64_t(w.seed) * 16 + std::uint64_t(w.kind))};
  c.floor = 0, c.torn = .8f, c.wind = w.wind;
  for (float& x : c.seed) x = b.lot(0, 1);
  // Of its width; and of a billow, an optical depth. The denser, the harder and whiter are the smallest heads: light goes in
  // for about six before it is thrown any way, and what is thinner than that it goes through.
  float lump = .1f, depth = 36;
  switch (w.kind) {
    case CloudWords::Kind::Fair: fair(b, w.width, w.height), lump = .16f, depth = 48; break;
    case CloudWords::Kind::Towering: towering(b, w.width, w.height, {}, 1); break;
    case CloudWords::Kind::Storm: storm(b, w.width, w.height, w.wind), depth = 28; break;
  }
  c.lump = lump * w.width, c.billow = c.lump / 5, out.amount = depth / c.billow;
  c.hash = cloud_hash(c);
  return out;
}

}  // namespace palladion::scene
