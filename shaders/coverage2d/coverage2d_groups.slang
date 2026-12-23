// N5 G.2, a step with groups or paints (coverage2d/groups.h): what its tiles'
// groups leave, and the coverage of the tiles that keep some, or show a draw
// that isn't a solid of normal blending. bin_layout.h has the
// plan and every word; the rules are Fold's (src/fold.cpp) and
// `grouped_coverage`'s (src/cpu.cpp), whose lists and values these equal.
//
// The records member's kernels composite what comes out, so nothing here
// knows a colour. Neither pass bounds a tile: a path's edges in one tile are
// taken by themselves, by as many turns as they need.
#define PAINTS 1
#define FOLDS 1
#include "coverage2d_fine_common.slang"
#include "coverage2d_area.slang"

#define gCtr g.report
uint regOff(uint r) { return cU(C_REG+2u*r); }
uint found(uint index) { return K_PAIRS+2u*index+1u; }
// The next `n` of a pool; true where they lie in it. Else the frame is refused.
bool take(uint index, uint n, out uint base) {
  InterlockedAdd(gCtr[found(index)],n,base);
  if (base+n <= cU(C_PROMISE+index)) return true;
  InterlockedOr(gCtr[K_ERROR+5],1u);
  return false;
}
// Whether a pass failed. One lane asks for its group: these passes can fail while they run, and no lane may leave the
// others at a barrier.
groupshared bool sRefused;
bool refused(uint lid) {
  if (lid == 0u) sRefused = failed();
  GroupMemoryBarrierWithGroupSync();
  return sRefused;
}
uint cover_at(uint part) { return cU(C_COVER+part); }

// ---------------------------------------------------------------- folding
groupshared uint sDraw[G2_MAX_ENT];   // by place in paint order: its draw
groupshared uint sWhat[G2_MAX_ENT];   // E_* | its path tile
groupshared uint sGroup[G2_MAX_ENT];  // the innermost group around it
groupshared uint sKeys[G2_MAX_ENT];
groupshared uint sSome;
groupshared uint sStep[G2_MOST_STEPS];  // kind << 30 | an entry's place, or a group; G2_NONE: gone
groupshared uint sMore[G2_MOST_STEPS];  // groups taken over << 16 | 1 + the innermost clip
groupshared uint sClip[G2_MAX_ENT];     // its entry | 1 + the clip around it << 10 | its new number << 20 | used << 31
groupshared uint sOpen[G2_MOST_OPEN], sOpenClip[G2_MOST_OPEN], sMaskAt[G2_MOST_OPEN];
groupshared uint sFirst[G2_MOST_OPEN], sBegin[G2_MOST_OPEN], sItems[G2_MOST_OPEN], sLevel[G2_MOST_OPEN];  // at most G2_MOST_LEVELS

static const uint E_EDGED = 1u<<31, E_OPAQUE = 1u<<30, E_WHITE = 1u<<29, E_NORMAL = 1u<<28, E_PLUS = 1u<<27;
static const uint E_PATH_TILE = E_PLUS-1u;
static const uint S_BEGIN = 0u, S_MASK = 1u, S_END = 2u, S_DRAW = 3u;
static const uint L_NORMAL = 1u, L_SOLID = 2u, L_WHITE = 4u, L_LIGHT = 8u;  // of a level's items (Fold::Level)
static const uint C_USED = 1u<<31;

// One lane folds, and a compiler may have the others read along, or read what a condition guards: whatever the place is, it
// has to lie in its array.
uint ENT(uint i) { return i&(G2_MAX_ENT-1u); }
uint STEP(uint i) { return i&(G2_MOST_STEPS-1u); }
uint OPEN(uint i) { return i&(G2_MOST_OPEN-1u); }
uint clip_of(uint c) { return sClip[ENT(c-1u)]; }  // by one more than its place

uint* group_of(uint k) { return gDraws+cU(C_GROUPS)+G2_GROUP_WORDS*k; }
static const uint GF_FIRST = 0u, GF_LAST = 1u, GF_MASK = 2u, GF_PARENT = 3u, GF_FLAGS = 4u, GF_END = 5u;

