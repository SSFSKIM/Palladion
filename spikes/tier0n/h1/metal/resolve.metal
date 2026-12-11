// Production's Tier 0 resolve (shaders/tier0/tier0_resolve_common.slang, resolve.cpp) hand-ported to MSL, resolving
// production's strip format straight to a final colour over the scene's background (a 2D-only frame: no Y5), in
// four forms that share one per-pixel function:
//   tile_resolve   a tile shader in a render pass: each thread resolves its pixel into the imageblock, which the
//                  pass stores to the colour attachment once per tile (no intermediate in device memory);
//   frag_resolve   the same per pixel as a fragment shader over a full-screen triangle;
//   cs_rgba8       a compute kernel writing the final colour to an RGBA8 texture;
//   cs_y5          a compute kernel writing production's Y5 record (16 B a pixel, with b_s), the baseline.
// The `_b` forms of tile_resolve, cs_rgba8 and cs_y5 give each 32-thread SIMD group one 8 x 4 block of pixels, which
// lies inside one wide tile at every width (8 to 64), so a SIMD group walks one command list in lockstep; the plain
// forms map threads to pixels row-major (a SIMD group is a 32 x 1 run: four wide tiles' lists at width 8).
// Every pixel is written every frame: a wide tile with no command resolves to the background.
#include <metal_stdlib>
using namespace metal;
#pragma clang fp contract(off)

struct U {
  uint tiles_x, wide_w, width, height;
  float4 bg;  // the background, opaque, sRGB-encoded
  uint sample_bits, pad0, pad1, pad2;
};
struct Paint {
  uint flags, entity, r0, r1;
  float4 color;
  uint4 fixed_;
};

constant uint KF = 6u;
constant uint kOpaque = 256u;
constant uint kFixedOne = 1u << 24;

static uint mulFixed(uint a, uint b) {
  uint ah = a >> 12, al = a & 0xFFFu, bh = b >> 12, bl = b & 0xFFFu;
  uint low = al * bl + (1u << 23), mid = ah * bl + al * bh;
  return ah * bh + ((mid + (low >> 12)) >> 12);
}
static uint4 overFixed(uint4 dst, uint4 c) {
  uint k = kFixedOne - c.w;
  return c + uint4(mulFixed(k, dst.x), mulFixed(k, dst.y), mulFixed(k, dst.z), mulFixed(k, dst.w));
}
static uint4 meanFixed(uint4 a, uint na, uint4 b, uint nb) {
  uint n = na + nb;
  return (a * na + b * nb + uint4(n / 2u)) / n;
}
static uint distanceFixed(uint4 a, uint4 b) {
  uint4 e = (max(a, b) - min(a, b)) >> 10;
  return e.x * e.x + e.y * e.y + e.z * e.z + e.w * e.w;
}
static uint popc2(uint2 m) { return popcount(m.x) + popcount(m.y); }

