// N5 G.2, a step with groups or paints: folds its tiles (bin_layout.h, "Groups"), by Fold's rules (src/fold.cpp).
//
// One lane of a group folds a tile, so what counts is how many tiles a core of the GPU works on at once, and the arrays of
// a group decide that: on the L4 room for the most entries that a tile can have is two groups a core. Nearly every tile has
// few entries, and this folds those with an eighth of the memory; it leaves a tile that has more, or whose groups lie too
// deep, to coverage2d_fold_deep.slang. (A lane a tile, with arrays of its own, is no faster at 1080p: a core has fewer
// tiles than it could hold, and each waits for its arrays.)
//
// DEEP 2, coverage2d_fold_any.slang, folds the tiles that the host names (C_DEEP): those that may have more than either has
// room for. Its arrays lie in `work`, where the host has given each tile room for all that it can have.
#ifndef DEEP
#define DEEP 0
#endif
#include "coverage2d_groups_common.slang"
#if DEEP == 2
#define LANES 64
#define MOST_OPEN G2_MOST_OPEN
#elif DEEP
#define LANES 64
#define MOST_ENT G2_MAX_ENT
#define MOST_STEPS G2_MOST_STEPS
#define MOST_OPEN G2_MOST_OPEN
#else
#define LANES 32
#define MOST_ENT 64
#define MOST_STEPS 128
#define MOST_OPEN 8
#endif

#if DEEP == 2
static uint tMostEnt, tMostSteps;
#define MOST_ENT tMostEnt
#define MOST_STEPS tMostSteps
static uint *sDraw, *sWhat, *sGroup, *sFlags, *sClip, *sUp, *sStep, *sMore;  // as below; of a clip its entry | used << 31
#else
groupshared uint sDraw[MOST_ENT];   // by place in paint order: its draw
groupshared uint sWhat[MOST_ENT];   // E_* | its path tile
groupshared uint sGroup[MOST_ENT];  // the innermost group around it
groupshared uint sFlags[MOST_ENT];  // its draw's
groupshared uint sStep[MOST_STEPS];  // kind << 30 | an entry's place, or a group; G2_NONE: gone
groupshared uint sMore[MOST_STEPS];  // groups taken over << 16 | 1 + the innermost clip
groupshared uint sClip[MOST_ENT];     // its entry | 1 + the clip around it << 10 | its new number << 20 | used << 31
#endif
groupshared uint sOpen[MOST_OPEN], sOpenClip[MOST_OPEN], sMaskAt[MOST_OPEN];
groupshared uint sLast[MOST_OPEN], sMasks[MOST_OPEN], sIs[MOST_OPEN];  // of an open one: GF_LAST, GF_MASK, GF_FLAGS
groupshared uint sFirst[MOST_OPEN], sBegin[MOST_OPEN], sItems[MOST_OPEN], sLevel[MOST_OPEN];  // at most G2_MOST_LEVELS

static const uint E_EDGED = 1u<<31, E_OPAQUE = 1u<<30, E_WHITE = 1u<<29, E_NORMAL = 1u<<28, E_PLUS = 1u<<27;
static const uint E_PATH_TILE = E_PLUS-1u;
static const uint S_BEGIN = 0u, S_MASK = 1u, S_END = 2u, S_DRAW = 3u;
static const uint L_NORMAL = 1u, L_SOLID = 2u, L_WHITE = 4u, L_LIGHT = 8u;  // of a level's items (Fold::Level)
static const uint C_USED = 1u<<31;

