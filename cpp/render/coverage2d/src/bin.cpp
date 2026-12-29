#include "palladion/render/coverage2d/paint_tiles.h"
#include "palladion/render/coverage2d/bin.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>

#include "denorm.h"
#include "path_input.h"
#include "paths.h"
#include "seen.h"
#include "tiles.h"
#include "palladion/curve/flatten.h"
#include "palladion/render/coverage2d/grid.h"
#include "palladion/render/coverage2d/groups.h"
#include "palladion/render/coverage2d/layer_view.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/render/coverage2d/streams.h"
#include "palladion/scene/compose.h"

namespace palladion::render::coverage2d::bin {
namespace {
static_assert(G2_GRID == kGrid && (1 << G2_TILE_GRID_BITS) == kTile*kGrid);
// What P6's general kernel is let have, which walks a tile's segments in
// every pixel: about 0.7 us each on the L4, so 23 ms for the fullest tile, and
// 0.1 s for a whole frame of such tiles. The videos' fullest tile has 319 and
// their largest frame 10 MB.
constexpr U kMostTileSegments = 32768, kMostWorkWords = 1u<<25;
constexpr U kMostSeenWords = 1u<<26;  // of a step with the walk, whose deepest tiles that kernel never gets
// Boxes over a tile of the frame on average, from which on the walk of seen.h is taken at once. The walk saves the
// card nothing and costs the host more, so this is only where the boxes' form would be refused for its depth
// anyway: a drawing's deepest tile has four to six times the average, and that form ends at 512.
constexpr U kDeepFrame = 100;
constexpr U kMostRoughWords = 1u<<28;  // of the cover slot, where part of it is sized by what frames need
// Paints that are made before their tiles are laid: so many of a tile that can be held, over the step, and so many of a step (a
// dispatch of as many groups is every device's).
constexpr U kMadeOfTile = 2, kMostMade = 65535;
constexpr U kMostCoverWords = 1u<<27;  // of the slot that groups add, which scratch memory backs only while a step has some
static_assert(G2_MOST_LEVELS == kMostLevels);
// Rectangle differences for candidate counts; sum of segment bounds
// over all verbs is checked before prefixing (int64 intermediate).
struct Difference {
  int stride;
  std::vector<int64_t>& v;
  Difference(int w,int h,std::vector<int64_t>& in) : stride(w+1), v(in) { v.assign(size_t(w+1)*(h+1),0); }
  void insert(Rect r,U n) {
    if (!r.size()) return;
    v[r.y*stride+r.x] += n; v[r.y*stride+r.r] -= n;
    v[r.b*stride+r.x] -= n; v[r.b*stride+r.r] += n;
  }
  // The counts, instead of the differences, from here on.
  void sum() {
    const size_t w = size_t(stride), h = v.size()/w;
    for (size_t y=0; y<h; ++y) {
      int64_t* row = v.data()+y*w;
      int64_t run = 0;
      for (size_t x=0; x<w; ++x) row[x] = run += row[x];
      if (!y) continue;
      const int64_t* over = row-w;
      for (size_t x=0; x<w; ++x) row[x] += over[x];
    }
  }
  U at(int x,int y) const { return sat(Wide(v[size_t(y)*size_t(stride)+size_t(x)])); }
};

// The bounds of eight curves that need nothing of `Summary::verb` but its
// first case: whole within the view and one tile, with no line of the grid in
// reach. That is most of a detailed frame. The same operations in the same
// order, so the same chords. `few`: those that lie within a few tiles instead,
// of which w by h from (tx, ty) are the view's, and for one chord at most how
// many `tiles` and row `visits`. Of a lane in neither mask nothing else is set.
struct Easy {
  U mask, few;
  int32_t chords[PathWords::kLanes], tx[PathWords::kLanes], ty[PathWords::kLanes];
  int32_t w[PathWords::kLanes], h[PathWords::kLanes], tiles[PathWords::kLanes], visits[PathWords::kLanes];
};
// The same for eight groups (PathWords): the tiles from (x, y) to before
// (r, b) their chords can meet, how many `chords` there are and the `most` of
// one curve, and for one chord at most how many `tiles` and row `visits`.
struct Near {
  U mask;
  int32_t chords[PathWords::kLanes], most[PathWords::kLanes], tiles[PathWords::kLanes], visits[PathWords::kLanes];
  int32_t x[PathWords::kLanes], y[PathWords::kLanes], r[PathWords::kLanes], b[PathWords::kLanes];
};
struct Limits {
  float outer[4], view[4], tol;  // the view ends within the last tiles
  Rect clip;
  // Of a path with sides, half its width in px, and the tolerance with what rounding moves its curves' points and its ends by.
  float half = 0, over = 0;
};
using Bound = Easy (*)(const PathWords::Curves&, const LastMap&, const Limits&);
using Bound8Groups = Near (*)(const PathWords::Groups&, const LastMap&, float scale, const Limits&);
#if defined(__x86_64__) || defined(__aarch64__)
#define PLD_BIN_LANES 1
#if defined(__x86_64__)
#define PLD_BIN_TARGET __attribute__((target("avx2")))
#else
#define PLD_BIN_TARGET
#endif
typedef float F8 __attribute__((vector_size(32)));
typedef int32_t I8 __attribute__((vector_size(32)));
template <bool kSides>
PLD_BIN_TARGET Easy bound8(const PathWords::Curves& c, const LastMap& m, const Limits& l) {
#define PLD_MIN(a,b) __builtin_elementwise_min(a,b)
#define PLD_MAX(a,b) __builtin_elementwise_max(a,b)
  F8 x[4], y[4];
  for (int j=0; j<4; ++j) {
    F8 u, v;
    std::memcpy(&u,c.x[j],sizeof u);
    std::memcpy(&v,c.y[j],sizeof v);
    u -= m.about.x; v -= m.about.y;
    x[j] = m.a*u + m.c*v + m.at.x;
    y[j] = m.b*u + m.d*v + m.at.y;
  }
  F8 x0 = PLD_MIN(PLD_MIN(x[0],x[1]),PLD_MIN(x[2],x[3])), x1 = PLD_MAX(PLD_MAX(x[0],x[1]),PLD_MAX(x[2],x[3]));
  F8 y0 = PLD_MIN(PLD_MIN(y[0],y[1]),PLD_MIN(y[2],y[3])), y1 = PLD_MAX(PLD_MAX(y[0],y[1]),PLD_MAX(y[2],y[3]));
  I8 cut;  // a side's chords
  std::memcpy(&cut,c.chords,sizeof cut);
  const I8 side = cut > 0;
  if (kSides) {
    const F8 grow = side ? 0*x0+(l.half+l.over) : 0*x0;
    x0 -= grow, y0 -= grow, x1 += grow, y1 += grow;
  }
  const F8 mag = PLD_MAX(PLD_MAX(__builtin_elementwise_abs(x0),__builtin_elementwise_abs(y0)),
                         PLD_MAX(__builtin_elementwise_abs(x1),__builtin_elementwise_abs(y1)));
  I8 line, quad;
  std::memcpy(&line,c.lines,sizeof line);
  std::memcpy(&quad,c.quads,sizeof quad);
  const F8 zero = mag*0.f, one = zero+1.f;
  const F8 err = line ? zero : 0x1p-16f*mag+.001f;
  const F8 ax = x[0]-2*x[1]+x[2], ay = y[0]-2*y[1]+y[2], bx = x[1]-2*x[2]+x[3], by = y[1]-2*y[2]+y[3];
  const F8 first = ax*ax+ay*ay, second = bx*bx+by*by;
  const F8 d = __builtin_elementwise_sqrt(quad ? first*(1/16.f) : PLD_MAX(first,second)*(9/16.f));
  const F8 off = 0x1p-19f*mag+0x1p-20f;
  F8 steps = line ? zero : __builtin_elementwise_sqrt((d+off)/l.tol)*(1+0x1p-20f);
  if (kSides) steps = side ? __builtin_convertvector(cut,F8)-one : steps;
  const F8 margin = err+0x1p-9f+0x1p-22f*mag;
  const F8 lx = (x0-margin)*(1/16.f), hx = (x1+margin)*(1/16.f), ly = (y0-margin)*(1/16.f), hy = (y1+margin)*(1/16.f);
  const I8 whole = (x0-err >= l.outer[0]) & (y0-err >= l.outer[1]) & (x1+err <= l.outer[2]) & (y1+err <= l.outer[3]) &
                   (steps < float(curve::kMaxCurveSteps));
  const F8 fx = __builtin_elementwise_floor(whole ? lx : zero), fy = __builtin_elementwise_floor(whole ? ly : zero);
  const F8 left = PLD_MAX(fx,zero+float(l.clip.x)), top = PLD_MAX(fy,zero+float(l.clip.y));
  const I8 easy = whole & (left == fx) & (top == fy) & (hx < float(l.clip.r)) & (hy < float(l.clip.b)) & (x0 <= l.view[2]) & (y0 <= l.view[3]) &
                  (lx > fx) & (hx < fx+one) & (ly > fy) & (hy < fy+one);
  // The tiles in reach, and with them the lines of the grid between or beside them; and those of the clip.
  const F8 w = __builtin_elementwise_floor(whole ? hx : zero)-fx+one, h = __builtin_elementwise_floor(whole ? hy : zero)-fy+one;
  const F8 right = PLD_MIN(fx+w,zero+float(l.clip.r)), bottom = PLD_MIN(fy+h,zero+float(l.clip.b));
  const I8 few = whole & ~easy & (w*h <= 12.f);
  const I8 seen = (left < right) & (top < bottom);
  const I8 tx = __builtin_convertvector(left,I8), ty = __builtin_convertvector(top,I8);
  // A chord goes no farther along an axis than the curve's longest leg does, times its degree over
  // the fewest chords the kernel takes: so many lines of the grid at most lie in its reach. A curve
  // out of view is one chord there; one that is nearly so counts as such.
  const F8 degree = line ? one : quad ? one+one : one+one+one;
  const F8 near = margin+2*l.over;
  const I8 away = (x1-near < l.view[0]) | (x0+near > l.view[2]) | (y1-near < l.view[1]) | (y0+near > l.view[3]);
  F8 least = PLD_MAX(one,line | away ? one : __builtin_elementwise_sqrt(PLD_MAX(d-off,zero)/l.tol)*(1-0x1p-20f));
  F8 beside = zero;  // how much farther than its curve's a side's chord goes, by its turns (measure of a Side)
  if (kSides) {
    least = side ? (away ? one : __builtin_convertvector(cut,F8)) : least;
    const F8 wx = x[3]-x[0], wy = y[3]-y[0];
    const auto along = [&](int k) PLD_BIN_TARGET { return (x[k+1]-x[k])*wx+(y[k+1]-y[k])*wy; };
    const float off = l.over-l.tol;
    const F8 w = __builtin_elementwise_sqrt(wx*wx+wy*wy);  // these points were rounded, as in paths.cpp
    const F8 way = PLD_MIN(PLD_MIN(along(0),along(1)),along(2))-3*off*w, turn = (__builtin_elementwise_sqrt(PLD_MAX(first,second))+2*off)*w/(way > 0.f ? way : one);
    beside = side ? (2*l.half*PLD_MIN(way > 0.f ? turn : one+one,one+one)*(1+0x1p-10f)/least+2*l.over)*(1/16.f) : zero;
  }
  const auto leg = [&](const F8* v) PLD_BIN_TARGET {
    return PLD_MAX(__builtin_elementwise_abs(v[1]-v[0]),PLD_MAX(__builtin_elementwise_abs(v[2]-v[1]),__builtin_elementwise_abs(v[3]-v[2])));
  };
  const F8 far = degree/least*(1/16.f)*(1+0x1p-18f), slack = margin*(4/16.f)+beside;
  const F8 v0 = PLD_MIN(__builtin_elementwise_floor(leg(x)*far+slack)+one,w-one+(lx <= fx ? one : zero));
  const F8 h0 = PLD_MIN(__builtin_elementwise_floor(leg(y)*far+slack)+one,h-one+(ly <= fy ? one : zero));
  const I8 chords = __builtin_convertvector(easy | few ? steps : zero,I8)+1;
  const auto ints = [&](F8 v, int32_t* to) PLD_BIN_TARGET {
    const I8 i = __builtin_convertvector(few ? v : zero,I8);
    std::memcpy(to,&i,sizeof i);
  };
  Easy e;
  e.mask = e.few = 0;
  for (int i=0; i<8; ++i) e.mask |= U(easy[i]&1) << i, e.few |= U(few[i]&1) << i;
  ints(seen ? right-left : zero,e.w); ints(seen ? bottom-top : zero,e.h);
  ints(seen ? PLD_MIN((v0+one)*(h0+one),one+2*(v0+h0)) : zero,e.tiles);
  ints(top < bottom ? one+2*h0 : zero,e.visits);
  std::memcpy(e.chords,&chords,sizeof chords);
  std::memcpy(e.tx,&tx,sizeof tx);
  std::memcpy(e.ty,&ty,sizeof ty);
  return e;
}

// Eight groups of short curves, none of which the guard band can clip. A
// curve that reaches less than 16 k px meets k lines of the grid each way at
// most, and no more than its group's box does; a chord then meets the tiles
// and rows that `Summary::met` and `Summary::verb` say. The chords are bounded
// by their sum. So every step only loosens what `verb` finds curve by curve.
PLD_BIN_TARGET Near near8(const PathWords::Groups& g, const LastMap& m, float scale, const Limits& l) {
  F8 x, y, w, h, reach, count, bent, sum, most, roots;
  std::memcpy(&x,g.x,sizeof x); std::memcpy(&y,g.y,sizeof y);
  std::memcpy(&w,g.w,sizeof w); std::memcpy(&h,g.h,sizeof h);
  std::memcpy(&reach,g.reach,sizeof reach);
  std::memcpy(&count,g.count,sizeof x); std::memcpy(&bent,g.bent,sizeof x);
  std::memcpy(&sum,g.sum,sizeof x); std::memcpy(&most,g.most,sizeof x); std::memcpy(&roots,g.roots,sizeof x);
  const float a = std::abs(m.a), b = std::abs(m.b), c = std::abs(m.c), d = std::abs(m.d);
  const F8 u = x-m.about.x, v = y-m.about.y;
  const F8 px = m.a*u+m.c*v+m.at.x, py = m.b*u+m.d*v+m.at.y, rx = a*w+c*h, ry = b*w+d*h;
  const F8 au = __builtin_elementwise_abs(u)+__builtin_elementwise_abs(x), av = __builtin_elementwise_abs(v)+__builtin_elementwise_abs(y);
  // The largest value on the way, with which every rounding here goes.
  const F8 mag = PLD_MAX(a*au+c*av+rx+std::abs(m.at.x),b*au+d*av+ry+std::abs(m.at.y));
  const F8 margin = 0x1p-15f*mag+.001f+0x1p-9f+l.over;
  const F8 lx = (px-rx-margin)*(1/16.f), hx = (px+rx+margin)*(1/16.f), ly = (py-ry-margin)*(1/16.f), hy = (py+ry+margin)*(1/16.f);
  const F8 off = (0x1p-17f*mag+0x1p-20f)*(1/l.tol), s = 0*mag+scale*(1/l.tol)*(1+0x1p-18f);
  const F8 largest = __builtin_elementwise_sqrt(most*s+off);
  const F8 steps = PLD_MIN(__builtin_elementwise_sqrt(bent*(sum*s+bent*off)),
                           roots*__builtin_elementwise_sqrt(s)+bent*__builtin_elementwise_sqrt(off))*(1+0x1p-18f);
  const F8 k = __builtin_elementwise_floor((reach*scale+2*margin)*(1/16.f))+1;
  const float* in = l.over > 0 ? l.view : l.outer;  // a side out of view is one chord, longer than `reach`
  const I8 fits = (px-rx-margin >= in[0]) & (py-ry-margin >= in[1]) & (px+rx+margin <= in[2]) & (py+ry+margin <= in[3]) & (k <= 4.f) &
                  (PLD_MAX(rx,ry) <= 128.f) &  // not of shapes far apart: every tile of the box is charged all chords
                  (largest < float(curve::kMaxCurveSteps/2));
  const F8 zero = 0*count;
  const F8 fx = __builtin_elementwise_floor(fits ? lx : zero), fy = __builtin_elementwise_floor(fits ? ly : zero);
  const F8 ex = __builtin_elementwise_floor(fits ? hx : zero), ey = __builtin_elementwise_floor(fits ? hy : zero);
  // Lines of the grid in the box, one just at its edge too.
  const F8 v0 = PLD_MIN(k,ex-fx+(lx == fx ? zero+1 : zero)), h0 = PLD_MIN(k,ey-fy+(ly == fy ? zero+1 : zero));
  const auto ints = [](F8 v, int32_t* to) PLD_BIN_TARGET {
    const I8 i = __builtin_convertvector(v,I8);
    std::memcpy(to,&i,sizeof i);
  };
  Near n;
  n.mask = 0;
  for (int i=0; i<8; ++i) n.mask |= U(fits[i]&1) << i;
  ints(fits ? steps+count : zero,n.chords);
  ints((fits ? largest : zero)+2,n.most);
  ints(fits ? PLD_MIN((v0+1)*(h0+1),1+2*(v0+h0)) : zero,n.tiles);
  ints(fits ? 1+2*h0 : zero,n.visits);
  ints(PLD_MAX(fx,zero+float(l.clip.x)),n.x); ints(PLD_MAX(fy,zero+float(l.clip.y)),n.y);
  ints(PLD_MIN(ex+1,zero+float(l.clip.r)),n.r); ints(PLD_MIN(ey+1,zero+float(l.clip.b)),n.b);
  return n;
}
#undef PLD_MIN
#undef PLD_MAX
#endif
struct Eight {
  Bound curves = nullptr, sides = nullptr;  // of a path with sides
  Bound8Groups groups = nullptr;
};
Eight eight_at_once() {
#if !defined(PLD_BIN_LANES)
  return {};
#elif defined(__x86_64__)
  static const bool found = __builtin_cpu_supports("avx2");
  return found ? Eight{bound8<false>,bound8<true>,near8} : Eight{};
#else
  return {bound8<false>,bound8<true>,near8};
#endif
}

// What one build after another writes in, of each thread its own.
struct TileCounts {
  std::vector<int64_t> draws, segments, clips;
  std::vector<U> single;
};

struct Summary {
  Upload& out;
  Bounds& b;
  Rect frame;
  Difference draws, segments, clips;  // `clips`: the tiles that can have an edge of one
  bool clip = false;                   // the draw at hand is one
  // Of the last draw: its tiles, how many of them can have an edge of it, and the pixels that can touch one.
  struct Extent {
    Rect box{};
    U edges = 0, pixels = 0;
  } last;
  View reach;
  Box &outer = reach.outer, &view = reach.view;
  float &band = reach.band, tol;
  U pieces = 0;
  const Seen* seen = nullptr;  // where the draws are bounded by what can be seen of them (seen.h), which has the tiles then
  struct Deep {
    U tile, room, entries, steps;
  };
  std::vector<Deep> deep;  // the tiles left to `foldAny`
  bool rough = false;      // whether the step may have less of the cover slot than it can take
  Eight eight;
  std::vector<U>& single;  // segments of the easy curves, by tile