struct Folding {
  uint steps, clips, open, levels;  // how many
  [mutating] void push(uint kind, uint at, uint clip) {
    if (steps < G2_MOST_STEPS) {  // as the host has proven
      sStep[STEP(steps)] = kind<<30|at;
      sMore[STEP(steps)] = clip;
    }
    ++steps;
  }
  [mutating] void level() {  // one that begins behind the last step
    sFirst[OPEN(levels)] = steps;
    sBegin[OPEN(levels)] = steps-1u;
    sItems[OPEN(levels)] = 0u;
    sLevel[OPEN(levels)] = L_NORMAL;
    ++levels;
  }
  void drop(uint from, uint to) {
    for (uint i=from; i<to; ++i) sStep[STEP(i)] = G2_NONE;
  }
  [mutating] void close() {
    --open;
    const uint k = sOpen[OPEN(open)]&0x7fffffffu;
    const bool in_mask = (sOpen[OPEN(open)]>>31) != 0u;
    uint* it = group_of(k);
    const uint flags = it[GF_FLAGS];
    if ((flags&GROUP_ISOLATED) == 0u) return;
    bool masked = (flags&GROUP_MASKED) != 0u, empty = masked && !in_mask;
    if (in_mask) {
      --levels;
      const uint mask = sLevel[OPEN(levels)];
      empty = sItems[OPEN(levels)] == 0u;
      if (sItems[OPEN(levels)] == 1u && (mask&L_SOLID) != 0u && ((flags&GROUP_LUMINANCE) == 0u || (mask&L_WHITE) != 0u)) {
        steps = sMaskAt[OPEN(open)];
        masked = false;
      }
    }
    --levels;
    const uint first = sFirst[OPEN(levels)], begin = sBegin[OPEN(levels)], items = sItems[OPEN(levels)], what = sLevel[OPEN(levels)], below = levels-1u;
    if (empty || items == 0u) {
      steps = begin;
      return;
    }
    const bool normal = (flags&GROUP_NORMAL) != 0u, solid = (what&L_SOLID) != 0u, plain = (what&L_NORMAL) != 0u;
    if (!masked && normal && (flags&GROUP_WHOLE) != 0u && (solid || (plain && ((what&L_LIGHT) == 0u || items == 1u)))) {
      if (solid) {  // it hides what its level below holds
        drop(sFirst[OPEN(below)],first);
        sFirst[OPEN(below)] = first;
        sItems[OPEN(below)] = items;
        sLevel[OPEN(below)] = what;
      } else {
        sStep[STEP(begin)] = G2_NONE;
        sItems[OPEN(below)] += items;
        sLevel[OPEN(below)] |= what&L_LIGHT;
      }
      return;
    }
    if (!masked && plain && items == 1u) {
      sMore[STEP(steps-1u)] += 1u<<16;
      sStep[STEP(begin)] = G2_NONE;
    } else {
      push(S_END,k,0u);
    }
    sItems[OPEN(below)] += 1u;
    if (!normal) sLevel[OPEN(below)] &= ~L_NORMAL;
    if (((what&L_LIGHT) != 0u && !solid) || (flags&GROUP_PLUS) != 0u) sLevel[OPEN(below)] |= L_LIGHT;
  }
};

