#include "exact.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <optional>

// Every binary32 operation in this file is rounded on its own (the target builds with -ffp-contract=off as well).
#pragma STDC FP_CONTRACT OFF

namespace palladion::graph::check {
namespace {

std::uint32_t bits(float f) { return std::bit_cast<std::uint32_t>(f); }
float from(std::uint32_t u) { return std::bit_cast<float>(u); }

enum class Op { Mad, Over, Lerp };
Op op_of(const std::string& kind) {
  if (kind.rfind("g.mad.", 0) == 0) return Op::Mad;
  if (kind.rfind("g.over.", 0) == 0) return Op::Over;
  return Op::Lerp;
}

float apply(Op op, float a, float p0, float p1) {
  switch (op) {
    case Op::Mad: {
      const float m = a * p0;
      return m + p1;
    }
    case Op::Over: {
      const float d = 1.0f - a;
      const float m = d * p0;
      return p1 + m;
    }
    case Op::Lerp: {
      const float d = p0 - a;
      const float m = d * p1;
      return a + m;
    }
  }
  return a;
}

float half_as(Half h, float v) {
  switch (h) {
    case Half::Forms: return round_half(v);
    case Half::TowardZero: return round_half_toward_zero(v);
    case Half::None: return v;
  }
  return v;
}

float round_form(const std::string& kind, float v, Half h) {
  if (kind.ends_with(".h16")) return half_as(h, v);
  if (kind.ends_with(".u8")) return round_unorm8(v);
  return v;
}

float link_out(const std::string& kind, float a, float p0, float p1) {
  return round_form(kind, apply(op_of(kind), a, p0, p1), Half::Forms);
}

/// One component of a chain over its input `a`, from link `from` on.
float chain_scalar(const Chain& ch, std::span<const std::array<float, 8>> p, int i, float a, std::size_t from = 0) {
  for (std::size_t l = from; l < ch.links.size(); ++l) a = link_out(ch.links[l], a, p[l][i], p[l][4 + i]);
  return a;
}

/// The value of a form just above `t`'s rounding, as the half-way point between round(t) and the next value up (a
/// binary16 half-way point is a binary32 value; an 8-bit one is not, and this is its nearest binary32 value). Null at
/// the top of the form.
std::optional<float> boundary_above(const std::string& kind, float t) {
  if (kind.ends_with(".h16")) {
    const float v = round_half(t);
    if (!(v < 65504.0f)) return std::nullopt;
    int e = 0;
    (void)std::frexp(v, &e);
    const float ulp = v < std::ldexp(1.0f, -14) ? std::ldexp(1.0f, -24) : std::ldexp(1.0f, e - 11);
    return v + 0.5f * ulp;  // exact: v has at most 11 significant bits
  }
  const std::uint32_t k = unorm8_code_exact(t);
  if (k >= 255u) return std::nullopt;
  return float((double(k) + 0.5) / 255.0);
}

/// An input in [0, 1] for component `i` at which link 0 stores a different word under `q` than under `p`, and so does
/// the chain's last link; none when the search finds none. Deterministic in `h`.
std::optional<float> straddle(const Chain& ch, std::span<const std::array<float, 8>> p,
                              std::span<const std::array<float, 8>> q, int i, std::uint32_t h) {
  const std::string& k0 = ch.links[kControlLink];
  const Op op = op_of(k0);
  const auto raw = [&](float a) { return apply(op, a, p[0][i], p[0][4 + i]); };
  const float r0 = raw(0.0f), r1 = raw(1.0f);
  const bool up = r1 >= r0;
  const float lo = std::min(r0, r1), hi = std::max(r0, r1);
  for (std::uint32_t attempt = 0; attempt < 64; ++attempt) {
    const float t = lo + unit(mix(h, attempt, 0x57AD1Eu, std::uint32_t(i))) * (hi - lo);
    const std::optional<float> m = boundary_above(k0, t);
    if (!m) continue;
    // The first input (by its bits, which order [0, 1] as its values) whose unrounded link 0 result reaches m.
    const auto reached = [&](std::uint32_t b) { return up ? raw(from(b)) >= *m : raw(from(b)) <= *m; };
    std::uint32_t a = 0, b = 0x3F800000u;
    if (reached(a) || !reached(b)) continue;
    while (b - a > 1) {
      const std::uint32_t c = a + (b - a) / 2;
      (reached(c) ? b : a) = c;
    }
    for (std::int64_t d = -24; d <= 24; ++d) {
      const std::int64_t at = std::int64_t(b) + d;
      if (at < 0 || at > 0x3F800000) continue;
      const float x = from(std::uint32_t(at));
      if (bits(link_out(k0, x, p[0][i], p[0][4 + i])) == bits(link_out(k0, x, q[0][i], q[0][4 + i]))) continue;
      if (bits(chain_scalar(ch, p, i, x)) == bits(chain_scalar(ch, q, i, x))) continue;
      return x;
    }
  }
  return std::nullopt;
}

std::uint32_t chain_tag(const Chain& ch) { return mix(std::uint32_t(ch.fused.size()), std::uint32_t(ch.fused.back()), 0xC0u, 0); }

}  // namespace

std::uint32_t unorm8_code(float x) {
  // forms.slang's unorm8Code: two binary32 roundings (the product, then the sum), then floor.
  const float c = std::clamp(x, 0.0f, 1.0f);
  const float scaled = c * 255.0f;
  const float t = scaled + 0.5f;
  return std::min(std::uint32_t(std::floor(t)), 255u);
}

std::uint32_t unorm8_code_exact(float x) {
  const double c = double(std::clamp(x, 0.0f, 1.0f));
  return std::min(std::uint32_t(std::floor(c * 255.0 + 0.5)), 255u);
}

std::uint32_t unorm8_code_fused(float x) {
  const float c = std::clamp(x, 0.0f, 1.0f);
  return std::min(std::uint32_t(std::floor(std::fma(c, 255.0f, 0.5f))), 255u);
}

std::vector<float> unorm8_boundary_inputs() {
  std::vector<float> v;
  for (std::uint32_t k = 0; k < 255; ++k) {
    // The point to binary64 (exact for k = 127, whose point is 1/2; otherwise no binary32 lies between it and the
    // point). `below` is the largest binary32 under the point, `above` the smallest at or over it.
    const double b = (double(k) + 0.5) / 255.0;
    float below = float(b);
    if (double(below) >= b) below = std::nextafter(below, 0.0f);
    const float above = std::nextafter(below, 2.0f);
    v.insert(v.end(), {std::nextafter(below, 0.0f), below, above, std::nextafter(above, 2.0f)});
  }
  return v;
}

float unorm8_value(std::uint32_t k) {
  // forms.slang's unorm8Value, step for step.
  if (k == 0) return 0.0f;
  if (k >= 255) return 1.0f;
  const std::uint32_t s = 8u - std::uint32_t(std::bit_width(k) - 1);
  const std::uint32_t t = k << s;
  const std::uint32_t n = t << 23;
  const std::uint32_t q = n / 255u;
  const std::uint32_t r = n - q * 255u;
  const std::uint32_t m = q + (2u * r > 255u ? 1u : 0u);
  return from(((127u - s) << 23) | (m - (1u << 23)));
}

float round_half(float x) {
  // forms.slang's roundHalf, step for step.
  const std::uint32_t b = bits(std::clamp(x, -65504.0f, 65504.0f));
  const std::uint32_t e = (b >> 23) & 0xFFu;
  const std::uint32_t s = e >= 113u ? 13u : std::min(126u - e, 25u);
  const std::uint32_t m = (b & 0x7FFFFFu) | 0x800000u;
  const std::uint32_t q = m >> s;
  const std::uint32_t r = m & ((1u << s) - 1u);
  const std::uint32_t h = 1u << (s - 1u);
  const std::uint32_t up = (r > h || (r == h && (q & 1u) != 0u)) ? 1u : 0u;
  const std::uint32_t mag = (q + up) << s;
  const std::uint32_t out = mag == 0u ? 0u : (e << 23) + (mag - 0x800000u);
  return from((b & 0x80000000u) | out);
}
float round_unorm8(float x) { return unorm8_value(unorm8_code(x)); }

float round_half_toward_zero(float x) {
  const std::uint32_t b = bits(std::clamp(x, -65504.0f, 65504.0f));
  const std::uint32_t e = (b >> 23) & 0xFFu;
  const std::uint32_t s = e >= 113u ? 13u : std::min(126u - e, 25u);
  const std::uint32_t m = (b & 0x7FFFFFu) | 0x800000u;
  const std::uint32_t mag = (m >> s) << s;
  const std::uint32_t out = mag == 0u ? 0u : (e << 23) + (mag - 0x800000u);
  return from((b & 0x80000000u) | out);
}

std::array<float, 4> chain_texel(const Chain& ch, std::span<const std::array<float, 8>> params, std::uint32_t x,
                                 std::uint32_t y, std::uint32_t seed, Half half) {
  std::array<float, 4> v = source_texel(x, y, seed);
  for (std::size_t l = 0; l < ch.links.size(); ++l) {
    const Op op = op_of(ch.links[l]);
    for (int i = 0; i < 4; ++i) v[i] = round_form(ch.links[l], apply(op, v[i], params[l][i], params[l][4 + i]), half);
  }
  return v;
}

std::vector<std::array<float, 8>> chain_params(const Chain& ch, std::uint32_t seed) {
  std::vector<std::array<float, 8>> p;
  for (std::size_t l = 0; l < ch.links.size(); ++l) p.push_back(link_params(ch.links[l], seed * 16 + std::uint32_t(l)));
  return p;
}

std::array<float, 4> effect_texel(std::uint32_t x, std::uint32_t y, Half half) {
  const std::array<float, 4> s = source_texel(x, y, 3), gain{0.75f, 0.5f, 0.9f, 1.1f}, bias{0.125f, 0.03f, 0.2f, -0.05f};
  std::array<float, 4> o{};
  for (int i = 0; i < 4; ++i) {
    const float m = s[i] * gain[i];
    o[i] = half_as(half, m + bias[i]);
  }
  return o;
}

std::array<float, 4> grain_texel(std::uint32_t x, std::uint32_t y, std::uint32_t seed, const std::array<float, 4>& amount) {
  const std::array<float, 4> s = source_texel(x, y, 3);
  std::array<float, 4> o{};
  for (std::uint32_t i = 0; i < 4; ++i) {
    const float d = unit(mix(x, y, seed, i)) - 0.5f;
    const float m = d * amount[i];
    o[i] = round_unorm8(s[i] + m);
  }
  return o;
}

std::array<float, 4> field_texel_h16(std::uint32_t x, std::uint32_t y, std::uint32_t salt, std::uint32_t seed) {
  std::array<float, 4> o{};
  for (std::uint32_t i = 0; i < 4; ++i) o[i] = round_half(unit(mix(x, y, salt + i, seed)));
  return o;
}

std::array<float, 8> ulp_moved(const std::string& kind, std::array<float, 8> p) {
  const int first = op_of(kind) == Op::Lerp ? 4 : 0;
  for (int i = first; i < first + 4; ++i) p[i] = from(bits(p[i]) + 1u);
  return p;
}

std::vector<std::array<float, 8>> control_params(const Chain& ch, std::uint32_t seed) {
  std::vector<std::array<float, 8>> q = chain_params(ch, seed);
  q[kControlLink] = ulp_moved(ch.links[kControlLink], q[kControlLink]);
  return q;
}

std::vector<std::array<float, 4>> control_inputs(const Chain& ch, std::uint32_t seed) {
  const std::vector<std::array<float, 8>> p = chain_params(ch, seed), q = control_params(ch, seed);
  const std::uint32_t tag = chain_tag(ch);
  std::vector<std::array<float, 4>> t(kControlInputs);
  for (std::uint32_t e = 0; e < kControlInputs; ++e)
    for (int i = 0; i < 4; ++i) {
      const std::uint32_t h = mix(e, seed, tag, std::uint32_t(i));
      t[e][std::size_t(i)] = straddle(ch, p, q, i, h).value_or(unit(mix(h, 0xFA11u, 0, 0)));
    }
  return t;
}

std::vector<std::array<float, 4>> control_picture(const Chain& ch, std::uint32_t seed, std::uint32_t width,
                                                  std::uint32_t height, bool control) {
  const std::vector<std::array<float, 4>> in = control_inputs(ch, seed);
  const std::vector<std::array<float, 8>> p = control ? control_params(ch, seed) : chain_params(ch, seed);
  std::vector<std::array<float, 4>> out(std::size_t(width) * height);
  for (std::size_t t = 0; t < out.size(); ++t)
    for (int i = 0; i < 4; ++i) out[t][std::size_t(i)] = chain_scalar(ch, p, i, in[t % kControlInputs][std::size_t(i)]);
  return out;
}

ControlProof control_proof(const Chain& ch, std::uint32_t seed, std::uint32_t width, std::uint32_t height) {
  const std::vector<std::array<float, 4>> in = control_inputs(ch, seed);
  const std::vector<std::array<float, 8>> p = chain_params(ch, seed), q = control_params(ch, seed);
  const std::string& k0 = ch.links[kControlLink];
  ControlProof r;
  for (std::uint32_t y = 0; y < height; ++y)
    for (std::uint32_t x = 0; x < width; ++x) {
      const std::array<float, 4>& a = in[(std::size_t(y) * width + x) % kControlInputs];
      for (int i = 0; i < 4; ++i) {
        const float v = a[std::size_t(i)];
        r.intermediate += bits(link_out(k0, v, p[0][i], p[0][4 + i])) != bits(link_out(k0, v, q[0][i], q[0][4 + i]));
        r.last += bits(chain_scalar(ch, p, i, v)) != bits(chain_scalar(ch, q, i, v));
        ++r.words;
      }
    }
  return r;
}

const std::array<ProbeTriple, 4>& probe_triples() {
  static const std::array<ProbeTriple, 4> t = [] {
    // (1 + 2^-12)^2 = 1 + 2^-11 + 2^-24 exactly; its binary32 rounding is a tie, to 1 + 2^-11.
    const float u = 1.0f + std::ldexp(1.0f, -12);
    const float v = 1.0f + std::ldexp(1.0f, -23), w = 1.0f - std::ldexp(1.0f, -24);
    const float g = 1.0f + 3.0f * std::ldexp(1.0f, -22);
    std::array<ProbeTriple, 4> r{{
        {u, u, -(1.0f + std::ldexp(1.0f, -11)), 0, 0},  // cancels to the product's rounding error: 2^-24 against 0
        {v, w, -1.0f, 0, 0},                             // 1 - 2^-47 + ... against 1: the error below the product's ulp
        {u, u, std::ldexp(1.0f, -25), 0, 0},             // no cancellation: a tie broken by c, against a tie to even
        {g, g, -1.0f, 0, 0},                             // a product whose low bits the sum keeps
    }};
    for (ProbeTriple& p : r) {
      p.once = bits(std::fma(p.a, p.b, p.c));
      const float m = p.a * p.b;
      p.twice = bits(m + p.c);
    }
    return r;
  }();
  return t;
}

}  // namespace palladion::graph::check