  Summary(Upload& u,int w,int h,float tolerance,bool lanes,TileCounts& in)
      : out(u), b(u.bounds), frame{0,0,(w+15)/16,(h+15)/16},
        draws(frame.r,frame.b,in.draws), segments(frame.r,frame.b,in.segments), clips(frame.r,frame.b,in.clips), tol(tolerance),
        eight(lanes ? eight_at_once() : Eight{}), single(in.single) {
    single.assign(frame.size(),0);
    auto& c = out.constants;
    c[C_TX] = frame.r; c[C_TY] = frame.b;
    int wa = (w+63)/64*64, ha = (h+3)/4*4;
    reach = view_of(wa,ha,tol);
    c[C_WA] = wa; c[C_HA] = ha; c[C_TOL] = bits(tol);
    U i = C_BANDO;
    for (float v : {outer.x0,outer.y0,outer.x1,outer.y1,view.x0,view.y0,view.x1,view.y1}) c[i++] = bits(v);
  }

  // One coordinate of a verb, cut into chords at uniform steps of its
  // parameter. `lines`: the tile lines a chord's closed extent can reach, at
  // most; `all`: that summed over the chords; `advance`: how far each chord
  // moves in one direction, at least (0: it may turn or stand still).
  struct Axis {
    U lines, all;
    float advance;
  };
  // The curve and its chords' ends stay within the control points' extent,
  // and a chord is a sum of the control differences by weights that are not
  // negative and add up to degree / chords (cpu_flat.cpp's chord_end). So it
  // spans at most `far`/least + slack, for a verb of `least` to `chords`
  // chords, and an extent h reaches at most floor(h/16) + 1 lines. Where all
  // differences have one sign the ends advance by `near`/chords less the
  // slack; if that is positive they are strictly monotone after the snap
  // too, and a line lies in the closed extents of two chords at most.
  static Axis axis(float far, float near, U least, U chords, U present, float slack) {
    Axis a;
    a.lines = std::min(present,U(std::min((far/float(least)+slack)*(1/16.f),1e6f))+1);
    a.advance = std::max(near/float(chords)-slack,0.f);
    a.all = std::min(times(chords,a.lines),a.advance > 0 ? times(2,present) : UINT32_MAX);
    return a;
  }
  // Closed tiles that chords meeting `u` and `v` lines in all can meet. One
  // chord meets one tile and one more at each line, or, through a corner of
  // the grid, one more again; along a line it meets both sides of it, which
  // is 2 (u + 1). Either is at most 1 + u + v + max(u,v), and without a line
  // of one kind it is 1 + u + v. At most min(u,v) of the chords meet lines of
  // both kinds, each with no more than `most` of a kind.
  static U met(U pieces, U u, U v, U most) {
    return plus(pieces,plus(plus(u,v),std::min(plus(u,v),times(std::min(u,v),most))));
  }

