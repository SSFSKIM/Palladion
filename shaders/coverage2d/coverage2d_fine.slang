// N5 G.2 P6, any tile: one 16x16 tile per group, one pixel per thread, and
// no subgroup operation. It draws the tiles of K_HARD, or of R_TLIST: those
// with an entry coverage2d_tile.slang has no room for, or all (its test).
// Its entries are solved one after another, so nothing but G2_MAX_ENT limits
// a tile.
#include "coverage2d_fine_common.slang"
#include "coverage2d_pair.slang"

static const uint kTileGrid = uint(G2_TILE_GRID);
static const float kInvGrid = 1.0f / float(G2_GRID);  // 2^-G2_GRID_BITS: grid units to pixels, exactly
groupshared uint sKey[FINE_ENT];   // entry i: its draw
groupshared uint sPt[FINE_ENT];    // entry i: its path tile
groupshared uint sOrd[FINE_ENT];   // sorted position s: entry
groupshared uint sDraw[FINE_ENT];  // sorted position s: draw
groupshared uint sCnt[FINE_ENT];   // segments (0: solid)
groupshared uint sBase[FINE_ENT];  // first segment slot
groupshared int sK[FINE_ENT];      // the backdrop, then K
groupshared uint sCut;
groupshared uint sSegPre[FINE_ENT + 1];  // segments of the sorted entries before s, from the cut (edged only)
groupshared int sDelta[2][256];            // per (pixel row, column): winding deltas at the pixel corners (two buffers)
groupshared uint sTN[2][256];              // per pixel: segments of the current entry meeting it
groupshared uint sTL[256 * 8];             // per pixel: the first 8 of them (segment index in the entry)
#define QI sKey  // dead after the sort: the queue's arrays
#define QW sPt
#define QM sOrd
groupshared int sKacc[2];                  // the current entry's K less its backdrop
groupshared uint sFirst[256];              // per pixel: the first edged entry meeting it (~0: none)
groupshared uint sCx[256];                 // per pixel: complex (two edged entries meet it)
groupshared uint sQN;
groupshared uint sEdged;  // edged entries from the cut
groupshared uint sSampled;  // one past the last entry whose blend is not linear
groupshared int sSX[64], sSY[64];  // the pattern on the grid

// ---------------------------------------------------------------- coverage helpers (oracle.cpp)
float area_right(float xa, float xb, float j) {
  float u0 = (j + 1.0f) - xa, u1 = (j + 1.0f) - xb, du = u1 - u0;
  if (abs(du) < 1e-6f) {
    float u = 0.5f * (u0 + u1);
    return u <= 0.0f ? 0.0f : (u >= 1.0f ? 1.0f : u);
  }
  float F1 = u1 <= 0.0f ? 0.0f : (u1 >= 1.0f ? u1 - 0.5f : (0.5f * u1) * u1);
  float F0 = u0 <= 0.0f ? 0.0f : (u0 >= 1.0f ? u0 - 0.5f : (0.5f * u0) * u0);
  return div_rn(F1 - F0, du);
}
uint cov_of(int64_t a, uint rule) {
  if (a < 0) a = -a;
  if (rule != 0u) {
    a = a & 131071;
    return uint(a > 65536 ? 131072 - a : a);
  }
  return uint(min(a, int64_t(65536)));
}

