// The part of coverage2d_bin.slang that a sweep has for itself: its curves lie in three places, at the begin of a part of the shutter,
// in its middle and at its end, and what a chord sweeps meets an area of tiles. The chords are cut into pieces once, which the tiles
// then name (bin_layout.h, "Sweeps").
#include "coverage2d_sweep_common.slang"

// A draw's words at one of the three times, and its path's.
uint* draw_at(uint d, uint k) {
  uint* own = gDraws+d*G2_DRAW_WORDS;
  return k == 1u ? own : (uint*)(uint64_t(own)+uint64_t(4*int64_t(cI(C_POSES+(k>>1)))));
}
Curve points_at(uint* draw, uint* path, uint vb, uint np) {
  Curve c;
  c.q[2] = c.q[3] = float2(0,0);
  for (uint i=0; i<np; ++i) {
    const uint p = path[1]+2u*(i==0u ? path[vb+1] : path[vb+2]+i-1u);
    c.q[i] = apply(draw,float2(asfloat(path[p]),asfloat(path[p+1])));
  }
  return c;
}

// P2, first half: as many chords as the time that needs the most, and turned as in the middle.
[shader("compute")]
[numthreads(64, 1, 1)]
void binCurves(uint3 tid : SV_DispatchThreadID) {
  if (tid.x >= pc.count || stopped(2)) return;
  const uint g = pc.first+tid.x;
  if (g >= actual(B_VERBS)) return;
  const uint d = draw_of(g,4u), vb = G2_HEADER+G2_VERB_WORDS*(g-gWork[at(R_DRAWX,G2_DX_WORDS,d,4u)]);
  const uint np = path_of(d*G2_DRAW_WORDS)[vb];
  uint chords = 1u, rev = 0u;
  if ((np&G2_SIDE) != 0u) {
    bool away = true;
    uint most = 1u;
    for (uint k=0; k<3u; ++k) {
      uint* draw = draw_at(d,k);
      uint* path = pc.paths+draw[1];
      const Side s = side_of(draw,path,vb);
      away = away && sides_away(s.curve,s.half_width,-1.0f,-1.0f,float(cU(C_WA)+1u),float(cU(C_HA)+1u));
      most = max(most,path[vb]>>8);
    }
    if (!away) chords = most;
  } else if (np > 2u) {
    bool away = true;
    float most = 1.0f;
    for (uint k=0; k<3u; ++k) {
      uint* draw = draw_at(d,k);
      const Curve c = points_at(draw,pc.paths+draw[1],vb,np);
      away = away && outside_view(c,np);
      if (k == 1u) for (uint i=0; i<np; ++i) {
        const float2 f = tiny_to_zero(c.q[i]), r = tiny_to_zero(c.q[np-1u-i]);
        if (lessp(r,f)) { rev = 1u; break; }
        if (lessp(f,r)) break;
      }
      const float steps = curve_steps(c,np,cF(C_TOL));
      most = steps > most || !(steps <= 4096.0f) ? steps : most;
    }
    // Out of view at all three it can still come in between, but no further than an eighth of its way past them.
    if (!away) chords = most <= 4096.0f ? uint(most) : 4096u;
  }
  largest(2,B_CHORDS+1,chords);
  const uint base = increase(2,B_CHORDS,chords);
  if (base+chords > regCap(R_CHORD)) {
    fail(2);
    return;
  }
  for (uint j=0; j<chords; ++j) {
    const uint c = at(R_CHORD,G2_CHORD_WORDS,base+j,0u);
    gWork[c] = vb;
    gWork[c+1u] = d;
    gWork[c+2u] = j|(chords<<13)|(rev<<26);
  }
}

float2 end_of(Curve c, uint np, uint j, uint chords, bool rev) {
  if (j == 0u) return c.q[0];
  if (j == chords) return c.q[np-1];
  return rev ? chord_end(reversed(c,np),np,chords-j,chords) : chord_end(c,np,j,chords);
}

