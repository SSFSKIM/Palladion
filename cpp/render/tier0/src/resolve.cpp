// The CPU mirror of the resolve (resolve.h), ported from S1's (spike/s1 at 5197ba0,
// spikes/s1/proto/src/resolve_cpu.cpp) to C1's scope: no layers, clips, gradients or images; a
// transparent base; the entity index of FD5 beside the colour and b_s. Every per-pixel state is
// set before use (S1's earlier mirror read an uninitialised accumulator that was clean at 10
// threads and wrong at 28).
#include "palladion/render/tier0/resolve.h"

#include <algorithm>
#include <bit>
#include <cstring>

namespace palladion::render::tier0 {
namespace {

constexpr int kWords = 2;  // u32 words per 64-sample mask
constexpr float kInvSamples = 1.f / float(kSamples);
constexpr float kInv255 = 1.f / 255.f;  // multiplied, never divided: GPU division is not exact
constexpr float kInvFixedSamples = 1.f / float(kSamples * kFixedOne);  // 2^-20

int popc(const uint32_t* m) { return std::popcount(m[0]) + std::popcount(m[1]); }

// A complex tile's fragments are integer, in kFixedOne units (strips.h), so every decision below
// (exact-colour reuse, the nearest-colour merge, the lowest index among equals) and every fragment
// colour is the same bit for bit in the shader. A simple tile's single colour is float.
struct Pixel {
  int kf = 1;
  uint32_t fm[kFragments][kWords];
  uint32_t fc[kFragments][4];  // fixed point
  float sc[4];                 // a simple tile's colour
  float t[4];  // transmittance at each 3D sample position: b_s = 1 - t
  uint32_t entity;
  uint64_t overflows = 0;