int64_t corr_area(Edge e, gc Lx, gc Ty, gc Yp1) {
  int64_t a = 0;
  if (e.sx < Lx && e.sy > Ty) a -= gi(clamp(Yp1 - e.sy, gc(0), gc(G2_GRID))) * G2_AREA_UNIT;
  if (e.ex < Lx && e.ey > Ty) a += gi(clamp(Yp1 - e.ey, gc(0), gc(G2_GRID))) * G2_AREA_UNIT;
  return a;
}
// e's signed part of the pixel's winding integral (2^16 a pixel; oracle.cpp's analytic branch)
int64_t part(Edge e, gc Xp0, gc Yp0, gc Xp1, gc Yp1) {
  if (e.dir == 0) return 0;
  gc ya = max(e.yt, Yp0), yb = min(e.yt + e.dy, Yp1);
  if (ya >= yb) return 0;
  gc na = gmul(e.xt, e.dy) + gmul(ya - e.yt, e.dx), nb = gmul(e.xt, e.dy) + gmul(yb - e.yt, e.dx);
  gc lo = min(na, nb), hi = max(na, nb);
  int64_t p;
  if (hi <= gmul(Xp0, e.dy)) {
    p = gi(yb - ya) * G2_AREA_UNIT;
  } else if (lo >= gmul(Xp1, e.dy)) {
    p = 0;
  } else {
    // every integer here is below 2^24 in magnitude (the grid's band), so the conversions through int32 are exact
    float sl = div_rn(gf(e.dx), gf(e.dy));
    float xa, xb;
    if (ya - e.yt <= e.yt + e.dy - yb) {
      float x0 = gf(e.xt - Xp0);
      xa = x0 + gf(ya - e.yt) * sl;
      xb = x0 + gf(yb - e.yt) * sl;
    } else {
      float x1 = gf(e.xt + e.dx - Xp0);
      xa = x1 - gf(e.yt + e.dy - ya) * sl;
      xb = x1 - gf(e.yt + e.dy - yb) * sl;
    }
    float h = gf(yb - ya) * kInvGrid;
    // j from the constants, not a literal: with a literal 0, Slang's SPIR-V backend folds (1 - a) - (1 - b) to b - a
    // and 0.5 (u0 + u1) to 0.5 (2 - (a + b)), which are not the model's float operations
    float v = h * area_right(xa * kInvGrid, xb * kInvGrid, asfloat(g.zero));
    p = int64_t(int(floor(v * 65536.0f + 0.5f)));
  }
  return int64_t(e.dir) * p;
}

int4 raw_at(uint slot) {
  uint b = at(R_SEGT, G2_SEG_WORDS, slot, 0u);
  return int4(int(gWork[b]), int(gWork[b + 1u]), int(gWork[b + 2u]), int(gWork[b + 3u]));
}
Edge seg_at(uint slot) { return edge_of(raw_at(slot)); }

// ---------------------------------------------------------------- the per-entry sweep's pieces
// The pixels of pixel row py of the tile a segment meets (closed boxes): the columns from a float estimate of its x
// extent in the row's band, each confirmed by the exact test (meets). mode 0: mark the pixel's first edged entry (id:
// the entry; a second entry makes the pixel complex); mode 1: list the segment (id: its index in the entry) in buffer
// buf.
void visit_row(Edge e, gc L, gc top, int py, uint mode, uint id, uint buf) {
  const gc Y0 = top + gc(py) * G2_GRID, Y1 = Y0 + G2_GRID;
  gc lo, hi, den;
  if (!x_in_band(e, Y0, Y1, lo, hi, den)) return;
  const float fl = float(lo) / float(den), fh = float(hi) / float(den);
  const int c0 = max(int(floor((fl - float(L)) * kInvGrid)) - 1, 0);
  const int c1 = min(int(floor((fh - float(L)) * kInvGrid)) + 1, 15);
  for (int c = c0; c <= c1; ++c) {
    const gc X0 = L + gc(c) * G2_GRID;
    if (lo > gmul(X0 + G2_GRID, den) || hi < gmul(X0, den)) continue;
    const uint pp = uint(py) * 16u + uint(c);
    if (mode == 0u) {
      uint old;
      InterlockedCompareExchange(sFirst[pp], 0xffffffffu, id, old);
      if (old != 0xffffffffu && old != id) InterlockedOr(sCx[pp],1u);
    } else {
      uint slot;
      InterlockedAdd(sTN[buf][pp], 1u, slot);
      if (slot < 8u) sTL[pp * 8u + slot] = id;
    }
  }
}
// every pixel row of the tile the segment's closed y extent reaches
void visit(Edge e, gc L, gc top, uint mode, uint id, uint buf) {
  const int py0 = int(clamp(gpx(e.yt - top) - gc(1), gc(0), gc(15)));
  const int py1 = int(clamp(gpx(e.yt + e.dy - top), gc(0), gc(15)));
  for (int py = py0; py <= py1; ++py) visit_row(e, L, top, py, mode, id, buf);
}

