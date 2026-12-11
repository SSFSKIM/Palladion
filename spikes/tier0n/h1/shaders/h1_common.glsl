// H1: Tier 0 on the hardware rasteriser (spikes/tier0n/h1). Shared by the span pass and the finish pass.
// Per pixel: the current item and its per-sample winding (P bit planes), and the composite state of
// production's resolve (resolve.cpp, tier0_resolve_common.slang): a simple pixel's float colour, or in a
// complex 4 x 4 tile up to six 2^-24 fixed-point fragments; the transmittance at the four 3D positions and
// the entity. An item's coverage is composited when the next item reaches the pixel, or in the finish pass.
// Every float operation that production performs is `precise` (SPIR-V NoContraction), so the arithmetic is
// production's bit for bit.
#extension GL_ARB_gpu_shader_fp64 : enable

layout(std430, set = 0, binding = 0) readonly buffer Pieces { uint pw[]; };      // 8 words a piece
layout(std430, set = 0, binding = 1) readonly buffer Far { double fd[]; };       // x0, slope of far pieces
layout(std430, set = 0, binding = 2) readonly buffer Paints { uint pp[]; };      // 12 words a paint
layout(std430, set = 0, binding = 3) readonly buffer Pattern { float psx[64]; float psy[64]; };
layout(std430, set = 0, binding = 4) readonly buffer TileSlot { uint tslot[]; }; // per strip row x 4x4 column
layout(std430, set = 0, binding = 5) coherent buffer HotItem { uint hitem[]; };  // item + 1, 0 none
layout(std430, set = 0, binding = 6) coherent buffer HotPlanes { uvec2 hpl[]; }; // q * P + plane
layout(std430, set = 0, binding = 7) coherent buffer SimpleC { vec4 ssc[]; };
layout(std430, set = 0, binding = 8) coherent buffer Trans { vec4 stt[]; };
layout(std430, set = 0, binding = 9) coherent buffer Ent { uint sent[]; };
layout(std430, set = 0, binding = 10) coherent buffer Frags { uint fw[]; };     // 36 words a complex pixel
layout(std430, set = 0, binding = 11) writeonly buffer Out { uvec4 y5[]; };
layout(std430, set = 0, binding = 12) writeonly buffer Dbg { uint dbg[]; };     // 9 words a pixel (debug)
layout(std430, set = 0, binding = 13) buffer Stats { uint stats[]; };

layout(push_constant) uniform PC {
  uint W, H, nt4, P;
  uint npieces, debug, sample_bits, pad;
} pc;

const uint kOpaque = 256u;
const uint KF = 6u;
const uint kFixedOne = 1u << 24;

uvec2 rangeMask(uint k0, uint k1) {
  if (k0 >= k1) return uvec2(0u);
  uvec2 hi = k1 >= 64u ? uvec2(~0u) : (k1 >= 32u ? uvec2(~0u, (1u << (k1 - 32u)) - 1u) : uvec2((1u << k1) - 1u, 0u));
  uvec2 lo = k0 >= 32u ? uvec2(~0u, (1u << (k0 - 32u)) - 1u) : uvec2((1u << k0) - 1u, 0u);
  return hi & ~lo;
}

// ---- production's fixed point (fixed.h)
uint mulFixed(uint a, uint b) {
  uint ah = a >> 12, al = a & 0xFFFu, bh = b >> 12, bl = b & 0xFFFu;
  uint low = al * bl + (1u << 23), mid = ah * bl + al * bh;
  return ah * bh + ((mid + (low >> 12)) >> 12);
}
uvec4 overFixed(uvec4 dst, uvec4 c) {
  uint k = kFixedOne - c.w;
  return c + uvec4(mulFixed(k, dst.x), mulFixed(k, dst.y), mulFixed(k, dst.z), mulFixed(k, dst.w));
}
uvec4 meanFixed(uvec4 a, uint na, uvec4 b, uint nb) {
  uint n = na + nb;
  return (a * na + b * nb + uvec4(n / 2u)) / n;
}
uint distanceFixed(uvec4 a, uvec4 b) {
  uvec4 e = (max(a, b) - min(a, b)) >> 10;
  return e.x * e.x + e.y * e.y + e.z * e.z + e.w * e.w;
}
uint popc2(uvec2 m) { return uint(bitCount(m.x) + bitCount(m.y)); }

uvec2 fmLoad(uint b, uint f) { return uvec2(fw[b + 2u * f], fw[b + 2u * f + 1u]); }
void fmStore(uint b, uint f, uvec2 m) { fw[b + 2u * f] = m.x; fw[b + 2u * f + 1u] = m.y; }
uvec4 fcLoad(uint b, uint f) { uint o = b + 12u + 4u * f; return uvec4(fw[o], fw[o + 1u], fw[o + 2u], fw[o + 3u]); }
void fcStore(uint b, uint f, uvec4 c) { uint o = b + 12u + 4u * f; fw[o] = c.x; fw[o + 1u] = c.y; fw[o + 2u] = c.z; fw[o + 3u] = c.w; }

