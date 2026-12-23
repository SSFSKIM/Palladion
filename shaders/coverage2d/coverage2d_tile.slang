// N5 G.2 P6: one 16x16 tile per group, a batch of its entries at once. No
// subgroup operation, so every executor runs the same kernel.
//
// The work is one lane per (segment, pixel) the segment meets. That lane
// computes what the segment adds to the winding at all 64 samples, against
// the winding at the pixel's upper left corner. Within one pixel that is
// a mask and ONE sign (see `pair`), so a pixel only counts masks, and the
// tests on a segment are never repeated by the lanes of a pixel.
//
// Nearly every tile is one batch, and this file as it stands draws those. It
// leaves the others to its BATCHED form (coverage2d_batch.slang) through
// R_DENSE: there a census of all batches first finds which pixels are
// complex and which entry each starts at, then each batch is drawn in paint
// order, and a batch that overflows is halved. The two are separate kernels
// because a pixel's state held over the batches takes registers, which cost
// every tile a third of its speed on the L4. A tile with a single entry
// that does not fit goes on to coverage2d_fine.slang through K_HARD. A
// kernel writes nothing of a tile it leaves.
// The function is oracle.cpp's; the notes say why each form equals it.
#ifndef BATCHED
#define BATCHED 0
#endif
#include "coverage2d_fine_common.slang"
#include "coverage2d_pair.slang"

#define ENTRIES 32  // a batch; bits of one word
#define EDGED 16    // of them with segments
#define ITEMS 512   // (segment, pixel row); at most G2_MAX_ENT, whose array it reuses
#define PAIRS 512   // (segment, pixel) in visible pixels; at most 1023
#define SLOTS 512   // (entry, edge pixel), visible; at most 1024
static const uint kEnd = 1023u;
static const float kInvGrid = 1.0f/float(G2_GRID);

groupshared uint sKey[G2_MAX_ENT];  // the sort's keys, then the items
#define sItem sKey
groupshared uint sOrd[G2_MAX_ENT];
#if PAINTS && !BATCHED
groupshared uint sTop;  // one past the last edged entry
#endif
#if PAINTS
groupshared uint sSampled;  // one past the last entry whose blend is not linear
#endif
groupshared uint sCut, sHard, sItems, sSlots, sFront, sBack, sEdgedCount, sSolid, sTake;
groupshared uint4 sEnt[ENTRIES];    // its draw's words, segment count, first segment, edged ordinal
groupshared int sBackdrop[ENTRIES];
groupshared uint4 sColor[ENTRIES];  // or a gradient's words
groupshared float sKeep[ENTRIES];   // 1 - alpha
#if PAINTS
groupshared uint sWhat[ENTRIES];
#endif
groupshared uint sEdge[EDGED];      // edged ordinal -> entry | even/odd << 8 | opaque << 9
groupshared uint sBase[EDGED];
groupshared uint sPrefix[EDGED+1];  // segments before
groupshared int sK[EDGED];          // winding at the tile's corner less its segments' share
groupshared uint sCorner[EDGED*4];  // per row, a byte: endpoints left of the tile that step there
groupshared uint sSteps[EDGED];     // how many such endpoints
groupshared uint sCross[EDGED*4];   // per row, a byte: segments that cross its top line
groupshared uint sWind[EDGED*64];   // per pixel, a byte: crossings, then the winding at its corner
groupshared uint sTouch[EDGED*8];   // per row, 16 bits: the pixels whose closed box a segment meets
groupshared uint sVisible[256];     // per pixel: the entries whose edges show there
groupshared uint sPixel[256];       // its first slot | complex << 16
groupshared uint sSlotA[SLOTS], sSlotB[SLOTS];  // list head, description; then the result
groupshared uint2 sMask[PAIRS];
groupshared int sArea[PAIRS];
groupshared uint sLink[PAIRS];      // what to compute; then next | negative << 10 | directions << 11 | segment << 15