// The first column whose corner (L + G2_GRID c, Y) lies right of e (0 to 16), e crossing the row (in_rows(e, Y))
int first_right(Edge e, gc L, gc Y) {
  const float x = float(e.xt) + float(Y - e.yt) * (float(e.dx) / float(e.dy));
  int c = clamp(int(floor((x - float(L)) * kInvGrid)) + 1, 0, 16);
  for (int i = 0; i < 17 && c > 0 && right_of(e, L + gc(c - 1) * G2_GRID, Y); ++i) c -= 1;
  for (int i = 0; i < 17 && c < 16 && !right_of(e, L + gc(c) * G2_GRID, Y); ++i) c += 1;
  return c;
}

// e's contribution to the winding at sample (sx, sy) of the pixel at (Xp0, Yp0): d right of it in its rows, and the
// pixel form's corner corrections
int at_sample(Edge e, gc Xp0, gc Yp0, int sx, int sy) {
  const gc X = Xp0 + gc(sx), Y = Yp0 + gc(sy);
  int c = (e.dir != 0 && in_rows(e, Y) && right_of(e, X, Y)) ? e.dir : 0;
  if (e.sx < Xp0 && e.sy > Yp0 && e.sy <= Y) c -= 1;
  if (e.ex < Xp0 && e.ey > Yp0 && e.ey <= Y) c += 1;
  return c;
}

// e's value at the pixel corner (Xp0, Yp0): what it adds to the winding there
int at_corner(Edge e, gc Xp0, gc Yp0) {
  return (e.dir != 0 && in_rows(e, Yp0) && right_of(e, Xp0, Yp0)) ? e.dir : 0;
}