  void reset(int fragments) {
    kf = fragments;
    std::memset(fm, 0, sizeof fm);
    std::memset(fc, 0, sizeof fc);
    std::memset(sc, 0, sizeof sc);
    fm[0][0] = fm[0][1] = ~0u;  // every sample in fragment 0, transparent
    for (float& v : t) v = 1;
    entity = 0;
  }
};

void blend(float* dst, const float* c) {  // premultiplied source-over
  float k = 1 - c[3];
  for (int i = 0; i < 4; ++i) dst[i] = c[i] + k * dst[i];
}

// Premultiplied source-over in fixed point, rounded half up. Valid premultiplied inputs keep every
// channel within [0, kFixedOne], so no product exceeds 2^28.
void blend_fixed(uint32_t* out, const uint32_t* dst, const uint32_t* c) {
  const uint32_t k = kFixedOne - c[3];
  for (int i = 0; i < 4; ++i) out[i] = c[i] + ((k * dst[i] + kFixedOne / 2) >> kFixedBits);
}

// The sample-weighted mean of two colours, rounded half up: (a * na + b * nb) / (na + nb).
void mean_fixed(uint32_t* a, uint32_t na, const uint32_t* b, uint32_t nb) {
  const uint32_t n = na + nb;
  for (int i = 0; i < 4; ++i) a[i] = (a[i] * na + b[i] * nb + n / 2) / n;
}

uint32_t distance_fixed(const uint32_t* a, const uint32_t* b) {  // squared, at most 4 * 2^28
  uint32_t d = 0;
  for (int i = 0; i < 4; ++i) {
    uint32_t e = a[i] > b[i] ? a[i] - b[i] : b[i] - a[i];
    d += e * e;
  }
  return d;
}

void fixed_of(const Paint& p, uint32_t* c) {
  c[0] = p.fixed[0] & 0xFFFFu;
  c[1] = p.fixed[0] >> 16;
  c[2] = p.fixed[1] & 0xFFFFu;
  c[3] = p.fixed[1] >> 16;
}

// Paint colour c on samples M (opaque: every covered sample becomes exactly c).
void apply_mask(Pixel& s, const uint32_t* M, const uint32_t* c, bool opaque) {
  if (!(M[0] | M[1])) return;
  const int kf = s.kf;
  if (opaque) {
    int same = -1, free_slot = -1;
    for (int f = 0; f < kf; ++f) {
      s.fm[f][0] &= ~M[0];
      s.fm[f][1] &= ~M[1];
      bool nz = (s.fm[f][0] | s.fm[f][1]) != 0;
      if (nz && same < 0 && std::memcmp(s.fc[f], c, 16) == 0) same = f;  // integer equality
      if (!nz && free_slot < 0) free_slot = f;
    }
    int g = same >= 0 ? same : free_slot;
    if (g < 0) {  // overflow: merge into the fragment nearest in colour, the lowest index among equals
      uint32_t best = UINT32_MAX;
      for (int f = 0; f < kf; ++f) {
        uint32_t d = distance_fixed(s.fc[f], c);
        if (d < best) {
          best = d;
          g = f;
        }
      }
      mean_fixed(s.fc[g], uint32_t(popc(s.fm[g])), c, uint32_t(popc(M)));
      s.fm[g][0] |= M[0];
      s.fm[g][1] |= M[1];
      ++s.overflows;
      return;
    }
    if (g == free_slot) std::memcpy(s.fc[g], c, 16);
    s.fm[g][0] |= M[0];
    s.fm[g][1] |= M[1];
    return;
  }
  uint32_t occupied = 0;
  for (int f = 0; f < kf; ++f)
    if (s.fm[f][0] | s.fm[f][1]) occupied |= 1u << f;
  uint32_t taken = occupied;
  for (int f = 0; f < kf; ++f) {
    if (!((occupied >> f) & 1)) continue;
    uint32_t in[kWords] = {s.fm[f][0] & M[0], s.fm[f][1] & M[1]};
    uint32_t out[kWords] = {s.fm[f][0] & ~M[0], s.fm[f][1] & ~M[1]};
    if (!(in[0] | in[1])) continue;
    uint32_t nc[4];
    blend_fixed(nc, s.fc[f], c);
    if (!(out[0] | out[1])) {
      std::memcpy(s.fc[f], nc, 16);
      continue;
    }
    int g = -1;
    for (int k = 0; k < kf; ++k)
      if (!((taken >> k) & 1)) {
        g = k;
        break;
      }
    if (g >= 0) {  // split: the covered samples move to a free fragment
      taken |= 1u << g;
      std::memcpy(s.fm[g], in, sizeof in);
      std::memcpy(s.fc[g], nc, 16);
      std::memcpy(s.fm[f], out, sizeof out);
    } else {  // overflow: the fragment takes the sample-weighted mean
      mean_fixed(s.fc[f], uint32_t(popc(out)), nc, uint32_t(popc(in)));
      ++s.overflows;
    }
  }
}

void apply_all(Pixel& s, const uint32_t* c, bool opaque) {  // full coverage
  if (opaque) {
    std::memset(s.fm, 0, sizeof s.fm);
    s.fm[0][0] = s.fm[0][1] = ~0u;
    std::memcpy(s.fc[0], c, 16);
    return;
  }
  for (int f = 0; f < s.kf; ++f) {
    uint32_t nc[4];
    blend_fixed(nc, s.fc[f], c);
    std::memcpy(s.fc[f], nc, 16);
  }
}

// The point samples at the 3D positions in `bits` take the paint's alpha. Transmittance is a
// product of (1 - a), each step a subtraction and a multiplication with no sum of products a
// compiler could fuse, so every IEEE device computes the same bits (FD15: b_s identical).
void point_update(Pixel& s, const Paint& p, unsigned bits) {
  float a = p.color[3];
  for (int k = 0; k < 4; ++k)
    if ((bits >> k) & 1) s.t[k] = s.t[k] * (1 - a);
  if ((bits & 1) && a > 0) s.entity = p.entity;
}

}  // namespace

void resolve(const StripBuffer& fb, ThreadPool& pool, Overlay& out) {
  const int W = fb.width, H = fb.height, ww = fb.wide_w;
  out.width = W;
  out.height = H;
  out.rgba.assign(size_t(W) * size_t(H) * 4, 0.f);
  out.alpha_at.assign(size_t(W) * size_t(H) * 4, 0.f);
  out.entity.assign(size_t(W) * size_t(H), 0);
  int sb[4];
  for (int k = 0; k < 4; ++k) sb[k] = int((fb.sample_bits >> (8 * k)) & 255);
  std::vector<uint64_t> overflows(size_t(pool.size()), 0);
  pool.parallel_for(fb.tiles_y, [&](int ty, int tid) {
    Pixel s;
    for (int tx = 0; tx < fb.tiles_x; ++tx) {
      size_t tile = size_t(ty) * size_t(fb.tiles_x) + size_t(tx);
      const uint32_t* tw = &fb.tiles[size_t(kTileWords) * tile];
      uint32_t first = tw[0], count = tw[1], dbase = tw[2], complex4 = tw[3];
      for (int ly = 0; ly < kTileRows; ++ly)
        for (int lx = 0; lx < ww; ++lx) {
          int px = tx * ww + lx, py = ty * kTileRows + ly;
          if (px >= W || py >= H) continue;
          const bool simple = !((complex4 >> (lx / 4)) & 1);
          s.reset(simple ? 1 : kFragments);
          for (uint32_t ci = first; ci < first + count; ++ci) {
            uint32_t w0 = fb.commands[2 * ci], off = fb.commands[2 * ci + 1];
            uint32_t op = w0 & 15, x0 = (w0 >> 4) & 63, x1 = (w0 >> 10) & 63;
            if (uint32_t(lx) < x0 || uint32_t(lx) > x1) continue;
            uint32_t col = uint32_t(lx) - x0;
            const Paint& p = fb.paints[w0 >> 16];
            const float* c = p.color;
            const bool opaque = (p.flags & kPaintOpaque) != 0;
            const uint32_t* M = nullptr;
            unsigned bits = 15;
            float cov = 1;
            uint32_t cov255 = 255;  // an alpha command's coverage byte; 255 for a fill
            if (op == kOpMask) {
              M = &fb.data[dbase + off + (col * 4 + uint32_t(ly)) * kWords];
              bits = 0;
              for (int k = 0; k < 4; ++k) bits |= ((M[sb[k] >> 5] >> (sb[k] & 31)) & 1u) << k;
              cov = float(popc(M)) * kInvSamples;
            } else if (op == kOpAlpha) {
              uint32_t aw = fb.data[dbase + off + col * 2], bw = fb.data[dbase + off + col * 2 + 1];
              cov255 = (aw >> (8 * ly)) & 255;
              cov = float(cov255) * kInv255;
              bits = (bw >> (4 * ly)) & 15;
            }
            if (simple) {
              float cc[4];
              for (int k = 0; k < 4; ++k) cc[k] = c[k] * cov;
              if (opaque && cov >= 1.f) std::memcpy(s.sc, cc, 16);
              else blend(s.sc, cc);
            } else {
              uint32_t fx[4];
              fixed_of(p, fx);
              if (op == kOpMask) {
                apply_mask(s, M, fx, opaque);
              } else {  // coverage as a byte: (c * cov255) / 255, rounded half up
                for (int k = 0; k < 4; ++k) fx[k] = (fx[k] * cov255 + 127) / 255;
                apply_all(s, fx, opaque && cov255 == 255);
              }
            }
            point_update(s, p, bits);
          }
          float acc[4] = {0, 0, 0, 0};
          if (simple) {
            std::memcpy(acc, s.sc, 16);
          } else {  // an integer below 2^21, then an exact power-of-two scale
            uint32_t sum[4] = {0, 0, 0, 0};
            for (int f = 0; f < s.kf; ++f) {
              uint32_t n = uint32_t(popc(s.fm[f]));
              for (int k = 0; k < 4; ++k) sum[k] += n * s.fc[f][k];
            }
            for (int k = 0; k < 4; ++k) acc[k] = float(sum[k]) * kInvFixedSamples;
          }
          size_t o = size_t(py) * size_t(W) + size_t(px);
          std::memcpy(&out.rgba[4 * o], acc, 16);
          for (int k = 0; k < 4; ++k) out.alpha_at[4 * o + size_t(k)] = 1 - s.t[k];
          out.entity[o] = s.entity;
        }
    }
    overflows[size_t(tid)] += s.overflows;
  });
  out.overflows = 0;
  for (uint64_t v : overflows) out.overflows += v;
}

}  // namespace palladion::render::tier0