// resolve.cpp apply_mask on the fragments at word base b
void applyMask(uint b, uvec2 M, uvec4 c, bool opaque) {
  uvec2 fm[6];
  uvec4 fc[6];
  for (uint f = 0u; f < KF; ++f) { fm[f] = fmLoad(b, f); fc[f] = fcLoad(b, f); }
  if (opaque) {
    int same = -1, freeSlot = -1;
    for (uint f = 0u; f < KF; ++f) {
      fm[f] &= ~M;
      bool nz = (fm[f].x | fm[f].y) != 0u;
      if (nz && same < 0 && all(equal(fc[f], c))) same = int(f);
      if (!nz && freeSlot < 0) freeSlot = int(f);
    }
    int g = same >= 0 ? same : freeSlot;
    if (g < 0) {
      uint best = 0xFFFFFFFFu;
      for (uint f = 0u; f < KF; ++f) {
        uint d = distanceFixed(fc[f], c);
        if (d < best) { best = d; g = int(f); }
      }
      fc[g] = meanFixed(fc[g], popc2(fm[g]), c, popc2(M));
      fm[g] |= M;
      atomicAdd(stats[0], 1u);
    } else {
      if (g == freeSlot) fc[g] = c;
      fm[g] |= M;
    }
  } else {
    uint occupied = 0u;
    for (uint f = 0u; f < KF; ++f) if ((fm[f].x | fm[f].y) != 0u) occupied |= 1u << f;
    uint taken = occupied;
    for (uint f = 0u; f < KF; ++f) {
      if (((occupied >> f) & 1u) == 0u) continue;
      uvec2 inm = fm[f] & M, outm = fm[f] & ~M;
      if ((inm.x | inm.y) == 0u) continue;
      uvec4 nc = overFixed(fc[f], c);
      if ((outm.x | outm.y) == 0u) { fc[f] = nc; continue; }
      int g = -1;
      for (uint k = 0u; k < KF; ++k) if (((taken >> k) & 1u) == 0u) { g = int(k); break; }
      if (g >= 0) {
        taken |= 1u << uint(g);
        fm[g] = inm; fc[g] = nc; fm[f] = outm;
      } else {
        fc[f] = meanFixed(fc[f], popc2(outm), nc, popc2(inm));
        atomicAdd(stats[0], 1u);
      }
    }
  }
  for (uint f = 0u; f < KF; ++f) { fmStore(b, f, fm[f]); fcStore(b, f, fc[f]); }
}

uvec2 coverOf(uint q, uint rule) {
  if (rule != 0u) return hpl[q * pc.P];
  uvec2 c = uvec2(0u);
  for (uint k = 0u; k < pc.P; ++k) c |= hpl[q * pc.P + k];
  return c;
}

uint fragBase(uint x, uint y) {
  uint ts = tslot[(y >> 2) * pc.nt4 + (x >> 2)];
  if (ts == 0xFFFFFFFFu) return 0xFFFFFFFFu;
  return (ts * 16u + (y & 3u) * 4u + (x & 3u)) * 36u;
}

// The item's coverage at pixel q composited as production's resolve composites one command there.
void applyItem(uint q, uint item, uint x, uint y) {
  uint pb = item * 12u;
  uint flags = pp[pb], entity = pp[pb + 1u], rule = pp[pb + 2u];
  uvec2 cov = coverOf(q, rule);
  if ((cov.x | cov.y) == 0u) return;
  bool opaque = (flags & kOpaque) != 0u;
  vec4 color = vec4(uintBitsToFloat(pp[pb + 4u]), uintBitsToFloat(pp[pb + 5u]), uintBitsToFloat(pp[pb + 6u]), uintBitsToFloat(pp[pb + 7u]));
  uint bits = 0u;
  for (uint k = 0u; k < 4u; ++k) {
    uint s = (pc.sample_bits >> (8u * k)) & 255u;
    uint w = s < 32u ? cov.x : cov.y;
    bits |= ((w >> (s & 31u)) & 1u) << k;
  }
  uint fb = fragBase(x, y);
  if (fb == 0xFFFFFFFFu) {
    precise float cv = float(popc2(cov)) * (1.0 / 64.0);
    precise vec4 cc = color * cv;
    vec4 d = ssc[q];
    if (opaque && cv >= 1.0) {
      d = cc;
    } else {
      precise float kk = 1.0 - cc.w;
      precise vec4 nd = cc + kk * d;
      d = nd;
    }
    ssc[q] = d;
  } else {
    uvec4 fx = uvec4(pp[pb + 8u], pp[pb + 9u], pp[pb + 10u], pp[pb + 11u]);
    applyMask(fb, cov, fx, opaque);
  }
  vec4 t = stt[q];
  precise float om = 1.0 - color.w;
  if ((bits & 1u) != 0u) { precise float v = t.x * om; t.x = v; }
  if ((bits & 2u) != 0u) { precise float v = t.y * om; t.y = v; }
  if ((bits & 4u) != 0u) { precise float v = t.z * om; t.z = v; }
  if ((bits & 8u) != 0u) { precise float v = t.w * om; t.w = v; }
  stt[q] = t;
  if ((bits & 1u) != 0u && color.w > 0.0) sent[q] = entity;
}
