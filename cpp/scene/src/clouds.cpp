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
float smooth(float a, float b, float x) {
  const float t = unit((x - a) / (b - a));
  return t * t * (3 - 2 * t);
}

/// What an age makes of a part of the cloud, which lives its own time: born late or soon, it rises more and more slowly until
/// some time after the cloud is full grown, and then frays away. At age 1 each is as the words have it.
struct Life {
  float high = 1;            // how high it has come, of what it is at 1; to a little over 1
  float wide = 1;            // the same for how wide its heads are
  float torn = 0, left = 1;  // how much of it is torn, and how much of its mist is there
  static Life of(float age, float born, float full, float frays, float gone) {
    const auto rise = [&](float a) { const float x = 1 - unit((a - born) / (full - born)); return 1 - x * x; };
    const float gone_by = smooth(frays, gone, age);
    Life o;
    o.high = rise(age) / rise(1), o.wide = (.4f + .6f * std::pow(o.high, .7f)) * (1 - .4f * gone_by);
    o.torn = std::max(.7f * (1 - smooth(0, .5f, o.high)), smooth(0, .4f, gone_by));
    const float still = 1 - gone_by;
    o.left = smooth(0, .3f, o.high) * still * still * still;
    return o;
  }
};

/// What all kinds are built from.
struct Builder {
  Cloud& c;
  Lot lot;
  Lot lives;      // for when each part comes and goes: apart from the other, which says what the cloud is
  float age = 1;
  V across{1, 0, 0}, along{0, 1, 0};  // the axes of the cloud's outline, which is no circle
  float slender = 1;

  void turn(float slender_) {
    const float a = lot(0, 2 * kPi);
    across = {std::cos(a), std::sin(a), 0}, along = {-std::sin(a), std::cos(a), 0}, slender = slender_;
  }
  V round(float angle, float far) const { return (across * std::cos(angle) + along * (std::sin(angle) * slender)) * far; }
  void ball(V at, float radius, float flat = 1, float lumps = 1, float torn = 0, float thin = 1, float sheet = 0, V moved = {}) {
    if (thin > 0 && radius > 0 && at.z + radius * flat > c.floor - c.lump) c.balls.push_back({{at.x, at.y, at.z}, radius, flat, lumps, torn, thin, sheet, {moved.x, moved.y, moved.z}});
  }
  /// The same with what its part's life makes of it.
  void ball(const Life& l, V at, float radius, float flat = 1, float lumps = 1, float torn = 0, float thin = 1, float sheet = 0, V moved = {}) {
    ball(at, radius * l.wide, flat, lumps, mix(torn, 1, l.torn), thin * l.left, sheet, moved);
  }
  /// Between these ages a part is born, and it frays away between some of the last.
  Life life(float soonest, float latest) {
    const float born = lives(soonest, latest), full = lives(1.05f, 1.35f), frays = lives(1.05f, 1.45f), lasts = lives(.4f, .55f);
    return Life::of(age, born, full, frays, frays + lasts);
  }