Folding fold(uint n) {
  Folding f;
  f.steps = f.clips = f.open = f.levels = 0u;
  f.level();
  for (uint i=0u; i<n; ) {
    const uint d = sDraw[ENT(i)], what = sWhat[ENT(i)];
    while (f.open != 0u) {
      if (group_of(sOpen[OPEN(f.open-1u)]&0x7fffffffu)[GF_LAST] > d) break;
      f.close();
    }
    uint around = G2_NONE, clip = 0u, last = 0u;
    if (f.open != 0u) {
      const uint o = f.open-1u;
      around = sOpen[OPEN(o)]&0x7fffffffu;
      uint* it = group_of(around);
      bool in_mask = (sOpen[OPEN(o)]>>31) != 0u;
      if (!in_mask && (it[GF_FLAGS]&GROUP_MASKED) != 0u && it[GF_MASK] <= d) {
        if (sItems[OPEN(f.levels-1u)] == 0u) last = it[GF_LAST];  // a mask of nothing
        else {
          in_mask = true;
          sOpen[OPEN(o)] |= 1u<<31;
          sMaskAt[OPEN(o)] = f.steps;
          f.push(S_MASK,around,0u);
          f.level();
        }
      }
      if (!in_mask) clip = sOpenClip[OPEN(o)];
    }
    uint k = sGroup[ENT(i)];
    if (last == 0u && k == around) {
      const uint top = f.levels-1u;
      if ((what&(E_EDGED|E_OPAQUE)) == E_OPAQUE && clip == 0u) {  // it hides what its level holds
        f.steps = sFirst[OPEN(top)];
        sItems[OPEN(top)] = 1u;
        sLevel[OPEN(top)] = L_NORMAL|L_SOLID|((what&E_WHITE) != 0u ? L_WHITE : 0u);
      } else {
        sItems[OPEN(top)] += 1u;
        if ((what&E_NORMAL) == 0u) sLevel[OPEN(top)] &= ~L_NORMAL;
        if ((what&E_PLUS) != 0u) sLevel[OPEN(top)] |= L_LIGHT;
      }
      f.push(S_DRAW,i,clip);
      ++i;
      continue;
    }
    if (last == 0u) {
      for (uint up=0u; up<G2_MOST_OPEN; ++up) {
        const uint out_ = group_of(k)[GF_PARENT];
        if (out_ == around) break;
        k = out_;
      }
      uint* it = group_of(k);
      const uint flags = it[GF_FLAGS];
      if ((flags&GROUP_CLIPPED) != 0u && it[GF_FIRST] != d) last = it[GF_LAST];  // its clip misses the tile
      else {
        if ((flags&GROUP_CLIPPED) != 0u) {
          if ((what&E_EDGED) != 0u) {
            sClip[ENT(f.clips)] = i|clip<<10;
            clip = ++f.clips;
          }
          ++i;
        }
        sOpen[OPEN(f.open)] = k;
        sOpenClip[OPEN(f.open)] = clip;
        ++f.open;
        if ((flags&GROUP_ISOLATED) != 0u) {
          f.push(S_BEGIN,k,0u);
          f.level();
        }
        continue;
      }
    }
    for (; i < n; ++i) if (sDraw[ENT(i)] >= last) break;
  }
  while (f.open != 0u) f.close();
  return f;
}

bool linear(uint blend) { return blend == BLEND_NORMAL || blend == BLEND_SCREEN || blend == BLEND_MULTIPLY; }
// The row that a draw paints with once `taken` groups handed themselves to it.
uint row_of(uint d, uint taken) { return taken == 0u ? d : gDraws[cU(C_GROUP_OF)+2u*d+1u]+taken-1u; }