// B2. The queue carries each pixel's winding at its upper-left corner.
// Subtract its listed edges there, then add their sample or area terms.
// The high marker distinguishes an analytic result from a sample mask.
// Identical test without ballots. Both directions have degree <= 1,
// one head reaches every edge, joints stay in the closed pixel.
bool simpleArc(uint pp,uint base,uint n,gc x,gc y) {
  if (n == 1u) return true;
  uint links = 0u, used = 0u;
  bool xp=true, xn=true, yp=true, yn=true;
  for (uint i=0; i<n; ++i) {
    Edge e = seg_at(base+sTL[pp*8+i]);
    gc ux=e.ex-e.sx, uy=e.ey-e.sy;
    xp = xp && ux>=0; xn = xn && ux<=0; yp = yp && uy>=0; yn = yn && uy<=0;
    uint next = 15u;
    for (uint j=0; j<n; ++j) {
      Edge b = seg_at(base+sTL[pp*8+j]);
      if (i==j || e.ex!=b.sx || e.ey!=b.sy) continue;
      if (next!=15u || (used & (1u<<j))!=0u) return false;
      if (e.ex<x || e.ex>x+G2_GRID || e.ey<y || e.ey>y+G2_GRID) return false;
      gc vx=b.ex-b.sx, vy=b.ey-b.sy;
      if (gmul(ux,vy)==gmul(uy,vx) && gmul(ux,vx)+gmul(uy,vy)<0) return false;
      next=j;
      used |= 1u<<j;
    }
    links |= next<<(4u*i);
  }
  uint heads = ~used & ((1u<<n)-1u);
  if (!(xp||xn||yp||yn) || countbits(heads)!=1u) return false;
  uint k=firstbitlow(heads);
  for (uint i=0; i<n; ++i) {
    if (k==15u) return false;
    k = (links>>(4u*k))&15u;
  }
  return k==15u;
}
// 64 counts below 2^32, bit by bit.
struct Counter {
  uint2 bits[32];
  uint used;
  [mutating] void reset() {
    for (uint b=0u; b<32u; ++b) bits[b]=uint2(0u);
    used=0u;
  }
  // 2^b more where `where` is set
  [mutating] void add(uint b, uint2 where) {
    for (; b<32u && any(where!=uint2(0u)); ++b) {
      const uint2 carry = bits[b]&where;
      bits[b] ^= where;
      where = carry;
      used = max(used,b+1u);
    }
  }
  [mutating] void addAll(uint v) {
    for (uint b=0u; b<32u && (v>>b)!=0u; ++b) if (((v>>b)&1u)!=0u) add(b,uint2(~0u));
  }
};
void solvePixel(uint s,uint pp,uint ntq,int64_t Kq,gc x,gc y,uint rule) {
  uint base = sBase[s];
  bool listed = ntq<=8u;
  if (listed && sCx[pp]==0u && simpleArc(pp,base,ntq,x,y)) {
    int64_t a=0;
    int4 points = int4(0);
    for (uint i=0; i<ntq; ++i) {
      Edge e = seg_at(base+sTL[pp*8u+i]);
      Kq -= at_corner(e,x,y);
      a += corr_area(e,x,y,y+G2_GRID)+part(e,x,y,x+G2_GRID,y+G2_GRID);
      [ForceUnroll] for (uint j=0; j<4u; ++j) {
        uint k=positionBit(j);
        points[j]+=at_sample(e,x,y,sSX[k],sSY[k]);
      }
    }
    uint bits=0u;
    [ForceUnroll] for (uint j=0; j<4u; ++j) if (cover(Kq+points[j],rule)) bits |= 1u<<j;
    QW[2u*pp] = cov_of(a+Kq*65536,rule);
    QW[2u*pp+1u] = 0x100u|bits;
    return;
  }
  // Per sample, the corner's winding and the segments' up in one counter and
  // down in the other: covered where they differ, or by their parity. A mask
  // a segment, so that a crowded entry costs a pixel one step a segment and
  // not one a sample too.
  Counter up, down;
  up.reset();
  down.reset();
  up.addAll(uint(max(int(Kq),0)));
  down.addAll(uint(max(-int(Kq),0)));
  const int2 origin = int2(int(x),int(y));
  const uint n = listed ? ntq : sCnt[s];
  for (uint i=0; i<n; ++i) {
    const uint slot = base+(listed ? sTL[pp*8u+i] : i);
    const int4 points = raw_at(slot);
    if (!listed && !meets(edge_of(points),x,x+G2_GRID,y,y+G2_GRID)) continue;
    const Pair r = pair(line_of(points-origin.xyxy),int2(0));
    if (r.negative) down.add(0u,r.mask);
    else up.add(0u,r.mask);
  }
  uint2 mask = up.bits[0]^down.bits[0];
  if (rule==0u) for (uint b=1u; b<max(up.used,down.used); ++b) mask |= up.bits[b]^down.bits[b];
  QM[2u*pp]=mask.x;
  QM[2u*pp+1u]=mask.y;
  QW[2u*pp+1u]=0u;
}