  /// Torn bits beside it, in small crowds, most of them low: what has come off it and is going.
  void shreds(int many, float wide, float high, float least, float most) {
    V at{};
    for (int k = 0; k < many; ++k) {
      const bool next = k % 3 == 0;
      const float angle = lot(0, 2 * kPi), far = .5f * wide * lot(1, 1.2f), up = high * lot(.05f, .6f), east = lot(-1, 1), north = lot(-1, 1), radius = wide * lot(least, most);
      if (next) at = round(angle, far) + V{0, 0, up};
      const float thin = lot(.12f, .4f);
      ball(life(.4f, .8f), next ? at : at + V{east, north, .3f * east} * (2.2f * most * wide), radius, .55f, 1, 1, thin);
    }
  }
  /// A stack of balls that rises from `at` to `top`, and leans, with bulges on it; its head is round and a little wider than what bears it.
  /// Younger, it is as far below as its head still has to come, and stands in the base; older, it is drawn out.
  void turret(V at, float radius, float top, V lean, int bulges, float least, const Life& l) {
    constexpr float kMostHigh = 24;  // balls on each other, which a tower four times as high as wide has
    const auto up = [&](float z) { return (l.high - 1) * top * (l.high < 1 ? 1 : (z - at.z) / std::max(top - at.z, 1e-6f)); };
    float z = at.z + .25f * radius;
    V side{};
    for (bool last = false; !last;) {
      const float k = unit((z - at.z) / std::max(top - at.z, 1e-6f)), now = radius * (1.16f - .3f * k) * lot(.82f, 1.15f);
      last = z + now >= top * .97f;
      if (last) z = std::max(at.z + .1f * now, top - now);
      const V middle = V{at.x, at.y, z} + side + lean * (z - at.z), moved = (V{0, 0, 1} + lean) * up(z), stands = V{at.x, at.y, z} + side * l.wide + lean * (z - at.z) + moved;
      ball(l, stands, now, 1, 1, 0, 1, 0, moved);
      for (int k2 = 0; k2 < bulges; ++k2) {
        const float rises = lot(-.15f, 1), a = lot(0, 2 * kPi), level = std::sqrt(std::max(0.f, 1 - rises * rises)), size = now * lot(least, .55f);
        const V out = V{level * std::cos(a), level * std::sin(a), rises} * (now * .85f);
        if (middle.z + out.z - .6f * size > at.z) ball(l, stands + out * l.wide, size, 1, 1, 0, 1, 0, moved);
      }
      const float east = lot(-1, 1), north = lot(-1, 1);
      side = side + V{east, north, 0} * (.22f * now), z += std::max(now * lot(.55f, .8f), (top - at.z) / kMostHigh);
    }
  }
};

void fair(Builder& b, float wide, float high) {
  b.turn(b.lot(.5f, .8f));
  const V lean{b.lot(-.15f, .25f), b.lot(-.1f, .1f), 0};
  // Two or three heads side by side, one the highest, on a low bank of many smaller ones that ends in thin rims.
  constexpr int kHeads = 3, kBank = 13;
  const float first = b.lot(-.12f, .12f), hand = b.lot(0, 1) < .5f ? -1.f : 1.f;
  for (int k = 0; k < kHeads + kBank; ++k) {
    const bool head = k < kHeads;
    const float by_lot = b.lot(-1, 1), among = (float(k - kHeads) + .5f) / float(kBank);
    const float angle = 2.39996f * float(k) + .4f * by_lot, far = head ? 0 : std::sqrt(among);
    const float radius = wide * (head ? .15f - .015f * float(k) : mix(.13f, .075f, far)) * b.lot(.85f, 1.15f);
    const float top = high * (k == 0 ? 1 : head ? b.lot(.55f, .9f) : b.lot(.35f, .7f) * (1 - .6f * far * far));
    const V at = head ? b.across * (hand * wide * (first + (k == 0 ? 0 : k == 1 ? .21f : -.24f) + .04f * by_lot)) + b.along * (wide * .05f * by_lot) : b.round(angle, far * (.5f * wide - radius));
    b.turret(at, std::min(radius, .55f * top + .1f * radius), top, lean, 6, .25f, k == 0 ? b.life(0, .05f) : b.life(.05f, .5f));
  }
  b.shreds(12, wide, high, .02f, .06f);
}

/// The life of its tallest turret.
Life towering(Builder& b, float wide, float high, V lean, float slim) {
  b.turn(b.lot(.6f, .9f));
  lean = lean + V{b.lot(-.12f, .12f), b.lot(-.08f, .08f), 0};
  constexpr int kTowers = 3, kTurrets = 14, kFeet = 14;
  const Life tallest = b.life(.1f, .15f);
  // Three towers, each lower than the one before and apart from it, out of a crowd of turrets that comes half as high.
  const float first = b.lot(0, 2 * kPi), hand = b.lot(0, 1) < .5f ? -1.f : 1.f;
  for (int k = 0; k < kTurrets; ++k) {
    const float among = float(k - kTowers) / float(kTurrets - kTowers), by_lot = b.lot(-1, 1);
    const float angle = k < kTowers ? first + hand * (2.2f * float(k) + .4f * by_lot) : 2.39996f * float(k) + .35f * by_lot;
    const float far = k == 0 ? b.lot(.1f, .3f) : k < kTowers ? b.lot(.5f, .8f) : std::sqrt(among) * b.lot(.85f, 1.1f);
    const float radius = wide * (k < kTowers ? .2f - .02f * float(k) : mix(.19f, .11f, far)) * b.lot(.88f, 1.14f);
    const float top = high * (k == 0 ? 1 : k == 1 ? b.lot(.62f, .88f) : k == 2 ? b.lot(.45f, .72f) : b.lot(.3f, .62f) * (1 - .45f * far * far));
    b.turret(b.round(angle, far * slim * (.5f * wide - .8f * radius)), std::min(radius, .7f * top), top, lean, 8, .2f, k == 0 ? tallest : b.life(0, .5f));
  }
  for (int k = 0; k < kFeet; ++k) {  // its foot is flat, and ragged at the rim
    const float angle = 2 * kPi * (float(k) + b.lot(0, .8f)) / float(kFeet), far = b.lot(.2f, .4f), radius = wide * b.lot(.09f, .14f);
    const float up = .05f * high * b.lot(.2f, 1), flat = b.lot(.5f, .8f), torn = b.lot(0, .55f);
    b.ball(b.life(0, .4f), b.round(angle, far * wide) + V{0, 0, up}, radius, flat, 1, torn);
  }
  b.shreds(10, wide, .5f * high, .012f, .035f);
  return tallest;
}

