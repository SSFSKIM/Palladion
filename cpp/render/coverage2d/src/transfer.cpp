#include "palladion/render/coverage2d/transfer.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace palladion::render::coverage2d {
namespace {
constexpr float value(uint32_t bits) { return std::bit_cast<float>(bits); }
constexpr uint32_t bits(float x) { return std::bit_cast<uint32_t>(x); }
constexpr uint32_t leading = 1u << 23;

// A p/q power on [1,2). Bin j holds its left endpoint raised to p/q,
// then Taylor coefficients binom(p/q,i)*mid^(p/q-i) for i=0..4,
// mid=1+(2j+1)/16. Relative distance <= 1/17. Scale residue r holds
// 2^(r*p/q) times 1.055^(-12/5) for decode or 1.055 for encode.
// These binary32 bits, not a platform libm, define the constants.
struct Curve {
  uint32_t coeff[8][6], factor[12];
  int q, p;
  float scale(int e) const {
    // e >= -9 and decode e >= -4. Bit shift by whole powers of two.
    const int periods = (e + q) / q - 1;
    const uint32_t f = factor[e - periods*q];
    // Decode passes binary32 at e = 54: infinite, not a carry into the sign.
    if (int(f >> 23) + periods*p >= 255) return std::numeric_limits<float>::infinity();
    return value(f + uint32_t(periods*p)*leading);
  }
  float power(float a) const {
    const uint32_t u = bits(a);
    const int exponent = int(u >> 23) - 127;
    const float m = value((u & (leading-1)) | 0x3f800000u);
    const unsigned bin = (u >> 20) & 7;
    const float d = m - (1.f + float(2*bin+1)*0x1p-4f);
    const auto& c = coeff[bin];
    float y = value(c[5]);
    for (int i=4;i>=1;--i) y = y*d + value(c[i]);
    // Adjacent bins share the exact same binary32 endpoint even
    // when crossing an exponent boundary. Forbid a backwards step.
    const float factor0 = scale(exponent);
    const float lo = value(c[0]) * factor0;
    const float hi = bin == 7 ? scale(exponent + 1) : value(coeff[bin+1][0]) * factor0;
    return std::clamp(y * factor0, lo, hi);
  }
};

constexpr Curve kDecode = {
    {
        {0x3f800000u, 0x3f940c04u, 0x402734b9u, 0x3fdc5185u, 0x3e5d2eb3u, 0xbcf9ce58u},
        {0x3fa9d0a3u, 0x3fc1580fu, 0x40436112u, 0x3fe6577eu, 0x3e4ee74bu, 0xbcd114d8u},
        {0x3fdaac23u, 0x3ff5d66du, 0x4060c40cu, 0x3fefc00du, 0x3e42d838u, 0xbcb224c6u},
        {0x40097019u, 0x4018e939u, 0x407f4b81u, 0x3ff8a294u, 0x3e387e93u, 0xbc9a0343u},
        {0x40295afau, 0x403ac9a0u, 0x408f73f0u, 0x400088a6u, 0x3e2f7dd0u, 0xbc86c706u},
        {0x404d3955u, 0x4060ae2au, 0x409fc5ceu, 0x40048d5au, 0x3e279275u, 0xbc6e5324u},
        {0x40752c18u, 0x40855b80u, 0x40b09569u, 0x40086548u, 0x3e208a0bu, 0xbc54937au},
        {0x4090a95au, 0x409c8174u, 0x40c1dd77u, 0x400c154au, 0x3e1a3dfbu, 0xbc3f0faau},
    },
    {0x3f61215fu, 0x409487d8u, 0x41c3fcc4u, 0x43014daeu, 0x442a9deeu}, 5, 12};
constexpr Curve kEncode = {
    {
        {0x3f800000u, 0x3f834645u, 0x3ecdebb8u, 0xbde21bedu, 0x3d60a19au, 0xbd088a63u},
        {0x3f86703fu, 0x3f898060u, 0x3ec0fc09u, 0xbdbd994cu, 0x3d288843u, 0xbcb750d9u},
        {0x3f8c78c8u, 0x3f8f5b51u, 0x3eb60a4fu, 0xbda1d046u, 0x3d0222c2u, 0xbc8011f4u},
        {0x3f92299cu, 0x3f94e51au, 0x3eaca1beu, 0xbd8c1b62u, 0x3ccdc2ceu, 0xbc38e2fcu},
        {0x3f978f11u, 0x3f9a28a7u, 0x3ea46fa1u, 0xbd758eceu, 0x3ca5e351u, 0xbc092251u},
        {0x3f9cb2e1u, 0x3f9f2eaeu, 0x3e9d3795u, 0xbd5962fbu, 0x3c87fa7du, 0xbbd02a22u},
        {0x3fa19ce2u, 0x3fa3fe42u, 0x3e96cc60u, 0xbd422196u, 0x3c621d4fu, 0xbba12399u},
        {0x3fa6537eu, 0x3fa89d39u, 0x3e910b60u, 0xbd2ead5bu, 0x3c3e5449u, 0xbb7dc5b7u},
    },
    {0x3f870a3du, 0x3fb441bcu, 0x3ff09d2au, 0x4020972du, 0x40565cd6u, 0x408f11e5u, 0x40bef9b4u, 0x40feebecu, 0x412a23c6u, 0x41631bfbu, 0x419793c8u, 0x41ca54d6u}, 12, 5};

}  // namespace