// A row of signed bytes, held as the sum of w << 8 c modulo 2^32, with every
// partial sum in [-127,127]: one product gives the sums up to each byte, and
// the bias makes them bytes again. No partial sum of an entry exceeds its
// |backdrop| plus the steps counted on the left and in the row, which the
// kernel checks; an entry has at most 255 segments, so the counts fit.
uint sums(uint v) { return v*0x01010101u + 0x80808080u; }
int digit(uint biased, uint c) { return int((biased >> (8u*c)) & 255u) - 128; }

float area_right(float xa, float xb, float j) {
  float u0 = (j+1.0f)-xa, u1 = (j+1.0f)-xb, du = u1-u0;
  if (abs(du) < 1e-6f) {
    float u = 0.5f*(u0+u1);
    return u <= 0.0f ? 0.0f : (u >= 1.0f ? 1.0f : u);
  }
  float F1 = u1 <= 0.0f ? 0.0f : (u1 >= 1.0f ? u1-0.5f : (0.5f*u1)*u1);
  float F0 = u0 <= 0.0f ? 0.0f : (u0 >= 1.0f ? u0-0.5f : (0.5f*u0)*u0);
  return divide(F1-F0,du);
}
uint cov_of(int a, uint rule) {
  a = abs(a);
  if (rule != 0u) {
    a &= 131071;
    return uint(a > 65536 ? 131072-a : a);
  }
  return uint(min(a,65536));
}

int4 segment(uint q, uint j, int2 origin) {
  const uint b = at(R_SEGT,G2_SEG_WORDS,sBase[q]+j,0u);
  return int4(int(gWork[b]),int(gWork[b+1u]),int(gWork[b+2u]),int(gWork[b+3u])) - origin.xyxy;
}

// floor(n / d) for d > 0 where it lies in the tile's columns; elsewhere a
// value on the same side of them.
int floorIn(int64_t n, int64_t d) { return floorNear(n,d,18.0f); }

// l's term of the pixel's winding integral, 2^-16 of a pixel (oracle.cpp's
// analytic branch: the same float operations in the same order).
int area(Line l, int2 corner) {
  int a = 0;
  if (l.p.x < corner.x && l.p.y > corner.y) a -= clamp(corner.y+kG-l.p.y,0,kG)*G2_AREA_UNIT;
  if (l.p.z < corner.x && l.p.w > corner.y) a += clamp(corner.y+kG-l.p.w,0,kG)*G2_AREA_UNIT;
  if (l.dir == 0) return a;
  const int ya = max(l.yt,corner.y), yb = min(l.yt+l.dy,corner.y+kG);
  if (ya >= yb) return a;
  const int64_t x = int64_t(l.xt-corner.x)*int64_t(l.dy);
  const int64_t na = x+int64_t(ya-l.yt)*int64_t(l.dx), nb = x+int64_t(yb-l.yt)*int64_t(l.dx);
  if (max(na,nb) <= 0) return a+l.dir*(yb-ya)*G2_AREA_UNIT;
  if (min(na,nb) >= int64_t(kG)*int64_t(l.dy)) return a;
  const float slope = divide(float(l.dx),float(l.dy));
  float xa, xb;
  if (ya-l.yt <= l.yt+l.dy-yb) {
    const float x0 = float(l.xt-corner.x);
    xa = x0+float(ya-l.yt)*slope;
    xb = x0+float(yb-l.yt)*slope;
  } else {
    const float x1 = float(l.xt+l.dx-corner.x);
    xa = x1-float(l.yt+l.dy-ya)*slope;
    xb = x1-float(l.yt+l.dy-yb)*slope;
  }
  const float h = float(yb-ya)*kInvGrid;
  // Not a literal 0: Slang would fold (1-a)-(1-b) to b-a, another float.
  const float v = h*area_right(xa*kInvGrid,xb*kInvGrid,asfloat(g.zero));
  return a+l.dir*int(floor(v*65536.0f+0.5f));
}