// The tiles of its draw that a piece sweeps, each counted, or given the piece; and with the count the changes of winding in the middle.
void sweep_tiles(Swept p, uint d, uint index, bool place) {
  const uint xb = at(R_DRAWX,G2_DX_WORDS,d,0u);
  const int tx0 = int(gWork[xb]), ty0 = int(gWork[xb+1u]), bw = int(gWork[xb+2u]), bh = int(gWork[xb+3u]);
  const uint pts = regOff(R_PT)+G2_PT_WORDS*gWork[xb+5u], segs = regOff(R_SEGT), cap = regCap(R_SEGT);
  const Sweep s = sweep_of(p);
  const float T = float(G2_TILE_GRID);
  const int r0 = max(int(floor((min(s.m.y,s.m.w)-s.h.y)/T)),ty0), r1 = min(int(floor((max(s.m.y,s.m.w)+s.h.y)/T)),ty0+bh-1);
  uint met = 0u, last = 0u;
  for (int r=r0; r<=r1; ++r) {
    const float2 x = within(s,float(r)*T,float(r+1)*T);
    if (x.x > x.y) continue;
    const int c0 = max(int(floor(max(x.x/T,-2.0f))),tx0), c1 = min(int(floor(min(x.y/T,65536.0f))),tx0+bw-1);
    for (int c=c0; c<=c1; ++c) {
      const uint pt = pts+G2_PT_WORDS*uint((r-ty0)*bw+(c-tx0));
      ++met;
      if (!place) {
        InterlockedAdd(gWork[pt],1u);
        continue;
      }
      uint slot;
      InterlockedAdd(gWork[pt+1u],1u,slot);
      if (slot >= gWork[pt]) {
        fail(5);
        continue;
      }
      slot += gWork[pt+3u];
      last = max(last,slot+1u);
      if (slot < cap) gWork[segs+slot] = index;
      else fail(5);
    }
  }
  const uint stage = place ? 5u : 2u;
  increase(stage,(place ? B_PLACE_STEPS : B_COUNT_STEPS)+4u,met);
  if (place) {
    largest(stage,B_SEG_CURSOR,last);
    return;
  }
  const Edge e = edge_of(p.m);
  if (e.dy <= gc(0)) return;
  const gc ymin = e.yt, ymax = e.yt+e.dy, T_ = gc(G2_TILE_GRID);
  const int q0 = int(max(gtile(ymin+T_-gc(1)),gc(ty0))), q1 = int(min(gtile(ymax-gc(1)),gc(ty0+bh-1)));
  for (int r=q0; r<=q1; ++r) {
    int64_t t = floor_tiles(mul32(e.xt,e.dy)+mul32(gc(r)*T_-e.yt,e.dx),e.dy)+1;
    t = max(t,gc(tx0));
    if (t < gc(tx0+bw)) InterlockedAdd(gWork[pts+G2_PT_WORDS*uint((r-ty0)*bw+(int(t)-tx0))+1u],uint(e.dir));
  }
}

// How far the three values of a coordinate reach, with all that lie between them on their curve.
float2 reach_of(float v0, float v1, float v2) {
  const float h = 0.5f*abs(v2-v0)+0.5f*abs((v0+v2)-2.0f*v1);
  return float2(v1-h,v1+h);
}
struct Three { float4 at[3]; };

