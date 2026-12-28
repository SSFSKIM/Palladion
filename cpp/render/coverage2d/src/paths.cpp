#include "paths.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <mutex>
#include <new>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include "path_input.h"

namespace palladion::render::coverage2d::bin {
namespace {
using U = uint32_t;
constexpr size_t N = PathWords::kLanes, kAlign = alignof(PathWords::Groups);
constexpr size_t kHashWords = sizeof(ir::Hash)/4, kShapeWords = sizeof(OutlineKey::Shape)/4;
using ShapeWords = std::array<U,kShapeWords>;
static_assert(std::is_trivially_destructible_v<PathEntry> && alignof(PathEntry) <= kAlign);

// The box of points as they are packed. In lanes of x, y, x, y.
typedef float F4 __attribute__((vector_size(16)));
typedef int32_t I4 __attribute__((vector_size(16)));
struct Extent {
  F4 lo{1e30f,1e30f,1e30f,1e30f}, hi{-1e30f,-1e30f,-1e30f,-1e30f};
  void take(F4 v) {
    lo = v < lo ? v : lo;
    hi = hi < v ? v : hi;
  }
};
// Points into words, with the box of them all in `box` (x0, y0, x1, y1).
template <class P>
void put_points(const P* from, size_t count, U* to, U* box) {
  static_assert(sizeof(P) == 8);
  Extent e;
  const auto two = [](const void* at) {  // flush_denormal of the bits: a zero exponent keeps the sign alone
    I4 b;
    std::memcpy(&b,at,sizeof b);
    return F4((b&0x7f800000) != 0 ? b : b&INT32_MIN);
  };
  size_t i = 0;
  for (; i+2<=count; i+=2) {
    const F4 v = two(from+i);
    e.take(v);
    std::memcpy(to+2*i,&v,sizeof v);
  }
  if (i < count) {
    P twice[2] = {from[i],from[i]};
    const F4 v = two(twice);
    e.take(v);
    std::memcpy(to+2*i,&v,8);
  }
  const float v[4] = {std::min(e.lo[0],e.lo[2]),std::min(e.lo[1],e.lo[3]),std::max(e.hi[0],e.hi[2]),std::max(e.hi[1],e.hi[3])};
  std::memcpy(box,v,sizeof v);
}

#define PLD_INLINE __attribute__((always_inline))
// The cubic whose side a verb is, or the part of it that it goes along, and how far the kernels' rounding can move that
// (Curves::loose).
struct Along {
  std::array<curve::Point,4> p;
  float loose;
};
PLD_INLINE inline Along along(const U* points, const U* verb) {
  curve::Contours::Curve c{{},0,G2_SIDE_DEPTH(verb[0]),G2_SIDE_INDEX(verb[0])};
  std::memcpy(c.p.data(),points+2*size_t(verb[2]&~G2_SIDE_BACK),sizeof c.p);
  if (!c.depth) return {c.p,0};
  return {c.part(),part_loose(c)};
}

// The groups of a path's `verbs`, whose words are written, and how far it goes (PathWords): the
// same sums in the same order whatever the processor's lanes.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpsabi"  // every function that takes lanes is inlined
typedef float F8 __attribute__((vector_size(32)));
typedef int32_t I8 __attribute__((vector_size(32)));
template <bool kSides>
PLD_INLINE inline void group_lanes(const U* words, size_t verbs, PathWords::Groups* over, PathWords& path) {
  const U* v = words+G2_HEADER;
  const U* points = words+words[1];
  const float half = kSides ? std::bit_cast<float>(points[-1]) : 0, rounding = kSides ? path.rounding() : 0;
  const I8 lane{0,1,2,3,4,5,6,7};
  const F8 zero{};
  const auto fold = [](F8 a, auto&& of) PLD_INLINE {
    a = of(a,__builtin_shufflevector(a,a,4,5,6,7,0,1,2,3));
    a = of(a,__builtin_shufflevector(a,a,2,3,0,1,6,7,4,5));
    return float(of(a,__builtin_shufflevector(a,a,1,0,3,2,5,4,7,6))[0]);
  };
  const auto min = [](F8 a, F8 b) PLD_INLINE { return __builtin_elementwise_min(a,b); };
  const auto max = [](F8 a, F8 b) PLD_INLINE { return __builtin_elementwise_max(a,b); };
  const auto least = [&](F8 a) PLD_INLINE { return fold(a,min); };
  const auto most = [&](F8 a) PLD_INLINE { return fold(a,max); };
  const auto sum_of = [&](F8 a) PLD_INLINE { return fold(a,[](F8 x, F8 y) PLD_INLINE { return x+y; }); };
  constexpr float up = 1+0x1p-20f;
  for (size_t at=0, j=0; at<verbs; at+=N, ++j) {
    const size_t all = std::min(N,verbs-at);
    alignas(32) U q[4][2*N];
    alignas(32) int32_t kind[N], cut[N];
    float loose = 0;
    for (size_t i=0; i<N; ++i) {
      const U* one = v+G2_VERB_WORDS*std::min(i,all-1);  // past the last, the last again: it moves no box
      if (kSides) {
        cut[i] = 1;
        if (one[0]&G2_SIDE) {
          kind[i] = 0, cut[i] = int32_t(G2_SIDE_CHORDS(one[0]));
          const Along c = along(points,one);
          for (size_t k=0; k<4; ++k) std::memcpy(q[k]+2*i,&c.p[k],8);
          loose = std::max(loose,c.loose);
          continue;
        }
      }
      kind[i] = int32_t(one[0]);
      std::memcpy(q[0]+2*i,points+2*size_t(one[1]),8);
      const U* to = points+2*size_t(one[2]);
      std::memcpy(q[1]+2*i,to,8);
      std::memcpy(q[2]+2*i,to+2*(one[0]>2),8);
      std::memcpy(q[3]+2*i,to+2*(one[0]-2),8);
    }
    v += G2_VERB_WORDS*all;
    F8 x[4], y[4];
    for (int k=0; k<4; ++k) {
      F8 a, b;
      std::memcpy(&a,q[k],sizeof a);
      std::memcpy(&b,q[k]+N,sizeof b);
      x[k] = __builtin_shufflevector(a,b,0,2,4,6,8,10,12,14);
      y[k] = __builtin_shufflevector(a,b,1,3,5,7,9,11,13,15);
    }
    I8 kinds;
    std::memcpy(&kinds,kind,sizeof kinds);
    const I8 there = lane < int32_t(all);
    F8 x0 = min(min(x[0],x[1]),min(x[2],x[3])), x1 = max(max(x[0],x[1]),max(x[2],x[3]));
    F8 y0 = min(min(y[0],y[1]),min(y[2],y[3])), y1 = max(max(y[0],y[1]),max(y[2],y[3]));
    F8 across = (x1-x0)*(x1-x0)+(y1-y0)*(y1-y0);
    F8 dx = __builtin_elementwise_abs(x[1]-x[0])+__builtin_elementwise_abs(x[2]-x[1])+__builtin_elementwise_abs(x[3]-x[2]);
    F8 dy = __builtin_elementwise_abs(y[1]-y[0])+__builtin_elementwise_abs(y[2]-y[1])+__builtin_elementwise_abs(y[3]-y[2]);
    float count = float(all);
    if (const I8 side = kinds == 0; kSides && most(side ? zero+1 : zero) > 0) {
      // Stroker::sides cuts a cubic so that each of its legs goes some way from end to end, `least` of it or more, and no leg
      // differs from the next by a d of more than twice that. By the parameter the tangent then turns by 2 d / least at most.
      F8 legs[3], along[3];
      const F8 wx = x[3]-x[0], wy = y[3]-y[0];
      for (int k=0; k<3; ++k) {
        const F8 lx = x[k+1]-x[k], ly = y[k+1]-y[k];
        legs[k] = lx*lx+ly*ly, along[k] = lx*wx+ly*wy;
      }
      const F8 ax = x[0]-2*x[1]+x[2], ay = y[0]-2*y[1]+y[2], bx = x[1]-2*x[2]+x[3], by = y[1]-2*y[2]+y[3];
      // The kernels' own legs differ by what these points were rounded by, which counts where a leg is hardly longer.
      const float off = rounding+loose;
      const F8 way = __builtin_elementwise_sqrt(wx*wx+wy*wy), d = (__builtin_elementwise_sqrt(max(ax*ax+ay*ay,bx*bx+by*by))+2*off)*way;
      const F8 least = min(min(along[0],along[1]),along[2])-3*off*way;
      const I8 goes = side & (least > 0.f);
      const F8 turn = half*2*(goes ? min(d/(goes ? least : zero+1),zero+2) : zero+2);
      F8 n;
      {
        I8 c;
        std::memcpy(&c,cut,sizeof c);
        n = __builtin_convertvector(c,F8);
      }
      const F8 longest = (3*__builtin_elementwise_sqrt(max(max(legs[0],legs[1]),legs[2]))+turn)/n+4*off;
      across = side ? longest*longest : across;
      dx = side ? dx+turn+4*off : dx, dy = side ? dy+turn+4*off : dy;
      const F8 grow = side ? zero+(half+off) : zero;
      x0 -= grow, y0 -= grow, x1 += grow, y1 += grow;
      count = sum_of(there ? n : zero);
    }
    path.across += sum_of(there ? dx : zero);
    path.down += sum_of(there ? dy : zero);
    const float bx0 = least(x0), bx1 = most(x1), by0 = least(y0), by1 = most(y1);
    float bent = 0, sum = 0, largest = 0, roots = 0;
    const I8 curved = there & (kinds > 2);
    if (most(curved ? zero+1 : zero) > 0) {
      const F8 ax = x[0]-2*x[1]+x[2], ay = y[0]-2*y[1]+y[2], bx = x[1]-2*x[2]+x[3], by = y[1]-2*y[2]+y[3];
      const F8 first = ax*ax+ay*ay, second = bx*bx+by*by;
      const F8 d = __builtin_elementwise_sqrt(curved ? (kinds == 3 ? first*(1/16.f) : max(first,second)*(9/16.f)) : zero);
      bent = sum_of(curved ? zero+1 : zero);
      sum = sum_of(d);
      largest = most(d);
      roots = sum_of(__builtin_elementwise_sqrt(d));
    }
    PathWords::Groups& to = over[j/N];
    const size_t k = j%N;
    to.x[k] = .5f*bx0+.5f*bx1;
    to.y[k] = .5f*by0+.5f*by1;
    to.w[k] = std::max(bx1-to.x[k],to.x[k]-bx0)*up;
    to.h[k] = std::max(by1-to.y[k],to.y[k]-by0)*up;
    to.reach[k] = std::sqrt(most(across))*up;
    to.count[k] = count; to.bent[k] = bent; to.sum[k] = sum; to.most[k] = largest; to.roots[k] = roots;
  }
}
using GroupCurves = void (*)(const U*, size_t, PathWords::Groups*, PathWords&);
void group_plain(const U* words, size_t verbs, PathWords::Groups* over, PathWords& path) {
  if (path.sides) group_lanes<true>(words,verbs,over,path);
  else group_lanes<false>(words,verbs,over,path);
}
#if defined(__x86_64__)
__attribute__((target("avx2"))) void group_avx2(const U* words, size_t verbs, PathWords::Groups* over, PathWords& path) {
  if (path.sides) group_lanes<true>(words,verbs,over,path);
  else group_lanes<false>(words,verbs,over,path);
}
#endif
#undef PLD_INLINE
#pragma GCC diagnostic pop
GroupCurves group_curves() {
#if defined(__x86_64__)
  static const bool found = __builtin_cpu_supports("avx2");
  if (found) return group_avx2;
#endif
  return group_plain;
}
}  // namespace

bool PathWords::curves(size_t block, Curves& c) const {
  const size_t first = N*block, all = std::min(N,words[0]-first);
  const U* v = words.data()+G2_HEADER+G2_VERB_WORDS*first;
  const U* points = words.data()+words[1];
  const auto point = [&](U i) {
    std::array<U,2> q;
    std::memcpy(&q,points+2*i,sizeof q);
    return std::bit_cast<curve::Point>(q);
  };
  bool lines = true;
  for (size_t i=0; i<all; ++i, v+=G2_VERB_WORDS) {
    c.chords[i] = 0, c.loose[i] = 0;
    if (v[0]&G2_SIDE) {
      const Along a = along(points,v);
      for (U j=0; j<4; ++j) c.x[j][i] = a.p[j].x, c.y[j][i] = a.p[j].y;
      c.lines[i] = c.quads[i] = 0;
      c.chords[i] = int32_t(G2_SIDE_CHORDS(v[0])), c.loose[i] = a.loose;
      lines = false;
      continue;
    }
    const auto from = point(v[1]), to = point(v[2]);
    c.x[0][i] = from.x; c.y[0][i] = from.y;
    c.lines[i] = v[0] == 2 ? -1 : 0;
    c.quads[i] = v[0] == 3 ? -1 : 0;
    if (v[0] == 2) {
      c.x[1][i] = c.x[2][i] = c.x[3][i] = to.x;
      c.y[1][i] = c.y[2][i] = c.y[3][i] = to.y;
      continue;
    }
    lines = false;
    for (U j=1; j<4; ++j) {
      const auto q = point(v[2]+std::min(j,v[0]-1)-1);
      c.x[j][i] = q.x; c.y[j][i] = q.y;
    }
  }
  for (size_t i=all; i<N; ++i) {
    for (U j=0; j<4; ++j) c.x[j][i] = c.y[j][i] = INFINITY;
    c.lines[i] = c.quads[i] = c.chords[i] = 0, c.loose[i] = 0;
  }
  return lines;
}

// ------------------------------------------------------------------- names
void append_name(scene::GeometryRef::Kind kind, const ir::Hash& hash, std::vector<U>& to) {
  const auto h = std::bit_cast<std::array<U,kHashWords>>(hash);
  to.push_back(U(kind));
  to.insert(to.end(),h.begin(),h.end());
}
void append_name(const OutlineKey& k, std::vector<U>& to) {
  append_name(k.kind,k.path,to);
  const auto shape = std::bit_cast<ShapeWords>(k.shape);
  to.insert(to.end(),shape.begin(),shape.end());
  to.insert(to.end(),k.closed.begin(),k.closed.end());
}
bool is_stroke(const PathName& n) { return n.words.size() > 1+kHashWords; }
void outline_key(const PathName& n, OutlineKey& k) {
  k.kind = scene::GeometryRef::Kind(n.words[0]);
  std::memcpy(&k.path,n.words.data()+1,sizeof k.path);
  std::memcpy(&k.shape,n.words.data()+1+kHashWords,sizeof k.shape);
  const auto closed = n.words.subspan(1+kHashWords+kShapeWords);
  k.closed.assign(closed.begin(),closed.end());
}
uint64_t name_hash(std::span<const U> words) {
  uint64_t h;  // the geometry's own hash is already well mixed
  std::memcpy(&h,words.data()+1,sizeof h);
  const auto mix = [&](U v) {
    h = (h^v)*0x9e3779b97f4a7c15u;
    h ^= h>>32;
  };
  mix(words[0]);
  for (U v : words.subspan(1+kHashWords)) mix(v);
  return h;
}

// ------------------------------------------------------------------ packing
Chunk::Chunk(size_t bytes)
    : memory(std::make_unique_for_overwrite<Line[]>((bytes+sizeof(Line)-1)/sizeof(Line))),
      at(memory[0].bytes), end(at+bytes), size(bytes) {}
Chunk::Chunk(std::shared_ptr<ChunkPool> from) : pool(std::move(from)), size(ChunkPool::kSize) {
  {
    std::lock_guard l(pool->m);
    if (!pool->free.empty()) memory = std::move(pool->free.back()), pool->free.pop_back();
  }
  if (!memory) memory = std::make_unique_for_overwrite<Line[]>(size/sizeof(Line));
  at = memory[0].bytes;
  end = at+size;
}
Chunk::~Chunk() {
  if (!pool) return;
  std::lock_guard l(pool->m);
  if (pool->free.size() < ChunkPool::kMost) pool->free.push_back(std::move(memory));
}

// An entry's parts, one after another: itself, its name, the words, then from
// the next multiple of 32 the groups.
struct Chunks::Layout {
  Chunk* in;
  PathEntry* entry;
  U *words, *points;
  size_t most;  // bytes
};
Chunks::Layout Chunks::begin(const PathName& name, size_t verbs, size_t points) {
  const size_t most = sizeof(PathEntry)+4*(name.words.size()+G2_HEADER+G2_VERB_WORDS*verbs+2*points)+
                      sizeof(PathWords::Groups)*(verbs/(N*N)+1)+2*kAlign;
  if (chunks_.empty() || size_t(chunks_.back()->end-chunks_.back()->at) < most) {
    if (pool_ && most <= ChunkPool::kSize) chunks_.push_back(std::make_shared<Chunk>(pool_));
    else {
      chunks_.push_back(std::make_shared<Chunk>(std::max(next_,most)));
      next_ = std::min(2*next_,size_t(1)<<18);
    }
  }
  Chunk& in = *chunks_.back();
  auto* entry = new (in.at) PathEntry;
  U* at = reinterpret_cast<U*>(in.at+sizeof(PathEntry));
  std::ranges::copy(name.words,at);
  entry->name = {name.hash,{at,name.words.size()}};
  return {&in,entry,at+name.words.size(),nullptr,most};
}
// The words are written; the groups after them.
const PathEntry* Chunks::finish(Layout& l, size_t verbs, U lines) {
  const auto aligned = [](std::byte* at) { return at+(-reinterpret_cast<uintptr_t>(at)&(kAlign-1)); };
  const size_t blocks = (verbs+N-1)/N, groups = (blocks+N-1)/N;
  auto* over = reinterpret_cast<PathWords::Groups*>(aligned(reinterpret_cast<std::byte*>(l.points)));
  PathWords& p = l.entry->path;
  p.words = {l.words,l.points};
  p.groups = {over,groups};
  p.lines = lines;
  for (size_t g=0; g<groups; ++g) new (over+g) PathWords::Groups;
  group_curves()(l.words,verbs,over,p);
  if (groups) {
    PathWords::Groups& last = over[groups-1];
    for (size_t j=blocks-N*(groups-1); j<N; ++j) {  // no group: in no tile
      last.x[j] = last.y[j] = INFINITY;
      last.w[j] = last.h[j] = last.reach[j] = last.count[j] = last.bent[j] = last.sum[j] = last.most[j] = last.roots[j] = 0;
    }
  }
  l.in->at = std::min(aligned(reinterpret_cast<std::byte*>(over+groups)),l.in->end);
  l.in->entries.push_back(l.entry);
  return l.entry;
}

// One work item per drawable verb. Make each implicit close explicit,
// including on a new Move; after Close the next current is the Move's
// point, not necessarily the preceding point in storage.
const PathEntry* Chunks::pack(const PathName& name, const scene::Path32& src) {
  check_path(src);
  if (src.points.size() > (UINT32_MAX-G2_HEADER)/8) throw Refused{"P0 path offsets"};
  Layout l = begin(name,src.verbs.size()+1,src.points.size());
  U* w = l.words+G2_HEADER;
  U start=0, cur=0, at=0, lines=0, end=UINT32_MAX;
  const auto verb = [&](U points, U from, U to) {
    lines += from != end;
    end = to+points-2;
    w[0] = points; w[1] = from; w[2] = to;
    w += G2_VERB_WORDS;
  };
  const auto close = [&] {
    if (cur != start && src.points[cur] != src.points[start]) verb(2,cur,start);
    cur = start;
  };
  for (auto code : src.verbs) {
    if (code == 0) {
      close();
      start = cur = at++;
    } else if (code == 4) close();
    else {
      verb(U(code)+1,cur,at);
      at += code;
      cur = at-1;
    }
  }
  close();
  const size_t verbs = size_t(w-l.words-G2_HEADER)/G2_VERB_WORDS;
  l.words[0] = U(verbs);
  l.words[1] = U(w-l.words);
  put_points(src.points.data(),src.points.size(),w,l.words+2);
  l.points = w+2*src.points.size();
  return finish(l,verbs,lines);
}
const PathEntry* Chunks::pack(const PathName& name, const curve::Contours& src) {
  const size_t n = src.points.size();
  size_t all = n;  // points, those of the curves behind the outline's; where one goes on from another they share one
  curves_.clear();
  for (size_t k=0; k<src.curves.size(); ++k) {
    if (k && src.curves[k].p == src.curves[k-1].p) {  // another part of it
      curves_.push_back(curves_.back());
      continue;
    }
    const bool on = k && src.curves[k].p[0] == src.curves[k-1].p[3];
    curves_.push_back(U(all-on));
    all += on ? 3 : 4;
  }
  if (all > (UINT32_MAX-G2_HEADER)/8) throw Refused{"P0 path offsets"};
  Layout l = begin(name,n,all+1);
  U* w = l.words+G2_HEADER;
  U i = 0;
  auto side = src.sides.begin();
  l.entry->path.sides = U(src.sides.size());
  const auto verb = [&](U points, U from, U to) {
    w[0] = points; w[1] = from; w[2] = to;
    w += G2_VERB_WORDS;
  };
  for (U end : src.ends) {
    const U start = i;
    while (i+1 < end) {
      if (side != src.sides.end() && side->end == i+1) {
        const auto& [cubic,chords,depth,index] = src.curves[side->curve];
        verb(2|G2_SIDE|chords<<8|depth<<20|index<<23,i,curves_[side->curve]|(side->back ? G2_SIDE_BACK : 0));
        l.entry->path.chords = std::max(l.entry->path.chords,chords);
        ++i, ++side;
        continue;
      }
      const U control = src.controls[i+1];
      verb(2+control,i,i+1);
      i += 1+control;
    }
    if (!(src.points[i] == src.points[start])) verb(2,i,start);
    ++i;
  }
  const size_t verbs = size_t(w-l.words-G2_HEADER)/G2_VERB_WORDS;
  l.words[0] = U(verbs);
  if (!src.sides.empty()) *w++ = std::bit_cast<U>(src.half);
  l.words[1] = U(w-l.words);
  put_points(src.points.data(),n,w,l.words+2);
  if (!src.sides.empty()) {
    float box[4], points[4];
    std::memcpy(box,l.words+2,sizeof box);
    for (size_t k=0; k<src.curves.size(); ++k) {
      put_points(src.curves[k].p.data(),4,w+2*size_t(curves_[k]),reinterpret_cast<U*>(points));
      const auto one = src.curves[k].depth ? sides_box(src.curves[k],src.half) : widened({points[0],points[1],points[2],points[3]},src.half,0);
      for (size_t s : {0,1}) box[s] = std::min(box[s],one[s]), box[2+s] = std::max(box[2+s],one[2+s]);
    }
    std::memcpy(l.words+2,box,sizeof box);
  }
  l.points = w+2*all;
  return finish(l,verbs,U(src.ends.size()));
}
const PathEntry* Chunks::copy(const PathEntry& e) {
  const auto& p = e.path;
  Layout l = begin(e.name,p.words[0],(p.words.size()-p.words[1])/2+1);
  l.entry->path.sides = p.sides, l.entry->path.chords = p.chords;
  l.points = std::ranges::copy(p.words,l.words).out;
  return finish(l,p.words[0],p.lines);
}

// -------------------------------------------------------------------- store
PathStore::Table::Table(size_t n)
    : slots(static_cast<std::atomic<uint64_t>*>(std::calloc(n,sizeof(std::atomic<uint64_t>)))), mask(n-1) {
  static_assert(std::atomic<uint64_t>::is_always_lock_free);
  if (!slots) throw std::bad_alloc();
}
const PathEntry* PathStore::Table::find(const PathName& name) const {
  for (size_t i=name.hash;; ++i) {
    const uint64_t s = slot(i).load(std::memory_order_acquire);
    if (!s) return nullptr;
    if (s>>48 != name.hash>>48) continue;
    const PathEntry* e = entry(s);
    if (e->name.hash == name.hash && std::ranges::equal(e->name.words,name.words)) return e;
  }
}
void PathStore::Table::insert(const PathEntry* e) {
  const uint64_t mine = reinterpret_cast<uintptr_t>(e)|e->name.hash>>48<<48;
  for (size_t i=e->name.hash;; ++i) {
    uint64_t s = 0;
    if (slots[i&mask].compare_exchange_strong(s,mine,std::memory_order_acq_rel,std::memory_order_acquire)) return;
    if (s>>48 == mine>>48 && entry(s)->name.hash == e->name.hash && std::ranges::equal(entry(s)->name.words,e->name.words)) return;
  }
}

// A path with a verb takes some 450 bytes, so the bytes run out before half the slots.
PathStore::PathStore(size_t bytes)
    : half_(bytes/2), slots_(std::bit_ceil(std::max(half_/128,size_t(64)))), now_(std::make_shared<Table>(slots_)),
      pool_(std::make_shared<ChunkPool>()), seen_(std::make_unique<std::atomic<U>[]>(kSeen)),
      strokes_(std::make_unique<Strokes>()) {}
PathStore::~PathStore() = default;

PathStore::Held PathStore::find(std::span<const PathName> names, std::span<const PathEntry*> found,
                                std::vector<U>& older) const {
  const Held in = [&] {
    std::lock_guard l(m_);
    return Held{now_,before_};
  }();
  const auto& [now, before] = in;
  for (size_t i=0; i<names.size(); ++i) {
    if (i+8 < names.size()) __builtin_prefetch(&now->slot(names[i+8].hash));
    if (i+4 < names.size()) soon(Table::entry(now->slot(names[i+4].hash).load(std::memory_order_acquire)),sizeof(PathEntry)+128);
    found[i] = now->find(names[i]);
    if (!found[i] && before && (found[i] = before->find(names[i]))) older.push_back(U(i));
  }
  return in;
}
bool PathStore::again(const PathName& name) const {
  // The geometry's hash leads a name's, so any of its bits will do.
  std::atomic<U>& at = seen_[name.hash%kSeen];
  const U mark = U(name.hash>>32)|1;
  if (at.load(std::memory_order_relaxed) == mark) return true;
  at.store(mark,std::memory_order_relaxed);
  return false;
}
void PathStore::keep(const Chunks& made) {
  for (const auto& chunk : made.all()) {
    if (chunk->size > half_ || chunk->entries.size() > slots_/2) continue;  // it would push out everything else
    std::shared_ptr<const Table> dropped;  // freed after the lock
    std::shared_ptr<Table> to;
    {
      std::lock_guard l(m_);
      if (now_->bytes+chunk->size > half_ || now_->count+chunk->entries.size() > slots_/2) {
        auto fresh = std::make_shared<Table>(slots_);
        dropped = std::exchange(before_,std::exchange(now_,std::move(fresh)));
      }
      to = now_;
      to->chunks.push_back(chunk);
      to->bytes += chunk->size;
      to->count += chunk->entries.size();
    }
    for (const PathEntry* e : chunk->entries) to->insert(e);
  }
}
size_t PathStore::bytes() const {
  std::lock_guard l(m_);
  return now_->bytes+(before_ ? before_->bytes : 0);
}
uint64_t PathStore::outlined() const { return strokes_->outlined.load(std::memory_order_relaxed); }

bool Outlining::mine(const PathName& name, U i) {
  if (!at_) return true;
  auto one = std::make_shared<PathStore::Strokes::One>();
  one->name = name.words;
  std::lock_guard l(at_->m);
  const auto [first, last] = at_->now.equal_range(name.hash);
  for (auto it=first; it!=last; ++it) {
    if (!std::ranges::equal(it->second->name,name.words)) continue;
    it->second->asked = true;
    others_.push_back({i,it->second});
    return false;
  }
  at_->now.emplace(name.hash,one);
  own_.emplace_back(name.hash,std::move(one));
  return true;
}
void Outlining::made(const PathEntry* e, std::shared_ptr<const void> in) {
  if (!at_) return;
  auto& one = *own_.back().second;
  one.entry = e;
  one.in = std::move(in);
  one.state.store(PathStore::Strokes::Made,std::memory_order_release);
  one.state.notify_all();
}
bool Outlining::Other::take() const {
  one->state.wait(PathStore::Strokes::Making,std::memory_order_acquire);
  return one->state.load(std::memory_order_acquire) == PathStore::Strokes::Made;
}
std::vector<const PathEntry*> Outlining::asked(const std::vector<std::shared_ptr<Chunk>>& in) const {
  std::vector<const PathEntry*> out;
  if (own_.empty()) return out;
  std::lock_guard l(at_->m);
  for (const auto& [hash, one] : own_)
    if (one->asked && std::ranges::any_of(in,[&](const auto& c) { return c == one->in; })) out.push_back(one->entry);
  return out;
}
void Outlining::end() {
  if (own_.empty()) return;
  {
    std::lock_guard l(at_->m);
    for (const auto& [hash, one] : own_) {
      const auto [first, last] = at_->now.equal_range(hash);
      at_->now.erase(std::find_if(first,last,[&](const auto& x) { return x.second == one; }));
    }
  }
  for (const auto& [hash, one] : own_) {
    if (one->state.load(std::memory_order_relaxed) != PathStore::Strokes::Making) continue;
    one->state.store(PathStore::Strokes::Left,std::memory_order_release);
    one->state.notify_all();
  }
  own_.clear();
}
}  // namespace palladion::render::coverage2d::bin