void storm(Builder& b, float wide, float high, std::array<float, 2> way) {
  const V wind{way[0], way[1], 0}, side{way[1], -way[0], 0};
  const Life tower = towering(b, wide, high * .97f, wind * .12f, .85f);
  // Its sheet begins where the tower has come so high, and spreads for as long as there is any of it.
  const Life ice = Life::of(b.age, .45f, 1.6f, 1.5f, 2);
  const float on_way = ice.high;
  Lot& lot = b.lot;
  const V head = wind * (.12f * high), risen = (V{0, 0, 1} + wind * .12f) * ((tower.high - 1) * high);  // where the tower goes through its sheet
  for (int k = 0; k < 5; ++k) {         // and still pushes up: a dome above it
    const float radius = wide * lot(.09f, .15f), x = lot(-.1f, .1f), y = lot(-.1f, .1f), up = lot(.98f, 1.05f);
    b.ball(tower, head + V{x * wide, y * wide, high * up - .6f * radius} + risen, radius, 1, 1, 0, 1, 0, risen);
  }
  const float length = wide * lot(1.1f, 1.6f), fan = lot(.55f, .85f), wave = lot(0, 2 * kPi);
  constexpr int kRim = 34, kSheet = 187, kFlare = 30;
  // Half as thick as this at each place down the wind: a wedge, thickest at the tower, flat above.
  const float deep = high * lot(.075f, .105f);
  const auto half = [&](float on) { return mix(deep, .012f * high, std::pow(on, .7f)); };
  constexpr float kTop = .975f;
  for (int k = 0; k < kFlare; ++k) {  // the tower opens into it on all sides
    const float t = 2.39996f * float(k) + lot(-.3f, .3f), far = std::sqrt((float(k) + .5f) / float(kFlare)), radius = wide * lot(.07f, .12f);
    const V out = V{std::cos(t), std::sin(t), 0} * (wide * mix(.08f, .3f, far));
    b.ball(ice, head + out * on_way + V{0, 0, high * mix(.76f, .91f, far) - .4f * radius}, radius, lot(.7f, .9f), 1, 0, 1, 0, out * (on_way - 1));
  }
  for (int k = 0; k < 2 * kRim; ++k) {  // against the wind and to its sides the sheet has a thick, lumpy rim
    const float t = kPi * (.45f + 1.1f * (float(k / 2) + lot(0, 1)) / float(kRim)), far = wide * lot(.28f, .5f) * (1 + .15f * std::sin(3 * t + wave));
    const float radius = wide * lot(.05f, .1f), up = lot(.9f, .945f), flat = lot(.4f, .65f);
    const V out = wind * (std::cos(t) * far * .8f) + side * ((k & 1 ? -1.15f : 1.15f) * std::sin(t) * far);
    b.ball(ice, head + out * on_way + V{0, 0, high * up}, radius, flat, .9f, 0, .9f, 0, out * (on_way - 1));
  }
  // Down the wind it grows thinner and smoother, spreads and bends, and ends in threads of uneven length.
  constexpr int kStrands = 11;
  std::array<float, kStrands> reach{}, bend{};
  for (int k = 0; k < kStrands; ++k) {
    const float over = 2 * float(k) / float(kStrands - 1) - 1;
    reach[std::size_t(k)] = (1 - .4f * over * over) * lot(.6f, 1.1f), bend[std::size_t(k)] = .12f * wide * lot(-1, 1);
  }
  const float turns = .25f * wide * lot(-1, 1);
  for (int k = 0; k < kSheet; ++k) {
    const std::size_t of = std::size_t(k * 7 % kStrands);
    const float on = float(k) / float(kSheet - 1), over = std::clamp(2 * (float(of) + lot(-.4f, .4f)) / float(kStrands - 1) - 1, -1.f, 1.f);
    const float radius = wide * mix(.17f, .09f, on) * lot(.85f, 1.2f), tall = half(on) * (1 - .5f * over * over) * lot(.85f, 1.1f);
    const float broad = wide * (.34f + fan * on) - .7f * radius;
    const float up = high * (kTop + .01f * on) - tall * lot(1, 1.08f);
    const V out = wind * (length * on * reach[of]) + side * (over * broad + (turns + bend[of]) * on * on);
    b.ball(ice, head + out * on_way + wind * (-.1f * wide) + V{0, 0, up}, radius, tall / radius, mix(.7f, .3f, unit(2 * on)), mix(0, .95f, unit(1.3f * on + .5f * (std::abs(over) - .6f))),
           .8f * std::pow(1 - .93f * on, 1.6f), unit(2.5f * on), out * (on_way - 1));
  }
}
}  // namespace