// One lane folds, and a compiler may have the others read along, or read what a condition guards: whatever the place is, it
// has to lie in its array.
#if DEEP == 2
uint ENT(uint i) { return min(i,tMostEnt-1u); }
uint STEP(uint i) { return min(i,tMostSteps-1u); }
#else
uint ENT(uint i) { return i&(MOST_ENT-1u); }
uint STEP(uint i) { return i&(MOST_STEPS-1u); }
#endif
uint OPEN(uint i) { return i&(MOST_OPEN-1u); }
// The clips, each by one more than its place: its entry, 1 + the clip around it, and its new number.
bool clip_used(uint c) { return (sClip[ENT(c-1u)]&C_USED) != 0u; }
#if DEEP == 2
uint clip_entry(uint c) { return sClip[ENT(c-1u)]&0xffffu; }
uint clip_around(uint c) { return sUp[ENT(c-1u)]&0xffffu; }
uint clip_number(uint c) { return sUp[ENT(c-1u)]>>16; }
void put_clip(uint c, uint entry, uint around) {
  sClip[ENT(c-1u)] = entry;
  sUp[ENT(c-1u)] = around;
}
void name_clip(uint c, uint number) { sUp[ENT(c-1u)] |= number<<16; }
#else
uint clip_entry(uint c) { return sClip[ENT(c-1u)]&1023u; }
uint clip_around(uint c) { return (sClip[ENT(c-1u)]>>10)&1023u; }
uint clip_number(uint c) { return (sClip[ENT(c-1u)]>>20)&1023u; }
void put_clip(uint c, uint entry, uint around) { sClip[ENT(c-1u)] = entry|around<<10; }
void name_clip(uint c, uint number) { sClip[ENT(c-1u)] |= number<<20; }
#endif

// What the constants say, read once: a lane that stores between two reads would have to wait for the second again.
static uint tGroups, tGroupOf, tEnds, tRows;
void constants() {
  tGroups = cU(C_GROUPS);
  tGroupOf = cU(C_GROUP_OF);
  tEnds = cU(C_ENDS);
  tRows = cU(C_ROWS);
}
uint* group_of(uint k) { return gDraws+tGroups+G2_GROUP_WORDS*k; }
static const uint GF_FIRST = 0u, GF_LAST = 1u, GF_MASK = 2u, GF_PARENT = 3u, GF_FLAGS = 4u, GF_END = 5u;

