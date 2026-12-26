// What P6's kernels share: the pushed block, the bins' accessors, the output.
// With FOLDS a step's tiles were folded (bin_layout.h, "Groups"): the entries of one can be cut, the draws can lie on a
// base, and tiles without transparency say so. What P6 is left of such a step are solid draws of normal blending.
#pragma once
#ifndef FOLDS
#define FOLDS 0
#endif
#include "coverage2d_paint.slang"
#ifdef LIGHT
#include "coverage2d_light.slang"
#endif
#include "coverage2d_bin_float.slang"
#include "overlay_record.slang"
#include "../../cpp/render/coverage2d/include/palladion/render/coverage2d/bin_layout.h"

struct FinePush {
  uint* constants;
  uint* draws;
  uint* work;
  uint* report;
  uint4* pixels;  // motion.overlay.v2: 256 a tile, those of the tiles drawn here
  uint4* tiles;   // and a record a tile
  uint* pattern;
  uint* cover;  // of a step with groups (bin_layout.h)
  uint width, height, hard, fault, writeIds, zero;
  DescriptorHandle<WTexture2D<uint>> ids;
};
[[vk::push_constant]] ConstantBuffer<FinePush> g;

#include "coverage2d_grid.slang"
#define G2_AREA_UNIT (65536 / G2_GRID)
#define FINE_ENT G2_MAX_ENT
#define gWork g.work
#define gDraws g.draws
uint cU(uint i) { return g.constants[i]; }
uint at(uint region, uint stride, uint i, uint j) { return cU(C_REG+2u*region)+i*stride+j; }
bool failed() {
  uint e = 0u;
  [ForceUnroll] for (uint i=0u; i<6u; ++i) e |= g.report[K_ERROR+i];
  return e != 0u;
}
uint positionBit(uint j) { return (g.pattern[64] >> (8u*j)) & 255u; }
float gf(gc v) { return float(int(v)); }
int64_t gi(gc v) { return v; }
gc gpx(gc v) { return v >> G2_GRID_BITS; }

