#include "paths.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <mutex>
#include <new>
#include <shared_mutex>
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

// Eight curves in one, as lane `j` of `to`; `all` of them are there.
typedef float F8 __attribute__((vector_size(32)));
typedef int32_t I8 __attribute__((vector_size(32)));
void group(const PathWords::Curves& c, size_t all, bool lines, PathWords::Groups& to, size_t j, PathWords& path) {
  F8 x[4], y[4];
  std::memcpy(x,c.x,sizeof x);
  std::memcpy(y,c.y,sizeof y);
  const auto least = [](F8 a, F8 b) { return b < a ? b : a; };
  const auto most = [](F8 a, F8 b) { return a < b ? b : a; };
  // Of a line the last points are all one.
  F8 x0 = least(x[0],x[1]), x1 = most(x[0],x[1]), y0 = least(y[0],y[1]), y1 = most(y[0],y[1]);
  if (!lines) {
    x0 = least(x0,least(x[2],x[3])); x1 = most(x1,most(x[2],x[3]));
    y0 = least(y0,least(y[2],y[3])); y1 = most(y1,most(y[2],y[3]));
  }
  const F8 across = (x1-x0)*(x1-x0)+(y1-y0)*(y1-y0);
  const auto way = [](F8 a, F8 b) { return a < b ? b-a : a-b; };
  F8 dx = way(x[0],x[1]), dy = way(y[0],y[1]);
  if (!lines) {
    dx += way(x[1],x[2])+way(x[2],x[3]);
    dy += way(y[1],y[2])+way(y[2],y[3]);
  }
  float gone_x = 0, gone_y = 0;
  float bx0=1e30f, by0=1e30f, bx1=-1e30f, by1=-1e30f, reach=0, bent=0, sum=0, largest=0, roots=0;
  for (size_t i=0; i<all; ++i) {
    bx0 = std::min(bx0,x0[i]); bx1 = std::max(bx1,x1[i]);
    by0 = std::min(by0,y0[i]); by1 = std::max(by1,y1[i]);
    reach = std::max(reach,across[i]);
    gone_x += dx[i]; gone_y += dy[i];
  }
  path.across += gone_x; path.down += gone_y;
  if (!lines) {
    const F8 ax = x[0]-2*x[1]+x[2], ay = y[0]-2*y[1]+y[2], bx = x[1]-2*x[2]+x[3], by = y[1]-2*y[2]+y[3];
    const F8 first = ax*ax+ay*ay, second = bx*bx+by*by;
    for (size_t i=0; i<all; ++i) {
      if (c.lines[i]) continue;
      const float d = std::sqrt(c.quads[i] ? first[i]*(1/16.f) : std::max(first[i],second[i])*(9/16.f));
      ++bent; sum += d; largest = std::max(largest,d); roots += std::sqrt(d);
    }
  }
  constexpr float up = 1+0x1p-20f;
  to.x[j] = .5f*bx0+.5f*bx1;
  to.y[j] = .5f*by0+.5f*by1;
  to.w[j] = std::max(bx1-to.x[j],to.x[j]-bx0)*up;
  to.h[j] = std::max(by1-to.y[j],to.y[j]-by0)*up;
  to.reach[j] = std::sqrt(reach)*up;
  to.count[j] = float(all); to.bent[j] = bent; to.sum[j] = sum; to.most[j] = largest; to.roots[j] = roots;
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
    c.lines[i] = c.quads[i] = 0;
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
    chunks_.push_back(std::make_shared<Chunk>(std::max(next_,most)));
    next_ = std::min(2*next_,size_t(1)<<18);
  }
  Chunk& in = *chunks_.back();
  auto* entry = new (in.at) PathEntry;
  U* at = reinterpret_cast<U*>(in.at+sizeof(PathEntry));
  std::ranges::copy(name.words,at);
  entry->name = {name.hash,{at,name.words.size()}};
  return {&in,entry,at+name.words.size(),nullptr,most};
}
// The words are written; the groups after them.
const PathEntry* Chunks::finish(Layout& l, size_t verbs) {
  const auto aligned = [](std::byte* at) { return at+(-reinterpret_cast<uintptr_t>(at)&(kAlign-1)); };
  const size_t blocks = (verbs+N-1)/N, groups = (blocks+N-1)/N;
  auto* over = reinterpret_cast<PathWords::Groups*>(aligned(reinterpret_cast<std::byte*>(l.points)));
  PathWords& p = l.entry->path;
  p.words = {l.words,l.points};
  p.groups = {over,groups};
  U end = UINT32_MAX;  // the last verb's
  for (const U* v = l.words+G2_HEADER; v != l.words+G2_HEADER+G2_VERB_WORDS*verbs; v+=G2_VERB_WORDS) {
    p.lines += v[1] != end;
    end = v[2]+v[0]-2;
  }
  for (size_t g=0; g<blocks; ++g) {
    if (g%N == 0) new (over+g/N) PathWords::Groups;
    PathWords::Curves c;
    const bool lines = p.curves(g,c);
    group(c,std::min(N,verbs-N*g),lines,over[g/N],g%N,p);
  }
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
  U start=0, cur=0, at=0;
  const auto verb = [&](U points, U from, U to) {
    w[0] = points; w[1] = from; w[2] = to;
    w += G2_VERB_WORDS;
  };
  const auto close = [&] {
    if (cur != start) verb(2,cur,start);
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
  return finish(l,verbs);
}
const PathEntry* Chunks::pack(const PathName& name, const curve::Contours& src) {
  const size_t n = src.points.size();
  if (n > (UINT32_MAX-G2_HEADER)/8) throw Refused{"P0 path offsets"};
  Layout l = begin(name,n,n);
  U* w = l.words+G2_HEADER;
  U i = 0;
  for (U end : src.ends) {
    const U start = i;
    for (; i<end; ++i, w+=G2_VERB_WORDS) {
      w[0] = 2; w[1] = i; w[2] = i+1;
    }
    w[-1] = start;
  }
  l.words[0] = U(n);
  l.words[1] = U(w-l.words);
  put_points(src.points.data(),n,w,l.words+2);
  l.points = w+2*n;
  return finish(l,n);
}
const PathEntry* Chunks::copy(const PathEntry& e) {
  const auto& p = e.path;
  Layout l = begin(e.name,p.words[0],(p.words.size()-p.words[1])/2);
  l.points = std::ranges::copy(p.words,l.words).out;
  return finish(l,p.words[0]);
}

// -------------------------------------------------------------------- store
const PathEntry* PathStore::Table::find(const PathName& name) const {
  const size_t mask = slots.size()-1;
  for (size_t i=name.hash&mask;; i=(i+1)&mask) {
    const Slot& s = slots[i];
    if (!s.entry || (s.hash == name.hash && std::ranges::equal(s.entry->name.words,name.words))) return s.entry;
  }
}
bool PathStore::Table::insert(const PathEntry* e) {
  if (find(e->name)) return false;
  const auto place = [](std::vector<Slot>& in, const Slot& s) {
    size_t i = s.hash&(in.size()-1);
    while (in[i].entry) i = (i+1)&(in.size()-1);
    in[i] = s;
  };
  if (++count > slots.size()/2) {
    std::vector<Slot> more(4*slots.size());
    for (const Slot& s : slots) if (s.entry) place(more,s);
    slots = std::move(more);
  }
  place(slots,{e->name.hash,e});
  return true;
}

PathStore::PathStore(size_t bytes) : half_(bytes/2), now_(std::make_shared<Table>()) {}
PathStore::~PathStore() = default;

PathStore::Held PathStore::find(std::span<const PathName> names, std::span<const PathEntry*> found,
                                std::vector<U>& older) const {
  std::shared_lock l(m_);
  const auto slot = [&](const PathName& n) -> const Table::Slot& { return now_->slots[n.hash&(now_->slots.size()-1)]; };
  for (size_t i=0; i<names.size(); ++i) {
    if (i+8 < names.size()) __builtin_prefetch(&slot(names[i+8]));
    if (i+4 < names.size()) soon(slot(names[i+4]).entry,sizeof(PathEntry)+128);
    found[i] = now_->find(names[i]);
    if (!found[i] && before_ && (found[i] = before_->find(names[i]))) older.push_back(U(i));
  }
  return {now_,before_};
}
void PathStore::keep(const Chunks& made) {
  for (const auto& chunk : made.all()) {
    if (chunk->size > half_) continue;  // it would push out everything else
    std::shared_ptr<const Table> dropped;  // freed after the lock
    std::unique_lock l(m_);
    if (now_->bytes+chunk->size > half_) {
      dropped = std::exchange(before_,now_);
      now_ = std::make_shared<Table>();
    }
    bool any = false;
    for (const PathEntry* e : chunk->entries) any |= now_->insert(e);
    if (!any) continue;  // another worker made the same
    now_->bytes += chunk->size;
    now_->chunks.push_back(chunk);
  }
}
size_t PathStore::bytes() const {
  std::shared_lock l(m_);
  return now_->bytes+(before_ ? before_->bytes : 0);
}
}  // namespace palladion::render::coverage2d::bin