struct Frags {
  uint2 fm[6];
  uint4 fc[6];
  void reset() {
    for (uint f = 0; f < KF; ++f) { fm[f] = uint2(0u); fc[f] = uint4(0u); }
    fm[0] = uint2(0xFFFFFFFFu);
  }
  void applyMask(uint2 M, uint4 c, bool opaque) {
    if ((M.x | M.y) == 0u) return;
    if (opaque) {
      int same = -1, freeSlot = -1;
      for (uint f = 0; f < KF; ++f) {
        fm[f] &= ~M;
        bool nz = (fm[f].x | fm[f].y) != 0u;
        if (nz && same < 0 && all(fc[f] == c)) same = int(f);
        if (!nz && freeSlot < 0) freeSlot = int(f);
      }
      int g = same >= 0 ? same : freeSlot;
      if (g < 0) {
        uint best = 0xFFFFFFFFu;
        for (uint f = 0; f < KF; ++f) {
          uint d = distanceFixed(fc[f], c);
          if (d < best) { best = d; g = int(f); }
        }
        fc[g] = meanFixed(fc[g], popc2(fm[g]), c, popc2(M));
        fm[g] |= M;
        return;
      }
      if (g == freeSlot) fc[g] = c;
      fm[g] |= M;
      return;
    }
    uint occupied = 0u;
    for (uint f = 0; f < KF; ++f) if ((fm[f].x | fm[f].y) != 0u) occupied |= 1u << f;
    uint taken = occupied;
    for (uint f = 0; f < KF; ++f) {
      if (((occupied >> f) & 1u) == 0u) continue;
      uint2 inM = fm[f] & M, outM = fm[f] & ~M;
      if ((inM.x | inM.y) == 0u) continue;
      uint4 nc = overFixed(fc[f], c);
      if ((outM.x | outM.y) == 0u) { fc[f] = nc; continue; }
      int g = -1;
      for (uint k = 0; k < KF; ++k) if (g < 0 && ((taken >> k) & 1u) == 0u) g = int(k);
      if (g >= 0) {
        taken |= 1u << uint(g);
        fm[g] = inM; fc[g] = nc; fm[f] = outM;
      } else {
        fc[f] = meanFixed(fc[f], popc2(outM), nc, popc2(inM));
      }
    }
  }
  void applyAll(uint4 c, bool opaque) {
    if (opaque) {
      for (uint f = 0; f < KF; ++f) fm[f] = uint2(f == 0u ? 0xFFFFFFFFu : 0u);
      fc[0] = c;
      return;
    }
    for (uint f = 0; f < KF; ++f) fc[f] = overFixed(fc[f], c);
  }
  float4 mean() const {
    uint4 acc = uint4(0u);
    for (uint f = 0; f < KF; ++f) acc += popc2(fm[f]) * fc[f];
    return float4((acc + uint4(32u)) >> 6) * (1.0f / 16777216.0f);
  }
};

struct Res {
  float4 c;  // premultiplied overlay colour
  float4 t;  // transmittance at the four 3D positions
};

// The wide tile of a pixel: its tile words and the pixel's place in it.
struct Site {
  uint4 tw;
  uint lx, ly;
};
static Site site_of(uint px, uint py, constant U& u, device const uint4* tiles) {
  const uint ww = u.wide_w, tx = px / ww;
  Site s;
  s.tw = tiles[(py >> 2) * u.tiles_x + tx];
  s.lx = px - tx * ww;
  s.ly = py & 3u;
  return s;
}

