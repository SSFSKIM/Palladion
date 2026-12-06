// S1 Tier-0 resolve: per-pixel composite of a strip buffer (see proto/src/format.h and
// publish/README.md). One workgroup per WT x 4 wide tile (-DWT=8 default), one thread per pixel. Each thread
// keeps up to KF fragments, each a set of samples (MW x 32-bit mask) with one premultiplied
// colour; a command with a sample mask splits fragments, an opaque one replaces the samples
// it covers. The pixel is the popcount-weighted mean of its fragments, which is the exact
// per-sample composite while no more than KF distinct fragments exist (counted otherwise).
// Alongside, the alpha at the four standard 4x MSAA positions (b4) is tracked exactly, for
// the per-sample Screen composite over 3D (root I4).
//
// Core WebGPU only: one bind group, 6 storage buffers + 1 uniform, no subgroups, no 64-bit,
// no f16 arithmetic (f16 only via packing). Variants: -DMW=2|8 (64/256 samples) -DKF=n;
// -DSIMPLE=1 is the single-fragment kernel for wide tiles where no 4x4 tile holds edges of two
// items: there every pixel has at most one partial-coverage command, so compositing its
// coverage (popcount / N, or analytic alpha) as an alpha is exactly the per-sample composite.
// The same kernel resolves analytic-coverage (conflating preview) buffers everywhere.

#ifndef MW
#define MW 2
#endif
#ifndef KF
#define KF 6
#endif
#ifndef SIMPLE
#define SIMPLE 0
#endif
#ifndef WT
#define WT 8
#endif
// A workgroup is 256 threads: TPW independent wide tiles of WT x 4 pixels, one per 32-thread slice
// along z (one SIMD group / warp each on Apple and NVIDIA GPUs), so narrow tiles keep wide groups.
#define TPW (64 / WT)
// With one tile per workgroup, commands and paints are staged in workgroup memory per chunk.
#define STAGE (TPW == 1)
static const uint NT = WT * 4;  // threads per tile
#if SIMPLE
#undef KF
#define KF 1
#endif

static const uint NS = MW * 32;

struct Uniforms {
  uint tiles_x, tiles_y, px_x0, px_y0;
  uint tile_base, out_offset, out_format, msaa_bits;
  float4 init_color;
  uint frame_w, frame_h, list_base, list_n;
};

struct Paint {
  uint kind, ramp;
  float opacity;
  uint image_b4;
  float4 color, g0, g1, g2, g3;
};

#include "half.slang"

[[vk::binding(0, 0)]] ConstantBuffer<Uniforms> U;
[[vk::binding(1, 0)]] StructuredBuffer<uint> cmds;
[[vk::binding(2, 0)]] StructuredBuffer<uint> sdata;
[[vk::binding(3, 0)]] StructuredBuffer<uint> paint_words;  // GpuPaint records, 24 words each
[[vk::binding(4, 0)]] StructuredBuffer<uint> ramps;
[[vk::binding(5, 0)]] StructuredBuffer<uint> images;
[[vk::binding(6, 0)]] RWStructuredBuffer<uint> outbuf;

static const uint CH = 64u;   // commands staged per chunk
static const uint PW = 24u;   // u32 words per paint record
groupshared uint sh_cmd[2 * 64];
groupshared uint sh_paint[24 * 64];

Paint load_paint(uint ci) {
  uint b = ci * PW;
  Paint p;
  p.kind = sh_paint[b]; p.ramp = sh_paint[b + 1u]; p.opacity = asfloat(sh_paint[b + 2u]); p.image_b4 = sh_paint[b + 3u];
  p.color = asfloat(uint4(sh_paint[b + 4u], sh_paint[b + 5u], sh_paint[b + 6u], sh_paint[b + 7u]));
  p.g0 = asfloat(uint4(sh_paint[b + 8u], sh_paint[b + 9u], sh_paint[b + 10u], sh_paint[b + 11u]));
  p.g1 = asfloat(uint4(sh_paint[b + 12u], sh_paint[b + 13u], sh_paint[b + 14u], sh_paint[b + 15u]));
  p.g2 = asfloat(uint4(sh_paint[b + 16u], sh_paint[b + 17u], sh_paint[b + 18u], sh_paint[b + 19u]));
  p.g3 = asfloat(uint4(sh_paint[b + 20u], sh_paint[b + 21u], sh_paint[b + 22u], sh_paint[b + 23u]));
  return p;
}