// The folded list, to where its reader is.
void put_steps(uint tile, uint first, Folding f) {
  const uint word = at(R_TCNT,1u,tile,0u);
  uint n = 0u, now = 1u, levels = 1u, deep = 0u, edged = 0u, own = 0u;
  bool held = false, sampled = false, graded_ = false, rare = false, layers = true;  // `held`: a level, a clip or a draw that P6 can't paint
  for (uint i=0u; i<f.steps; ++i) {
    const uint s = sStep[STEP(i)];
    if (s == G2_NONE) continue;
    const uint kind = s>>30, k = s&0x3fffffffu, more = sMore[STEP(i)];
    sStep[STEP(n)] = s;
    sMore[STEP(n)] = more;
    ++n;
    held = held || kind != S_DRAW || (more&0xffffu) != 0u;
    layers = layers && kind == S_DRAW && (more&0xffffu) == 0u && (sWhat[ENT(k)]&E_EDGED) == 0u;
    if (kind == S_BEGIN) sMaskAt[OPEN(deep++)] = now;
    if (kind == S_BEGIN || kind == S_MASK) ++now;
    if (kind == S_END) now = sMaskAt[OPEN(--deep)];
    levels = max(levels,now);
    if (kind == S_MASK) sampled = sampled || (group_of(k)[GF_FLAGS]&GROUP_LUMINANCE) != 0u;
    if (kind == S_END) sampled = sampled || !linear(gDraws[cU(C_ENDS)+4u*(group_of(k)[GF_END]+(more>>16))+2u]&15u);
    if (kind != S_DRAW) continue;
    const uint flags = gDraws[G2_DRAW_WORDS*row_of(sDraw[ENT(k)],more>>16)+10u];
    sampled = sampled || !linear(PAINT_BLEND(flags>>8));
    graded_ = graded_ || (flags&G2_GRADIENT) != 0u;
    rare = rare || ((flags>>8)&PAINT_RARE) != 0u;
    held = held || (flags&G2_PAINTED) != 0u;
    layers = layers && ((flags>>8)&255u) == PAINT_LAYER;  // and of normal blending
    if ((sWhat[ENT(k)]&E_EDGED) != 0u) ++own;
    if ((sWhat[ENT(k)]&E_EDGED) != 0u || (more&0xffffu) != 0u) ++edged;
    for (uint c = more&0xffffu; c != 0u && (clip_of(c)&C_USED) == 0u; c = (clip_of(c)>>10)&1023u) sClip[ENT(c-1u)] |= C_USED;
  }
  if (!held) {
    for (uint i=0u; i<n; ++i) {
      const uint k = sStep[STEP(i)]&0x3fffffffu, e = at(R_ENT,G2_ENT_WORDS,first+i,0u);
      gWork[e] = row_of(sDraw[ENT(k)],sMore[STEP(i)]>>16);
      gWork[e+1u] = sWhat[ENT(k)]&E_PATH_TILE;
    }
    gWork[word] = n|G2_ORDERED|(own == 0u && n <= G2_MAX_FLAT ? G2_FLAT : 0u);
    return;
  }
  uint clips = 0u;
  for (uint c=0u; c<f.clips; ++c)
    if ((sClip[ENT(c)]&C_USED) != 0u) sClip[ENT(c)] |= clips++<<20;
  uint steps, covers, slot;
  const bool fits = take(B_STEP_WORDS,n+2u*(edged+clips),steps) && take(B_COVERS,own+clips,covers) && take(B_HELD,1u,slot);
  if (!fits) return;
  const bool value = edged == 0u && !graded_;
  const uint kind = layers ? 3u : rare || levels > 2u ? 2u : levels-1u;
  const uint h = at(R_HELD,G2_HELD_WORDS,slot,0u), to = regOff(R_STEPS)+steps, list = at(R_COVERS,G2_COVER_WORDS,covers,0u);
  gWork[h] = tile;
  gWork[h+1u] = steps;
  gWork[h+2u] = n|kind<<28|(sampled ? H_SAMPLED : 0u)|(value ? H_VALUE : 0u);
  gWork[h+3u] = edged|clips<<16;
  const uint args = regOff(R_ARGS);
  InterlockedMax(gWork[args+1u],(covers+own+clips+63u)/64u);
  InterlockedAdd(gWork[args+3u],1u);
  const uint after = to+n+2u*edged;
  for (uint c=0u; c<f.clips; ++c) {
    const uint w = sClip[ENT(c)], up = (w>>10)&1023u;
    if ((w&C_USED) == 0u) continue;
    const uint k = (w>>20)&1023u, e = w&1023u;
    gWork[after+2u*k] = covers+k;
    gWork[after+2u*k+1u] = up == 0u ? G2_NONE : (clip_of(up)>>20)&1023u;
    gWork[list+2u*k] = tile|(gDraws[G2_DRAW_WORDS*sDraw[ENT(e)]+10u]&1u)<<30|1u<<31;
    gWork[list+2u*k+1u] = sWhat[ENT(e)]&E_PATH_TILE;
  }
  uint layer = 0u, next = clips;
  bool opaque = cU(C_BASE+3) != 0u;
  for (uint i=0u; i<n; ++i) {
    const uint kind = sStep[STEP(i)]>>30, k = sStep[STEP(i)]&0x3fffffffu, taken = sMore[STEP(i)]>>16, clip = sMore[STEP(i)]&0xffffu;
    uint entry = 3u<<30|kind<<28;
    if (kind == S_END) entry |= group_of(k)[GF_END]+taken;
    if (kind == S_DRAW) {
      const uint what = sWhat[ENT(k)];
      const bool own_edge = (what&E_EDGED) != 0u;
      entry = cU(C_ROWS)+row_of(sDraw[ENT(k)],taken);
      if (own_edge || clip != 0u) {
        entry |= 1u<<31;
        gWork[to+n+2u*layer] = own_edge ? covers+next : G2_NONE;
        gWork[to+n+2u*layer+1u] = clip != 0u ? (clip_of(clip)>>20)&1023u : G2_NONE;
        ++layer;
        if (own_edge) {
          gWork[list+2u*next] = tile|(gDraws[G2_DRAW_WORDS*sDraw[ENT(k)]+10u]&1u)<<30;
          gWork[list+2u*next+1u] = what&E_PATH_TILE;
          ++next;
        }
      } else if ((what&E_OPAQUE) != 0u && taken == 0u) {
        entry |= 1u<<30;
        if (i == 0u) opaque = true;
      }
    }
    gWork[to+i] = entry;
  }
  gWork[word] = G2_HELD|(value ? G2_VALUE : 0u)|(opaque ? G2_OPAQUE : 0u)|(gWork[word]&0xffffu);
}

