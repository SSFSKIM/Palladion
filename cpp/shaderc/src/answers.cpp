#include "palladion/shaderc/answers.h"

#include <algorithm>
#include <bit>
#include <cmath>

#include "shader_run.h"

namespace palladion::shaderc {
namespace {

using Record = std::array<std::uint32_t, 4>;
using Three = std::array<float, 3>;

float of_bits(std::uint32_t w, int from, std::uint32_t most) { return float(w >> from & most) / float(most); }

/// A record as Material and Answer pack it (palladion.shader, unpackMaterial).
struct Unpacked {
  bool alone = false, shown = false;
  Three base{}, light{};
  float metal = 0, rough = 1, opacity = 1;
};
Unpacked unpacked(const Record& w) {
  Unpacked o;
  o.alone = w[0] >> 31, o.shown = w[0] >> 30 == 3;
  if (o.alone) {
    for (std::size_t c = 0; c < 3; ++c) o.light[c] = real(w[c + 1]);
    if (w[0] >> 29 & 1) o.opacity = of_bits(w[0], 0, 0xffff);
    return o;
  }
  for (int c = 0; c < 3; ++c) {
    const float b = of_bits(w[0], 10 * c, 1023);
    o.base[std::size_t(c)] = b * b;
    o.light[std::size_t(c)] = std::ldexp(float(w[2] >> 9 * c & 511), int(w[2] >> 27) - 24);
  }
  o.metal = of_bits(w[1], 0, 255), o.rough = of_bits(w[1], 8, 255);
  if (w[3] >> 31) o.opacity = w[0] >> 30 & 1 ? of_bits(w[3], 24, 127) : of_bits(w[3], 0, 0xffff);
  return o;
}

/// The way in which u rises, and the hand on which v does (palladion.shader, MaterialPoint): the triangle's, by how (u, v) changes along it.
/// A hand of 0 where that says no way.
std::array<float, 4> tangent_of(const SurfaceAt& p) {
  const float turn = p.uv_x[0] * p.uv_y[1] - p.uv_x[1] * p.uv_y[0];
  if (!(turn != 0)) return {};
  Three u, v;
  float along = 0, size = 0;
  for (std::size_t c = 0; c < 3; ++c) {
    u[c] = (p.x[c] * p.uv_y[1] - p.y[c] * p.uv_x[1]) / turn, v[c] = (p.y[c] * p.uv_x[0] - p.x[c] * p.uv_y[0]) / turn;
    along += p.normal[c] * u[c];
  }
  for (std::size_t c = 0; c < 3; ++c) u[c] -= p.normal[c] * along, size += u[c] * u[c];
  if (!(size > 0) || !std::isfinite(size)) return {};
  for (float& c : u) c /= std::sqrt(size);
  // On the side that the front faces.
  const float hand = (p.normal[1] * u[2] - p.normal[2] * u[1]) * v[0] + (p.normal[2] * u[0] - p.normal[0] * u[2]) * v[1] + (p.normal[0] * u[1] - p.normal[1] * u[0]) * v[2];
  return {u[0], u[1], u[2], (hand < 0) == p.front ? -1.f : 1.f};
}

std::array<std::uint32_t, kPointWords + kArrivingWords> words_of(const SurfaceAt& p) {
  std::array<std::uint32_t, kPointWords + kArrivingWords> out{};
  std::uint32_t at = 0;
  const auto put = [&](const auto& v) { for (const float x : v) out[at++] = bits(x); };
  put(p.position), put(p.x), put(p.y), put(p.own), put(p.own_x), put(p.own_y);
  put(p.normal), put(Three{}), put(Three{}), put(p.normal), put(p.normal);  // the shaded normal, how it changes, the triangle's, the way to the eye
  out[at++] = p.front;
  put(p.uv), put(p.uv_x), put(p.uv_y), put(p.uv2), put(p.uv2_x), put(p.uv2_y), put(p.color), put(p.color_x), put(p.color_y);
  put(std::array{p.value, p.value_x, p.value_y}), put(tangent_of(p));
  static_assert(kPointTangent + 4 == kPointBase);
  put(p.base);
  out[at++] = bits(p.frame);
  out[kPointOne] = 1;
  return out;
}

constexpr float kWhite = 1000;  // cd/m2: what a white matte thing sends in the sun

/// `much` of white light at a point, 0 to 1, from square on: as much from each part of it that the shader looks at. A share of 0 is the dark.
void arrive(std::span<std::uint32_t> words, const Three& normal, float much, std::uint32_t lamps, std::uint32_t reads) {
  const auto uses = [&](std::uint32_t part) { return (reads >> (kUsesFrom + part) & 1) != 0; };
  enum : std::uint32_t { Together, Open, Around, Rest };
  const float white = kWhite / float(std::max(lamps + uses(Around) + uses(Rest), 1u));
  std::uint32_t at = 0;
  const auto put = [&](std::initializer_list<float> v) { for (const float x : v) words[at++] = bits(x); };
  for (std::uint32_t l = 0; l < kMostLamps; ++l) {
    const bool lit = l < lamps;
    // What arrives says how much, and in the dark there is no lamp at all: whatever of its words a shader goes by, what it answers there is its own.
    put({lit ? much : 0, 0, 0}), put({lit && much > 0 ? 1.f : 0.f, 0, 0});
    for (int c = 0; c < 3; ++c) put({lit && much > 0 ? white : 0});
    for (const float n : normal) put({n});
  }
  const float all = white * much, bare = much > 0 ? white : 0;
  put({much, 0, 0}), put({1, 0, 0}), put({all, all, all}), put({all, all, all}), put({0, 0, 0}), put({bare, bare, bare}), put({0, 0, 0});
}

}  // namespace

void surface_answers(const wire::CheckT& q, const SceneGives& scene, std::span<const SurfaceAt> points, std::span<SurfaceSaid> said) {
  ShaderRun shader(q, &scene);
  if (!shader || q.scene.empty() || !on_surface(q.point)) return;
  const std::vector<std::uint32_t>& numbers = q.scene[0]->words;
  shader.give(*q.scene[0]);
  for (std::size_t i = 0; i < points.size(); ++i) {
    SurfaceSaid& to = said[i];
    to = {};
    shader.allow(kSceneSteps);  // for all that it is asked here
    struct Told {
      const ShaderRun& shader;
      std::uint64_t& steps;
      ~Told() { steps = kSceneSteps - shader.left(); }
    } told{shader, to.steps};
    auto front = words_of(points[i]);
    const auto run = [&]() -> std::optional<Unpacked> {
      Outcome o;
      try {
        o = shader.on(front, numbers);
      } catch (const Unknown&) {
        return std::nullopt;
      }
      if (o.fault || !o.stored) return std::nullopt;
      const Unpacked u = unpacked(o.bits);
      if (!std::ranges::all_of(u.light, [](float v) { return std::isfinite(v); })) return std::nullopt;
      return u;
    };
    if (q.point == kMaterial) {
      const auto u = run();
      if (!u) continue;
      to.known = true, to.glow = u->light, to.rough = u->rough, to.opacity = u->opacity, to.metal = u->alone ? 0 : u->metal;
      for (std::size_t c = 0; c < 3 && !u->alone; ++c) to.matte[c] = u->base[c] * (1 - u->metal), to.mirror[c] = u->base[c] * u->metal + .04f * (1 - u->metal);
      continue;
    }
    // A painted surface has no matte colour: it answers how much light arrives with any colour. What others get of it is reckoned as from a
    // matte one, so many times the light that comes to it, and it is given the one that says best what it answers to white light, from
    // little to all. A colour that it shows is shown whatever the light is: of those the mean, each by its light, so that a flat one is
    // itself, and the shade's own colour, which a drawing has in the dark too, lights nothing there. Of an answer that is light, how much it
    // grows with what comes, and what is there in the dark is its own.
    constexpr int kAmounts = 4;
    std::array<std::optional<Unpacked>, kAmounts + 1> answers;
    const std::span arriving = std::span(front).subspan(kPointWords);
    bool all = true;
    for (int k = kAmounts; k >= 0 && all; --k) {
      if (k == 0 && answers[kAmounts]->shown) break;
      arrive(arriving, points[i].normal, float(k) / kAmounts, q.lamps, q.reads);
      answers[std::size_t(k)] = run();
      if (k == 0 && !answers[0]) answers[0] = Unpacked{};  // it divides by a light that isn't there: nothing is known to be its own
      all = answers[std::size_t(k)].has_value();
    }
    if (!all) continue;
    const Unpacked& full = *answers[kAmounts];
    const bool dark = !full.shown && !answers[0]->shown;
    to.known = true, to.screens = full.shown, to.opacity = full.opacity;
    for (std::size_t c = 0; c < 3; ++c) {
      float sum = 0, by = 0;
      if (dark) to.glow[c] = std::max(answers[0]->light[c], 0.f);
      for (std::size_t k = 1; k <= kAmounts; ++k) {
        const Unpacked& a = *answers[k];
        const float much = float(k) / kAmounts;
        if (a.shown != full.shown) continue;
        if (full.shown) sum += much * a.light[c], by += much;
        else sum += much * (a.light[c] - to.glow[c]), by += much * much * kWhite;
      }
      to.matte[c] = std::clamp(sum / by, 0.f, 1.f);
    }
  }
}

}  // namespace palladion::shaderc