Paint load_paint_global(uint pi) {
  uint b = pi * PW;
  Paint p;
  p.kind = paint_words[b]; p.ramp = paint_words[b + 1u]; p.opacity = asfloat(paint_words[b + 2u]); p.image_b4 = paint_words[b + 3u];
  p.color = asfloat(uint4(paint_words[b + 4u], paint_words[b + 5u], paint_words[b + 6u], paint_words[b + 7u]));
  p.g0 = asfloat(uint4(paint_words[b + 8u], paint_words[b + 9u], paint_words[b + 10u], paint_words[b + 11u]));
  p.g1 = asfloat(uint4(paint_words[b + 12u], paint_words[b + 13u], paint_words[b + 14u], paint_words[b + 15u]));
  p.g2 = asfloat(uint4(paint_words[b + 16u], paint_words[b + 17u], paint_words[b + 18u], paint_words[b + 19u]));
  p.g3 = asfloat(uint4(paint_words[b + 20u], paint_words[b + 21u], paint_words[b + 22u], paint_words[b + 23u]));
  return p;
}

float4 unpack8(uint v) {
  return float4(float(v & 255u), float((v >> 8) & 255u), float((v >> 16) & 255u), float(v >> 24)) / 255.0;
}
uint pack8(float4 c) {
  uint4 q = uint4(round(saturate(c) * 255.0));
  return q.x | (q.y << 8) | (q.z << 16) | (q.w << 24);
}

float spread_t(float t, uint spread) {
  if (spread == 1u) { float u = fmod(abs(t), 2.0); return u > 1.0 ? 2.0 - u : u; }
  if (spread == 2u) return t - floor(t);
  return saturate(t);
}

float4 ramp_sample(uint base, float t) {
  float x = t * 255.0;
  int i0 = clamp(int(floor(x)), 0, 254);
  float f = saturate(x - float(i0));
  float4 a = unpack8(ramps[base + uint(i0)]);
  float4 b = unpack8(ramps[base + uint(i0) + 1u]);
  return a + (b - a) * f;
}

// Paint colour at the pixel centre; image paints may also carry per-sample alpha (ib4).
float4 eval_paint(Paint p, int px, int py, out float4 ib4, out bool has_ib4) {
  ib4 = float4(0.0);
  has_ib4 = false;
  uint kind = p.kind & 255u;
  float x = float(px) + 0.5, y = float(py) + 0.5;
  if (kind == 0u) return p.color;
  if (kind == 3u) {
    int lx = px - int(p.g0.x), ly = py - int(p.g0.y), w = int(p.g0.z), h = int(p.g0.w);
    if (lx < 0 || ly < 0 || lx >= w || ly >= h) return float4(0.0);
    uint idx = p.ramp + 2u * uint(ly * w + lx);
    if (p.image_b4 != 0u) { ib4 = unpack8(images[idx + 1u]) * p.opacity; has_ib4 = true; }
    return unpack8(images[idx]) * p.opacity;
  }
  float t;
  if (kind == 1u) {
    t = p.g0.x * x + p.g0.y * y + p.g0.z;
  } else {
    float qx = p.g0.x * x + p.g0.y * y + p.g0.z, qy = p.g1.x * x + p.g1.y * y + p.g1.z;
    float dcx = p.g2.x - p.g3.x, dcy = p.g2.y - p.g3.y, dr = p.g2.z - p.g3.z;
    float pfx = qx - p.g3.x, pfy = qy - p.g3.y, fr = p.g3.z;
    float a = dcx * dcx + dcy * dcy - dr * dr;
    float b = pfx * dcx + pfy * dcy + fr * dr;
    float c = pfx * pfx + pfy * pfy - fr * fr;
    if (abs(a) < 1e-6) {
      if (b == 0.0) return float4(0.0);
      t = c / (2.0 * b);
    } else {
      float disc = b * b - a * c;
      if (disc < 0.0) return float4(0.0);
      float s = sqrt(disc), t1 = (b + s) / a, t2 = (b - s) / a;
      t = max(t1, t2);
      if (fr + t * dr < 0.0) t = min(t1, t2);
      if (fr + t * dr < 0.0) return float4(0.0);
    }
  }
  t = spread_t(t, (p.kind >> 16) & 3u);
  return ramp_sample(p.ramp, t) * p.opacity;
}