// A group a tile of the frame.
[shader("compute")]
[numthreads(64,1,1)]
void foldTiles(uint3 group : SV_GroupID, uint lid : SV_GroupIndex) {
  const uint tile = group.x;
  if (tile == 0u && lid < V_FIRST) g.cover[lid] = lid < 3u*V_ARGS && lid%3u != 0u ? 1u : 0u;  // the composite's dispatches, before any has a tile
  if (refused(lid)) return;
  const uint taken = gWork[at(R_TCNT,1u,tile,0u)];
  if ((taken&G2_FLAT) != 0u) return;
  const uint n = taken&0xffffu, first = gWork[at(R_TOFF,1u,tile,0u)];
  if (lid == 0u) sSome = 0u;
  for (uint i=lid; i<n; i+=64u) sKeys[i] = gWork[at(R_ENT,G2_ENT_WORDS,first+i,0u)];
  GroupMemoryBarrierWithGroupSync();
  for (uint i=lid; i<n; i+=64u) {  // draws are distinct within a tile
    const uint d = sKeys[i], flags = gDraws[d*G2_DRAW_WORDS+10u], pt = gWork[at(R_ENT,G2_ENT_WORDS,first+i,1u)];
    uint rank = 0u;
    for (uint j=0u; j<n; ++j) rank += sKeys[j] < d ? 1u : 0u;
    if ((flags&(G2_GROUPED|G2_PAINTED)) != 0u) sSome = 1u;
    const uint mode = PAINT_BLEND(flags>>8);
    sDraw[rank] = d;
    sWhat[rank] = pt|(gWork[at(R_PT,G2_PT_WORDS,pt,0u)] != 0u ? E_EDGED : 0u)|((flags&2u) != 0u ? E_OPAQUE : 0u)
                | ((flags&G2_WHITE) != 0u ? E_WHITE : 0u)|(mode == BLEND_NORMAL ? E_NORMAL : 0u)|(mode == BLEND_PLUS ? E_PLUS : 0u);
    sGroup[rank] = gDraws[cU(C_GROUP_OF)+2u*d];
  }
  GroupMemoryBarrierWithGroupSync();
  if (lid == 0u && sSome != 0u) put_steps(tile,first,fold(n));
}

// ---------------------------------------------------------------- one path's edges in one tile
#define LISTED 8u  // segments of a pixel that are kept; more of them have no area of their own (oracle.cpp's kMaxShortcut)
groupshared int sWind[256];   // per pixel: crossings, then the winding at its corner
groupshared int sCorner[16];  // per row: endpoints left of the tile that step there
groupshared uint sTouch[16];  // per row: the pixels whose closed box a segment meets
groupshared uint sFull[16];   // and those of a clip along pixel borders that are inside it
groupshared uint sMet[256];   // per pixel: the segments that meet it
groupshared uint sWhich[256*LISTED];
groupshared uint sPixel[256];  // the touched ones, in order
groupshared uint sBetween, sBase;
groupshared int sK0;

int4 segment(uint base, uint j, int2 origin) {
  const uint b = at(R_SEGT,G2_SEG_WORDS,base+j,0u);
  return int4(int(gWork[b]),int(gWork[b+1u]),int(gWork[b+2u]),int(gWork[b+3u])) - origin.xyxy;
}