namespace {
NamedCloud made(const CloudWords& w, float age) {
  NamedCloud out;
  Cloud& c = out.cloud;
  const std::uint64_t which = std::uint64_t(w.seed) * 16 + std::uint64_t(w.kind);
  Builder b{c, Lot(which), Lot(which ^ 0x6c69766573ull), age};
  c.floor = 0, c.torn = .8f, c.wind = w.wind;
  for (float& x : c.seed) x = b.lot(0, 1);
  // Of its width. Through a droplet's cloud one sees some twenty metres: that is much of a heap a kilometre wide, whose edges
  // are soft and whose small heads the light goes through, and nothing of a mountain of cloud, which looks hard and white.
  const bool fair_one = w.kind == CloudWords::Kind::Cumulus;
  c.lump = (fair_one ? .16f : .1f) * w.width, c.billow = c.lump / 8, c.soft = (fair_one ? .07f : .05f) * c.lump;
  out.amount = (fair_one ? 400.f : w.kind == CloudWords::Kind::Congestus ? 1000.f : 1400.f) / w.width;
  switch (w.kind) {
    case CloudWords::Kind::Cumulus: fair(b, w.width, w.height); break;
    case CloudWords::Kind::Congestus: towering(b, w.width, w.height, {}, 1); break;
    case CloudWords::Kind::Cumulonimbus: storm(b, w.width, w.height, w.wind); break;
  }
  return out;
}
}  // namespace

NamedCloud named_cloud(const CloudWords& w) {
  NamedCloud out = made(w, 1);
  out.cloud.hash = cloud_hash(out.cloud);
  return out;
}
NamedCloud named_cloud(const CloudWords& w, double age, const CloudBox& of_all_ages) {
  NamedCloud out;
  if (age > 0 && age < 2) out = made(w, float(age));
  out.cloud.ages = true, out.cloud.low = of_all_ages.low, out.cloud.high = of_all_ages.high;
  out.cloud.hash = cloud_hash(out.cloud);
  return out;
}
CloudBox cloud_box(const CloudWords& w) {
  constexpr int kAges = 48;
  constexpr float kMost = std::numeric_limits<float>::infinity();
  CloudBox out{{kMost, kMost, kMost}, {-kMost, -kMost, -kMost}};
  for (int k = 1; k < kAges; ++k) {
    const Cloud c = made(w, 2 * float(k) / float(kAges)).cloud;
    for (const Cloud::Ball& b : c.balls) {
      const auto [wide, high] = c.reach(b);
      for (std::size_t a = 0; a < 3; ++a) out.low[a] = std::min(out.low[a], b.at[a] - float(a == 2 ? high : wide)), out.high[a] = std::max(out.high[a], b.at[a] + float(a == 2 ? high : wide));
    }
  }
  return out;
}

}  // namespace palladion::scene