struct State {
  uint fm[KF][MW];
  float4 fc[KF];
  uint clip[MW];
  float clip_alpha;
  uint clip_b4;  // clip at the 4 MSAA positions when the clip is an analytic alpha (op 7), else 15
  bool clip_on;
  float4 b4;
  uint overflow;
};

float4 over(float4 dst, float4 c) { return c + (1.0 - c.w) * dst; }

uint popc(uint m[MW]) {
  uint s = 0u;
  [ForceUnroll] for (int w = 0; w < MW; w++) s += countbits(m[w]);
  return s;
}

void apply_mask(inout State s, uint M[MW], float4 c, bool opaque) {
  bool anyM = false;
  [ForceUnroll] for (int w = 0; w < MW; w++) anyM = anyM || (M[w] != 0u);
  if (!anyM) return;
  if (opaque) {
    int same = -1, fr = -1;
    [ForceUnroll] for (int f = 0; f < KF; f++) {
      bool nz = false;
      [ForceUnroll] for (int w = 0; w < MW; w++) { s.fm[f][w] &= ~M[w]; nz = nz || (s.fm[f][w] != 0u); }
      if (nz && same < 0 && all(s.fc[f] == c)) same = f;
      if (!nz && fr < 0) fr = f;
    }
    int g = same >= 0 ? same : fr;
    if (g < 0) {
      float best = 1e30;
      [ForceUnroll] for (int f = 0; f < KF; f++) {
        float4 d = s.fc[f] - c;
        float dd = dot(d, d);
        if (dd < best) { best = dd; g = f; }
      }
      uint pm = popc(M);
      [ForceUnroll] for (int f = 0; f < KF; f++) {
        if (f == g) {
          uint pg = popc(s.fm[f]);
          s.fc[f] = (s.fc[f] * float(pg) + c * float(pm)) / float(pg + pm);
          [ForceUnroll] for (int w = 0; w < MW; w++) s.fm[f][w] |= M[w];
        }
      }
      s.overflow++;
      return;
    }
    [ForceUnroll] for (int f = 0; f < KF; f++) {
      if (f == g) {
        if (g == fr) s.fc[f] = c;
        [ForceUnroll] for (int w = 0; w < MW; w++) s.fm[f][w] |= M[w];
      }
    }
    return;
  }
  uint occ = 0u;
  [ForceUnroll] for (int f = 0; f < KF; f++) {
    bool nz = false;
    [ForceUnroll] for (int w = 0; w < MW; w++) nz = nz || (s.fm[f][w] != 0u);
    if (nz) occ |= 1u << uint(f);
  }
  uint taken = occ;
  [ForceUnroll] for (int f = 0; f < KF; f++) {
    if (((occ >> uint(f)) & 1u) != 0u) {
      uint inm[MW], outm[MW];
      bool anyin = false, anyout = false;
      [ForceUnroll] for (int w = 0; w < MW; w++) {
        inm[w] = s.fm[f][w] & M[w];
        outm[w] = s.fm[f][w] & ~M[w];
        anyin = anyin || (inm[w] != 0u);
        anyout = anyout || (outm[w] != 0u);
      }
      if (anyin) {
        float4 nc = over(s.fc[f], c);
        if (!anyout) {
          s.fc[f] = nc;
        } else {
          bool placed = false;
          [ForceUnroll] for (int g = 0; g < KF; g++) {
            if (!placed && ((taken >> uint(g)) & 1u) == 0u) {
              placed = true;
              taken |= 1u << uint(g);
              [ForceUnroll] for (int w = 0; w < MW; w++) s.fm[g][w] = inm[w];
              s.fc[g] = nc;
            }
          }
          if (placed) {
            [ForceUnroll] for (int w = 0; w < MW; w++) s.fm[f][w] = outm[w];
          } else {
            float pi = float(popc(inm)), po = float(popc(outm));
            s.fc[f] = (s.fc[f] * po + nc * pi) / (pi + po);
            s.overflow++;
          }
        }
      }
    }
  }
}