// Is this pixel's list one open chain, linked end to start inside the closed
// pixel, without a fold back, weakly monotone in x or in y? (oracle.cpp's
// single arc.) A link outside the pixel is not looked for: its successor
// then counts as a head, which already refuses the pixel, except where that
// link closes the chain; the last test is for that one. Under monotony two
// linked segments can only fold back along an axis.
bool arc(uint head, uint q, uint n, uint directions, int2 origin) {
  if ((directions&3u) == 3u && (directions&12u) == 12u) return false;
  uint start[8], end[8], sign[8], which[8];
  uint k = head;
  [ForceUnroll] for (uint i=0u; i<8u; ++i) {
    start[i] = 0xfffffffeu;
    end[i] = 0xffffffffu;
    sign[i] = 0u;
    which[i] = 0u;
    if (k != kEnd) {
      const uint link = sLink[k];
      const int4 p = segment(q,link>>15,origin);
      if (all(p.xy >= 0) && all(p.xy <= kG)) start[i] = uint(p.x)|(uint(p.y)<<16);
      if (all(p.zw >= 0) && all(p.zw <= kG)) end[i] = uint(p.z)|(uint(p.w)<<16);
      sign[i] = (link>>11)&15u;
      which[i] = link>>15;
      k = link&1023u;
    }
  }
  bool ok = true;
  uint next = 0u, used = 0u;
  [ForceUnroll] for (uint i=0u; i<8u; ++i) {
    uint to = 15u;
    [ForceUnroll] for (uint j=0u; j<8u; ++j)
      if (i != j && end[i] == start[j]) {
        const uint a = sign[i], b = sign[j], both = a|b;
        if (to != 15u || ((used>>j)&1u) != 0u) ok = false;
        if (((both&3u) == 0u && (both&12u) == 12u) || ((both&12u) == 0u && (both&3u) == 3u)) ok = false;
        to = j;
        used |= 1u<<j;
      }
    next |= to<<(4u*i);
  }
  const uint heads = ~used & ((1u<<n)-1u);
  if (!ok || countbits(heads) != 1u) return false;
  const uint first = firstbitlow(heads);
  uint last = first, length = 1u;
  [ForceUnroll] for (uint i=0u; i<7u; ++i) {
    const uint to = (next>>(4u*last))&15u;
    if (to != 15u) { last = to; ++length; }
  }
  if (length != n) return false;
  uint a = 0u, b = 0u;
  [ForceUnroll] for (uint i=0u; i<8u; ++i) {
    if (i == first) a = which[i];
    if (i == last) b = which[i];
  }
  return any(segment(q,a,origin).xy != segment(q,b,origin).zw);
}

// Which limit a tile exceeds, kept above its number for the tests.
static const uint kWinding = 1u, kLength = 2u, kItems = 3u, kSlots = 4u, kPairs = 5u, kEntries = 6u;
void leave(uint lid, uint tile, uint why) {
  if (lid != 0u) return;
#if BATCHED
  uint* left = g.report+K_HARD;
#else
  uint* left = g.work+at(R_DENSE,1u,0u,0u);
#endif
  uint i;
  InterlockedAdd(left[0],1u,i);
  left[3u+i] = tile|(why<<24);
}

// The 3D pattern's four positions, of a mask.
uint pointsOf(uint2 m) {
  return ((m.x>>8)&1u)|(((m.x>>24)&1u)<<1)|(((m.y>>8)&1u)<<2)|(((m.y>>24)&1u)<<3);
}

// A tile is one batch, or many, counted and then drawn.
static const uint kOnly = 0u, kCensus = 1u, kDraw = 2u;