// shaders/graph/palladion/graph/forms.slang roundHalf, returning the
// stored word rather than expanding the rounded significand again.
uint16_t half_bits(float x) {
  const uint32_t b = bits(std::clamp(x,-65504.f,65504.f));
  const uint32_t e = (b >> 23) & 255;
  const uint32_t s = e >= 113 ? 13 : std::min(126-e,25u);
  const uint32_t m = leading | (b & (leading-1));
  const uint32_t q = m >> s, r = m & ((1u << s)-1), mid = 1u << (s-1);
  const uint32_t mag = (e >= 113 ? (e-113)*1024 : 0) + q + (r > mid || (r == mid && (q & 1)));
  return uint16_t(((b >> 16)&0x8000) | mag);
}

float from_half(uint16_t h) {
  const uint32_t sign = uint32_t(h & 0x8000) << 16;
  const uint32_t e = (h >> 10) & 31;
  const uint32_t m = h & 1023;
  if (!e) return value(sign | bits(float(m)*0x1p-24f));
  return value(sign | ((e == 31 ? 255 : e+112) << 23) | (m << 13));
}

float decode(float encoded) {
  const float x = std::abs(encoded);
  if (x == 1) return encoded;
  if (x < std::numeric_limits<float>::min()) return std::copysign(0.f, encoded);
  const float y = x <= .04045f ? x*(1.f/12.92f) : kDecode.power(x+.055f);
  if (y < std::numeric_limits<float>::min()) return std::copysign(0.f, encoded);
  return std::copysign(x < 1 ? std::min(1.f,y) : std::max(1.f,y), encoded);
}

float encode(float linear) {
  const float x = std::abs(linear);
  if (x == 1) return linear;
  if (x < std::numeric_limits<float>::min()) return std::copysign(0.f, linear);
  // The rounded sRGB knot itself has a small downward discontinuity.
  constexpr float toe = .0031308f;
  const float y = x <= toe ? x*12.92f : std::max(toe*12.92f, kEncode.power(x)-.055f);
  return std::copysign(x < 1 ? std::min(1.f,y) : std::max(1.f,y), linear);
}

float divide_count(float x,uint32_t count) {
  if (!count || count > (1u<<24)) throw std::invalid_argument("invalid shutter divisor");
  if (x==0 || count==1) return x;
  const uint32_t u=bits(x);
  const unsigned shift=std::bit_width(count)-1;
  int e=int((u>>23)&255)-int(shift);
  if (e<=1 || e>=255) throw std::invalid_argument("shutter sum outside half domain");
  if (std::has_single_bit(count)) return value(u-(shift<<23));
  const uint32_t div=count<<(23-shift);
  uint32_t rem=leading|(u&(leading-1));
  if (rem<div) { rem*=2; --e; }
  rem-=div;
  // Restoring division of normalized significands. Remainder always
  // less than 2^24, including at the final nearest-even decision.
  uint32_t q=0;
  for (int i=0;i<23;++i) {
    rem*=2;
    q=2*q+(rem>=div);
    if (rem>=div) rem-=div;
  }
  q+=(2*rem>div || (2*rem==div && (q&1)));
  return value((u&0x80000000u) | ((uint32_t(e)<<23)+q));
}

Picture composite(uint32_t width,uint32_t height,std::span<const std::span<const Y5>> steps,
                  std::array<float,3> background) {
  const size_t pixels=size_t(width)*height;
  if (!pixels || steps.empty() || steps.size()>(1u<<24))
    throw std::invalid_argument("empty picture or invalid shutter");
  for (auto step:steps) if (step.size()!=pixels) throw std::invalid_argument("overlay extent");
  for (float& v:background) v=from_half(half_bits(decode(v)));
  Picture out{width,height,{}};
  out.pixels.resize(pixels);
  for (size_t i=0;i<pixels;++i) {
    auto& color=out.pixels[i];
    color[3]=1;
    for (size_t start=0,end;start<steps.size();start=end) {
      const auto& state=steps[start][i];
      end=start+1;
      auto sum=background;
      while (end<steps.size() && steps[end][i]==state) {
        for (int k=0;k<3;++k) sum[k]+=background[k];
        ++end;
      }
      auto count=uint32_t(end-start);
      const float weight=divide_count(float(count),uint32_t(steps.size()));
      const float a=from_half(uint16_t(state[1]>>16));
      std::array<float,3> over;
      for (int k=0;k<3;++k) over[k]=from_half(uint16_t(state[k/2]>>(16*(k%2))));
      const bool none=a==0 && over==std::array<float,3>{}, light=std::ranges::any_of(over,[&](float o) { return o>a; });
      for (int k=0;k<3;++k) {
        const float o=over[k];
        float b=divide_count(sum[k],count);
        const float all=o+(1-a)*encode(b);
        float v=none ? b : a==1 ? decode(o) : decode(light ? std::min(all,1.f) : all);
        color[k]+=weight*v;
      }
    }
  }
  return out;
}
}  // namespace palladion::render::coverage2d
