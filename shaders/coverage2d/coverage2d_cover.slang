// N5 G.2, a step with groups or paints: the coverage of one path in one tile, by itself, so that nothing about the tile
// bounds it (bin_layout.h, "Groups").
//
// Most paths have a few segments in a tile. Of those this takes the pixels that they touch, and leaves each to a lane of
// coverage2d_pixels.slang with the segments it meets: the groups here need little memory, so that a core works on more of
// them at once (coverage2d_fold.slang), and there no lane idles. coverage2d_cover_deep.slang does the others whole, with
// lists by pixel, and the clips that lie along pixel borders.
#ifndef DEEP
#define DEEP 0
#endif
#include "coverage2d_cover_common.slang"

#if DEEP
#define LANES 64
#else
#define LANES 32
#endif
groupshared int sWind[256];   // per pixel: crossings, then the winding at its corner
groupshared int sCorner[16];  // per row: endpoints left of the tile that step there
groupshared uint sTouch[16];  // per row: the pixels whose closed box a segment meets
groupshared uint sFull[16];   // and those of a clip along pixel borders that are inside it
groupshared uint sPixel[64];  // the touched ones, in order, a byte each
#if DEEP
groupshared uint sMet[256];   // per pixel: the segments that meet it
groupshared uint sWhich[128*LISTED];  // which ones, two in a word: a tile has at most 2^15
#else
groupshared int4 sSegment[KEPT];
groupshared uint sSpan[16*KEPT];  // per row and segment: the first pixel it meets there | how many << 8
#endif
groupshared uint sBetween, sBase;
groupshared int sK0;

#if DEEP
// Pixel `pp`, whose winding at its corner is w.
Sampled sample(uint pp, uint base, uint count, int w, uint rule, int2 origin) {
  const uint n = sMet[pp];
  const int2 corner = int2(int(pp&15u),int(pp>>4))*kG;
  if (n > LISTED) {
    Counter up, down;
    up.reset();
    down.reset();
    up.addAll(uint(max(w,0)));
    down.addAll(uint(max(-w,0)));
    for (uint i=0u; i<count; ++i) {
      const int4 s = segment(base,i,origin);
      if (!meets(edge_of(s),gc(corner.x),gc(corner.x+kG),gc(corner.y),gc(corner.y+kG))) continue;
      const Pair p = pairAny(line_of(s),corner);
      if (p.negative) down.add(0u,p.mask);
      else up.add(0u,p.mask);
    }
    Sampled r;
    r.mask = up.bits[0]^down.bits[0];
    if (rule == 0u) for (uint b=1u; b<max(up.used,down.used); ++b) r.mask |= up.bits[b]^down.bits[b];
    r.area = bitsOf(r.mask)*1024u|(pointsOf(r.mask)<<17);
    return r;
  }
  Meeting m;
  m.start(Meeting.less(w));
  [loop] for (uint i=0u; i<n; ++i) {
    const uint listed = LISTED*pp+i;
    m.add(segment(base,(sWhich[listed>>1]>>(16u*(listed&1u)))&0xffffu,origin),corner);
  }
  return m.done(rule,corner);
}
#endif