// One pixel over its wide tile's commands (production's Pixel::apply, resolveTile). BS also tracks b_s; CX false
// compiles the fragment arithmetic out (production's resolve_simple: only for wide tiles with no complex 4 x 4 tile).
template <bool BS, bool CX = true>
static Res resolve_site(Site st, constant U& u, device const uint2* cmds, device const uint* data,
                        device const Paint* paints) {
  const uint4 tw = st.tw;
  const uint lx = st.lx, ly = st.ly;
  const uint start = tw.x, count = tw.y, dbase = tw.z;
  const bool frag = CX && ((tw.w >> (lx >> 2)) & 1u) != 0u;
  Res r;
  r.c = float4(0.0f);
  r.t = float4(1.0f);
  Frags F;
  if (CX && frag) F.reset();
  for (uint ci = 0; ci < count; ++ci) {
    const uint2 cw = cmds[start + ci];
    const uint w0 = cw.x, op = w0 & 15u, x0 = (w0 >> 4) & 63u, x1 = (w0 >> 10) & 63u;
    if (lx < x0 || lx > x1) continue;
    const uint col = lx - x0;
    const Paint p = paints[w0 >> 16];
    const bool opaque = (p.flags & kOpaque) != 0u;
    float cov = 1.0f;
    uint cov255 = 255u, bits = 15u;
    uint2 M = uint2(0xFFFFFFFFu);
    if (op == 2u) {
      const uint b = dbase + cw.y + (col * 4u + ly) * 2u;
      M = uint2(data[b], data[b + 1u]);
      cov = float(popc2(M)) * (1.0f / 64.0f);
      if (BS) {
        bits = 0u;
        for (uint k = 0; k < 4u; ++k) {
          uint s = (u.sample_bits >> (8u * k)) & 255u;
          bits |= (((s < 32u ? M.x : M.y) >> (s & 31u)) & 1u) << k;
        }
      }
    } else if (op == 3u) {
      const uint aw = data[dbase + cw.y + col * 2u];
      cov255 = (aw >> (8u * ly)) & 255u;
      cov = float(cov255) * (1.0f / 255.0f);
      if (BS) bits = (data[dbase + cw.y + col * 2u + 1u] >> (4u * ly)) & 15u;
    }
    if (!CX || !frag) {
      const float4 cc = p.color * cov;
      r.c = (opaque && cov >= 1.0f) ? cc : cc + (1.0f - cc.w) * r.c;
    } else if (op == 2u) {
      F.applyMask(M, p.fixed_, opaque);
    } else {
      F.applyAll((p.fixed_ * cov255 + uint4(127u)) / 255u, opaque && cov255 == 255u);
    }
    if (BS) {
      const float om = 1.0f - p.color.w;
      for (uint k = 0; k < 4u; ++k)
        if (((bits >> k) & 1u) != 0u) r.t[k] = r.t[k] * om;
    }
  }
  if (CX && frag) r.c = F.mean();
  return r;
}
template <bool BS>
static Res resolve_pixel(uint px, uint py, constant U& u, device const uint4* tiles, device const uint2* cmds,
                         device const uint* data, device const Paint* paints) {
  return resolve_site<BS>(site_of(px, py, u, tiles), u, cmds, data, paints);
}

static float4 over_background(float4 c, float4 bg) { return c + (1.0f - c.w) * bg; }

struct TileOut {
  float4 color [[color(0)]];
};

// Thread i of a (tw x th) group, tw a multiple of 8 and th of 4: its pixel in the group when each SIMD group of 32
// takes an 8 x 4 block.
static ushort2 block_pixel(ushort2 lid, ushort tw) {
  const uint i = uint(lid.y) * tw + lid.x, b = i >> 5, j = i & 31u, bpr = tw >> 3;
  return ushort2((b % bpr) * 8u + (j & 7u), (b / bpr) * 4u + (j >> 3));
}

kernel void tile_resolve_b(imageblock<TileOut, imageblock_layout_implicit> ib, constant U& u [[buffer(0)]],
                           device const uint4* tiles [[buffer(1)]], device const uint2* cmds [[buffer(2)]],
                           device const uint* data [[buffer(3)]], device const Paint* paints [[buffer(4)]],
                           ushort2 lid [[thread_position_in_threadgroup]], ushort2 tsz [[threads_per_threadgroup]],
                           uint2 gid [[thread_position_in_grid]]) {
  const ushort2 lp = block_pixel(lid, tsz.x);
  const uint2 p = gid - uint2(lid) + uint2(lp);
  if (p.x >= u.width || p.y >= u.height) return;
  Res r = resolve_pixel<false>(p.x, p.y, u, tiles, cmds, data, paints);
  TileOut o;
  o.color = over_background(r.c, u.bg);
  ib.write(o, lp);
}