  // Tiles that `n` segments of the draw can lie in.
  void meet(Rect r, U n) {
    if (seen) return;
    segments.insert(r,n);
    if (clip) clips.insert(r,1);
  }
  // `side`: it is this, and the points are its curve's.
  void verb(const Point* q, int n, Rect candidate, U& drawPieces, const Side* side = nullptr) {
    const Measured v_ = side ? measure(*side,reach) : measure(q,n,reach);
    if (v_.away) {
      const Point ends[] = {side ? side->from : q[0],side ? side->to : q[n-1]};  // the kernel's outside_view: one chord
      return verb(ends,2,candidate,drawPieces);
    }
    const auto [x0,y0,x1,y1,dx0,dx1,dy0,dy1,margin,longest,chords,least,depth,away] = v_;
    const Rect span = tiles({x0,y0,x1,y1},margin,candidate);
    const float degree = float(n-1);
    auto far = [&](float lo, float hi) { return degree*std::max(-lo,hi); };
    const U lines = 1+4*depth, all = times(chords,lines);
    add(pieces,all,"P2 pieces");
    add(drawPieces,all,"P2 winding");
    // P6 enumerates 16 rows per segment in a uint loop. Winding
    // corrections and crossings fit signed lane sums at this cap too.
    if (drawPieces > (UINT32_MAX-256u)/16u) throw Refused{"P2 winding"};
    b.max_path_segments = std::max(b.max_path_segments,drawPieces);
    add(b.chords,chords,"P2 chords"); b.max_chords = std::max(b.max_chords,chords);
    U steps = 1+(1+8*depth)*(1+2*depth);
    add(b.steps,times(chords,steps),"P2 steps"); b.max_steps = std::max(b.max_steps,steps);
    if (span.size() == 1 && !depth && below(x0-margin) == below(x1+margin) && below(y0-margin) == below(y1+margin) &&
        above(x0-margin) > below(x1+margin) && above(y0-margin) > below(y1+margin)) {
      // No line of the grid in reach, as for most verbs: a tile a chord.
      add(b.row_visits,chords,"P2 row visits"); b.max_row_visits = std::max(b.max_row_visits,1u);
      add(b.incidences,chords,"P2 incidences"); b.max_incidences = std::max(b.max_incidences,1u);
      meet(span,chords);
      return;
    }
    // An off-left clipped piece may collapse to x=-2; it can affect
    // winding and visits its rows, never the set of touched tiles.
    if (!span.height()) return;

    const float slack = 2*margin;
    auto near = [&](float lo, float hi) { return degree*std::max({lo,-hi,0.f}); };
    // Lines of the grid within the extent, beside or between the span's tiles.
    auto present = [&](float lo, float hi) { return U(std::max(0,below(hi+margin)-above(lo-margin)+1)); };
    Axis h = axis(far(dy0,dy1),near(dy0,dy1),least,chords,std::min(present(y0,y1),span.height()+1),slack);
    Axis v = axis(far(dx0,dx1),near(dx0,dx1),least,chords,std::min(present(x0,x1),span.width()+1),slack);
    if (depth) {  // a joint of two pieces may lie on a line
      for (Axis* a : {&h,&v}) {
        a->lines = plus(a->lines,lines-1);
        a->all = plus(a->all,times(chords,lines-1));
        a->advance = 0;
      }
    }
    // The rows of the closed extent, and again each line it crosses.
    const U rows = plus(std::min(plus(lines,h.lines),times(lines,span.height())),h.lines);
    add(b.row_visits,std::min(times(chords,rows),plus(all,times(2,h.all))),"P2 row visits");
    b.max_row_visits = std::max(b.max_row_visits,rows);
    if (!span.width()) return;
    const U inc = std::min(times(lines,span.size()),met(lines,h.lines,v.lines,std::max(h.lines,v.lines)));
    add(b.incidences,std::min(times(chords,inc),met(all,h.all,v.all,std::max(h.lines,v.lines))),"P2 incidences");
    b.max_incidences = std::max(b.max_incidences,inc);

    // In one tile: the chords with an end in its 16 px, and one more.
    U here = chords;
    for (float a : {h.advance,v.advance}) if (a > 0) here = std::min(here,U(std::min(16/a,1e6f))+2);
    here = times(here,lines);
    if (n == 2 && !depth && span.width() > 2 && span.height() > 2) {
      // A long line meets few tiles of its box: row by row.
      const double slope = double(q[1].x-q[0].x)/(double(q[1].y)-q[0].y);
      for (int r=span.y; r<span.b; ++r) {
        const double top = std::max(16.*r-margin,double(y0)), end = std::min(16.*(r+1)+margin,double(y1));
        const double xa = q[0].x+(std::min(top,end)-q[0].y)*slope, xb = q[0].x+(std::max(top,end)-q[0].y)*slope;
        // Within 2 margins of a line this steep in y or less, the snapped
        // one is within that much of its slope in x too.
        const float m = float(margin*(2+2*std::abs(slope)));
        meet(tiles({float(std::min(xa,xb)),16.f*float(r)+8,float(std::max(xa,xb)),16.f*float(r)+8},m,
                              {span.x,r,span.r,r+1}),1);
      }
    } else if (n > 2 && !depth && chords > 8 && span.size() > 4) {
      // A long curve meets few tiles of its box too: by quarters. A chord
      // lies within its own extent of its ends, which are off the curve by
      // less than the tolerance, so within both of a quarter it has a part
      // in; that is a quarter of them and two.
      Point c[4], left[4], right[4];
      std::copy_n(q,n,c);
      const U part = std::min(here,chords/4+2);
      auto halve = [&](const Point* p, Point* l, Point* o) {
        Point w[4];
        std::copy_n(p,n,w);
        for (int k=0; k<n; ++k) {
          l[k] = w[0];
          o[n-1-k] = w[n-1-k];
          for (int i=0; i+1<n-k; ++i) w[i] = {.5f*w[i].x+.5f*w[i+1].x,.5f*w[i].y+.5f*w[i+1].y};
        }
      };
      halve(c,left,right);
      for (const Point* half : {left,right}) {
        Point l[4], o[4];
        halve(half,l,o);
        for (const Point* p : {l,o}) {
          Box part_of;
          for (int i=0; i<n; ++i) {
            part_of.x0 = std::min(part_of.x0,p[i].x); part_of.x1 = std::max(part_of.x1,p[i].x);
            part_of.y0 = std::min(part_of.y0,p[i].y); part_of.y1 = std::max(part_of.y1,p[i].y);
          }
          meet(tiles(part_of,margin+longest+1.01f*tol+(side ? side->half+side->ends : 0),span),part);
        }
      }
    } else meet(span,here);
  }
  void draw(U at, const Draw& d, const PathWords& path, bool clips_group) {
    clip = clips_group;
    const U before = b.incidences, cut = pieces;
    last = {};
    const Seen::Of* of = seen ? &seen->of[at] : nullptr;
    bin(d,path,of);
    if (!last.box.size()) return;
    const U met = b.incidences-before, all = of ? of->edges : last.box.size();
    // A line without a break that goes less than a pixel, both axes together, meets no two lines of the grid one way, so
    // four closed pixels at most; so one that goes `way` meets 4 (way + 1), and of tiles likewise. The snap adds less
    // than 2^-9 a piece.
    const LastMap& m = d.map;
    const float way = (1+0x1p-10f)*((std::abs(m.a)+std::abs(m.b))*path.across+(std::abs(m.c)+std::abs(m.d))*path.down)
                    + 0x1p-9f*float(pieces-cut) + 9*tol*float(path.sides);  // an inner end lies off its side by less than `tol`
    const auto most = [&](float size) { return times(4,plus(sat(Wide(std::min(way/size,4e9f))),plus(path.lines,1))); };
    last.edges = std::min({all,met,most(16)});
    last.pixels = std::min(of ? of->pixels : times(256,last.edges),most(1));
    b.edged += last.edges, b.edge_pixels += last.pixels;
  }
  void bin(const Draw& d, const PathWords& path, const Seen::Of* of) {
    const std::span<const U> w = path.words;
    auto m = d.map;
    const Rect r = of ? of->box : drawn_tiles(d,path,frame);
    if (!r.size()) return;
    last.box = r;
    if (!of) draws.insert(r,1);
    add(b.rows,r.height(),"P1 rows");
    add(b.path_tiles,of ? of->tiles : r.size(),"P1 path tiles");
    b.max_width = std::max(b.max_width,of ? of->widest : r.width());
    add(b.verbs,w[0],"P1 verbs");
    auto point = [&](U i) { return m.apply({real(w[w[1]+2*i]),real(w[w[1]+2*i+1])}); };
    U drawPieces=0;
    auto one = [&](U i) {
      auto* v = w.data()+G2_HEADER+i*G2_VERB_WORDS;
      if (v[0]&G2_SIDE) {
        const Side side = side_of(path,m,v);
        return verb(side.points().data(),4,r,drawPieces,&side);
      }
      Point q[4]{point(v[1])};
      for (U j=1; j<v[0]; ++j) q[j] = point(v[2]+j-1);
      verb(q,int(v[0]),r,drawPieces);
    };
    if (!eight.curves) {
      for (U i=0; i<w[0]; ++i) one(i);
      return;
    }
    constexpr U N = PathWords::kLanes;
    // The most the map lengthens anything.
    const float scale = .5f*(std::hypot(m.a+m.d,m.b-m.c)+std::hypot(m.a-m.d,m.b+m.c))*(1+0x1p-18f);
    const Limits limits{{outer.x0,outer.y0,outer.x1,outer.y1},{view.x0,view.y0,view.x1,view.y1},tol,r,
                        path.sides ? real(w[w[1]-1])*scale : 0,path.sides ? tol+2*path.rounding()*scale : 0};
    const Bound curves = path.sides ? eight.sides : eight.curves;
    Wide sum = 0, visits = 0, met = 0;
    U most = 0, mostVisits = 0, mostMet = 0;
    const auto put = [&](U x, U y, U chords) {
      if (seen) return;
      single[size_t(y)*U(frame.r)+x] += chords;
      if (clip) clips.insert({int(x),int(y),int(x)+1,int(y)+1},1);
    };
    for (U g=0; g<path.groups.size(); ++g) {
      const Near n = eight.groups(path.groups[g],m,scale,limits);
      const U blocks = std::min(path.blocks()-N*g,N);
      for (U j=0; j<blocks; ++j) {
        if (n.mask>>j&1) {
          const U chords = U(n.chords[j]), all = U(n.tiles[j]), rows = U(n.visits[j]);
          const Rect to{n.x[j],n.y[j],n.r[j],n.b[j]};
          if (to.size() > 4) meet(to,chords);
          else for (int y=to.y; y<to.b; ++y) for (int x=to.x; x<to.r; ++x) put(U(x),U(y),chords);
          sum += chords; met += Wide(chords)*all; visits += Wide(chords)*rows;
          most = std::max(most,std::min(chords,std::max(U(n.most[j]),path.chords)));
          mostMet = std::max(mostMet,all); mostVisits = std::max(mostVisits,rows);
          continue;
        }
        const U k = N*g+j;
        PathWords::Curves c;
        path.curves(k,c);
        const Easy e = curves(c,m,limits);
        const U all = std::min(w[0]-N*k,N), wanted = U((1ull << all)-1);
        for (U left = e.mask&wanted; left; left &= left-1) {
          const U i = U(std::countr_zero(left)), chords = U(e.chords[i]);
          sum += chords; met += chords; visits += chords; most = std::max(most,chords);
          put(U(e.tx[i]),U(e.ty[i]),chords);
        }
        for (U left = e.few&wanted; left; left &= left-1) {
          const U i = U(std::countr_zero(left)), chords = U(e.chords[i]), all = U(e.tiles[i]), rows = U(e.visits[i]);
          sum += chords; met += Wide(chords)*all; visits += Wide(chords)*rows; most = std::max(most,chords);
          mostMet = std::max(mostMet,all); mostVisits = std::max(mostVisits,rows);
          const Rect to{e.tx[i],e.ty[i],e.tx[i]+e.w[i],e.ty[i]+e.h[i]};
          if (to.size() > 4) meet(to,chords);
          else for (int y=to.y; y<to.b; ++y) for (int x=to.x; x<to.r; ++x) put(U(x),U(y),chords);
        }
        for (U left = ~(e.mask|e.few)&wanted; left; left &= left-1) one(N*k+U(std::countr_zero(left)));
      }
    }
    if (!sum) return;
    const U chords = sat(sum);  // what `verb` adds for each, in one
    add(pieces,chords,"P2 pieces");
    add(drawPieces,chords,"P2 winding");
    if (drawPieces > (UINT32_MAX-256u)/16u) throw Refused{"P2 winding"};
    b.max_path_segments = std::max(b.max_path_segments,drawPieces);
    add(b.chords,chords,"P2 chords"); b.max_chords = std::max(b.max_chords,most);
    add(b.steps,times(chords,2),"P2 steps"); b.max_steps = std::max(b.max_steps,2u);
    add(b.row_visits,sat(visits),"P2 row visits"); b.max_row_visits = std::max({b.max_row_visits,mostVisits,1u});
    add(b.incidences,sat(met),"P2 incidences"); b.max_incidences = std::max({b.max_incidences,mostMet,1u});
  }

