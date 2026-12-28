// Of a sweep (bin_layout.h, "Sweeps"): by path and tile, which pixels the path covers all through its part of the shutter, and for those that
// it touches meanwhile which of its pieces come near, so that who asks for a cover at one time goes over those alone.
#define PAST SW_NEARS
#include "coverage2d_groups_common.slang"
#include "coverage2d_area.slang"
#include "coverage2d_sweep_common.slang"

#define LANES 64u
#define BATCH 64u  // pieces at once
groupshared Swept sPiece[BATCH];
groupshared int sWind[256];     // per pixel: crossings, then the winding at its corner in the middle
groupshared int sLess[256];     // what the near pieces add there
groupshared int sCorner[16];    // per row: ends left of the tile that step there
groupshared uint sTouch[16];    // per row: the pixels that a piece comes near
groupshared uint sMoves[8];     // by pixel, whether one of those moves
groupshared uint sNear[512];    // per pixel: this batch's near it
groupshared uint sPixel[64];    // the touched ones in order, a byte each
groupshared uint sAt;
groupshared int sK;

// The pixels of row r that a piece comes near, the first | past the last << 8. At rest those whose closed box it meets, by the rule of
// coverage2d_cover.slang.
uint span_of(Swept s, int r) {
  const int y = r*kG;
  int c0, c1;
  if (s.moves()) {
    const float2 x = within(sweep_of(s),float(y),float(y+kG));
    if (x.x > x.y) return 0u;
    c0 = max(int(floor(max(x.x*(1.0f/1024.0f),-1.0f))),0);
    c1 = min(int(floor(min(x.y*(1.0f/1024.0f),16.0f))),15);
  } else {
    if (min(s.m.y,s.m.w) > y+kG || max(s.m.y,s.m.w) < y) return 0u;
    const Line l = line_of(s.m);
    const int64_t d = int64_t(max(l.dy,1))*int64_t(kG);
    int64_t na = int64_t(l.xt), nb = int64_t(l.xt+l.dx);
    if (l.dir != 0) {
      const int64_t x = na*int64_t(l.dy);
      na = x+int64_t(max(y,l.yt)-l.yt)*int64_t(l.dx);
      nb = x+int64_t(min(y+kG,l.yt+l.dy)-l.yt)*int64_t(l.dx);
    }
    c0 = max(-floorIn(-min(na,nb),d)-1,0);
    c1 = min(floorIn(max(na,nb),d),15);
  }
  return c0 > c1 ? 0u : uint(c0)|uint(c1+1)<<8;
}

// The pieces of a batch and the pixels near them; the first time also how the winding changes along the tile, in the middle.
void go_over(uint lid, uint first, uint count, uint batch, int2 origin, bool wind) {
  const uint n = min(count-BATCH*batch,BATCH);
  if (lid < n) sPiece[lid] = piece_at(gWork+at(R_PIECES,G2_PIECE_WORDS,gWork[regOff(R_SEGT)+first+BATCH*batch+lid],0u),origin);
  for (uint i=lid; i<512u; i+=LANES) sNear[i] = 0u;
  GroupMemoryBarrierWithGroupSync();
  for (uint i=lid; i<16u*n; i+=LANES) {
    const uint j = i>>4;
    const int r = int(i&15u), y = r*kG;
    const Swept p = sPiece[j];
    const uint span = span_of(p,r), c0 = span&255u, c1 = span>>8;
    if (span != 0u) InterlockedOr(sTouch[r],(1u<<c1)-(1u<<c0));
    for (uint c=c0; c<c1; ++c) InterlockedOr(sNear[2u*(16u*uint(r)+c)+(j>>5)],1u<<(j&31u));
    if (!wind) continue;
    // As cover_draw: an end left of the tile steps every row from the first at or below it.
    if (p.m.x < 0 && p.m.y > 0 && (p.m.y+kG-1)>>G2_GRID_BITS == r) InterlockedAdd(sCorner[r],-1);
    if (p.m.z < 0 && p.m.w > 0 && (p.m.w+kG-1)>>G2_GRID_BITS == r) InterlockedAdd(sCorner[r],1);
    const Line l = line_of(p.m);
    if (l.dir != 0 && l.yt <= y && y < l.yt+l.dy) {
      const int64_t across = int64_t(l.xt)*int64_t(l.dy)+int64_t(y-l.yt)*int64_t(l.dx);
      const int c = clamp(floorIn(across,int64_t(l.dy)*int64_t(kG))+1,0,16);
      if (c < 16) InterlockedAdd(sWind[16*r+c],l.dir);
      if (r == 0 && c == 0) InterlockedAdd(sK,-l.dir);
    }
  }
  GroupMemoryBarrierWithGroupSync();
}