uint2 pixelOf(uint tile, uint lid) {
  uint tx = cU(C_TX);
  return 16u*uint2(tile%tx,tile/tx) + uint2(lid&15u,lid>>4);
}
// The entries of a tile, which folding can have cut. Then they lie in paint order.
struct Entries {
  uint first, n;
  bool ordered;
};
Entries entriesOf(uint tile) {
  Entries e;
  e.first = gWork[at(R_TOFF,1u,tile,0u)];
#if FOLDS
  const uint w = gWork[at(R_TCNT,1u,tile,0u)];
  e.n = w&0xffffu;
  e.ordered = (w&G2_ORDERED) != 0u;
#else
  e.n = gWork[at(R_TOFF,1u,tile+1u,0u)]-e.first;
  e.ordered = false;
#endif
  return e;
}
// Whether folding took a tile of R_TLIST from P6: it has one value after all, or is held.
bool folded(uint tile) { return FOLDS != 0 && (gWork[at(R_TCNT,1u,tile,0u)]&(G2_FLAT|G2_HELD)) != 0u; }
uint placeOf(uint tile) {
  const uint2 first = uint2(cU(C_WINDOW),cU(C_WINDOW+1u));
  const uint tx = cU(C_TX), end = cU(C_WINDOW+2u);
  return 256u*(end == 0u ? tile : (tile/tx-first.y)*(end-first.x)+tile%tx-first.x);
}
void writeId(uint2 p, uint entity) {
  if (g.writeIds != 0u && p.x < g.width && p.y < g.height) g.ids.Store(p,entity);
}
void writePixel(uint tile, uint lid, uint2 p, uint4 y5, uint entity, bool opaque) {
  if (opaque) ((uint2*)(g.pixels+placeOf(tile)))[lid] = y5.xy;
  else g.pixels[placeOf(tile)+lid] = y5;
  writeId(p,entity);
}
// The colour that the draws lie on; its alpha is none where they lie on nothing.
uint4 baseColor() { return FOLDS != 0 ? uint4(cU(C_BASE),cU(C_BASE+1),cU(C_BASE+2),cU(C_BASE+3)) : uint4(0u); }
// A pixel's record, from colours that may be held lower than their alphas.
uint4 recordOf(uint4 c, float4 keep) { return FOLDS != 0 && cU(C_CELLS) != 0u ? packCells(c) : packY5(FOLDS != 0 ? uint4(c.xyz << cU(C_ABOVE),c.w) : c,keep); }
float baseKeep() { return FOLDS != 0 && cU(C_BASE+3) != 0u ? 0.0f : 1.0f; }
// Whether all of a tile is opaque, whose shown entries begin with `solid`: a draw that covers it, or none.
bool opaqueTile(uint draw, bool solid) {
  return FOLDS != 0 && cU(C_UNNAMED) == 0u && (cU(C_BASE+3) != 0u || (solid && (gDraws[draw*G2_DRAW_WORDS+10u]&2u) != 0u));
}
// How much of a pixel a shape covers of which only the places are for sure.
uint placesOrArea(uint cov, uint places) {
#ifdef LIGHT
  return coverOf(cov,places);
#else
  return places*1024u;
#endif
}
// What a drawing covers of a pixel in part mixes what was there with itself, laid over all of it; and a pixel is the mean
// of its fragments. Both of encoded values as in a flat drawing, or with LIGHT of light.
uint4 partly(Drawn d, uint4 below, uint cov) {
#ifdef LIGHT
  const uint4 above = blend<true>(d.mode,below,d.color);
  return cov >= 65536u ? above : cov == 0u ? below : fixedOfLight(lerp(lightOfFixed(below),lightOfFixed(above),float(cov)*(1.0f/65536.0f)));
#else
  return blend<true>(d.mode,below,scaled(d.color,cov));
#endif
}
#ifdef LIGHT
// Which of a pixel's 64 places a shape covers says how several lie to one another in it, but how much it covers only to a
// place: a floor's thin lines sparkle far away. So the area is kept too, where the places bear it out, which they don't
// where a path covers itself; and what covers little of a pixel in all, or leaves little of it free, is laid by areas, each
// as if by chance over the others, which is off by less than half of the square of that little.
uint coverOf(uint cov, uint places) {
  // As far as 64 places by chance would stray from it: three times their deviation, and one.
  const float part = float(cov)*(1.0f/65536.0f), off = part-float(places)*(1.0f/64.0f);
  return abs(off) <= 0.375f*sqrt(part*(1.0f-part))+1.0f/64.0f ? cov : places*1024u;
}
struct Uneven {
  uint sum;
  [mutating] void add(uint cov) { sum += min(cov,65536u-cov); }
  float byPlaces() { return smoothstep(0.15f,0.35f,float(sum)*(1.0f/65536.0f)); }
};
uint4 meanOf(Fragments of, uint4 byAreas, Uneven uneven) {
  const float k = uneven.byPlaces();
  return k == 0.0f ? byAreas : k == 1.0f ? meanOf(of) : fixedOfLight(lerp(lightOfFixed(byAreas),lightOfFixed(meanOf(of)),k));
}
#endif
uint4 meanOf(Fragments of) {
#ifdef LIGHT
  float4 sum = float4(0.0f);
  [ForceUnroll] for (uint f=0u; f<kFragments; ++f) {
    const uint n = bitsOf(of.mask[f]);
    if (n == 64u) return of.color[f];
    if (n != 0u) sum += float(n)*lightOfFixed(of.color[f]);
  }
  return fixedOfLight(sum*(1.0f/64.0f));
#else
  return of.mean();
#endif
}
uint whatOf(uint db) { return PAINTS != 0 ? G2_WHAT(gDraws[db+10u]) : 0u; }  // PAINT_WHAT's word
// Four raw premultiplied channels. Add the rounding bit only after
// conversion: adding .5 to a float above 2^23 can change an exact integer.
uint4 fixedColor(uint db) {
  float4 f = asfloat(uint4(gDraws[db+11],gDraws[db+12],gDraws[db+13],gDraws[db+14])) * 16777216.0f;
  uint4 q = uint4(f);
  return q + uint4(f-float4(q)>=.5f);
}