  // The groups that a tile can be left with as a level: not one that vanishes, or hands itself on, wherever it lies.
  static std::vector<uint8_t> staying(const GroupTable& t, std::span<const Paint> paints) {
    struct Level {
      U items = 0;        // that it can have, at most
      bool quiet = true;  // all of them blend normally, and none holds light
    };
    std::vector<Level> of(t.groups.size());
    const auto level = [&](U g, U first) -> Level* {  // the one that draw `first` adds to, if it is no mask's
      if (g != kNoGroup && !t.groups[g].isolated()) g = t.up[g];
      return g == kNoGroup || (t.groups[g].mask != MaskKind::None && first >= t.groups[g].mask_first) ? nullptr : &of[g];
    };
    for (U d=0; d<t.of_draw.size(); ++d)
      if (!t.is_clip(d))
        if (Level* l = level(t.of_draw[d],d)) ++l->items, l->quiet &= paints[d].blend() == BLEND_NORMAL;
    std::vector<uint8_t> stays(t.groups.size());
    for (size_t g=t.groups.size(); g-- > 0;) {
      const Group& it = t.groups[g];
      if (!it.isolated()) continue;
      const Level& in = of[g];
      const bool plain = it.plain();
      stays[g] = it.mask != MaskKind::None || !in.quiet || (in.items > 1 && !plain);
      if (Level* l = level(t.up[g],it.first)) {
        l->items = plus(l->items,plain ? in.items : 1);  // its own items, if it vanishes
        l->quiet &= in.quiet && it.blend == BLEND_NORMAL;
      }
    }
    return stays;
  }

