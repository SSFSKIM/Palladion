#include "palladion/scene/clouds.h"

#include <algorithm>
#include <cmath>

#include "palladion/scene/hashes.h"

namespace palladion::scene {
namespace {
float mix(float a, float b, float t) { return a + (b - a) * t; }
float unit(float x) { return std::clamp(x, 0.f, 1.f); }
float smooth(float a, float b, float x) {
  const float t = unit((x - a) / (b - a));
  return t * t * (3 - 2 * t);
}

/// What an age makes of a ball.
struct Life {
  float high = 1;            // how much of its way it has come, of that at the age 1; to a little over 1
  float wide = 1;            // how wide it is, of that
  float torn = 0, left = 1;  // how much of it is torn, and how much of its mist is there
  static Life of(float age, const std::array<float, 4>& life) {
    constexpr float kLeast = 1e-3f;  // so that nothing is divided by 0, whatever a row says
    const float born = std::min(life[0], 1 - kLeast), full = std::max(life[1], born + kLeast), frays = std::max(life[2], 1.f), gone = std::max(life[3], frays + kLeast);
    const auto rise = [&](float a) { const float x = 1 - unit((a - born) / (full - born)); return 1 - x * x; };
    const float by = smooth(frays, gone, age), still = 1 - by;
    Life o;
    o.high = rise(age) / rise(1), o.wide = (.4f + .6f * std::pow(o.high, .7f)) * (1 - .4f * by);
    o.torn = std::max(.7f * (1 - smooth(0, .5f, o.high)), smooth(0, .4f, by));
    o.left = smooth(0, .3f, o.high) * still * still * still;
    return o;
  }
};

Cloud made(const Puffs& p, float age) {
  Cloud c;
  c.lump = p.heads, c.billow = p.heads / 8, c.soft = p.edge, c.torn = p.ragged, c.wind = p.wind, c.seed = p.seed;
  if (p.base) c.floor = 0;
  c.balls.reserve(p.all.size());
  std::array<float, 4> last{};
  Life l;
  bool first = true;
  for (const Puffs::Puff& x : p.all) {
    Cloud::Ball b = x.ball;
    if (!(b.radius > 0) || !std::isfinite(b.radius + b.at[0] + b.at[1] + b.at[2] + b.moved[0] + b.moved[1] + b.moved[2])) continue;
    b.flat = std::isfinite(b.flat) ? std::clamp(b.flat, .01f, 100.f) : 1, b.lumps = std::isfinite(b.lumps) ? std::max(b.lumps, 0.f) : 1;
    b.torn = unit(b.torn), b.thin = unit(b.thin), b.sheet = unit(b.sheet);
    if (age != 1 && x.life[3] < std::numeric_limits<float>::infinity()) {
      if (first || x.life != last) l = Life::of(age, x.life), last = x.life, first = false;  // parts of one life mostly follow each other
      const float on = (l.high - 1) * (l.high < 1 ? 1 : x.drawn);
      for (std::size_t k = 0; k < 3; ++k) {
        const float comes = x.rises[k] * on;
        b.at[k] += x.spreads[k] * (l.wide - 1) + comes, b.moved[k] += comes;
      }
      b.radius *= l.wide, b.torn = mix(b.torn, 1, l.torn), b.thin *= l.left;
    }
    if (b.thin > 0 && b.radius > 0 && (!p.base || b.at[2] + b.radius * b.flat > -c.lump)) c.balls.push_back(b);
  }
  return c;
}
void hold(CloudBox& box, const Cloud& c) {
  for (const Cloud::Ball& b : c.balls) {
    const auto [wide, high] = c.reach(b);
    for (std::size_t a = 0; a < 3; ++a) box.low[a] = std::min(box.low[a], b.at[a] - float(a == 2 ? high : wide)), box.high[a] = std::max(box.high[a], b.at[a] + float(a == 2 ? high : wide));
  }
}
}  // namespace

Cloud cloud_of(const Puffs& p, double age, const CloudBox* always) {
  Cloud c = made(p, float(age));
  if (always) c.ages = true, c.low = always->low, c.high = always->high;
  c.hash = cloud_hash(c);
  return c;
}
CloudBox cloud_box(const Puffs& p) {
  constexpr int kAges = 48;
  constexpr float kMost = std::numeric_limits<float>::infinity();
  CloudBox out{{kMost, kMost, kMost}, {-kMost, -kMost, -kMost}};
  for (int k = 1; k < kAges; ++k) hold(out, made(p, 2 * float(k) / float(kAges)));
  for (std::size_t a = 0; a < 3; ++a)
    if (!(out.low[a] <= out.high[a])) out.low[a] = out.high[a] = 0;  // nothing of it, ever
  return out;
}

}  // namespace palladion::scene