// Is a pixel's list one open chain, linked end to start inside the closed pixel, without a fold back, weakly monotone in x
// or in y? coverage2d_tile.slang's `arc`, of segments at hand.
bool chain(int4 s[LISTED], uint n, uint directions, int2 corner) {
  if ((directions&3u) == 3u && (directions&12u) == 12u) return false;
  uint start[LISTED], end[LISTED], sign[LISTED];
  [ForceUnroll] for (uint i=0u; i<LISTED; ++i) {
    start[i] = 0xfffffffeu;
    end[i] = 0xffffffffu;
    sign[i] = 0u;
    if (i >= n) continue;
    const int4 p = s[i]-corner.xyxy;
    if (all(p.xy >= 0) && all(p.xy <= kG)) start[i] = uint(p.x)|(uint(p.y)<<16);
    if (all(p.zw >= 0) && all(p.zw <= kG)) end[i] = uint(p.z)|(uint(p.w)<<16);
    sign[i] = (p.z > p.x ? 1u : 0u)|(p.z < p.x ? 2u : 0u)|(p.w > p.y ? 4u : 0u)|(p.w < p.y ? 8u : 0u);
  }
  bool ok = true;
  uint next = 0u, used = 0u;
  [ForceUnroll] for (uint i=0u; i<LISTED; ++i) {
    uint to = 15u;
    [ForceUnroll] for (uint j=0u; j<LISTED; ++j)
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
  [ForceUnroll] for (uint i=0u; i<LISTED-1u; ++i) {
    const uint to = (next>>(4u*last))&15u;
    if (to != 15u) {
      last = to;
      ++length;
    }
  }
  if (length != n) return false;
  int2 a = int2(0), b = int2(0);
  [ForceUnroll] for (uint i=0u; i<LISTED; ++i) {
    if (i == first) a = s[i].xy;
    if (i == last) b = s[i].zw;
  }
  return any(a != b);
}

struct Sampled {
  uint area;  // as in a record: the area | the four points << 17
  uint2 mask;
};
// Pixel `pp`, whose winding at its corner is w.
Sampled sample(uint pp, uint base, uint count, int w, uint rule, int2 origin) {
  const uint n = sMet[pp];
  const int2 corner = int2(int(pp&15u),int(pp>>4))*kG;
  Sampled r;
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
    r.mask = up.bits[0]^down.bits[0];
    if (rule == 0u) for (uint b=1u; b<max(up.used,down.used); ++b) r.mask |= up.bits[b]^down.bits[b];
    r.area = bitsOf(r.mask)*1024u|(pointsOf(r.mask)<<17);
    return r;
  }
  // So few segments cannot bring a winding this large to zero: a smaller one of its parity has the same samples and area.
  if (abs(w) > 32) w = (w < 0 ? -1 : 1)*(32+(abs(w)&1));
  uint2 plane[7];
  [ForceUnroll] for (uint b=0u; b<7u; ++b) plane[b] = uint2(((w>>b)&1) != 0 ? ~0u : 0u);
  int sum = w*65536;
  uint directions = 0u;
  int4 s[LISTED];
  [ForceUnroll] for (uint i=0u; i<LISTED; ++i) s[i] = int4(0);
  [loop] for (uint i=0u; i<n; ++i) {
    const int4 p = segment(base,sWhich[LISTED*pp+i],origin);
    [ForceUnroll] for (uint k=0u; k<LISTED; ++k) if (k == i) s[k] = p;
    const Line l = line_of(p);
    const Pair one = pairAny(l,corner);
    const uint flip = one.negative ? ~0u : 0u;
    uint2 carry = one.mask;
    [ForceUnroll] for (uint b=0u; b<7u; ++b) {
      const uint2 c = (plane[b]^flip)&carry;
      plane[b] ^= carry;
      carry = c;
    }
    sum += area(l,corner)-65536*one.corner;
    directions |= (p.z > p.x ? 1u : 0u)|(p.z < p.x ? 2u : 0u)|(p.w > p.y ? 4u : 0u)|(p.w < p.y ? 8u : 0u);
  }
  r.mask = plane[0];
  if (rule == 0u) [ForceUnroll] for (uint b=1u; b<7u; ++b) r.mask |= plane[b];
  const bool one = n == 1u || chain(s,n,directions,corner);
  r.area = (one ? cov_of(sum,rule) : bitsOf(r.mask)*1024u)|(pointsOf(r.mask)<<17);
  return r;
}