struct Folding {
  uint steps, clips, open, levels;  // how many
  bool more;                        // than the arrays hold, which the host has proven of the deep ones
  [mutating] void push(uint kind, uint at, uint clip) {
    sStep[STEP(steps)] = kind<<30|at;
    sMore[STEP(steps)] = clip;
    if (steps < MOST_STEPS) ++steps;
    else more = true;
  }
  [mutating] void level() {  // one that begins behind the last step
    sFirst[OPEN(levels)] = steps;
    sBegin[OPEN(levels)] = steps-1u;
    sItems[OPEN(levels)] = 0u;
    sLevel[OPEN(levels)] = L_NORMAL;
    if (levels < MOST_OPEN) ++levels;
    else more = true;
  }
  void drop(uint from, uint to) {
    for (uint i=from; i<to; ++i) sStep[STEP(i)] = G2_NONE;
  }
  [mutating] void close() {
    --open;
    const uint k = sOpen[OPEN(open)]&0x7fffffffu;
    const bool in_mask = (sOpen[OPEN(open)]>>31) != 0u;
    const uint flags = sIs[OPEN(open)];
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
  f.more = false;
  f.level();
  for (uint i=0u; i<n && !f.more; ) {
    const uint d = sDraw[ENT(i)], what = sWhat[ENT(i)];
    while (f.open != 0u) {
      if (sLast[OPEN(f.open-1u)] > d) break;
      f.close();
    }
    uint around = G2_NONE, clip = 0u, last = 0u;
    if (f.open != 0u) {
      const uint o = f.open-1u;
      around = sOpen[OPEN(o)]&0x7fffffffu;
      bool in_mask = (sOpen[OPEN(o)]>>31) != 0u;
      if (!in_mask && (sIs[OPEN(o)]&GROUP_MASKED) != 0u && sMasks[OPEN(o)] <= d) {
        if (sItems[OPEN(f.levels-1u)] == 0u) last = sLast[OPEN(o)];  // a mask of nothing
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
      if ((sFlags[ENT(i)]&F_GONE) != 0u) {
        ++i;
        continue;
      }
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
      const uint begin = it[GF_FIRST], end = it[GF_LAST], mask = it[GF_MASK], flags = it[GF_FLAGS];
      if ((flags&GROUP_CLIPPED) != 0u && begin != d) last = end;  // its clip misses the tile
      else {
        if ((flags&GROUP_CLIPPED) != 0u) {
          if ((what&E_EDGED) != 0u) {
            put_clip(++f.clips,i,clip);
            clip = f.clips;
          }
          ++i;
        }
        sOpen[OPEN(f.open)] = k;
        sOpenClip[OPEN(f.open)] = clip;
        sLast[OPEN(f.open)] = end;
        sMasks[OPEN(f.open)] = mask;
        sIs[OPEN(f.open)] = flags;
        if (f.open < MOST_OPEN) ++f.open;
        else f.more = true;
        if ((flags&GROUP_ISOLATED) != 0u) {
          f.push(S_BEGIN,k,0u);
          f.level();
        }
        continue;
      }
    }
    for (; i < n; ++i) if (sDraw[ENT(i)] >= last) break;
  }
  while (f.open != 0u && !f.more) f.close();
  return f;
}

bool linear(uint blend) { return BLEND_LINEAR(blend); }
// The row that a draw paints with once `taken` groups handed themselves to it.
uint row_of(uint d, uint taken) { return taken == 0u ? d : gDraws[tGroupOf+2u*d+1u]+taken-1u; }

// What P6 and the composite's kernels ask of a draw that is shown.
static const uint A_HELD = 1u, A_SAMPLED = 2u, A_GRADED = 4u, A_RARE = 8u, A_DRAWN = 16u, A_LEAN = 32u, A_GROWS = 64u, A_CREASED = 128u;
// Whether every pixel of a tile has its centre's colour, though the gradient is PAINT_RARE (paint_layout.h EVEN_*): the same
// bits as `even_gradient`. `row`: its row in the paint table.
bool evenGradient(uint what, uint row, uint tile) {
  if ((what&PAINT_RARE) == 0u || (what&(EVEN_NEEDS|EVEN_BUT)) != EVEN_NEEDS) return false;
  uint4* at = (uint4*)gDraws+PAINT_WORDS/4*row;
  const Row of = Row(at[0],at[1]);
  const Place place = Place(gDraws,of);
  const float2 middle = float2(pixelOf(tile,0u))+7.5f;
  float t;
  float3 unused;
  place.coordinate(middle,t,unused);
  const float reach = EVEN_REACH*place.u.w;
  float lo = t-reach, hi = t+reach;
  const uint spread = PAINT_SPREAD(what), bits = PAINT_BITS(what);
  if (spread == SPREAD_PAD) {
    lo = clamp(lo,0.0f,1.0f);
    hi = clamp(hi,0.0f,1.0f);
  } else {
    const float period = floor(lo);
    if (floor(hi) != period) return false;
    lo = lo-period;
    hi = hi-period;
    if (spread == SPREAD_REFLECT && period-2.0f*floor(0.5f*period) != 0.0f) {
      const float was = lo;
      lo = 1.0f-hi;
      hi = 1.0f-was;
    }
  }
  const uint cells = 1u<<bits, first = min(uint(lo*float(cells)),cells-1u), last = min(uint(hi*float(cells)),cells-1u);
  if (last-first > EVEN_CELLS) return false;
  uint4* list = (uint4*)(gDraws+of.at())+LIST_HEADER/4;
  bool plain = true;
  [loop] for (uint i=first; i<=last && plain; ++i) {
    const uint2 c = list[i].xy;
    plain = c.x != CELL_NOT_PLAIN || c.y != 0u;
  }
  return plain;
}
// Whether a pixel of the tile may show more than one place at rest of a bent draw (CREASES_*).
bool creased(uint draw, uint tile) {
  const uint at = gDraws[G2_DRAW_WORDS*draw+G2_CREASES];
  if (at == 0u) return false;
  const uint across = cU(C_TX), from = gDraws[at+CREASES_FROM], size = gDraws[at+CREASES_SIZE], columns = size&0xffffu;
  const int2 of = int2(int(tile%across),int(tile/across))-int2(int(from&0xffffu),int(from>>16));
  const uint2 to = uint2(clamp(of,int2(0),int2(int(columns),int(size>>16))-1));
  return ((gDraws[at+CREASES_BITS+to.y*((columns+31u)>>5)+(to.x>>5)]>>(to.x&31u))&1u) != 0u;
}
// `draw`: whose paint's row it is, among the draws' own.
uint asks(uint flags, uint draw, uint tile) {
  const uint what = G2_WHAT(flags), kind = what&15u, row = tRows+draw;
  const bool even = (kind == PAINT_LINEAR || kind == PAINT_RADIAL) && evenGradient(what,row,tile);
  return ((flags&G2_PAINTED) != 0u ? A_HELD : 0u)|(!linear(PAINT_BLEND(what)) ? A_SAMPLED : 0u)|(EVEN_PAINT(what) ? 0u : A_GRADED)
       | DIRECT_FORM(what) | ((what&PAINT_BENT) != 0u && creased(draw,tile) ? A_CREASED : 0u)
       | (PAINT_GROWS(what) ? A_GROWS|A_LEAN : PAINT_DRAWN(what) ? A_DRAWN : (what&PAINT_RARE) == 0u ? 0u : PAINT_LEAN(what) || even ? A_LEAN : A_RARE);
}

// The folded list, to where its reader is.
void put_steps(uint tile, uint first, Folding f) {
  const uint word = at(R_TCNT,1u,tile,0u), tail = gWork[word]&0xffffu;
  uint n = 0u, now = 1u, levels = 1u, deep = 0u, edged = 0u, own = 0u;
  uint all = 0u;  // A_*; held: also of a level or a clip
  uint dear = 0u;  // draws whose paint can be made before the tile is laid
  bool here = cU(C_ABOVE) != 0u;  // whether something keeps the tile to the kernels that know all paints
  for (uint i=0u; i<f.steps; ++i) {
    const uint s = sStep[STEP(i)];
    if (s == G2_NONE) continue;
    const uint kind = s>>30, k = s&0x3fffffffu, more = sMore[STEP(i)];
    sStep[STEP(n)] = s;
    sMore[STEP(n)] = more;
    ++n;
    if (kind != S_DRAW || (more&0xffffu) != 0u) all |= A_HELD;
    if (kind == S_BEGIN) sMaskAt[OPEN(deep++)] = now;
    if (kind == S_BEGIN || kind == S_MASK) ++now;
    if (kind == S_END) now = sMaskAt[OPEN(--deep)];
    levels = max(levels,now);
    if (kind == S_MASK && (group_of(k)[GF_FLAGS]&GROUP_LUMINANCE) != 0u) all |= A_SAMPLED;
    if (kind == S_END) {
      const uint blend = gDraws[tEnds+4u*(group_of(k)[GF_END]+(more>>16))+2u]&255u;
      all |= (linear(blend) ? 0u : A_SAMPLED)|(BLEND_FURTHER(blend) ? A_DRAWN : 0u);
      here = here || BLEND_FURTHER(blend);
    }
    if (kind != S_DRAW) continue;
    const uint flags = (more>>16) == 0u ? sFlags[ENT(k)] : gDraws[G2_DRAW_WORDS*row_of(sDraw[ENT(k)],more>>16)+10u];
    all |= asks(flags,row_of(sDraw[ENT(k)],more>>16),tile);
    if (PAINT_DEAR(G2_WHAT(flags))) ++dear;
    here = here || PAINT_HERE(G2_WHAT(flags));
    if ((sWhat[ENT(k)]&E_EDGED) != 0u) ++own;
    if ((sWhat[ENT(k)]&E_EDGED) != 0u || (more&0xffffu) != 0u) ++edged;
    for (uint c = more&0xffffu; c != 0u && !clip_used(c); c = clip_around(c)) sClip[ENT(c-1u)] |= C_USED;
  }
  if (DEEP == 2 && n != 0u) all |= A_HELD;  // P6 has room for no such tile
  if ((all&A_HELD) == 0u) {
    const uint list = at(R_ENT,G2_ENT_WORDS,first,0u);
    for (uint i=0u; i<n; ++i) {
      const uint k = sStep[STEP(i)]&0x3fffffffu, e = list+G2_ENT_WORDS*i;
      gWork[e] = row_of(sDraw[ENT(k)],sMore[STEP(i)]>>16);
      gWork[e+1u] = sWhat[ENT(k)]&E_PATH_TILE;
    }
    gWork[word] = n|G2_ORDERED|(own == 0u && n <= G2_MAX_FLAT ? G2_FLAT : 0u);
    return;
  }
  uint clips = 0u;
  for (uint c=1u; c<=f.clips; ++c)
    if (clip_used(c)) name_clip(c,clips++);
  uint steps, covers, slot;
  const bool fits = take(B_STEP_WORDS,n+2u*(edged+clips),steps) && take(B_COVERS,own+clips,covers) && take(B_HELD,1u,slot);
  if (!fits) return;
  const bool value = edged == 0u && (all&A_GRADED) == 0u;
  const uint kind = (all&A_DRAWN) != 0u || cU(C_ABOVE) != 0u || (all&(A_GROWS|A_RARE)) == (A_GROWS|A_RARE) ? 3u : (all&A_RARE) != 0u ? 2u : (all&A_LEAN) != 0u || levels > 1u ? 1u : 0u;
  const uint h = at(R_HELD,G2_HELD_WORDS,slot,0u), to = regOff(R_STEPS)+steps, list = at(R_COVERS,G2_COVER_WORDS,covers,0u);
  gWork[h] = tile;
  gWork[h+1u] = steps;
  const bool several = !value && (all&A_CREASED) != 0u;
  const uint lit = !value && !several && n == 1u && edged == 0u ? ((all&FORM_SIMPLE) != 0u ? H_LIT : (all&FORM_BRUSH) != 0u ? H_BRUSH : 0u) : 0u;
  const bool made = kind >= 2u && !value && !several && lit == 0u && !here;  // where a pixel shows several places its paints are found in its own kernel
  if (made) InterlockedAdd(gCtr[found(B_MADE)],dear);
  gWork[h+2u] = n|kind<<28|lit|(several ? H_CREASED : 0u)|(made ? H_MADE : 0u)|((all&A_SAMPLED) != 0u ? H_SAMPLED : 0u)|(value ? H_VALUE : 0u);
  gWork[h+3u] = edged|clips<<16;
  const uint args = regOff(R_ARGS);
  const uint rows = (covers+own+clips+63u)/64u;
  InterlockedMax(gWork[args+1u],rows);
  InterlockedMax(gWork[args+7u],rows);
  InterlockedAdd(gWork[args+3u],1u);
  const uint after = to+n+2u*edged;
  bool opaque = cU(C_BASE+3) != 0u;
  for (uint c=1u; c<=f.clips; ++c) {
    if (!clip_used(c)) continue;
    const uint k = clip_number(c), e = clip_entry(c), up = clip_around(c);
    gWork[after+2u*k] = covers+k;
    gWork[after+2u*k+1u] = up == 0u ? G2_NONE : clip_number(up);
    gWork[list+2u*k] = tile|(sFlags[ENT(e)]&1u)<<30|1u<<31;
    gWork[list+2u*k+1u] = sWhat[ENT(e)]&E_PATH_TILE;
  }
  uint layer = 0u, next = clips;
  for (uint i=0u; i<n; ++i) {
    const uint kind = sStep[STEP(i)]>>30, k = sStep[STEP(i)]&0x3fffffffu, taken = sMore[STEP(i)]>>16, clip = sMore[STEP(i)]&0xffffu;
    uint entry = 3u<<30|kind<<28;
    if (kind == S_END) entry |= group_of(k)[GF_END]+taken;
    if (kind == S_DRAW) {
      const uint what = sWhat[ENT(k)];
      const bool own_edge = (what&E_EDGED) != 0u;
      entry = tRows+row_of(sDraw[ENT(k)],taken);
      if (own_edge || clip != 0u) {
        entry |= 1u<<31;
        gWork[to+n+2u*layer] = own_edge ? covers+next : G2_NONE;
        gWork[to+n+2u*layer+1u] = clip != 0u ? clip_number(clip) : G2_NONE;
        ++layer;
        if (own_edge) {
          gWork[list+2u*next] = tile|(sFlags[ENT(k)]&1u)<<30;
          gWork[list+2u*next+1u] = what&E_PATH_TILE;
          ++next;
        }
      } else if ((what&E_OPAQUE) != 0u && taken == 0u && cU(C_UNNAMED) == 0u) {  // by which the composite names the tile too
        entry |= 1u<<30;
        if (i == 0u) opaque = true;
      }
    }
    gWork[to+i] = entry;
  }
  gWork[word] = G2_HELD|(value ? G2_VALUE : 0u)|(opaque && cU(C_UNNAMED) == 0u ? G2_OPAQUE : 0u)|tail;
}

static const uint F_GONE = 128u;  // in sFlags, whose draw has none there: it paints nothing in the tile
// What a draw's paint does all over the tile, G2_NOTHING or G2_WHOLE, where it is told.
uint told(uint d, uint flags, uint tile) {
  if ((flags&G2_TILED) == 0u) return 0u;
  uint* where = gDraws+G2_DRAW_WORDS*d+11u;
  const uint across = cU(C_TX), from = where[1], size = where[2];
  const uint x = tile%across-(from&0xffffu), y = tile/across-(from>>16), columns = size&0xffffu;
  if (x >= columns || y >= size>>16) return 0u;
  return gDraws[where[0]+y*((columns+15u)>>4)+(x>>4)]>>(2u*(x&15u))&3u;
}
// A draw of the tile that has the place `rank` there.
void put_entry(uint rank, uint d, uint pt, uint flags, uint tile) {
  const uint is = told(d,flags,tile);
  if (is == G2_WHOLE) flags |= 2u;
  if (is == G2_NOTHING) flags |= F_GONE;
  const uint mode = PAINT_BLEND(G2_WHAT(flags));
  sDraw[rank] = d;
  sFlags[rank] = flags;
  sWhat[rank] = pt|(gWork[at(R_PT,G2_PT_WORDS,pt,0u)] != 0u ? E_EDGED : 0u)|((flags&2u) != 0u ? E_OPAQUE : 0u)
              | ((flags&G2_WHITE) != 0u ? E_WHITE : 0u)|(mode == BLEND_NORMAL ? E_NORMAL : 0u)|(mode == BLEND_PLUS ? E_PLUS : 0u);
  sGroup[rank] = gDraws[tGroupOf+2u*d];
}

#if DEEP == 2
// By 32 draws of the step a bit each: whether the tile has it; and how many it has of those before.
#define DRAW_WORDS ((G2_BLOCK*G2_MAX_BLOCKS)/32)
groupshared uint sHave[DRAW_WORDS], sBelow[DRAW_WORDS], sCount[LANES];

// A group a tile. Its lanes find the entries' places; one does the rest, for what it stores in `work` only it can read back.
[shader("compute")]
[numthreads(LANES,1,1)]
void foldAny(uint3 group : SV_GroupID, uint lid : SV_GroupIndex) {
  if (refused(lid)) return;
  constants();
  const uint which = placed(group.x);
  if (which >= cU(C_DEEPS)) return;
  uint* deep = gDraws+cU(C_DEEP)+G2_DEEP_WORDS*which;
  const uint tile = deep[0], word = at(R_TCNT,1u,tile,0u), taken = gWork[word], n = taken&0xffffu, first = gWork[at(R_TOFF,1u,tile,0u)];
  if ((taken&G2_FLAT) != 0u) return;
  const uint words = (cU(C_ND)+31u)/32u, each = DRAW_WORDS/LANES;
  for (uint i=lid; i<words; i+=LANES) sHave[i] = 0u;
  GroupMemoryBarrierWithGroupSync();
  for (uint i=lid; i<n; i+=LANES) {
    const uint d = gWork[at(R_ENT,G2_ENT_WORDS,first+i,0u)];
    InterlockedOr(sHave[(d>>5)&(DRAW_WORDS-1u)],1u<<(d&31u));
  }
  GroupMemoryBarrierWithGroupSync();
  uint sum = 0u;
  for (uint i=each*lid; i<min(each*(lid+1u),words); ++i) {
    sBelow[i] = sum;
    sum += countbits(sHave[i]);
  }
  sCount[lid] = sum;
  GroupMemoryBarrierWithGroupSync();
  if (lid != 0u) return;
  tMostEnt = deep[2];
  tMostSteps = deep[3];
  uint* room = gWork+regOff(R_ROOM)+deep[1];
  sDraw = room;
  sWhat = room+tMostEnt;
  sGroup = room+2u*tMostEnt;
  sFlags = room+3u*tMostEnt;
  sClip = room+4u*tMostEnt;
  sUp = room+5u*tMostEnt;
  sStep = room+6u*tMostEnt;
  sMore = sStep+tMostSteps;
  for (uint l=0u, before=0u; l<LANES; ++l) {
    const uint own = sCount[l];
    sCount[l] = before;
    before += own;
  }
  bool more = n > tMostEnt;  // than the host has proven
  for (uint i=0u; i<n && !more; ++i) {
    const uint e = at(R_ENT,G2_ENT_WORDS,first+i,0u), d = gWork[e], k = (d>>5)&(DRAW_WORDS-1u);
    put_entry(ENT(sCount[k/each]+sBelow[k]+countbits(sHave[k]&((1u<<(d&31u))-1u))),d,gWork[e+1u],gDraws[d*G2_DRAW_WORDS+10u],tile);
  }
  Folding f;
  if (!more) {
    f = fold(n);
    more = f.more;
  }
  if (more) InterlockedOr(gCtr[K_ERROR+5],1u);
  else put_steps(tile,first,f);
}
#else
bool named(uint tile) { return cU(C_DEEPS) != 0u && ((gDraws[cU(C_DEEP_BITS)+(tile>>5)]>>(tile&31u))&1u) != 0u; }  // one that foldAny folds
groupshared uint sKeys[MOST_ENT];
groupshared uint sSome;
// One tile, by a group.
void fold_tile(uint tile, uint lid) {
  const uint word = at(R_TCNT,1u,tile,0u), taken = gWork[word], n = taken&0xffffu, first = gWork[at(R_TOFF,1u,tile,0u)];
  if ((taken&G2_FLAT) != 0u) return;
  if (n > MOST_ENT || named(tile)) {
    if (lid == 0u) gWork[word] = taken|G2_DEEP;
    return;
  }
  if (lid == 0u) sSome = 0u;
  for (uint i=lid; i<n; i+=LANES) sKeys[i] = gWork[at(R_ENT,G2_ENT_WORDS,first+i,0u)];
  GroupMemoryBarrierWithGroupSync();
  for (uint i=lid; i<n; i+=LANES) {  // draws are distinct within a tile
    const uint d = sKeys[i], flags = gDraws[d*G2_DRAW_WORDS+10u];
    uint rank = 0u;
    for (uint j=0u; j<n; ++j) rank += sKeys[j] < d ? 1u : 0u;
    if ((flags&(G2_GROUPED|G2_PAINTED)) != 0u) sSome = 1u;
    put_entry(rank,d,gWork[at(R_ENT,G2_ENT_WORDS,first+i,1u)],flags,tile);
  }
  GroupMemoryBarrierWithGroupSync();
  if (lid != 0u || sSome == 0u) return;
  const Folding f = fold(n);
  if (f.more) gWork[word] = taken|G2_DEEP;
  else put_steps(tile,first,f);
}

#if DEEP
groupshared uint sDeep;
// The tiles that the others left. They are few: a group looks through some for them.
#define LOOKED 8u
[shader("compute")]
[numthreads(LANES,1,1)]
void foldDeep(uint3 group : SV_GroupID, uint lid : SV_GroupIndex) {
  if (refused(lid)) return;
  constants();
  if (lid == 0u) sDeep = 0u;
  GroupMemoryBarrierWithGroupSync();
  const uint first = LOOKED*placed(group.x);
  if (lid < LOOKED && first+lid < cU(C_TX)*cU(C_TY) && (gWork[at(R_TCNT,1u,first+lid,0u)]&G2_DEEP) != 0u) InterlockedOr(sDeep,1u<<lid);
  GroupMemoryBarrierWithGroupSync();
  for (uint left=sDeep; left!=0u; left&=left-1u) {
    fold_tile(first+firstbitlow(left),lid);
    GroupMemoryBarrierWithGroupSync();
  }
}
#else
// A group a tile of the frame.
[shader("compute")]
[numthreads(LANES,1,1)]
void foldTiles(uint3 group : SV_GroupID, uint lid : SV_GroupIndex) {
  const uint tile = placed(group.x);
  if (tile == 0u)  // the composite's dispatches, before any has a tile
    for (uint i=lid; i<V_FIRST; i+=LANES) g.cover[i] = i < 3u*V_ARGS && i%3u != 0u ? 1u : 0u;
  if (refused(lid)) return;
  constants();
  if (tile < cU(C_TX)*cU(C_TY)) fold_tile(tile,lid);
}
#endif
#endif