  // What folding and the coverage of what it leaves can take (bin_layout.h), of draws whose extents are given. Only tiles
  // that are left with a level, a clip's edge or a painted draw take any of it. `paints` has the further ones behind.
  void grouped(const GroupTable& t, std::span<const Paint> paints, std::span<const PlacedNet> nets, std::span<const Extent> of, std::vector<uint8_t>& deep_tiles) {
    // By group: how deep it lies, the levels open in it and in its mask, the tiles that its clips leave it, and over the
    // clips around its draws their sums.
    struct In {
      U open, levels;
      Rect box;
      Wide edges, pixels;
    };
    const auto common = [](const Rect& a, const Rect& b) { return Rect{std::max(a.x,b.x),std::max(a.y,b.y),std::min(a.r,b.r),std::min(a.b,b.b)}; };
    const auto stays = staying(t,paints);
    std::vector<In> in(t.groups.size());
    std::vector<int64_t> of_borders, of_levels, of_steps;
    Difference borders(frame.r,frame.b,of_borders), levels(frame.r,frame.b,of_levels);  // and in `levels` the tiles of painted draws
    Difference steps_of(frame.r,frame.b,of_steps);
    const auto weight_of = [](const Paint& p) { return PAINT_DRAWN(p.what) && !PAINT_GROWS(p.what) ? kDrawnWeight : p.pictured() || (p.what & PAINT_RARE) ? kRareWeight : 1u; };
    U border_words = 0;
    std::vector<uint8_t> shown(seen ? frame.size() : 0);  // and of painted draws those where they can be seen
    std::vector<uint64_t> seen_weight(seen ? frame.size() : 0);  // instead of `steps_of`
    for (size_t g=0; g<t.groups.size(); ++g) {
      const Group& it = t.groups[g];
      In now{0,1,frame,0,0};
      if (const U up = t.parent[g]; up != kNoGroup) {
        now = in[up];
        // In a mask one more is open; and the clip around the group is not around its mask, which a sum may forget.
        const bool mask = t.groups[up].mask != MaskKind::None && it.first >= t.groups[up].mask_first;
        now.levels += mask;
      }
      ++now.open;
      now.levels += it.isolated();
      if (now.open > G2_MOST_OPEN || now.levels+(it.mask != MaskKind::None) > G2_MOST_LEVELS) throw Refused{"groups in one another"};
      // A clip that misses a tile drops its group there, its mask too.
      if (it.clipped) now.edges += of[it.first].edges, now.pixels += of[it.first].pixels, now.box = common(now.box,of[it.first].box);
      in[g] = now;
      if (!it.isolated()) continue;
      Rect box = {frame.r,frame.b,0,0};
      for (U d=it.content_first(); d<it.last; ++d)
        if (const Rect& r = of[d].box; r.size())
          box = {std::min(box.x,r.x),std::min(box.y,r.y),std::max(box.r,r.r),std::max(box.b,r.b)};
      box = common(box,now.box);
      const U each = it.mask == MaskKind::None ? 2 : 3;
      borders.insert(box,each);
      if (!stays[g]) continue;
      levels.insert(box,1);
      add(border_words,times(each,box.size()),"P5 steps");
    }
    for (U d=0; d<of.size(); ++d) {
      if (t.is_clip(d)) continue;
      bool painted = !paints[d].plain();
      U weight = weight_of(paints[d]);
      for (U i=t.paint[d], end = d+1 < of.size() ? t.paint[d+1] : U(paints.size()); i<end; ++i) painted |= !paints[i].plain(), weight = std::max(weight,weight_of(paints[i]));  // one of them is drawn
      if (painted && !seen) levels.insert(of[d].box,1);
      if (painted && seen) each_run(d,[&](const Seen::Run& run) { std::fill_n(shown.begin()+ptrdiff_t(run.y*U(frame.r)+run.x),run.end-run.x,uint8_t(1)); });
      if (!seen) steps_of.insert(of[d].box,weight);
      else each_run(d,[&](const Seen::Run& run) { for (U x=run.x; x<run.end; ++x) seen_weight[size_t(run.y)*size_t(frame.r)+x] += weight; });
      if (!paints[d].net) continue;
      const PlacedNet& net = nets[paints[d].net-1];
      const Rect& r = of[d].box;
      const U shared = net.shared(paints[d].what);
      if (!seen) net.each_crease(shared,[&](U x, U y) { if (int(x) >= r.x && int(x) < r.r && int(y) >= r.y && int(y) < r.b) steps_of.insert({int(x),int(y),int(x)+1,int(y)+1},kCreasedWeight); });
      else if (shared) each_run(d,[&](const Seen::Run& run) { for (U x=run.x; x<run.end; ++x) if (net.creased_in(shared,x,run.y,x,run.y)) seen_weight[size_t(run.y)*size_t(frame.r)+x] += kCreasedWeight; });
    }
    for (Difference* d : {&borders,&levels,&clips,&steps_of}) d->sum();
    // The tiles that can be held, summed from the frame's corner.
    const size_t stride = size_t(frame.r)+1;
    std::vector<U> held(stride*(size_t(frame.b)+1));
    for (int y=0; y<frame.b; ++y) for (int x=0; x<frame.r; ++x) {
      const size_t own = size_t(y)*size_t(frame.r)+size_t(x);
      const U steps = plus(borders.at(x,y),entries_at(x,y));
      if (steps > (seen ? 0xffffu : G2_MOST_STEPS)) throw Refused{"P5 steps"};  // coverage2d_lay.slang counts them in 16 bits
      bool some = levels.at(x,y) || (seen ? seen->clip_edges[own] || shown[own] : clips.at(x,y) != 0);
      if (seen && (deep_tiles[own] || steps > G2_MOST_STEPS)) {
        // foldAny's room: six words an entry, two a step (coverage2d_fold.slang).
        deep_tiles[own] = 1;
        deep.push_back({U(own),b.room_words,entries_at(x,y),steps});
        add(b.room_words,plus(times(6,entries_at(x,y)),times(2,steps)),"P5 room");
        some = true;
      }
      const size_t at = size_t(y)*stride+size_t(x);
      if (some) {
        const uint64_t weight = (seen ? seen_weight[own] : steps_of.at(x,y))+uint64_t(borders.at(x,y));
        b.steps_weight += weight, b.max_steps_weight = std::max(b.max_steps_weight,weight);
      }
      held[at+stride+1] = held[at+stride]+held[at+1]-held[at]+some;
    }
    const auto within = [&](const Rect& r) -> U {
      if (!r.size()) return 0;
      const auto at = [&](int x,int y) { return held[size_t(y)*stride+size_t(x)]; };
      return at(r.r,r.b)-at(r.x,r.b)-at(r.r,r.y)+at(r.x,r.y);
    };
    const auto held_of = [&](U d) {
      if (!seen) return within(of[d].box);
      U n = 0;
      each_run(d,[&](const Seen::Run& run) { n += within({int(run.x),int(run.y),int(run.end),int(run.y)+1}); });
      return n;
    };
    U layers = 0, masks = 0, entries = 0;
    const auto dear = [](const Paint& p) { return PAINT_DEAR(p.what); };
    for (U d=0; d<of.size(); ++d) {
      const U all = held_of(d), own = std::min(all,of[d].edges), pixels = std::min(of[d].pixels,times(256,own));
      add(b.covers,own,"P5 covers");
      add(b.pixels,pixels,"P5 pixels");
      if (t.is_clip(d)) continue;
      const U g = t.of_draw[d];
      const U edges = seen ? std::min(all,seen->of[d].layers) : g == kNoGroup ? own : U(std::min<Wide>(all,own+in[g].edges));
      add(entries,all,"P5 steps");
      if (dear(paints[d]) || std::any_of(paints.begin()+t.paint[d],d+1 < of.size() ? paints.begin()+t.paint[d+1] : paints.end(),dear)) b.dear = U(std::min<Wide>(~0u,Wide(b.dear)+all));
      add(layers,edges,"P5 layers");
      add(masks,seen ? std::min(times(256,edges),seen->of[d].laid) : g == kNoGroup ? pixels : U(std::min<Wide>(256ull*edges,pixels+in[g].pixels)),"P5 masks");
    }
    b.held = held.back();
    b.made = std::min({b.dear,times(kMadeOfTile,b.held),kMostMade});
    // After a tile's steps, two words an edged one and two a clip.
    b.step_words = plus(plus(entries,border_words),times(2,plus(layers,b.covers)));
    b.heads = plus(plus(times(10,b.held),entries),plus(border_words,times(8,layers)));
    b.chunk_words = plus(times(16,layers),times(2,masks));
    if (rough && rough_always.load(std::memory_order_relaxed)) {
      out.rough = true;
      b.cover_words = lay_cover(out.constants,b,b.pixels/64,b.chunk_words/64);
      return;
    }
    b.cover_words = lay_cover(out.constants,b,b.pixels,b.chunk_words);
    if (b.cover_words <= kMostCoverWords) return;
    // An outline through a tile counts for as many pixels as it can cross there at most, and it crosses a third. Where the
    // frame that reads it can ask for more, it gets what such steps take and says what it needed.
    out.rough = rough;
    b.cover_words = lay_cover(out.constants,b,std::min(b.pixels,times(24,b.covers)),std::min(b.chunk_words,times(64,layers)));
    if (!rough || b.cover_words > kMostRoughWords) throw Refused{"P5 cover"};
  }

  template <class F>
  void each_run(size_t d, const F& f) const {
    const Seen::Of& of = seen->of[d];
    for (U i=seen->rows[of.row], end=seen->rows[of.row+of.box.height()]; i<end; ++i) f(seen->runs[i]);
  }
  U entries_at(int x, int y) const { return seen ? seen->depth[size_t(y)*size_t(frame.r)+size_t(x)] : draws.at(x,y); }
  U segments_at(int x, int y) const {
    const size_t at = size_t(y)*size_t(frame.r)+size_t(x);
    return seen ? seen->segments[at] : plus(segments.at(x,y),single[at]);
  }

  // After finish()'s sums. What a picture paints can be as fine as an edge.
  void varied(std::span<const Paint> paints, std::span<const Extent> extents) {
    const size_t R = size_t(frame.r), B = size_t(frame.b);
    std::vector<uint8_t> at(R*B);
    const auto painted = [&](auto&& of) {
      if (std::ranges::none_of(paints,of)) return;
      std::vector<int64_t> store;
      Difference boxes(frame.r,frame.b,store);
      for (size_t d=0; d<extents.size(); ++d) if (of(paints[d])) {
        if (seen) each_run(d,[&](const Seen::Run& run) { boxes.insert({int(run.x),int(run.y),int(run.end),int(run.y)+1},1); });
        else boxes.insert(extents[d].box,1);
      }
      boxes.sum();
      for (size_t y=0; y<B; ++y) for (size_t x=0; x<R; ++x) at[y*R+x] |= boxes.at(int(x),int(y)) != 0;
    };
    const std::span<const U,4> window(&out.constants[C_WINDOW],4);
    const auto drawn = [&](size_t x,size_t y) { return !window[2] || (x >= window[0] && y >= window[1] && x < window[2] && y < window[3]); };
    const auto count = [&](U& in_window) {  // with the eight around each
      std::vector<uint8_t> wide(R*B);
      for (size_t y=0; y<B; ++y) for (size_t x=0; x<R; ++x) wide[y*R+x] = at[y*R+x] | (x ? at[y*R+x-1] : 0) | (x+1 < R ? at[y*R+x+1] : 0);
      U n = 0;
      in_window = 0;
      for (size_t y=0; y<B; ++y) for (size_t x=0; x<R; ++x) {
        const U one = wide[y*R+x] | (y ? wide[(y-1)*R+x] : 0) | (y+1 < B ? wide[(y+1)*R+x] : 0);
        n += one, in_window += drawn(x,y) ? one : 0;
      }
      return n;
    };
    for (size_t y=0; y<B; ++y) for (size_t x=0; x<R; ++x) at[y*R+x] = segments_at(int(x),int(y)) != 0;
    painted([](const Paint& p) { return p.pictured(); });
    out.bounds.edge_tiles = count(out.bounds.window_edges);
    painted([](const Paint& p) { return p.kind() != PAINT_SOLID && !p.pictured(); });
    U all = 0;
    out.bounds.shaded_tiles = count(all)-out.bounds.edge_tiles;
    out.bounds.window_shaded = all-out.bounds.window_edges;
  }