// tile2: two tile dispatches in one render pass, as production splits its resolve: the simple kernel (no fragment
// state) writes every pixel of the wide tiles with no complex 4 x 4 tile, then the complex kernel writes the rest.
// The imageblock holds the first dispatch's writes until the pass stores it once.
kernel void tile_simple_b(imageblock<TileOut, imageblock_layout_implicit> ib, constant U& u [[buffer(0)]],
                          device const uint4* tiles [[buffer(1)]], device const uint2* cmds [[buffer(2)]],
                          device const uint* data [[buffer(3)]], device const Paint* paints [[buffer(4)]],
                          ushort2 lid [[thread_position_in_threadgroup]], ushort2 tsz [[threads_per_threadgroup]],
                          uint2 gid [[thread_position_in_grid]]) {
  const ushort2 lp = block_pixel(lid, tsz.x);
  const uint2 p = gid - uint2(lid) + uint2(lp);
  if (p.x >= u.width || p.y >= u.height) return;
  const Site st = site_of(p.x, p.y, u, tiles);
  if (st.tw.w != 0u) return;
  Res r = resolve_site<false, false>(st, u, cmds, data, paints);
  TileOut o;
  o.color = over_background(r.c, u.bg);
  ib.write(o, lp);
}
kernel void tile_complex_b(imageblock<TileOut, imageblock_layout_implicit> ib, constant U& u [[buffer(0)]],
                           device const uint4* tiles [[buffer(1)]], device const uint2* cmds [[buffer(2)]],
                           device const uint* data [[buffer(3)]], device const Paint* paints [[buffer(4)]],
                           ushort2 lid [[thread_position_in_threadgroup]], ushort2 tsz [[threads_per_threadgroup]],
                           uint2 gid [[thread_position_in_grid]]) {
  const ushort2 lp = block_pixel(lid, tsz.x);
  const uint2 p = gid - uint2(lid) + uint2(lp);
  if (p.x >= u.width || p.y >= u.height) return;
  const Site st = site_of(p.x, p.y, u, tiles);
  if (st.tw.w == 0u) return;
  Res r = resolve_site<false, true>(st, u, cmds, data, paints);
  TileOut o;
  o.color = over_background(r.c, u.bg);
  ib.write(o, lp);
}

// Diagnostic (wrong output by design): the tile pass with no resolve, the background only: its fixed cost.
kernel void tile_bg(imageblock<TileOut, imageblock_layout_implicit> ib, constant U& u [[buffer(0)]],
                    ushort2 lid [[thread_position_in_threadgroup]]) {
  TileOut o;
  o.color = u.bg;
  ib.write(o, lid);
}

kernel void tile_resolve(imageblock<TileOut, imageblock_layout_implicit> ib, constant U& u [[buffer(0)]],
                         device const uint4* tiles [[buffer(1)]], device const uint2* cmds [[buffer(2)]],
                         device const uint* data [[buffer(3)]], device const Paint* paints [[buffer(4)]],
                         ushort2 lid [[thread_position_in_threadgroup]], uint2 gid [[thread_position_in_grid]]) {
  if (gid.x >= u.width || gid.y >= u.height) return;
  Res r = resolve_pixel<false>(gid.x, gid.y, u, tiles, cmds, data, paints);
  TileOut o;
  o.color = over_background(r.c, u.bg);
  ib.write(o, lid);
}

struct VOut {
  float4 pos [[position]];
};
vertex VOut fullscreen_vertex(uint vid [[vertex_id]]) {
  VOut o;
  float2 p = float2((vid << 1) & 2u, vid & 2u);
  o.pos = float4(p * 2.0f - 1.0f, 0.0f, 1.0f);
  return o;
}
fragment float4 frag_resolve(VOut in [[stage_in]], constant U& u [[buffer(0)]], device const uint4* tiles [[buffer(1)]],
                             device const uint2* cmds [[buffer(2)]], device const uint* data [[buffer(3)]],
                             device const Paint* paints [[buffer(4)]]) {
  uint2 p = uint2(in.pos.xy);
  Res r = resolve_pixel<false>(p.x, p.y, u, tiles, cmds, data, paints);
  return over_background(r.c, u.bg);
}