[shader("compute")]
[numthreads(256,1,1)]
void fineTiles(uint3 group : SV_GroupID, uint lid : SV_GroupIndex) {
  if (failed()) return;
#if BATCHED
  const uint tile = gWork[at(R_DENSE,1u,group.x,3u)]&0xffffffu;
#else
  const uint tile = gWork[at(R_TLIST,1u,group.x,0u)];
#endif
  const uint first = gWork[at(R_TOFF,1u,tile,0u)], n = gWork[at(R_TOFF,1u,tile+1u,0u)]-first;
  const uint2 p = pixelOf(tile,lid);
  const int2 origin = int2(p & ~15u)*kG;
  const uint row = lid>>4, col = lid&15u;

  if (lid == 0u) sCut = 0u;
#if PAINTS && !BATCHED
  if (lid == 0u) sTop = 0u;
#endif
#if PAINTS
  if (lid == 0u) sSampled = 0u;
#endif
  for (uint i=lid; i<n; i+=256u) sKey[i] = gWork[at(R_ENT,G2_ENT_WORDS,first+i,0u)];
  GroupMemoryBarrierWithGroupSync();
  for (uint i=lid; i<n; i+=256u) {  // draws are distinct within a tile
    const uint k = sKey[i];
    uint rank = 0u;
    for (uint j=0u; j<n; ++j) rank += sKey[j] < k ? 1u : 0u;
    sOrd[rank] = i;
    const uint e = at(R_ENT,G2_ENT_WORDS,first+i,0u);
    const bool solid = gWork[at(R_PT,G2_PT_WORDS,gWork[e+1u],0u)] == 0u;
    if (solid && (gDraws[k*G2_DRAW_WORDS+10u]&2u) != 0u) InterlockedMax(sCut,rank);
#if PAINTS && !BATCHED
    if (!solid) InterlockedMax(sTop,rank+1u);
#endif
#if PAINTS
    if (!linearBlend(PAINT_BLEND(whatOf(k*G2_DRAW_WORDS)))) InterlockedMax(sSampled,rank+1u);
#endif
  }
  GroupMemoryBarrierWithGroupSync();
  const uint cut = sCut, entries = n-cut;
#if PAINTS
  const uint lowest = at(R_ENT,G2_ENT_WORDS,first+sOrd[cut],0u);
  const bool allOpaque = opaqueTile(gWork[lowest],gWork[at(R_PT,G2_PT_WORDS,gWork[lowest+1u],0u)] == 0u);
  const uint many = sSampled > cut ? 1u : 2u;  // edges that make a pixel complex
#else
  const bool allOpaque = false;
  const uint many = 2u;
#endif
#if PAINTS && !BATCHED
  if (sTop <= cut) {  // nothing but draws that cover it: each pixel by itself
    uint4 c = baseColor();
    float k = baseKeep();
    uint last = 0u;
    for (uint s=cut; s<n; ++s) {
      const uint db = sKey[sOrd[s]]*G2_DRAW_WORDS;
      const Drawn d = drawn(gDraws,paintWords(db),1.0f-asfloat(gDraws[db+14u]),whatOf(db),p);
      c = blend(d.mode,c,d.color);
      k *= d.keep;
      last = gDraws[db+15u];
    }
    writePixel(tile,lid,p,packY5(c,float4(k)),last,allOpaque);
    return;
  }
#endif

#if BATCHED
  // The batch is [from, from + take) of the tile's entries. These three are
  // the same in every lane.
  uint from = 0u, limit = ENTRIES;
  uint step = kCensus;
#else
  const uint from = 0u, limit = ENTRIES;
  const uint step = kOnly;
  if (entries > ENTRIES) {
    leave(lid,tile,kEntries);
    return;
  }
#endif
  uint start = 0u, touching = 0u;  // this pixel's first shown entry and its edged ones, over all batches
  float4 keep = float4(baseKeep());
  uint entity = 0u;
  bool edges = false;
  uint4 colour = baseColor();
  Fragments fragments;
#if BATCHED
  fragments.reset(colour);
  while (from < entries)
#endif
  {
    // ------------------------------------------------ the batch
    const uint want = min(limit,entries-from);
    if (lid == 0u) sHard = sItems = sSlots = sFront = sBack = 0u;
    if (lid < EDGED*4) sCorner[lid] = sCross[lid] = 0u;
    if (lid < EDGED) sSteps[lid] = 0u;
    if (lid < want) {
      const uint e = at(R_ENT,G2_ENT_WORDS,first+sOrd[cut+from+lid],0u);
      const uint db = gWork[e]*G2_DRAW_WORDS, pt = at(R_PT,G2_PT_WORDS,gWork[e+1u],0u);
      sEnt[lid] = uint4(db,gWork[pt],gWork[pt+3u],0u);
      sBackdrop[lid] = int(gWork[pt+2u]);
      sColor[lid] = paintWords(db);
#if PAINTS
      sWhat[lid] = whatOf(db);
#endif
      sKeep[lid] = 1.0f-asfloat(gDraws[db+14u]);
    }
    GroupMemoryBarrierWithGroupSync();
    if (lid == 0u) {
      uint edged = 0u, total = 0u, solid = 0u, s = 0u;
      for (; s<want; ++s) {
        const uint count = sEnt[s].y;
        if (count == 0u) {
          solid |= 1u<<s;
          continue;
        }
        if (edged == EDGED) break;
        if (count > 255u || abs(sBackdrop[s]) > 127) sHard = kWinding;
        const uint flags = gDraws[sEnt[s].x+10u];
        sEdge[edged] = s|((flags&3u)<<8);
        sBase[edged] = sEnt[s].z;
        sK[edged] = sBackdrop[s];
        sPrefix[edged] = total;
        sEnt[s].w = edged;
        total += count;
        ++edged;
      }
      sPrefix[edged] = total;
      sEdgedCount = edged;
      sSolid = solid;
      sTake = s;
    }
    GroupMemoryBarrierWithGroupSync();
    if (sHard != 0u) {
      leave(lid,tile,sHard);
      return;
    }
    const uint edged = sEdgedCount, take = sTake;
#if !BATCHED
    if (take < entries) {
      leave(lid,tile,kEntries);
      return;
    }
#endif
    uint visible = 0u, covered = sSolid, slot = 0u;
    if (edged != 0u) {
      // One lane per segment: the rows its closed extent reaches.
      for (uint i=lid; i<edged*64u; i+=256u) sWind[i] = 0u;
      if (lid < edged*8u) sTouch[lid] = 0u;
      for (uint i=lid; i<sPrefix[edged]; i+=256u) {
        uint q = 0u;
        while (sPrefix[q+1u] <= i) ++q;
        const uint j = i-sPrefix[q];
        const int4 s = segment(q,j,origin);
        if (uint(abs(s.x-s.z))+uint(abs(s.y-s.w)) > (1u<<23)) sHard = kLength;  // `pair`'s 32 bits
        // An end left of the tile steps every row from the first at or below it.
        const int a = s.x < 0 && s.y > 0 ? (s.y+kG-1)>>G2_GRID_BITS : 16;
        const int b = s.z < 0 && s.w > 0 ? (s.w+kG-1)>>G2_GRID_BITS : 16;
        if (min(a,16) != min(b,16)) {
          if (a < 16) InterlockedAdd(sCorner[4u*q+uint(a>>2)],0u-(1u<<(8*(a&3))));
          if (b < 16) InterlockedAdd(sCorner[4u*q+uint(b>>2)],1u<<(8*(b&3)));
          InterlockedAdd(sSteps[q],2u);
        }
        const int r0 = max((min(s.y,s.w)-1)>>G2_GRID_BITS,0), r1 = min(max(s.y,s.w)>>G2_GRID_BITS,15);
        if (r0 > r1) continue;
        uint at;
        InterlockedAdd(sItems,uint(r1-r0+1),at);
        for (int r=r0; r<=r1 && at<ITEMS; ++r, ++at) sItem[at] = uint(r)|(q<<4)|(j<<8);
      }
      GroupMemoryBarrierWithGroupSync();
      if (sHard != 0u || (sItems > ITEMS && (take == 1u || !BATCHED))) {
        leave(lid,tile,sHard != 0u ? sHard : kItems);
        return;
      }
#if BATCHED
      if (sItems > ITEMS) {
        limit = take>>1;
        GroupMemoryBarrierWithGroupSync();
        continue;
      }
#endif

      // One lane per (segment, row): the pixels it meets there, and the first
      // corner right of it on the row's top line.
      for (uint i=lid; i<sItems; i+=256u) {
        const uint w = sItem[i], r = w&15u, q = (w>>4)&15u;
        const Line l = line_of(segment(q,w>>8,origin));
        const int y = int(r)*kG;
        const int64_t d = int64_t(max(l.dy,1))*int64_t(kG);
        int64_t na = int64_t(l.xt), nb = int64_t(l.xt+l.dx);
        if (l.dir != 0) {
          const int64_t x = na*int64_t(l.dy);
          na = x+int64_t(max(y,l.yt)-l.yt)*int64_t(l.dx);
          nb = x+int64_t(min(y+kG,l.yt+l.dy)-l.yt)*int64_t(l.dx);
          if (l.yt <= y && y < l.yt+l.dy) {  // na is the crossing
            const int c = clamp(floorIn(na,d)+1,0,16);
            if (c < 16) {
              InterlockedAdd(sWind[64u*q+4u*r+uint(c>>2)],uint(l.dir)<<(8*(c&3)));
              InterlockedAdd(sCross[4u*q+(r>>2)],1u<<(8u*(r&3u)));
            }
            if (r == 0u && c == 0) InterlockedAdd(sK[q],-l.dir);
          }
        }
        const int c0 = max(-floorIn(-min(na,nb),d)-1,0), c1 = min(floorIn(max(na,nb),d),15);
        uint out = 0u;
        if (c0 <= c1) {
          InterlockedOr(sTouch[8u*q+(r>>1)],((2u<<c1)-(1u<<c0))<<(16u*(r&1u)));
          out = (1u<<31)|(uint(c0)<<16)|(uint(c1)<<20);
        }
        sItem[i] = w|out;
      }
      GroupMemoryBarrierWithGroupSync();
      if (lid < 16u*edged) {  // the windings of a row's corners
        const uint q = lid>>4, r = lid&15u;
        // sK moved by at most the crossings of row 0
        const uint most = uint(abs(sBackdrop[sEdge[q]&255u]))+sSteps[q]+(sCross[4u*q]&255u)
                        + ((sCross[4u*q+(r>>2)]>>(8u*(r&3u)))&255u);
        if (most > 127u) sHard = kWinding;
        int sum = sK[q];
        for (uint k=0u; k<(r>>2); ++k) sum += digit(sums(sCorner[4u*q+k]),3u);
        sum += digit(sums(sCorner[4u*q+(r>>2)]),r&3u);
        [ForceUnroll] for (uint k=0u; k<4u; ++k) {
          const uint b = sums(sWind[64u*q+4u*r+k]);
          sWind[64u*q+4u*r+k] = b+uint(sum)*0x01010101u;
          sum += digit(b,3u);
        }
      }
      GroupMemoryBarrierWithGroupSync();
      if (sHard != 0u) {
        leave(lid,tile,sHard);
        return;
      }
    }

    // ------------------------------------------------ one lane per pixel:
    // what shows there. A later opaque draw over the whole pixel resets the
    // colour, the point alphas and the id, so nothing before it is
    // evaluated; its edges still make the pixel complex.
    uint opaque = 0u;
    for (uint q=0u; q<edged; ++q) {
      const uint e = sEdge[q], s = e&255u;
      if (((sTouch[8u*q+(row>>1)]>>(16u*(row&1u)+col))&1u) != 0u) {
        visible |= 1u<<s;
      } else {
        const int w = digit(sWind[64u*q+4u*row+(col>>2)],col&3u);
        if ((e&256u) != 0u ? (w&1) != 0 : w != 0) {
          covered |= 1u<<s;
          if ((e&512u) != 0u) opaque = from+s;
        }
      }
    }
    if (step != kDraw) {
      start = max(start,opaque);
      touching += countbits(visible);
    }
#if BATCHED
    if (step == kCensus) {
      from += take;
      limit = ENTRIES;
      if (from == entries) {
        from = 0u;
        step = kDraw;
      }
      GroupMemoryBarrierWithGroupSync();
      continue;
    }
#endif
    const bool complex = touching >= many;
    const uint shown = start <= from ? ~0u : (start-from < 32u ? ~0u<<(start-from) : 0u);
    visible &= shown;
    covered &= shown;
    if (edged != 0u) {
      const uint count = countbits(visible);
      if (count != 0u) {
        InterlockedAdd(sSlots,count,slot);
        uint at = slot;
        for (uint b=visible; b!=0u && at<SLOTS; b&=b-1u, ++at) {
          const uint s = firstbitlow(b), q = sEnt[s].w;
          sSlotA[at] = kEnd;
          sSlotB[at] = lid|(q<<8)|((sEdge[q]&256u)<<4)|(complex ? 1u<<13 : 0u)
                     | (((sWind[64u*q+4u*row+(col>>2)]>>(8u*(col&3u)))&255u)<<16);
        }
      }
      sVisible[lid] = visible;
      sPixel[lid] = slot|(complex ? 1u<<16 : 0u);
      GroupMemoryBarrierWithGroupSync();

      // One pair per visible (segment, pixel): complex pixels from the front,
      // simple ones from the back, so that few subgroups hold both.
      if (sSlots <= SLOTS) for (uint i=lid; i<sItems; i+=256u) {
        const uint w = sItem[i];
        if ((w>>31) == 0u) continue;
        const uint r = w&15u, s = sEdge[(w>>4)&15u]&255u, c1 = (w>>20)&15u;
        uint front = 0u, back = 0u;
        for (uint c=(w>>16)&15u; c<=c1; ++c) {
          if (((sVisible[16u*r+c]>>s)&1u) == 0u) continue;
          if ((sPixel[16u*r+c]>>16) != 0u) front |= 1u<<c;
          else back |= 1u<<c;
        }
        uint at;
        if (front != 0u) {
          InterlockedAdd(sFront,countbits(front),at);
          for (; front!=0u && at<PAIRS; front&=front-1u, ++at) sLink[at] = firstbitlow(front)|(i<<4);
        }
        if (back != 0u) {
          InterlockedAdd(sBack,countbits(back),at);
          for (; back!=0u && at<PAIRS; back&=back-1u, ++at) sLink[PAIRS-1u-at] = firstbitlow(back)|(i<<4);
        }
      }
      GroupMemoryBarrierWithGroupSync();
      const uint pairs = sFront+sBack;
      if (sSlots > SLOTS || pairs > PAIRS) {
        if (take == 1u || !BATCHED) {
          leave(lid,tile,sSlots > SLOTS ? kSlots : kPairs);
          return;
        }
#if BATCHED
        limit = take>>1;
        GroupMemoryBarrierWithGroupSync();
        continue;
#endif
      }
      for (uint i=lid; i<pairs; i+=256u) {
        const uint k = i < sFront ? i : PAIRS-1u-(i-sFront);
        const uint c = sLink[k]&15u, w = sItem[sLink[k]>>4], q = (w>>4)&15u, pixel = 16u*(w&15u)+c;
        const int2 corner = int2(int(c),int(w&15u))*kG;
        const Line l = line_of(segment(q,(w>>8)&255u,origin));
        const Pair r = pair(l,corner);
        sMask[k] = r.mask;
        if (i >= sFront) sArea[k] = area(l,corner)-65536*r.corner;
        const uint at = (sPixel[pixel]&0xffffu)+countbits(sVisible[pixel]&~(~0u<<(sEdge[q]&255u)));
        uint next;
        InterlockedExchange(sSlotA[at],k,next);
        const uint directions = (l.p.z > l.p.x ? 1u : 0u)|(l.p.z < l.p.x ? 2u : 0u)
                              | (l.p.w > l.p.y ? 4u : 0u)|(l.p.w < l.p.y ? 8u : 0u);
        sLink[k] = next|(r.negative ? 1024u : 0u)|(directions<<11)|(((w>>8)&255u)<<15);
      }
      GroupMemoryBarrierWithGroupSync();

      // One lane per slot: the winding at each sample modulo 256, in bit
      // planes. It is at most 127 + the pairs, so with 128 of those or fewer
      // only a winding of zero reads as zero.
      for (uint i=lid; i<sSlots; i+=256u) {
        const uint what = sSlotB[i], head = sSlotA[i], q = (what>>8)&15u;
        const int winding = int(what>>16)-128;
        uint2 plane[8];
        [ForceUnroll] for (uint b=0u; b<8u; ++b) plane[b] = uint2(((winding>>b)&1) != 0 ? ~0u : 0u);
        uint count = 0u, directions = 0u;
        int sum = winding*65536;
        for (uint k=head; k!=kEnd; ) {
          const uint link = sLink[k];
          const uint flip = (link&1024u) != 0u ? ~0u : 0u;
          uint2 carry = sMask[k];
          [ForceUnroll] for (uint b=0u; b<8u; ++b) {
            const uint2 c = (plane[b]^flip)&carry;
            plane[b] ^= carry;
            carry = c;
          }
          sum += sArea[k];
          directions |= (link>>11)&15u;
          ++count;
          k = link&1023u;
        }
        if (count > 128u) sHard = kWinding;
        const uint rule = (what>>12)&1u;
        uint2 mask = plane[0];
        if (rule == 0u) [ForceUnroll] for (uint b=1u; b<8u; ++b) mask |= plane[b];
        if ((what&(1u<<13)) != 0u) {
          sSlotA[i] = mask.x;
          sSlotB[i] = mask.y;
          continue;
        }
        const uint pixel = what&255u;
        const bool one = count == 1u || (count <= 8u && arc(head,q,count,directions,origin+int2(int(pixel&15u),int(pixel>>4))*kG));
        sSlotA[i] = (one ? cov_of(sum,rule) : bitsOf(mask)*1024u)|(pointsOf(mask)<<17);
      }
      GroupMemoryBarrierWithGroupSync();
      if (sHard != 0u) {
        leave(lid,tile,sHard);
        return;
      }
    }

    // ------------------------------------------------ in paint order
#if !BATCHED
    if (complex) fragments.reset(colour);
#endif
    uint at = slot;
    for (uint b=visible|covered; b!=0u; b&=b-1u) {
      const uint s = firstbitlow(b);
#if PAINTS
      const Drawn d = drawn(gDraws,sColor[s],sKeep[s],sWhat[s],p);
#else
      const Drawn d = drawn(gDraws,sColor[s],sKeep[s],0u,p);
#endif
      uint points = 15u;
#if PAINTS
      uint2 mask = uint2(0xffffffffu,0xffffffffu);
      uint v = 65536u;
      if (((visible>>s)&1u) != 0u) {
        if (complex) mask = uint2(sSlotA[at],sSlotB[at]);
        else v = sSlotA[at];
        ++at;
        points = complex ? pointsOf(mask) : v>>17;
      }
      if (complex) fragments.apply(mask,d);
      else colour = blend(d.mode,colour,scaled(d.color,v&0x1ffffu));
#else
      if (((visible>>s)&1u) == 0u) {
        if (complex) fragments.applyAll(d);
        else colour = blend(d.mode,colour,d.color);
      } else if (complex) {
        const uint2 mask = uint2(sSlotA[at],sSlotB[at]);
        ++at;
        fragments.apply(mask,d);
        points = pointsOf(mask);
      } else {
        const uint v = sSlotA[at++];
        colour = blend(d.mode,colour,scaled(d.color,v&0x1ffffu));
        points = v>>17;
      }
#endif
      if ((points&1u) != 0u) entity = gDraws[sEnt[s].x+15u];
      const float f = d.keep;
      keep *= float4((points&1u) != 0u ? f : 1.0f,(points&2u) != 0u ? f : 1.0f,
                     (points&4u) != 0u ? f : 1.0f,(points&8u) != 0u ? f : 1.0f);
    }
    edges = edges || visible != 0u;
#if BATCHED
    from += take;
    if (from < entries) GroupMemoryBarrierWithGroupSync();
#endif
  }
  uint4 y5 = packY5(touching >= many ? fragments.mean() : colour,keep);
  if (g.fault != 0u && edges && all(p == uint2(0u))) {
    if (g.fault == 1u) return;
    y5.x ^= 1u;
  }
  writePixel(tile,lid,p,y5,entity,allOpaque);
}