void apply_all(inout State s, float4 c, bool opaque) {
  if (opaque) {
    [ForceUnroll] for (int f = 0; f < KF; f++) {
      [ForceUnroll] for (int w = 0; w < MW; w++) s.fm[f][w] = (f == 0) ? 0xFFFFFFFFu : 0u;
    }
    s.fc[0] = c;
    return;
  }
  [ForceUnroll] for (int f = 0; f < KF; f++) s.fc[f] = over(s.fc[f], c);
}

void b4_update(inout State s, float a, uint bits, float4 ib4, bool has_ib4) {
  float4 ak = has_ib4 ? ib4 : float4(a);
  [ForceUnroll] for (int k = 0; k < 4; k++) {
    if (((bits >> uint(k)) & 1u) != 0u) s.b4[k] = ak[k] + (1.0 - ak[k]) * s.b4[k];
  }
}

uint mask_bit(uint m[MW], uint k) {
  uint v = 0u;
  [ForceUnroll] for (int w = 0; w < MW; w++) if (uint(w) == (k >> 5)) v = (m[w] >> (k & 31u)) & 1u;
  return v;
}

[shader("compute")]
[numthreads(WT, 4, TPW)]
void resolve(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) {
  uint tx, ty;
  if (U.list_base != 0xFFFFFFFFu) {
    uint li = (gid.y * 65535u + gid.x) * uint(TPW) + lid.z;
    if (li >= U.list_n) return;
    uint t = cmds[U.list_base + li];
    tx = t % U.tiles_x;
    ty = t / U.tiles_x;
  } else {
    tx = gid.x * uint(TPW) + lid.z;
    ty = gid.y;
    if (tx >= U.tiles_x) return;
  }
  int px = int(U.px_x0 + tx * uint(WT) + lid.x), py = int(U.px_y0 + ty * 4u + lid.y);
  uint tb = U.tile_base + 3u * (ty * U.tiles_x + tx);
  uint start = cmds[tb], count = cmds[tb + 1u], dbase = cmds[tb + 2u];
  uint msb[4] = { U.msaa_bits & 255u, (U.msaa_bits >> 8) & 255u, (U.msaa_bits >> 16) & 255u, U.msaa_bits >> 24 };

  State s;
  [ForceUnroll] for (int f = 0; f < KF; f++) {
    [ForceUnroll] for (int w = 0; w < MW; w++) s.fm[f][w] = (f == 0) ? 0xFFFFFFFFu : 0u;
    s.fc[f] = float4(0.0);
  }
  s.fc[0] = U.init_color;
  [ForceUnroll] for (int w = 0; w < MW; w++) s.clip[w] = 0xFFFFFFFFu;
  s.clip_alpha = 1.0;
  s.clip_b4 = 15u;
  s.clip_on = false;
  s.b4 = float4(U.init_color.w);
  s.overflow = 0u;

  uint ncmd = count / 2u;
#if STAGE
  // Commands (2 words each) and their paints are staged in workgroup memory CH at a time, so the
  // per-command dependent loads (command word -> paint) are paid once per chunk, not per command.
  uint tid = lid.y * uint(WT) + lid.x;
  for (uint c0 = 0u; c0 < ncmd; c0 += CH) {
    uint nc = min(CH, ncmd - c0);
    GroupMemoryBarrierWithGroupSync();
    for (uint k = tid; k < 2u * nc; k += NT) sh_cmd[k] = cmds[start + 2u * c0 + k];
    GroupMemoryBarrierWithGroupSync();
    for (uint k = tid; k < PW * nc; k += NT) {
      uint ci = k / PW, wi = k - ci * PW;
      sh_paint[k] = paint_words[(sh_cmd[2u * ci] >> 16) * PW + wi];
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint ci = 0u; ci < nc; ci++) {
    uint w0 = sh_cmd[2u * ci];
    uint off = sh_cmd[2u * ci + 1u];
#else
  {
    for (uint ci = 0u; ci < ncmd; ci++) {
    uint w0 = cmds[start + 2u * ci];
    uint off = cmds[start + 2u * ci + 1u];
#endif
    uint op = w0 & 15u, x0 = (w0 >> 4) & 63u, x1 = (w0 >> 10) & 63u;
    if (op == 4u) { [ForceUnroll] for (int w = 0; w < MW; w++) s.clip[w] = 0u; s.clip_alpha = 1.0; s.clip_b4 = 15u; s.clip_on = true; continue; }
    if (op == 8u) { [ForceUnroll] for (int w = 0; w < MW; w++) s.clip[w] = 0xFFFFFFFFu; s.clip_alpha = 1.0; s.clip_b4 = 15u; s.clip_on = false; continue; }
    if (lid.x < x0 || lid.x > x1) continue;
    uint col = lid.x - x0;
    if (op == 5u) { [ForceUnroll] for (int w = 0; w < MW; w++) s.clip[w] = 0xFFFFFFFFu; s.clip_alpha = 1.0; s.clip_b4 = 15u; continue; }
    if (op == 6u) {
      uint base = dbase + off + (col * 4u + lid.y) * uint(MW);
      [ForceUnroll] for (int w = 0; w < MW; w++) s.clip[w] = sdata[base + uint(w)];
      s.clip_alpha = 1.0;
      s.clip_b4 = 15u;
      continue;
    }
    if (op == 7u) {
      uint aw = sdata[dbase + off + col * 2u], bw = sdata[dbase + off + col * 2u + 1u];
      [ForceUnroll] for (int w = 0; w < MW; w++) s.clip[w] = 0xFFFFFFFFu;
      s.clip_alpha = float((aw >> (8u * lid.y)) & 255u) / 255.0;
      s.clip_b4 = (bw >> (4u * lid.y)) & 15u;  // b_s is point-sampled: the clip is binary at each MSAA position
      continue;
    }
#if STAGE
    Paint p = load_paint(ci);
#else
    Paint p = load_paint_global(w0 >> 16);
#endif
    float4 ib4; bool has_ib4;
    float4 c = eval_paint(p, px, py, ib4, has_ib4);
    bool opaque = (p.kind & 256u) != 0u;
    bool clip_partial = false;
    uint clipbits = 15u;
    if (s.clip_on) {
      [ForceUnroll] for (int w = 0; w < MW; w++) clip_partial = clip_partial || (s.clip[w] != 0xFFFFFFFFu);
      clipbits = 0u;
      [ForceUnroll] for (int k = 0; k < 4; k++) clipbits |= mask_bit(s.clip, msb[k]) << uint(k);
      clipbits &= s.clip_b4;
    }
    float ca = s.clip_alpha;
#if SIMPLE
    // single fragment: every command composites as an alpha
    float cov;
    uint bits;
    if (op == 1u) {
      cov = clip_partial ? float(popc(s.clip)) / float(NS) : 1.0;
      bits = clipbits;
    } else if (op == 2u) {
      uint base = dbase + off + (col * 4u + lid.y) * uint(MW);
      uint M[MW];
      [ForceUnroll] for (int w = 0; w < MW; w++) M[w] = sdata[base + uint(w)] & s.clip[w];
      cov = float(popc(M)) / float(NS);
      bits = 0u;
      [ForceUnroll] for (int k = 0; k < 4; k++) bits |= mask_bit(M, msb[k]) << uint(k);
      bits &= clipbits;
    } else {
      uint aw = sdata[dbase + off + col * 2u], bw = sdata[dbase + off + col * 2u + 1u];
      cov = float((aw >> (8u * lid.y)) & 255u) / 255.0;
      if (clip_partial) cov *= float(popc(s.clip)) / float(NS);
      bits = ((bw >> (4u * lid.y)) & 15u) & clipbits;
    }
    cov *= ca;
    float4 cc = c * cov;
    s.fc[0] = (opaque && cov >= 1.0) ? cc : over(s.fc[0], cc);
    b4_update(s, c.w, bits, ib4, has_ib4 && op != 3u);
    }
  }
#else
    if (op == 1u) {
      if (ca < 1.0) {
        float4 cc = c * ca;
        apply_all(s, cc, false);
        b4_update(s, c.w, clipbits, ib4, has_ib4);
      } else if (clip_partial) {
        apply_mask(s, s.clip, c, opaque);
        b4_update(s, c.w, clipbits, ib4, has_ib4);
      } else {
        apply_all(s, c, opaque);
        b4_update(s, c.w, 15u, ib4, has_ib4);
      }
    } else if (op == 2u) {
      uint base = dbase + off + (col * 4u + lid.y) * uint(MW);
      uint M[MW];
      [ForceUnroll] for (int w = 0; w < MW; w++) M[w] = sdata[base + uint(w)] & s.clip[w];
      uint bits = 0u;
      [ForceUnroll] for (int k = 0; k < 4; k++) bits |= mask_bit(M, msb[k]) << uint(k);
      float4 cc = c * ca;
      apply_mask(s, M, cc, opaque && ca >= 1.0);
      b4_update(s, c.w, bits & clipbits, ib4, has_ib4);
    } else if (op == 3u) {
      uint aw = sdata[dbase + off + col * 2u], bw = sdata[dbase + off + col * 2u + 1u];
      float a = float((aw >> (8u * lid.y)) & 255u) / 255.0 * ca;
      if (clip_partial) a *= float(popc(s.clip)) / float(NS);
      uint bits = ((bw >> (4u * lid.y)) & 15u) & clipbits;
      apply_all(s, c * a, opaque && a >= 1.0);
      b4_update(s, c.w, bits, ib4, false);
    }
    }
  }
#endif

  float4 acc = float4(0.0);
#if SIMPLE
  acc = s.fc[0];
#else
  [ForceUnroll] for (int f = 0; f < KF; f++) acc += float(popc(s.fm[f])) * s.fc[f];
  acc /= float(NS);
#endif
  float4 ob4 = s.b4;
  uint lw = U.tiles_x * uint(WT);
  uint lp = uint(py - int(U.px_y0)) * lw + uint(px - int(U.px_x0));
  if (U.out_format == 0u) {
    outbuf[U.out_offset + 2u * lp] = pack8(acc);
    outbuf[U.out_offset + 2u * lp + 1u] = pack8(ob4);
  } else {
    outbuf[U.out_offset + 3u * lp] = f2h(acc.x) | (f2h(acc.y) << 16);
    outbuf[U.out_offset + 3u * lp + 1u] = f2h(acc.z) | (f2h(acc.w) << 16);
    outbuf[U.out_offset + 3u * lp + 2u] = pack8(ob4);
  }
}