  // The entries of a tile stay in `draws` once this has run.
  void finish(const GroupTable& table, std::span<const Paint> paints, std::span<const PlacedNet> nets, std::span<const Extent> extents) {
    auto& c = out.constants;
    U nd = c[C_ND] = U(out.draws.size()), nt = frame.size();
    draws.sum();
    segments.sum();
    if (seen) {
      b.incidences = std::min(b.incidences,seen->incidences);
      b.max_path_segments = std::min(b.max_path_segments,seen->most);
      // A deep tile's draws are covered one by one, so this binds each alone.
      if (seen->most > kMostTileSegments) throw Refused{"P6 tile segments"};
    }
    std::vector<uint8_t> deep_tiles(seen ? nt : 0);  // by tile
    for (int y=0; y<frame.b; ++y) for (int x=0; x<frame.r; ++x) {
      const U n = entries_at(x,y), n_segments = segments_at(x,y);
      if (n > (seen ? 0xffffu : G2_MAX_ENT)) throw Refused{"P6 entries"};
      if (n_segments > kMostTileSegments && !seen) throw Refused{"P6 tile segments"};
      if (seen && (n > G2_MAX_ENT || n_segments > kMostTileSegments)) deep_tiles[size_t(y)*size_t(frame.r)+size_t(x)] = 1;
      b.max_entries = std::max(b.max_entries,n);
      b.max_tile_segments = std::max(b.max_tile_segments,n_segments);
      const U ranked = std::min(n,U(G2_MAX_ENT));  // P6 ranks no more; in 256s, so that no frame's sum wraps
      add(b.rank_pairs,(ranked*ranked+255)/256,"P4 rank pairs");
    }
    b.max_path_segments = std::min(b.max_path_segments,b.max_tile_segments);
    varied(paints,extents);
    if (out.folds) grouped(table,paints,nets,extents,deep_tiles);
    // One group per scan, at most G2_MAX_BLOCKS steps.
    b.scan_blocks[0] = (nd+G2_BLOCK-1)/G2_BLOCK;
    b.scan_blocks[1] = (nt+G2_BLOCK-1)/G2_BLOCK;
    auto groups = [](U n,const char* why) {
      if (n > 65535*64) throw Refused{why};
      return std::max(1u,(n+63)/64);
    };
    b.groups = {groups(std::max({nd,nt,b.path_tiles}),"P0 groups"), 1, groups(b.verbs,"P2 groups"), groups(b.chords,"P2 groups"),
                groups(b.rows,"P3 groups"), 1, groups(plus(b.chords,(b.path_tiles+G2_PLACE_TILES-1)/G2_PLACE_TILES),"P5 groups")};
    auto region = [&](U r,U n,U stride) {
      c[C_REG+2*r] = b.work_words;
      c[C_REG+2*r+1] = n;
      add(b.work_words,times(n,stride),"P5 work offsets");
    };
    region(R_DRAWX,nd,G2_DX_WORDS);
    region(R_PT,b.path_tiles,G2_PT_WORDS);
    region(R_SEGT,b.incidences,G2_SEG_WORDS);
    region(R_ENT,b.path_tiles,G2_ENT_WORDS);
    region(R_TCNT,nt,1); region(R_TOFF,nt+1,1); region(R_TLIST,nt,1); region(R_DENSE,nt+3,1); region(R_CHORD,b.chords,G2_CHORD_WORDS);
    region(R_STEPS,b.step_words,1); region(R_HELD,b.held,G2_HELD_WORDS); region(R_COVERS,b.covers,G2_COVER_WORDS);
    region(R_ARGS,out.folds ? 9 : 0,1); region(R_ROOM,b.room_words,1);
    if (b.work_words > (seen ? kMostSeenWords : kMostWorkWords)) throw Refused{"P5 work"};
    b.report_words = K_HARD+3+nt;
    auto* p = c.data()+C_PROMISE;
    p[B_POINTS] = 4*nd; p[B_CLEARED] = 2*b.path_tiles+nt;
    p[B_VERBS] = b.verbs; p[B_TILES] = b.path_tiles; p[B_ROWS] = b.rows;
    p[B_PREP_DEPTH] = b.scan_blocks[0]; p[B_SCAN_DEPTH] = b.scan_blocks[1];
    for (U i : {B_COUNT_STEPS,B_PLACE_STEPS}) {
      p[i] = b.steps; p[i+1] = b.max_steps;
      p[i+2] = b.row_visits; p[i+3] = b.max_row_visits;
      p[i+4] = b.incidences; p[i+5] = b.max_incidences;
    }
    p[B_CHORDS] = b.chords; p[B_CHORDS+1] = b.max_chords;
    p[B_WIDTH] = b.max_width; p[B_MAX_SEG] = b.max_path_segments;
    p[B_SLOTS] = b.incidences; p[B_ENTRIES] = b.path_tiles;
    p[B_MAX_ENT] = b.max_entries; p[B_PAIRS] = b.rank_pairs;
    p[B_LIVE] = nt; p[B_ENTRY_CURSOR] = b.path_tiles; p[B_SEG_CURSOR] = b.incidences;
    p[B_STEP_WORDS] = b.step_words; p[B_HELD] = b.held; p[B_COVERS] = b.covers;
    p[B_HEADS] = b.heads; p[B_MADE] = b.dear;
    p[B_ROUGH] = out.rough;  // B_PIXELS and B_CHUNK_WORDS: lay_cover
  }
};

// Upload::tables of a step whose draws are bounded by what can be seen of them: their runs, and the tiles of any depth.
void put_seen(Upload& u, const Seen& seen, std::span<const Summary::Deep> deep) {
  const U nd = U(u.draws.size()), nt = u.constants[C_TX]*u.constants[C_TY];
  auto& to = u.tables;
  auto& c = u.constants;
  const auto word = [&] { return nd*G2_DRAW_WORDS+U(to.size()); };
  c[C_SEEN] = word();
  for (const Seen::Of& of : seen.of) to.insert(to.end(),{U(of.box.x)|U(of.box.y)<<16,of.box.width()|of.box.height()<<16,of.tiles,of.row});
  c[C_RUNS] = word();
  c[C_RUN_COUNT] = U(seen.runs.size());
  for (const Seen::Run& r : seen.runs) to.insert(to.end(),{r.x|r.end<<16,r.at,r.draw,r.y});
  c[C_ROW_RUNS] = word();
  to.insert(to.end(),seen.rows.begin(),seen.rows.end());
  u.bounds.deep_tiles = c[C_DEEPS] = U(deep.size());
  c[C_DEEP] = word();
  for (const auto& d : deep) to.insert(to.end(),{d.tile,d.room,d.entries,d.steps});
  c[C_DEEP_BITS] = word();
  std::vector<U> of_tile((nt+31)/32);
  for (const auto& d : deep) of_tile[d.tile/32] |= 1u << (d.tile%32);
  to.insert(to.end(),of_tile.begin(),of_tile.end());
  while (word()%4) to.push_back(0);
}

// The step's groups, in the numbers of the draws whose places in it are given. One that neither clips nor sets its draws
// apart does nothing, and one without draws neither.
GroupTable groups_of(std::span<const scene::DrawGroup> groups, std::span<const U> places, bool above) {
  std::vector<Group> kept;
  const auto number = [&](U at) { return U(std::ranges::lower_bound(places,at)-places.begin()); };
  for (const auto& g : groups) {
    Group to{number(g.first),number(g.last),0,g.mask,g.clipped,g.isolate,U(g.blend),g.opacity};
    if (to.first == to.last || !(to.clipped || to.isolated())) continue;
    to.mask_first = number(g.mask_first);
    kept.push_back(to);
  }
  if (!kept.empty()) return group_table(kept,U(places.size()),above);
  GroupTable none;  // whose draws have no further paints
  none.of_draw.assign(places.size(),kNoGroup);
  none.paint.assign(places.size(),none.paints = U(places.size()));
  return none;
}

// Upload::tables of a step whose tiles are folded, and the flags that folding reads.
void put_groups(Upload& u, const GroupTable& t, std::span<const Paint> paints, const Paints& placed,
                const PaintTable& table, const std::optional<C4>& base, std::span<const std::array<int,4>> boxes) {
  const U nd = U(u.draws.size());
  auto& to = u.tables;
  auto& c = u.constants;
  const auto word = [&] { return nd*G2_DRAW_WORDS+U(to.size()); };
  for (U d=0; d<nd; ++d) {
    Draw& draw = u.draws[d];
    const Paint& p = paints[d];
    if (t.of_draw[d] != kNoGroup) draw.flags |= G2_GROUPED;
    if (p.plain() && p.color == std::array{1.f,1.f,1.f,1.f}) draw.flags |= G2_WHITE;
    const U end = d+1 < nd ? t.paint[d+1] : u.rows;
    for (U i=t.paint[d]; i<end; ++i) {
      Draw more = draw;
      more.flags = (draw.flags&(1u|G2_GROUPED)) | G2_OF_WHAT(paints[i].what);
      std::ranges::copy(paints[i].color,more.paint.color.begin());
      const auto words = std::bit_cast<std::array<U,G2_DRAW_WORDS>>(more);
      to.insert(to.end(),words.begin(),words.end());
    }
  }
  c[C_ROWS] = word()/PAINT_WORDS;
  for (const Paint& p : paints) {
    const auto row = paint_row(p,placed,table);
    to.insert(to.end(),row.begin(),row.end());
  }
  std::array<U,PAINT_WORDS> under{};
  if (base) std::ranges::copy(*base,under.begin());
  to.insert(to.end(),under.begin(),under.end());
  to.insert(to.end(),table.words.begin(),table.words.end());
  while (to.size()%kEndWords) to.push_back(0);
  c[C_ENDS] = word();
  for (const LevelEnd& e : t.ends) to.insert(to.end(),{e.fixed,bits(e.opacity),e.blend|U(e.mask)<<8,e.above ? 1u : 0u});
  c[C_GROUP_OF] = word();
  for (U d=0; d<nd; ++d) to.insert(to.end(),{t.of_draw[d],t.paint[d]});
  c[C_GROUPS] = word();
  for (size_t g=0; g<t.groups.size(); ++g) {
    const Group& it = t.groups[g];
    const U flags = (it.clipped ? GROUP_CLIPPED : 0) | (it.isolated() ? GROUP_ISOLATED : 0) |
                    (it.mask != MaskKind::None ? GROUP_MASKED : 0) | (it.mask == MaskKind::Luminance ? GROUP_LUMINANCE : 0) |
                    (it.blend == BLEND_NORMAL ? GROUP_NORMAL : 0) | (it.blend == BLEND_PLUS ? GROUP_PLUS : 0) |
                    (it.opacity == 1 ? GROUP_WHOLE : 0);
    to.insert(to.end(),{it.first,it.last,it.mask_first,t.parent[g],flags,t.end[g],0,0});
  }
  std::vector<bool> clip(nd);
  for (const Group& g : t.groups) if (g.clipped) clip[g.first] = true;
  for (U d=0; d<nd; ++d) {
    if (clip[d]) continue;
    const auto told = paint_tiles(paints[d],placed,boxes[d]);
    if (!told) continue;
    Draw& draw = u.draws[d];
    draw.flags |= G2_TILED;
    const auto [x0,y0,x1,y1] = told->box;
    const std::array<U,3> where{word(),U(x0)|U(y0)<<16,U(x1-x0)|U(y1-y0)<<16};
    std::memcpy(draw.paint.color.data(),where.data(),sizeof where);
    to.insert(to.end(),told->words.begin(),told->words.end());
  }
  while (word()%4) to.push_back(0);
  for (U i=0; i<u.rows; ++i) {
    if (!(paints[i].what&PAINT_BENT)) continue;
    const PlacedNet& net = placed.nets[paints[i].net-1];
    const U shared = net.shared(paints[i].what), at = shared ? table.nets[paints[i].net-1]+shared : 0;
    if (i < nd) u.draws[i].paint.color[3] = std::bit_cast<float>(at);
    else to[size_t(i-nd)*G2_DRAW_WORDS+G2_CREASES] = at;
    u.creased |= at != 0;
  }
}
static_assert(offsetof(Draw,paint) == 4*(G2_CREASES-3));
const scene::Path32& square() {
  static const scene::Path32 unit{{0,1,1,1,4},{{0,0},{1,0},{1,1},{0,1}}};
  return unit;
}
// The memory a thread's builds share, one after another.
struct Member {
  U at, clips;
  Paint paint;
};
struct Scratch {
  std::vector<Draw> shown;  // `path`: an index in `names`
  std::vector<PathName> names;
  std::vector<const scene::Path32*> sources;  // null: a resource not decoded
  std::vector<U> bits, starts;  // all names' words, and where each begins
  std::vector<U> named;         // a table of indices by the names' hashes
  std::vector<Member> members;
  std::vector<const PathEntry*> paths;
  std::vector<U> older, offsets;
  curve::Stroker stroker;
  OutlineKey outline;
  StrokePlan plan;
  TileCounts tiles;
};
}  // namespace

uint32_t lay_cover(std::span<uint32_t> c, const Bounds& b, uint32_t pixels, uint32_t chunk_words) {
  U at = V_FIRST;
  const auto part = [&](U which,U words) {
    c[C_COVER+which] = at;
    at = plus(at,words);
  };
  part(V_LISTS,times(2*(V_VALUES+1),times(c[C_TX],c[C_TY])));
  part(V_JOBS,times(2+MADE_CLASSES,b.made));
  part(V_RAW,times(G2_RAW_WORDS,b.covers));
  part(V_PIXELS,times(3,pixels));
  part(V_HEADS,b.heads);
  part(V_CHUNKS,chunk_words);
  c[C_PROMISE+B_PIXELS] = pixels, c[C_PROMISE+B_CHUNK_WORDS] = chunk_words;
  return at;
}

void write_paths(const Upload& u, std::span<std::byte> to) {
  if (to.size() < 4*size_t(u.path_words)) throw std::length_error("coverage2d: the paths' region is too short");
  for (size_t i=0; i<u.paths.size(); ++i) {
    if (i+2 < u.paths.size()) soon(u.paths[i+2].words->words.data(),1024);
    const Path& p = u.paths[i];
    std::memcpy(to.data()+4*size_t(p.offset),p.words->words.data(),4*p.words->words.size());
  }
}

uint64_t drawn_points(const scene::FrameDescription& frame, size_t step, const CpuResources& resources) {
  const auto& s = *frame.overlay.at(step);
  uint64_t points = 0;
  for (const auto* d : s.draws) {
    if (!(d->color[3]*d->opacity > 0) || !scene::composed_shows(*d,s.header)) continue;
    const auto& ref = d->geometry;
    if (ref.path) points += ref.path->points.size();
    else if (ref.kind == scene::GeometryRef::Kind::Resource) points += resource_points(resources,ref.hash);
  }
  return points;
}

Upload build(const scene::FrameDescription& frame, size_t step, int width, int height, const CpuResources& resources,
             float tolerance, PathStore* kept, bool lanes, SoftStore* soft, const ResidentPlaces* resident, const StepLayers* layers, bool fold,
             const TileWindow& window, bool above, See look, bool rough) try {
  if (look == See::Auto) look = see_as.load(std::memory_order_relaxed);
  if (width<=0 || height<=0 || width>kGridLimit || height>kGridLimit ||
      !(tolerance>0 && tolerance<=curve::kMaxDeviceTolerance) ||
      !frame.view || !(frame.view->frame_size[0]>0 && std::isfinite(frame.view->frame_size[0])))
    throw std::invalid_argument("coverage2d: invalid bin frame");
  const int tiles = ((width+15)/16)*((height+15)/16);
  if (tiles > G2_BLOCK*G2_MAX_BLOCKS) throw Refused{"P4 scan"};
  if (tiles > 65535) throw Refused{"P6 groups"};  // indirect, one group per nonempty tile
  const auto& s = *frame.overlay.at(step);
  if (s.draws.size() > size_t(kIndexMask)+1) throw Refused{"P0 draw index"};
  Upload u;
  const float px = float(width)/frame.view->frame_size[0];
  const auto aside = aside_of(*frame.view,px);

  // The shown draws and the paths they name, each path once.
  static thread_local Scratch scratch;
  auto& [shown, names, sources, bits, starts, named, members, paths, older, offsets, stroker, outline, plan, counts] = scratch;
  shown.clear(), names.clear(), sources.clear(), bits.clear(), starts.clear(), members.clear(), older.clear();
  named.assign(std::bit_ceil(2*s.draws.size()+2),UINT32_MAX);
  // The path of the name from `start` in `bits`, which goes if it is not new.
  const auto path_of = [&](size_t start, const scene::Path32* src) {
    const std::span<const U> words(bits.data()+start,bits.size()-start);
    const uint64_t hash = name_hash(words);
    const size_t mask = named.size()-1;
    size_t i = hash&mask;
    for (; named[i] != UINT32_MAX; i=(i+1)&mask) {
      const U at = named[i], end = at+1 < starts.size() ? starts[at+1] : U(start);
      if (names[at].hash != hash || !std::ranges::equal(words,std::span(bits).subspan(starts[at],end-starts[at]))) continue;
      bits.resize(start);
      return at;
    }
    named[i] = U(names.size());
    names.push_back({hash,{}});
    starts.push_back(U(start));
    sources.push_back(src);
    return named[i];
  };
  std::map<ir::Hash,scene::Path32> decoded;
  auto decode = [&](const ir::Hash& hash) {
    auto [it,fresh] = decoded.try_emplace(hash);
    if (fresh) it->second = resource_path(resources,hash);
    return &it->second;
  };
  Placed drawn;
  std::optional<SoftStore> own;
  SoftStore* pictures = soft;  // not `soft` itself, which the build after a refusal is given
  // With groups or paints, `members`: by shown draw its place in the step, its paint, and as a clip its group's end.
  size_t group = 0;
  U hidden = 0;  // draws before this one lie in a group that lets nothing through
  bool plain = !s.base && !fold && look != See::Always, solids_only = !s.base && !fold;  // the second: and would be plain but for `look`
  if (s.base) std::ranges::copy(base_colour(*s.base,above),u.constants.begin()+C_BASE);
  if (above && !fold) throw std::invalid_argument("coverage2d: a step above white for the passes of plain ones");
  u.constants[C_ABOVE] = above ? ABOVE_BITS : 0;
  const auto solids = [&](size_t end) {  // the draws up to `end` before the first of a step that has another paint
    while (members.size() < end) {
      const Draw& d = shown[members.size()];
      members.push_back({U(members.size()),0,{d.paint.color,d.paint.entity,G2_WHAT(d.flags)}});
    }
  };
  U index = 0;
  shown.reserve(s.draws.size());
  names.reserve(s.draws.size());
  sources.reserve(s.draws.size());
  starts.reserve(s.draws.size());
  bits.reserve(16*s.draws.size());
  for (size_t at=0; at<s.draws.size(); ++at) {
    if (at+12 < s.draws.size()) soon(s.draws[at+12],sizeof(scene::Draw2));
    if (at+6 < s.draws.size()) __builtin_prefetch(s.draws[at+6]->geometry.path.get());
    const auto* d = s.draws[at];
    U clips = 0;
    for (; group<s.groups.size() && s.groups[group].first<=at; ++group) {
      const scene::DrawGroup& g = s.groups[group];
      clips = g.clipped && g.first == at ? g.last : 0;
      if (g.opacity == 0) hidden = std::max(hidden,g.last);
    }
    if (clips && d->stroke) throw std::invalid_argument("coverage2d: a group's clip is not a fill");
    if (!scene::composed_shows(*d,s.header)) continue;
    U original = index++;
    const bool nothing = (d->color[3]*d->opacity == 0 && !clips) || at < hidden;
    if (nothing && scene::needs_pictures(*d)) continue;  // so that none is made for it
    const bool solid = d->paint == scene::PaintKind::Solid && !d->edge;
    if (!solid && !pictures) pictures = &own.emplace();
    Paint paint = solid ? paint_of(*d,{},width,height,drawn.gradients)
                              : paint_draw(*d,to_pixels(*d,s.header,px,width,height,aside),width,height,resources,*pictures,drawn,s.over_scene,layers ? layers->of(*d) : nullptr);
    if (nothing) continue;
    light_paint(paint,drawn.gradients,d->brightness,above);
    plain = plain && paint.plain(), solids_only = solids_only && paint.plain();
    const auto& ref = d->geometry;
    const scene::Path32* src = ref.path.get();
    if (ref.kind == scene::GeometryRef::Kind::Generated && !src) throw std::invalid_argument("coverage2d: missing bin path");
    LastMap map;
    const size_t start = bits.size();
    if (whole_pixels(*d)) {  // whole pixels, so it has no edge that shows
      if (!paint.whole()) continue;
      const auto [x0,y0,x1,y1] = paint.reach(drawn);
      map = {float(x1-x0),0,0,float(y1-y0),{},{float(x0),float(y0)}};
      src = &square();
      append_name(scene::GeometryRef::Kind::Whole,{},bits);
    } else if (d->stroke) {
      if (ref.kind == scene::GeometryRef::Kind::Resource) src = decode(ref.hash);
      if (src->verbs.empty()) { check_path(*src); continue; }
      plan_stroke(*d,s.header,*src,px,width,height,tolerance,plan,aside);
      map = plan.to_px;
      append_name(plan.key,bits);
    } else {
      map = fill_map(*d,s.header,px,width,height,aside);
      if (ref.kind == scene::GeometryRef::Kind::Resource) src = nullptr;
      append_name(ref.kind,ref.hash,bits);
    }
    const U path = path_of(start,src);
    for (auto* v : {&map.a,&map.b,&map.c,&map.d,&map.about.x,&map.about.y,&map.at.x,&map.at.y})
      *v = flush_denormal(*v);
    U flags = U(!d->stroke && !d->edge && d->fill_rule == schema::FillRule::EvenOdd) | (U(paint.opaque())<<1) | G2_OF_WHAT(paint.what);
    shown.push_back({original,path,map,flags,{paint.color,paint.entity}});
    if (s.groups.empty() && plain) continue;
    solids(shown.size()-1);
    members.push_back({s.groups.empty() ? U(members.size()) : U(at),clips,paint});
  }
  if (!plain) solids(shown.size());

  for (size_t i=0; i<names.size(); ++i)
    names[i].words = std::span(bits).subspan(starts[i],(i+1 < starts.size() ? starts[i+1] : bits.size())-starts[i]);
  paths.assign(names.size(),nullptr);
  Chunks made, once(kept ? kept->pool() : nullptr);
  if (kept) {
    for (auto& table : kept->find(names,paths,older)) u.held.push_back(std::move(table));
    for (U i : older) paths[i] = made.copy(*paths[i]);  // into the present table
  }
  const auto generated = [&](U i) { return scene::GeometryRef::Kind(names[i].words[0]) != scene::GeometryRef::Kind::Resource; };
  const auto outlined = [&](U i, Chunks& to) {
    outline_key(names[i],outline);
    paths[i] = to.pack(names[i],outline_sides(outline,*sources[i],stroker));
    if (kept) kept->strokes().outlined.fetch_add(1,std::memory_order_relaxed);
  };
  Outlining strokes(kept);
  for (U i=0; i<paths.size(); ++i) {
    if (paths[i]) continue;
    if (is_stroke(names[i])) {
      if (!strokes.mine(names[i],i)) continue;
      if (kept) {  // another may have kept it since it was looked for
        std::vector<U> before;
        auto held = kept->find({&names[i],1},{&paths[i],1},before);
        if (paths[i]) {
          strokes.made(paths[i],u.held.emplace_back(std::make_shared<PathStore::Held>(std::move(held))));
          continue;
        }
      }
      Chunks& to = kept && generated(i) && !kept->again(names[i]) ? once : made;
      outlined(i,to);
      strokes.made(paths[i],to.all().back());
    } else {
      Chunks& to = kept && generated(i) && !kept->again(names[i]) ? once : made;
      const scene::Path32* src = sources[i];
      if (!src) {
        ir::Hash hash;
        std::memcpy(&hash,names[i].words.data()+1,sizeof hash);
        src = decode(hash);
      }
      paths[i] = to.pack(names[i],*src);
    }
  }
  for (const auto& other : strokes.others()) {
    if (!other.take()) {
      outlined(other.path,made);
      continue;
    }
    paths[other.path] = other.one->entry;
    if (u.held.empty() || u.held.back() != other.one->in) u.held.push_back(other.one->in);
  }
  for (const PathEntry* e : strokes.asked(once.all())) made.copy(*e);
  for (const Chunks* in : {&made,&once}) u.held.insert(u.held.end(),in->all().begin(),in->all().end());
  if (kept) kept->keep(made);
  strokes.end();

  Summary summary(u,width,height,tolerance,lanes,counts);
  std::ranges::copy(window,u.constants.begin()+C_WINDOW);
  constexpr U kNone = UINT32_MAX;
  offsets.assign(paths.size(),kNone);
  u.draws.reserve(shown.size());
  std::vector<U> places;  // of `members`, by draw: its place in the step
  std::vector<Paint> paints;
  std::vector<Summary::Extent> extents;
  std::vector<U> named_by;  // by draw, its path among `paths`
  named_by.reserve(shown.size());
  bool walk = look == See::Always;
  hidden = 0;
  for (size_t at=0; at<shown.size(); ++at) {
    if (at+8 < shown.size()) soon(paths[shown[at+8].path],sizeof(PathEntry));
    if (at+4 < shown.size()) {
      const PathWords& next = paths[shown[at+4].path]->path;
      soon(next.words.data(),64);
      soon(next.groups.data(),std::min(next.groups.size(),size_t(4))*sizeof(PathWords::Groups));
    }
    Draw& d = shown[at];
    const PathWords& p = paths[d.path]->path;
    if (!members.empty()) {
      const Member& m = members[at];
      if (m.at < hidden) continue;
      if (!p.words[0]) hidden = std::max(hidden,m.clips);  // a clip without inside
    }
    if (!p.words[0]) continue;  // it draws nothing
    if (!walk && u.draws.size() >= G2_BLOCK*G2_MAX_BLOCKS) throw Refused{"P1 scan"};
    U& offset = offsets[d.path];
    if (offset == kNone) {
      offset = u.path_words;
      add(u.path_words,sat(p.words.size()),"P0 path offsets");
      u.paths.push_back({&p,offset});
    }
    named_by.push_back(d.path);
    d.path = offset;
    u.draws.push_back(d);
    if (!walk) summary.draw(U(u.draws.size())-1,d,p,!members.empty() && members[at].clips);
    if (look == See::Auto && u.bounds.path_tiles > kDeepFrame*U(tiles)) {
      // As good as refused (kDeepFrame). The walk's steps are laid out for folding.
      if (plain) return build(frame,step,width,height,resources,tolerance,kept,lanes,soft,resident,layers,fold,window,above,See::Always,rough);
      walk = true;
    }
    if (members.empty()) continue;
    places.push_back(members[at].at);
    paints.push_back(members[at].paint);
    if (!walk) extents.push_back(summary.last);
  }
  GroupTable groups = groups_of(s.groups,places,above);
  std::optional<Seen> seen;
  std::optional<Summary> anew;
  if (walk) {
    std::vector<const PathWords*> words;
    words.reserve(u.draws.size());
    for (const U k : named_by) words.push_back(&paths[k]->path);
    seen = see(u.draws,words,groups,summary.frame.r,summary.frame.b,summary.reach,window);
    // What is seen nowhere goes, and with it the paths that nothing else names.
    std::vector<U> now(u.draws.size());
    std::ranges::fill(offsets,kNone);
    u.paths.clear(), u.path_words = 0;
    size_t n = 0;
    for (size_t d=0; d<u.draws.size(); ++d) {
      if (!seen->of[d].tiles) continue;
      now[d] = U(n);
      U& offset = offsets[named_by[d]];
      if (offset == kNone) {
        offset = u.path_words;
        add(u.path_words,sat(words[d]->words.size()),"P0 path offsets");
        u.paths.push_back({words[d],offset});
      }
      u.draws[n] = u.draws[d], u.draws[n].path = offset;
      places[n] = places[d], paints[n] = paints[d], seen->of[n] = seen->of[d], words[n] = words[d];
      ++n;
    }
    if (n > G2_BLOCK*G2_MAX_BLOCKS) throw Refused{"P1 scan"};
    u.draws.resize(n), places.resize(n), paints.resize(n), seen->of.resize(n);
    for (Seen::Run& run : seen->runs) run.draw = now[run.draw];
    groups = groups_of(s.groups,places,above);
    u.bounds = {};
    anew.emplace(u,width,height,tolerance,lanes,counts);
    anew->seen = &*seen;
    extents.clear();
    for (size_t d=0; d<n; ++d) {
      anew->draw(U(d),u.draws[d],*words[d],groups.is_clip(U(d)));
      extents.push_back(anew->last);
    }
  }
  // The CPU's records tell such a step from one of solid draws by the same rule (Paints::plain).
  const bool grouped = std::ranges::any_of(s.groups,[](const scene::DrawGroup& g) { return g.clipped || g.isolated(); });
  u.folds = !plain || grouped;
  u.constants[C_UNNAMED] = u.folds && !fold && solids_only && !grouped;
  const U nd = U(u.draws.size());
  if (u.folds) add_paints(groups,paints);
  if (!drawn.forms.empty()) for (const Paint& p : paints)  // the rows of draws that groups handed themselves to are no longer DIRECT_FORM
    if (p.kind() == PAINT_FORM) u.lit |= EVEN_PAINT(p.what) ? FORM_EVEN : DIRECT_FORM(p.what);
  u.further = std::ranges::any_of(paints,[](const Paint& p) { return BLEND_FURTHER(p.blend()); }) ||
              std::ranges::any_of(groups.groups,[](const Group& g) { return BLEND_FURTHER(g.blend); });
  u.rows = u.folds ? U(paints.size()) : nd;
  const size_t rows = u.rows*size_t(G2_DRAW_WORDS)+(u.folds ? (u.rows+1)*size_t(PAINT_WORDS) : 0);
  PaintTable table;
  const Paints placed({},drawn.gradients,{},nullptr,drawn.pictures,drawn.nets.placed,drawn.forms,drawn.edges);
  if (!drawn.gradients.empty() || !drawn.pictures.empty() || !drawn.forms.empty() || !drawn.edges.empty()) {
    table = paint_table(placed,rows,resident);
  }
  std::vector<std::array<int,4>> boxes;  // the tiles of each
  for (const auto& e : extents) boxes.push_back({e.box.x,e.box.y,e.box.r,e.box.b});
  if (soft) for (const Paint& p : paints) soft->look(p,drawn.pictures);
  if (u.folds) put_groups(u,groups,paints,placed,table,s.base ? std::optional(base_colour(*s.base,above)) : std::nullopt,boxes);
  u.paints = std::move(table);
  Summary& bounds = anew ? *anew : summary;
  bounds.rough = rough;
  bounds.finish(groups,paints,drawn.nets.placed,extents);
  if (seen) put_seen(u,*seen,bounds.deep);
  return u;
} catch (Refused failure) {
  if (look == See::Auto)  // what can be seen of it may fit
    return build(frame,step,width,height,resources,tolerance,kept,lanes,soft,resident,layers,fold,window,above,See::Always,rough);
  Upload refused;
  refused.refusal = failure.why;
  return refused;
}
}  // namespace palladion::render::coverage2d::bin