kernel void cs_rgba8(constant U& u [[buffer(0)]], device const uint4* tiles [[buffer(1)]], device const uint2* cmds [[buffer(2)]],
                     device const uint* data [[buffer(3)]], device const Paint* paints [[buffer(4)]],
                     texture2d<float, access::write> out [[texture(0)]], uint2 gid [[thread_position_in_grid]]) {
  if (gid.x >= u.width || gid.y >= u.height) return;
  Res r = resolve_pixel<false>(gid.x, gid.y, u, tiles, cmds, data, paints);
  out.write(over_background(r.c, u.bg), gid);
}

kernel void cs_rgba8_b(constant U& u [[buffer(0)]], device const uint4* tiles [[buffer(1)]], device const uint2* cmds [[buffer(2)]],
                       device const uint* data [[buffer(3)]], device const Paint* paints [[buffer(4)]],
                       texture2d<float, access::write> out [[texture(0)]], ushort2 lid [[thread_position_in_threadgroup]],
                       ushort2 tsz [[threads_per_threadgroup]], uint2 tg [[threadgroup_position_in_grid]]) {
  const uint2 p = tg * uint2(tsz) + uint2(block_pixel(lid, tsz.x));
  if (p.x >= u.width || p.y >= u.height) return;
  Res r = resolve_pixel<false>(p.x, p.y, u, tiles, cmds, data, paints);
  out.write(over_background(r.c, u.bg), p);
}

kernel void cs_y5_b(constant U& u [[buffer(0)]], device const uint4* tiles [[buffer(1)]], device const uint2* cmds [[buffer(2)]],
                    device const uint* data [[buffer(3)]], device const Paint* paints [[buffer(4)]],
                    device uint4* y5 [[buffer(5)]], ushort2 lid [[thread_position_in_threadgroup]],
                    ushort2 tsz [[threads_per_threadgroup]], uint2 tg [[threadgroup_position_in_grid]]) {
  const uint2 p = tg * uint2(tsz) + uint2(block_pixel(lid, tsz.x));
  if (p.x >= u.width || p.y >= u.height) return;
  Res r = resolve_pixel<true>(p.x, p.y, u, tiles, cmds, data, paints);
  const float4 b = float4(1.0f) - r.t;
  const half4 hc = half4(r.c), hb = half4(b);
  y5[p.y * u.width + p.x] = uint4(as_type<uint>(half2(hc.xy)), as_type<uint>(half2(hc.zw)),
                                  as_type<uint>(half2(hb.xy)), as_type<uint>(half2(hb.zw)));
}

// y5c's second pass: production's two-pass shape for a 2D-only frame (resolve to Y5, then a composite reads Y5 and
// writes the final colour), with the least composite there can be: the overlay halves over the background.
kernel void cs_compose(constant U& u [[buffer(0)]], device const uint4* y5 [[buffer(5)]],
                       texture2d<float, access::write> out [[texture(0)]], uint2 gid [[thread_position_in_grid]]) {
  if (gid.x >= u.width || gid.y >= u.height) return;
  const uint4 w = y5[gid.y * u.width + gid.x];
  const float4 c = float4(float2(as_type<half2>(w.x)), float2(as_type<half2>(w.y)));
  out.write(over_background(c, u.bg), gid);
}

kernel void cs_y5(constant U& u [[buffer(0)]], device const uint4* tiles [[buffer(1)]], device const uint2* cmds [[buffer(2)]],
                  device const uint* data [[buffer(3)]], device const Paint* paints [[buffer(4)]],
                  device uint4* y5 [[buffer(5)]], uint2 gid [[thread_position_in_grid]]) {
  if (gid.x >= u.width || gid.y >= u.height) return;
  Res r = resolve_pixel<true>(gid.x, gid.y, u, tiles, cmds, data, paints);
  const float4 b = float4(1.0f) - r.t;
  const half4 hc = half4(r.c), hb = half4(b);
  y5[gid.y * u.width + gid.x] = uint4(as_type<uint>(half2(hc.xy)), as_type<uint>(half2(hc.zw)),
                                      as_type<uint>(half2(hb.xy)), as_type<uint>(half2(hb.zw)));
}