// What of a chord is in reach, a piece of its own each: halved where the guard band does it, all three at the same place, so that an
// outline stays closed at every time.
uint piece_action(Three g, bool last, out Three to) {
  const float4 o = bandO(), v = bandI();
  const float2 xa = reach_of(g.at[0].x,g.at[1].x,g.at[2].x), ya = reach_of(g.at[0].y,g.at[1].y,g.at[2].y);
  const float2 xb = reach_of(g.at[0].z,g.at[1].z,g.at[2].z), yb = reach_of(g.at[0].w,g.at[1].w,g.at[2].w);
  const float2 lo = min(float2(xa.x,ya.x),float2(xb.x,yb.x)), hi = max(float2(xa.y,ya.y),float2(xb.y,yb.y));
  to = g;
  if (in_o(o,lo.x,lo.y) && in_o(o,hi.x,hi.y)) return kClipOut;
  if (!(hi.y >= v.y) || !(lo.y <= v.w) || !(lo.x <= v.z)) return kClipDrop;
  if (!(hi.x >= v.x)) {
    for (uint k=0; k<3u; ++k)
      to.at[k] = float4(-2.0f,fminp(fmaxp(g.at[k].y,o.y),o.w),-2.0f,fminp(fmaxp(g.at[k].w,o.y),o.w));
    return kClipOut;
  }
  // One that is in reach at some time and far out at another. Where it is far out it needs no edge rule, which only the middle's place
  // has to be right for, so there is more room at the two ends.
  bool near = true, close_ = true;
  for (uint k=0; k<3u; ++k) {
    const float4 p = g.at[k];
    const float2 d = abs(p.zw-p.xy);
    const float far = k == 1u ? 0.0f : 6000.0f;
    near = near && d.x <= o.z-o.x && d.y <= o.w-o.y && in_o(o+float4(-far,-far,far,far),p.x,p.y) && in_o(o+float4(-far,-far,far,far),p.z,p.w);
    close_ = close_ && d.x <= 512.0f && d.y <= 512.0f;
  }
  if (near) return kClipOut;
  if (!close_ && !last) return kClipSplit;
  // It goes past more than that within a part: nobody sees where it goes on.
  for (uint k=0; k<3u; ++k) {
    const float far = k == 1u ? 0.0f : 6000.0f;
    to.at[k] = clamp(g.at[k],(o-far).xyxy,(o+far).zwzw);
  }
  return kClipOut;
}
void leave_piece(Three g, uint d) {
  int4 at_[3];
  [ForceUnroll] for (uint k=0; k<3u; ++k)
    at_[k] = int4(int(rne(g.at[k].x*float(G2_GRID))),int(rne(g.at[k].y*float(G2_GRID))),int(rne(g.at[k].z*float(G2_GRID))),int(rne(g.at[k].w*float(G2_GRID))));
  if (all(at_[0].xy == at_[0].zw) && all(at_[1].xy == at_[1].zw) && all(at_[2].xy == at_[2].zw)) return;
  Swept p;
  p.m = at_[1];
  p.w = at_[2]-at_[0];
  p.b = 2*(at_[0]+at_[2])-4*at_[1];
  const uint i = increase(3,B_PIECES,1u);  // where there is no more room the tiles are counted all the same
  if (i < regCap(R_PIECES)) {
    uint* to = gWork+at(R_PIECES,G2_PIECE_WORDS,i,0u);
    *(uint4*)to = uint4(p.m);
    *(uint4*)(to+4) = uint4(p.w);
    *(uint4*)(to+8) = uint4(p.b);
    to[12] = d;
  }
  sweep_tiles(p,d,i,false);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void binCount(uint3 tid : SV_DispatchThreadID) {
  if (tid.x >= pc.count || stopped(3)) return;
  const uint i = pc.first+tid.x;
  if (i >= actual(B_CHORDS)) return;
  const uint c = at(R_CHORD,G2_CHORD_WORDS,i,0u);
  const uint vb = gWork[c], d = gWork[c+1u], w = gWork[c+2u], j = w&8191u, chords = (w>>13)&8191u;
  const bool rev = (w>>26) != 0u;
  Three whole;
  for (uint k=0; k<3u; ++k) {
    uint* draw = draw_at(d,k);
    uint* path = pc.paths+draw[1];
    const uint np = path[vb];
    if ((np&G2_SIDE) != 0u) {
      const Side s = side_of(draw,path,vb);
      whole.at[k] = float4(side_end(s,j,chords),side_end(s,j+1u,chords));
      continue;
    }
    const Curve q = points_at(draw,path,vb,np);
    whole.at[k] = float4(end_of(q,np,j,chords,rev),end_of(q,np,j+1u,chords,rev));
  }
  // Depth first, as float_segment.
  uint bits = 0u, depth = 0u;
  for (uint guard=0; guard<4096u; ++guard) {
    Three s = whole;
    for (uint h=0; h<depth; ++h)
      [ForceUnroll] for (uint k=0; k<3u; ++k) {
        const float2 mid = .5f*s.at[k].xy+.5f*s.at[k].zw;
        s.at[k] = ((bits>>h)&1u) == 0u ? float4(s.at[k].xy,mid) : float4(mid,s.at[k].zw);
      }
    Three to;
    const uint action = piece_action(s,depth == G2_CLIP_DEPTH,to);
    if (action == kClipSplit) {
      bits &= ~(1u<<depth);
      ++depth;
      continue;
    }
    if (action == kClipOut) leave_piece(to,d);
    while (depth > 0u) {
      if ((bits&(1u<<(depth-1u))) == 0u) break;
      --depth;
    }
    if (depth == 0u) return;
    bits |= 1u<<(depth-1u);
  }
  fail(2);
}

void place_piece(uint i) {
  uint* p = gWork+at(R_PIECES,G2_PIECE_WORDS,i,0u);
  sweep_tiles(piece_at(p,int2(0)),p[12],i,true);
}