[shader("compute")]
[numthreads(256,1,1)]
void fineTiles(uint3 group : SV_GroupID, uint lid : SV_GroupIndex) {
  if (failed()) return;
  const uint t = g.hard != 0u ? g.report[K_HARD+3u+group.x]&0xffffffu : gWork[at(R_TLIST,1u,group.x,0u)];
  const uint base = gWork[at(R_TOFF,1u,t,0u)], n = gWork[at(R_TOFF,1u,t+1u,0u)] - base;
  const uint2 p = pixelOf(t,lid);
  const gc L = gc(p.x & ~15u)*G2_GRID, top = gc(p.y & ~15u)*G2_GRID;
  if (lid < 64u) {
    uint xy = g.pattern[lid];
    sSX[lid] = int(xy&65535u);
    sSY[lid] = int(xy>>16);
  }
  if (lid==0u) sCut=sSampled=0u;
  sFirst[lid] = 0xffffffffu;
  if (lid == 0u) sQN = 0u;
  sCx[lid] = 0u;
  sDelta[0][lid] = 0;
  sDelta[1][lid] = 0;
  sTN[0][lid] = 0u;
  sTN[1][lid] = 0u;
  if (lid < 2u) sKacc[lid] = 0;

  for (uint i=lid; i<n; i+=256u) {
    uint eb=at(R_ENT,G2_ENT_WORDS,base+i,0u);
    sKey[i]=gWork[eb];
    sPt[i]=gWork[eb+1u];
  }
  GroupMemoryBarrierWithGroupSync();
  for (uint i = lid; i < n; i += 256u) {  // rank sort: draws are distinct within a tile
    uint k = sKey[i], rank = 0u;
    for (uint j = 0u; j < n; ++j) rank += sKey[j] < k ? 1u : 0u;
    sOrd[rank] = i;
  }
  GroupMemoryBarrierWithGroupSync();
  for (uint s = lid; s < n; s += 256u) {
    uint i = sOrd[s], d = sKey[i], pw = at(R_PT, G2_PT_WORDS, sPt[i], 0u);
    uint cnt = gWork[pw], sb = gWork[pw + 3u];
    sDraw[s] = d;
    sCnt[s] = cnt;
    sK[s] = int(gWork[pw + 2u]);
    sBase[s] = sb;
    if (cnt==0u && (gDraws[d*G2_DRAW_WORDS+10u]&2u)!=0u) InterlockedMax(sCut,s);
    if (!linearBlend(PAINT_BLEND(whatOf(d*G2_DRAW_WORDS)))) InterlockedMax(sSampled,s+1u);
  }
  GroupMemoryBarrierWithGroupSync();
  if (lid == 0u) {  // the segments of the entries from the cut, prefix-summed for the complexity pass
    uint acc = 0u, edged = 0u;
    for (uint s = 0u; s < n; ++s) {
      sSegPre[s] = acc;
      if (s >= sCut) {
        acc += sCnt[s];
        edged += sCnt[s] > 0u ? 1u : 0u;
      }
    }
    sSegPre[n] = acc;
    sEdged = edged;
  }
  GroupMemoryBarrierWithGroupSync();
  const uint cut = sCut;
  const bool allOpaque = opaqueTile(sDraw[cut],sCnt[cut] == 0u);
  // complexity: two different edged entries meeting a pixel make it complex, or one where a blend is not linear
  const bool sampled = sSampled > cut;
  if (sEdged >= (sampled ? 1u : 2u)) {
    const uint total = sSegPre[n];
    for (uint i = lid; i < total; i += 256u) {
      uint lo = cut, hi = n - 1u;  // the last s with sSegPre[s] <= i
      for (uint it = 0u; it < 12u && lo < hi; ++it) {
        uint mid = (lo + hi + 1u) >> 1;
        if (sSegPre[mid] <= i) lo = mid;
        else hi = mid - 1u;
      }
      const uint s = lo;
      visit(seg_at(sBase[s] + (i - sSegPre[s])), L, top, 0u, s, 0u);
    }
    GroupMemoryBarrierWithGroupSync();
    if (sampled) {
      if (sFirst[lid] != 0xffffffffu) sCx[lid] = 1u;
      GroupMemoryBarrierWithGroupSync();
    }
  }

  const bool complex = sCx[lid]!=0u;
  uint4 sc=baseColor();
  Fragments fr;
  if (complex) fr.reset(sc);
  float4 tr = float4(baseKeep());
  uint entity=0u, buf=0u;
  bool touched=false;
  for (uint s=cut; s<n; ++s) {
    const uint db=sDraw[s]*G2_DRAW_WORDS, flags=gDraws[db+10u], rule=flags&1u;
    const Drawn one = drawn(gDraws,paintWords(db),1.0f-asfloat(gDraws[db+14u]),whatOf(db),p);
    const float om = one.keep;
    const uint cnt=sCnt[s];
    uint cov = 65536u, bits = 15u;
    uint2 M = uint2(0xffffffffu, 0xffffffffu);
    bool mask = false;
    if (cnt > 0u) {
      // phase A: a thread per (segment, pixel row r): K (r = 0), the crossing of the corner line at r, the corner
      // corrections of r, and the pixels of row r it meets
      for (uint i = lid; i < cnt * 16u; i += 256u) {
        const uint j = i >> 4;
        const int r = int(i & 15u);
        Edge e = seg_at(sBase[s] + j);
        const gc Y = top + gc(r) * G2_GRID;
        if (r == 0 && e.dir != 0 && in_rows(e, top) && right_of(e, L, top)) InterlockedAdd(sKacc[buf], -e.dir);
        int corr0 = 0;
        if (e.sx < L && e.sy > top && e.sy <= Y) corr0 -= 1;
        if (e.ex < L && e.ey > top && e.ey <= Y) corr0 += 1;
        if (corr0 != 0) InterlockedAdd(sDelta[buf][uint(r) * 16u], corr0);
        if (Y > e.yt + e.dy || Y + G2_GRID < e.yt) continue;  // the segment does not reach the row's closed band
        if (e.dir != 0 && in_rows(e, Y)) {
          const int c = first_right(e, L, Y);
          if (c < 16) InterlockedAdd(sDelta[buf][uint(r) * 16u + uint(c)], e.dir);
        }
        visit_row(e, L, top, r, 1u, j, buf);
      }
      GroupMemoryBarrierWithGroupSync();

      // B1: the winding at each pixel's top left. The wide kernel
      // assigns two consecutive rows of 16 to one subgroup.
      int64_t Wc = int64_t(sK[s])+sKacc[buf];
      for (uint i=lid&~15u; i<=lid; ++i) Wc += sDelta[buf][i];
      uint nt=sTN[buf][lid];
      bool need = nt!=0u;
      if (!need) {
        const bool c = cover(Wc,rule);
        cov = c ? 65536u : 0u;
        bits = c ? 15u : 0u;
      } else {
        touched=true;
        uint index;
        InterlockedAdd(sQN,1u,index);
        QI[index]=lid;
        QW[2u*lid]=uint(Wc);
        QW[2u*lid+1u]=uint(Wc>>32);
      }
      GroupMemoryBarrierWithGroupSync();
      uint count=sQN;
      if (count!=0u) {
        for (uint q=lid; q<count; q+=256u) {
          const uint pp=QI[q];
          const gc x=L+gc(pp&15u)*G2_GRID, y=top+gc(pp>>4)*G2_GRID;
          const int64_t w=int64_t(QW[2u*pp]) | (int64_t(QW[2u*pp+1u])<<32);
          solvePixel(s,pp,sTN[buf][pp],w,x,y,rule);
        }
        GroupMemoryBarrierWithGroupSync();
      }
      if (need) {
        const uint fl = QW[2u * lid + 1u];
        if ((fl & 0x100u) != 0u) {  // analytic
          mask = false;
          cov = QW[2u * lid];
          bits = fl & 15u;
        } else {
          mask = true;
          M = uint2(QM[2u * lid], QM[2u * lid + 1u]);
        }
      }
      if (mask) {
        cov = bitsOf(M) * 1024u;
        bits = 0u;
        [ForceUnroll] for (uint j = 0u; j < 4u; ++j) {
          const uint k = positionBit(j);
          bits |= ((((k >> 5) != 0u ? M.y : M.x) >> (k & 31u)) & 1u) << j;
        }
      }

      if (lid == 0u) sQN = 0u;
      sDelta[buf^1u][lid] = 0;
      sTN[buf^1u][lid] = 0u;
      if (lid == 0u) sKacc[buf^1u] = 0;
      GroupMemoryBarrierWithGroupSync();
      buf ^= 1u;
    }
    if (complex) {
#if PAINTS
      if (mask || cov!=0u) fr.apply(mask ? M : uint2(0xffffffffu,0xffffffffu),one);
#else
      if (mask) fr.apply(M,one);
      else if (cov!=0u) fr.applyAll(one);
#endif
    } else if (cov!=0u) sc=blend(one.mode,sc,scaled(one.color,cov));
    if ((bits&1u)!=0u) {
      entity=gDraws[db+15u];
      tr.x*=om;
    }
    if ((bits&2u)!=0u) tr.y*=om;
    if ((bits&4u)!=0u) tr.z*=om;
    if ((bits&8u)!=0u) tr.w*=om;
  }
  uint4 y5=packY5(complex ? fr.mean() : sc,tr);
  if (g.fault!=0u && touched && all(p==uint2(0u))) {
    if (g.fault==1u) return;
    y5.x ^= 1u;
  }
  writePixel(t,lid,p,y5,entity,allOpaque);
}