[shader("compute")]
[numthreads(64,1,1)]
void coverDraws(uint3 group : SV_GroupID, uint lid : SV_GroupIndex) {
  if (refused(lid)) return;
  const uint slot = 64u*group.y+group.x;
  if (slot >= gCtr[found(B_COVERS)]) return;
  const uint c = at(R_COVERS,G2_COVER_WORDS,slot,0u), what = gWork[c], tile = what&0xffffu, rule = (what>>30)&1u;
  const bool clip = (what>>31) != 0u;
  const uint pt = at(R_PT,G2_PT_WORDS,gWork[c+1u],0u), count = gWork[pt], base = gWork[pt+3u];
  const int2 origin = int2(pixelOf(tile,0u))*kG;
  for (uint i=lid; i<256u; i+=64u) {
    sWind[i] = 0;
    sMet[i] = 0u;
  }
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
  for (uint i=lid; i<16u*count; i+=64u) {
    const uint j = i>>4;
    const int r = int(i&15u), y = r*kG;
    const int4 s = segment(base,j,origin);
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
    for (int c=c0; c<=c1; ++c) {
      uint k;
      InterlockedAdd(sMet[16*r+c],1u,k);
      if (k < LISTED) sWhich[LISTED*uint(16*r+c)+k] = j;
    }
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
      if (((sTouch[lid]>>x)&1u) != 0u) sPixel[n++] = 16u*lid+x;
      else if (rule != 0u ? (w&1) != 0 : w != 0) full |= 1u<<x;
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
  if (lid == 0u) {
    sBase = 0u;
    if (!trims && !take(B_PIXELS,total,sBase)) sBase = G2_NONE;
  }
  GroupMemoryBarrierWithGroupSync();
  const uint pixels = sBase, raw = cover_at(V_RAW)+G2_RAW_WORDS*slot;
  if (pixels == G2_NONE) return;
  for (uint q=lid; q<total; q+=64u) {
    const uint pp = sPixel[q];
    const Sampled v = sample(pp,base,count,sWind[pp],rule,origin);
    if (trims) {
      if (any(v.mask != 0u)) InterlockedOr(sFull[pp>>4],1u<<(pp&15u));
      continue;
    }
    const uint to = cover_at(V_PIXELS)+3u*(pixels+q);
    g.cover[to] = v.area;
    g.cover[to+1u] = v.mask.x;
    g.cover[to+2u] = v.mask.y;
  }
  GroupMemoryBarrierWithGroupSync();
  if (lid < 16u) g.cover[raw+lid] = sFull[lid]|(trims ? 0u : sTouch[lid]<<16);
  else if (lid < 24u) g.cover[raw+lid] = pixels+before[lid-16u];
}

// ---------------------------------------------------------------- a tile's record
groupshared uint sOnce[64], sTwice[64];  // eight parts of the layers, by two rows each
groupshared uint sComplex[8];
groupshared uint sWords, sHead, sChunk;

// Two rows of an edged step: the pixels its sources all cover, those one source touches, and those more do.
struct Rows {
  uint full, one, many;
  uint touched() { return one|many; }
};
struct Layers {
  uint layers, clips;  // where their words are
  uint raw(uint cover) { return cover_at(V_RAW)+G2_RAW_WORDS*cover; }
  Rows rows(uint layer, uint p) {
    uint there = ~0u, any_ = 0u, more = 0u;
    uint clip = gWork[layers+2u*layer+1u];
    for (uint of = gWork[layers+2u*layer]; ; ) {
      if (of != G2_NONE) {
        const uint a = g.cover[raw(of)+2u*p], b = g.cover[raw(of)+2u*p+1u];
        const uint in_ = (a&0xffffu)|(b<<16), t = (a>>16)|(b&0xffff0000u);
        there &= in_|t;
        more |= any_&t;
        any_ |= t;
      }
      if (clip == G2_NONE) break;
      of = gWork[clips+2u*clip];
      clip = gWork[clips+2u*clip+1u];
    }
    Rows r;
    r.full = there&~any_;
    r.one = there&any_&~more;
    r.many = there&more;
    return r;
  }
  // The pixel of bit q there: the one area, or the common samples.
  Sampled pixel(uint layer, uint p, uint q) {
    Sampled r;
    r.area = 0u;
    r.mask = uint2(~0u);
    uint clip = gWork[layers+2u*layer+1u];
    for (uint of = gWork[layers+2u*layer]; ; ) {
      if (of != G2_NONE) {
        const uint t = (g.cover[raw(of)+2u*p]>>16)|(g.cover[raw(of)+2u*p+1u]&0xffff0000u);
        if (((t>>q)&1u) != 0u) {
          const uint from = cover_at(V_PIXELS)+3u*(g.cover[raw(of)+16u+p]+countbits(t&((1u<<q)-1u)));
          r.area = g.cover[from];
          r.mask &= uint2(g.cover[from+1u],g.cover[from+2u]);
        }
      }
      if (clip == G2_NONE) break;
      of = gWork[clips+2u*clip];
      clip = gWork[clips+2u*clip+1u];
    }
    return r;
  }
};

[shader("compute")]
[numthreads(64,1,1)]
void layTiles(uint3 group : SV_GroupID, uint lid : SV_GroupIndex) {
  if (refused(lid)) return;
  const uint h = at(R_HELD,G2_HELD_WORDS,group.x,0u), tile = gWork[h], what = gWork[h+2u], n = what&0xffffu, layers = gWork[h+3u]&0xffffu;
  const uint steps = regOff(R_STEPS)+gWork[h+1u];
  const bool sampled = (what&H_SAMPLED) != 0u, block = layers >= (sampled ? 1u : 2u);
  Layers of;
  of.layers = steps+n;
  of.clips = of.layers+2u*layers;
  // The pixels that one draw touches, and those that two do.
  uint once = 0u, twice = 0u;
  for (uint j=lid>>3; j<layers; j+=8u) {
    const uint t = of.rows(j,lid&7u).touched();
    twice |= once&t;
    once |= t;
  }
  sOnce[lid] = once;
  sTwice[lid] = twice;
  if (lid == 0u) sWords = 0u;
  GroupMemoryBarrierWithGroupSync();
  if (lid < 8u) {
    once = twice = 0u;
    for (uint k=lid; k<64u; k+=8u) {
      twice |= sTwice[k]|(once&sOnce[k]);
      once |= sOnce[k];
    }
    sComplex[lid] = sampled ? once : twice;
  }
  GroupMemoryBarrierWithGroupSync();
  uint mine = 0u, at_ = 0u;
  for (uint i=lid; i<8u*layers; i+=64u) {
    const Rows r = of.rows(i>>3,i&7u);
    const uint t = r.touched();
    if ((r.full|t) != 0u) mine += 2u+countbits(t)+countbits(t&sComplex[i&7u]);
  }
  if (mine != 0u) InterlockedAdd(sWords,mine,at_);
  GroupMemoryBarrierWithGroupSync();
  const uint start = block ? 10u : 2u, table = start+n;
  if (lid == 0u) {
    uint head, chunk;
    const bool fits = take(B_HEADS,table+8u*layers,head) && take(B_CHUNK_WORDS,sWords,chunk);
    sHead = fits ? cover_at(V_HEADS)+head : G2_NONE;
    sChunk = cover_at(V_CHUNKS)+chunk;
  }
  GroupMemoryBarrierWithGroupSync();
  if (sHead == G2_NONE) return;
  uint* record = g.cover+sHead;
  for (uint i=lid; i<n; i+=64u) record[start+i] = gWork[steps+i];
  if (lid == 0u) {
    record[0] = n;
    record[1] = (block ? 1u : 0u)|(sampled ? 2u : 0u);
  }
  if (block && lid < 8u) record[2u+lid] = sComplex[lid];
  uint to = sChunk+at_;
  for (uint i=lid; i<8u*layers; i+=64u) {
    const uint layer = i>>3, p = i&7u, complex = sComplex[p];
    const Rows r = of.rows(layer,p);
    const uint t = r.touched();
    record[table+i] = (r.full|t) != 0u ? to-sHead : 0u;
    if ((r.full|t) == 0u) continue;
    g.cover[to++] = (r.full&0xffffu)|(t<<16);
    g.cover[to++] = (r.full>>16)|(t&0xffff0000u);
    for (uint left=t; left!=0u; left&=left-1u) {
      const uint q = firstbitlow(left);
      const Sampled v = of.pixel(layer,p,q);
      if (((complex>>q)&1u) != 0u) {
        g.cover[to++] = v.mask.x;
        g.cover[to++] = v.mask.y;
      } else {
        g.cover[to++] = ((r.one>>q)&1u) != 0u ? v.area : bitsOf(v.mask)*1024u|(pointsOf(v.mask)<<17);
      }
    }
  }
  if (lid != 0u) return;
  uint any_ = 0u;
  [ForceUnroll] for (uint k=0u; k<8u; ++k) any_ |= sComplex[k];
  const uint nt = cU(C_TX)*cU(C_TY), kind = H_KIND(what);
  if ((what&H_VALUE) != 0u) {
    uint slot;
    InterlockedAdd(g.cover[3u*(V_VALUES+1u)],1u,slot);
    const uint w = cover_at(V_LISTS)+2u*(V_VALUES*nt+slot);
    g.cover[w] = tile;
    g.cover[w+1u] = sHead;
    InterlockedMax(g.cover[3u*V_VALUES],slot/256u+1u);
    InterlockedAdd(g.cover[V_FIRST-1u],1u);
    return;
  }
  [unroll] for (uint k=0u; k<2u; ++k) {
    if (k == 1u && any_ == 0u) break;
    const uint list = kind == 3u ? V_LAYERS : kind+k*V_KINDS;
    uint slot;
    InterlockedAdd(g.cover[3u*(kind == 3u ? V_LAYERS_ARGS : list)],1u,slot);
    const uint w = cover_at(V_LISTS)+2u*(list*nt+slot);
    g.cover[w] = tile;
    g.cover[w+1u] = sHead;
  }
}