// Draw `slot` of those whose coverage is taken, by a group.
void cover_draw(uint slot, uint lid) {
  const uint c = at(R_COVERS,G2_COVER_WORDS,slot,0u), what = gWork[c], tile = what&0xffffu, rule = (what>>30)&1u;
  const bool clip = (what>>31) != 0u;
  const uint pt = at(R_PT,G2_PT_WORDS,gWork[c+1u],0u), count = gWork[pt], base = gWork[pt+3u], raw = cover_at(V_RAW)+G2_RAW_WORDS*slot;
#if !DEEP
  if (count > KEPT) {
    if (lid == 0u) g.cover[raw+16u] = G2_NONE;  // left
    return;
  }
#endif
  const int2 origin = int2(pixelOf(tile,0u))*kG;
  for (uint i=lid; i<256u; i+=LANES) {
    sWind[i] = 0;
#if DEEP
    sMet[i] = 0u;
    [ForceUnroll] for (uint k=0u; k<LISTED/2u; ++k) sWhich[LISTED/2u*i+k] = 0u;
#endif
  }
  for (uint i=lid; i<64u; i+=LANES) sPixel[i] = 0u;
#if !DEEP
  if (lid < count) sSegment[lid] = segment(base,lid,origin);
#endif
  if (lid < 16u) {
    sCorner[lid] = 0;
    sTouch[lid] = sFull[lid] = 0u;
  }
  if (lid == 0u) {
    sBetween = 0u;
    sK0 = int(gWork[pt+2u]);
  }
  GroupMemoryBarrierWithGroupSync();

  // A lane a (segment, row of pixels): coverage2d_tile.slang's items, not packed.
  for (uint i=lid; i<16u*count; i+=LANES) {
    const uint j = i>>4;
    const int r = int(i&15u), y = r*kG;
#if DEEP
    const int4 s = segment(base,j,origin);
#else
    const int4 s = sSegment[j];
    sSpan[KEPT*uint(r)+j] = 0u;
#endif
    // An end left of the tile steps every row from the first at or below it.
    if (s.x < 0 && s.y > 0 && (s.y+kG-1)>>G2_GRID_BITS == r) InterlockedAdd(sCorner[r],-1);
    if (s.z < 0 && s.w > 0 && (s.w+kG-1)>>G2_GRID_BITS == r) InterlockedAdd(sCorner[r],1);
    const Line l = line_of(s);
    if (r == 0 && !((l.dx == 0 && (l.xt&(kG-1)) == 0) || (l.dy == 0 && (l.yt&(kG-1)) == 0))) sBetween = 1u;
    if (min(s.y,s.w) > y+kG || max(s.y,s.w) < y) continue;  // not in the row's closed band
    const int64_t d = int64_t(max(l.dy,1))*int64_t(kG);
    int64_t na = int64_t(l.xt), nb = int64_t(l.xt+l.dx);
    if (l.dir != 0) {
      const int64_t x = na*int64_t(l.dy);
      na = x+int64_t(max(y,l.yt)-l.yt)*int64_t(l.dx);
      nb = x+int64_t(min(y+kG,l.yt+l.dy)-l.yt)*int64_t(l.dx);
      if (l.yt <= y && y < l.yt+l.dy) {  // na is the crossing of the row's top line
        const int c = clamp(floorIn(na,d)+1,0,16);
        if (c < 16) InterlockedAdd(sWind[16*r+c],l.dir);
        if (r == 0 && c == 0) InterlockedAdd(sK0,-l.dir);
      }
    }
    const int c0 = max(-floorIn(-min(na,nb),d)-1,0), c1 = min(floorIn(max(na,nb),d),15);
    if (c0 > c1) continue;
    InterlockedOr(sTouch[r],(2u<<c1)-(1u<<c0));
#if DEEP
    for (int c=c0; c<=c1; ++c) {
      uint k;
      InterlockedAdd(sMet[16*r+c],1u,k);
      if (k < LISTED) InterlockedOr(sWhich[(LISTED*uint(16*r+c)+k)>>1],j<<(16u*(k&1u)));
    }
#else
    sSpan[KEPT*uint(r)+j] = uint(c0)|uint(c1-c0+1)<<8;
#endif
  }
  GroupMemoryBarrierWithGroupSync();
  if (lid < 16u) {  // the windings of a row's corners, and its touched pixels
    int w = sK0;
    uint n = 0u, full = 0u;
    for (uint r=0u; r<=lid; ++r) w += sCorner[r];
    for (uint r=0u; r<lid; ++r) n += countbits(sTouch[r]);
    for (uint x=0u; x<16u; ++x) {
      w += sWind[16u*lid+x];
      sWind[16u*lid+x] = w;
      if (((sTouch[lid]>>x)&1u) != 0u) {
        InterlockedOr(sPixel[n>>2],(16u*lid+x)<<(8u*(n&3u)));
        ++n;
      } else if (rule != 0u ? (w&1) != 0 : w != 0) full |= 1u<<x;
    }
    sFull[lid] = full;
  }
  GroupMemoryBarrierWithGroupSync();
  uint before[9];
  before[0] = 0u;
  for (uint k=0u; k<8u; ++k) before[k+1u] = before[k]+countbits(sTouch[2u*k])+countbits(sTouch[2u*k+1u]);
  const uint total = before[8];
  // Along pixel borders a clip takes or leaves whole pixels, and touches none.
  const bool trims = clip && sBetween == 0u;
#if DEEP
  if (lid == 0u) {
    sBase = 0u;
    if (!trims && !take(B_PIXELS,total,sBase)) sBase = G2_NONE;
  }
#else
  if (trims) {
    if (lid == 0u) g.cover[raw+16u] = G2_NONE;
    return;
  }
  if (lid == 0u) {
    if (!take(B_PIXELS,total,sBase)) sBase = G2_NONE;
    else InterlockedMax(gCtr[K_PIXELS+1u],(sBase+total+64u*PIXEL_GROUPS-1u)/(64u*PIXEL_GROUPS));
  }
#endif
  GroupMemoryBarrierWithGroupSync();
  const uint pixels = sBase;
  if (pixels == G2_NONE) return;
  for (uint q=lid; q<total; q+=LANES) {
    const uint pp = (sPixel[q>>2]>>(8u*(q&3u)))&255u;
#if DEEP
    const Sampled v = sample(pp,base,count,sWind[pp],rule,origin);
    if (!trims) put_pixel(pixels+q,v);
    else if (any(v.mask != 0u)) InterlockedOr(sFull[pp>>4],1u<<(pp&15u));
#else
    uint met = 0u;
    for (uint j=0u; j<count; ++j) {
      const uint span = sSpan[KEPT*(pp>>4)+j];
      if ((pp&15u)-(span&255u) < span>>8) met |= 1u<<j;
    }
    const uint to = cover_at(V_PIXELS)+3u*(pixels+q);
    g.cover[to] = slot|pp<<24;
    g.cover[to+1u] = met|uint(Meeting.less(sWind[pp]))<<24;
#endif
  }
  GroupMemoryBarrierWithGroupSync();
  if (lid < 16u) g.cover[raw+lid] = sFull[lid]|(trims ? 0u : sTouch[lid]<<16);
  else if (lid < 24u) g.cover[raw+lid] = pixels+before[lid-16u];
}

#if DEEP
groupshared uint sDeep;
#define LOOKED 8u
#endif
[shader("compute")]
[numthreads(LANES,1,1)]
void coverDraws(uint3 group : SV_GroupID, uint lid : SV_GroupIndex) {
  if (elsewhere(group.x + 64u * group.y) || refused(lid,B_PIXELS)) return;
  const uint covers = gCtr[found(B_COVERS)];
#if DEEP
  // The draws that the others left. They are few: a group looks through some for them.
  const uint first = LOOKED*(8u*group.y+group.x);
  if (lid == 0u) sDeep = 0u;
  GroupMemoryBarrierWithGroupSync();
  if (lid < LOOKED && first+lid < covers && g.cover[cover_at(V_RAW)+G2_RAW_WORDS*(first+lid)+16u] == G2_NONE) InterlockedOr(sDeep,1u<<lid);
  GroupMemoryBarrierWithGroupSync();
  for (uint left=sDeep; left!=0u; left&=left-1u) {
    cover_draw(first+firstbitlow(left),lid);
    GroupMemoryBarrierWithGroupSync();
  }
#else
  const uint slot = 64u*group.y+group.x;
  if (slot < covers) cover_draw(slot,lid);
#endif
}