[shader("compute")]
[numthreads(64,1,1)]
void nearDraws(uint3 group : SV_GroupID, uint lid : SV_GroupIndex) {
  if (refused(lid)) return;
  const uint slot = 64u*group.y+group.x;
  if (slot >= gCtr[found(B_COVERS)]) return;
  const uint c = at(R_COVERS,G2_COVER_WORDS,slot,0u), what = gWork[c], tile = what&0xffffu, rule = (what>>30)&1u;
  const uint pt = at(R_PT,G2_PT_WORDS,gWork[c+1u],0u), count = gWork[pt], first = gWork[pt+3u], raw = cover_at(V_RAW)+SW_RAW_WORDS*slot;
  const int2 origin = int2(pixelOf(tile,0u))*kG;
  const uint batches = (count+BATCH-1u)/BATCH, words = 1u+2u*batches;
  for (uint i=lid; i<256u; i+=LANES) {
    sWind[i] = 0;
    sLess[i] = 0;
  }
  sPixel[lid] = 0u;
  if (lid < 16u) {
    sCorner[lid] = 0;
    sTouch[lid] = 0u;
  }
  if (lid < 8u) sMoves[lid] = 0u;
  if (lid == 0u) sK = int(gWork[pt+2u]);
  GroupMemoryBarrierWithGroupSync();
  for (uint b=0u; b<batches; ++b) go_over(lid,first,count,b,origin,true);
  uint before[9];
  before[0] = 0u;
  for (uint k=0u; k<8u; ++k) before[k+1u] = before[k]+countbits(sTouch[2u*k])+countbits(sTouch[2u*k+1u]);
  const uint total = before[8];
  if (lid < 16u) {  // the windings of a row's corners, and its touched pixels
    int w = sK;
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
    g.cover[raw+lid] = full|sTouch[lid]<<16;
  }
  if (lid == 0u) {
    uint base;
    sAt = take(B_NEAR,total*words,base) ? cover_at(V_PIXELS)+base : G2_NONE;
  }
  GroupMemoryBarrierWithGroupSync();
  const uint pixels = sAt;
  if (pixels == G2_NONE) return;
  if (lid < 8u) g.cover[raw+16u+lid] = pixels+before[lid]*words;
  if (lid == 8u) g.cover[raw+24u] = words|rule<<31;
  if (lid == 9u) g.cover[raw+25u] = first;
  for (uint b=0u; b<batches; ++b) {
    if (batches > 1u) go_over(lid,first,count,b,origin,false);
    for (uint q=lid; q<total; q+=LANES) {
      const uint pp = (sPixel[q>>2]>>(8u*(q&3u)))&255u, to = pixels+q*words+1u+2u*b;
      const int2 corner = int2(int(pp&15u),int(pp>>4))*kG;
      [unroll] for (uint k=0u; k<2u; ++k) {
        const uint near = sNear[2u*pp+k];
        g.cover[to+k] = near;
        for (uint left=near; left!=0u; left&=left-1u) {
          const Swept p = sPiece[32u*k+firstbitlow(left)];
          sLess[pp] += crosses_corner(p.m-corner.xyxy);
          if (p.moves()) InterlockedOr(sMoves[pp>>5],1u<<(pp&31u));
        }
      }
    }
    GroupMemoryBarrierWithGroupSync();
  }
  for (uint q=lid; q<total; q+=LANES) {
    const uint pp = (sPixel[q>>2]>>(8u*(q&3u)))&255u;
    const bool moves = ((sMoves[pp>>5]>>(pp&31u))&1u) != 0u;
    g.cover[pixels+q*words] = (uint(moves ? sWind[pp]-sLess[pp] : sWind[pp])&0xffffffu)|(moves ? SW_MOVES : 0u);
  }
}
