#include "palladion/render/coverage2d/sweep.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>

#include "paths.h"
#include "seen.h"
#include "tiles.h"
#include "palladion/scene/compose.h"

namespace palladion::render::coverage2d::bin {
namespace {
constexpr U kMostWorkWords = 1u<<27, kMostCoverWords = 1u<<28, kMostLooks = 1u<<28;
constexpr double kMostMet = kMostNear/256;  // tiles that all pieces of a frame meet: each may come near every pixel there

const PathWords& path_of(std::span<const Path> paths, U offset) {
  const auto at = std::ranges::lower_bound(paths,offset,{},&Path::offset);
  if (at == paths.end() || at->offset != offset) throw std::logic_error("coverage2d: a draw's path is not in its step");
  return *at->words;
}
// Whether two paths have the same verbs of the same points, wherever those are. A stroke's side may take more chords in one
// than in the other: the kernel cuts it into the most of them at every time.
bool alike(const PathWords& a, const PathWords& b) {
  if (&a == &b) return true;
  if (a.words[1] != b.words[1] || a.words[0] != b.words[0] || (a.sides != 0) != (b.sides != 0)) return false;
  for (U v=0; v<a.words[0]; ++v) {
    const U *x = a.words.data()+G2_HEADER+v*G2_VERB_WORDS, *y = b.words.data()+G2_HEADER+v*G2_VERB_WORDS;
    const U kind = x[0]&G2_SIDE ? 255 : UINT32_MAX;
    if ((x[0]&kind) != (y[0]&kind) || x[1] != y[1] || x[2] != y[2]) return false;
  }
  return true;
}
// A packed path's outline where a map takes it, each contour closed.
scene::Path32 outline_of(const PathWords& path, const LastMap& map) {
  const auto w = path.words;
  scene::Path32 out;
  const auto point = [&](U i) {
    const Point p = map.apply({real(w[w[1]+2*i]),real(w[w[1]+2*i+1])});
    out.points.push_back({p.x,p.y});
  };
  U start = UINT32_MAX, at = UINT32_MAX;
  const auto close = [&] { if (start != UINT32_MAX) out.verbs.push_back(4); };
  for (U v=0; v<w[0]; ++v) {
    const U* verb = w.data()+G2_HEADER+v*G2_VERB_WORDS;
    if (verb[1] != at) {
      close();
      out.verbs.push_back(0);
      point(start = verb[1]);
    }
    if (verb[0]&G2_SIDE) {
      const Side side = side_of(path,map,verb);
      std::vector<Point> ends(side.chords-1);
      if (!ends.empty()) sides::sides_ends(side.curve,side.half,side.chords,ends.data());
      for (const Point& p : ends) out.verbs.push_back(1), out.points.push_back({p.x,p.y});
      out.verbs.push_back(1);
      point(at = verb[1]+1);
      continue;
    }
    if (verb[0] == 2 && verb[2] == start) {
      at = UINT32_MAX;
      continue;
    }
    out.verbs.push_back(uint8_t(verb[0]-1));
    for (U i=0; i+1<verb[0]; ++i) point(verb[2]+i);
    at = verb[2]+verb[0]-2;
  }
  close();
  return out;
}
constexpr LastMap kHere{1,0,0,1,{},{}};
// The draws of a part at its begin or its end, in the order of those in its middle, and their paths.
struct Pose {
  std::vector<Draw> draws;
  std::vector<Path> paths;
  U path_words = 0;
};

U shown_draws(const scene::OverlayStep& s) {
  return U(std::ranges::count_if(s.draws,[&](const scene::Draw2* d) { return scene::composed_shows(*d,s.header); }));
}
bool same_place(const Draw& a, const Draw& b) { return std::memcmp(&a.map,&b.map,sizeof a.map) == 0; }

// The least and the most that a value goes to on the curve through three.
struct Reach {
  float lo, hi;
  Reach(float a, float b, float c) {
    const float h = .5f*std::abs(c-a)+.5f*std::abs((a+c)-2*b);
    lo = b-h, hi = b+h;
  }
};

// One part with its draws' places at its begin and its end.
struct Placed {
  const Upload& mid;
  std::array<const Pose*,2> ends;
  std::array<const Draw*,3> draws(size_t d) const { return {ends[0] ? &ends[0]->draws[d] : &mid.draws[d],&mid.draws[d],ends[1] ? &ends[1]->draws[d] : &mid.draws[d]}; }
  std::array<const PathWords*,3> paths(size_t d) const {
    const auto of = draws(d);
    const PathWords* own = &path_of(mid.paths,of[1]->path);
    const auto at = [&](size_t e) {
      if (!ends[e]) return own;
      const PathWords* is = &path_of(ends[e]->paths,of[2*e]->path);
      return is == own || std::ranges::equal(is->words,own->words) ? own : is;
    };
    return {at(0),own,at(1)};
  }
};
bool moves(const std::array<const Draw*,3>& of, const std::array<const PathWords*,3>& paths) {
  for (const size_t k : {0,2}) if (!same_place(*of[k],*of[1]) || paths[k] != paths[1]) return true;
  return false;
}

// How many points of a path are places, and from which on they are those of its strokes' cubics.
std::pair<U,U> places(const PathWords& path) {
  const auto w = path.words;
  const U all = U(w.size()-w[1])/2;
  if (!path.sides) return {all,all};
  U first = all;
  for (U v=0; v<w[0]; ++v) if (const U* verb = w.data()+G2_HEADER+v*G2_VERB_WORDS; verb[0]&G2_SIDE) first = std::min(first,verb[2]&~G2_SIDE_BACK);
  return {all-w[w[1]-2],first};
}

// The tiles that a draw sweeps.
Rect swept_tiles(const std::array<const Draw*,3>& of, const std::array<const PathWords*,3>& paths, Rect frame, float tolerance) {
  if (!moves(of,paths)) return drawn_tiles(*of[1],*paths[1],frame);
  Box a;
  float mag = 0;
  for (const Draw* d : of) mag = std::max({mag,std::abs(d->map.at.x),std::abs(d->map.at.y)});
  const auto put = [&](Point p, Point q, Point r, float grow = 0) {
    const Reach x(p.x,q.x,r.x), y(p.y,q.y,r.y);
    a.point({x.lo-grow,y.lo-grow}), a.point({x.hi+grow,y.hi+grow});
  };
  if (paths[0] == paths[1] && paths[2] == paths[1]) {
    const auto w = paths[1]->words;
    for (const U i : {2,4}) for (const U j : {3,5}) {
      const Point p{real(w[i]),real(w[j])};
      put(of[0]->map.apply(p),of[1]->map.apply(p),of[2]->map.apply(p));
    }
  } else {
    const auto point = [&](size_t k, U i) {
      const auto w = paths[k]->words;
      return of[k]->map.apply({real(w[w[1]+2*i]),real(w[w[1]+2*i+1])});
    };
    const auto [n,curves] = places(*paths[1]);
    // What is cut from a side lies half the width off its cubic and no farther than this from there. The weights of three places
    // on the way through them come to 5/4 at most, by their sizes.
    float beside = 0;
    if (paths[1]->sides)
      for (size_t k=0; k<3; ++k) {
        const auto w = paths[k]->words;
        const float scale = sides::sides_scale(of[k]->map.a,of[k]->map.b);
        beside = std::max(beside,1.25f*(real(w[w[1]-1])*scale+tolerance+2*paths[k]->rounding()*scale));
      }
    for (U i=0; i<n; ++i) put(point(0,i),point(1,i),point(2,i),i < curves ? 0 : beside);
  }
  mag = std::max(mag,a.mag());
  return tiles(a,1+mag*0x1p-16f,frame);
}
// About how many tiles the pieces of a draw meet, by some of its verbs.
double met_tiles(const std::array<const Draw*,3>& of, const std::array<const PathWords*,3>& paths, float right, float bottom) {
  const auto own = paths[1]->words;
  const U n = own[0], each = n/256+1;
  double met = 0;
  for (U v=0; v<n; v+=each) {
    const U* verb = own.data()+G2_HEADER+v*G2_VERB_WORDS;
    const U from = verb[1], to = verb[0]&G2_SIDE ? verb[1]+1 : verb[2]+verb[0]-2;
    std::array<std::array<Point,2>,3> at;
    for (size_t k=0; k<3; ++k) {
      const auto w = paths[k]->words;
      for (const size_t e : {0,1}) {
        const U i = w[1]+2*(e ? to : from);
        const Point p = of[k]->map.apply({real(w[i]),real(w[i+1])});
        at[k][e] = {std::clamp(p.x,-16.f,right+16),std::clamp(p.y,-16.f,bottom+16)};
      }
    }
    const float dx = at[1][1].x-at[1][0].x, dy = at[1][1].y-at[1][0].y;
    float across = 0, way = 0;
    for (const size_t e : {0,1}) {
      const float wx = at[2][e].x-at[0][e].x, wy = at[2][e].y-at[0][e].y;
      across = std::max(across,std::abs(dx*wy-dy*wx)), way = std::max(way,std::abs(wx)+std::abs(wy));
    }
    met += 1+double(across)/256+double(std::abs(dx)+std::abs(dy)+way)/16;
  }
  return met*each;
}
}  // namespace

SweptSize lay_sweep(std::span<U> c, const Upload& u, const Rooms& rooms) {
  const Bounds& b = u.bounds;
  const auto room = [&](Room r) { return rooms[size_t(r)]; };
  const U nt = c[C_TX]*c[C_TY], nd = c[C_ND];
  U work = 0;
  const auto region = [&](U r, U n, U stride) {
    c[C_REG+2*r] = work;
    c[C_REG+2*r+1] = n;
    work = plus(work,(times(n,stride)+3u)&~3u);  // pieces are read four words at a time
  };
  region(R_DRAWX,nd,G2_DX_WORDS);
  region(R_PT,b.path_tiles,G2_PT_WORDS);
  region(R_SEGT,room(Room::Segments),1);
  region(R_ENT,b.path_tiles,G2_ENT_WORDS);
  region(R_TCNT,nt,1); region(R_TOFF,nt+1,1); region(R_TLIST,nt,1); region(R_DENSE,3,1); region(R_CHORD,room(Room::Chords),G2_CHORD_WORDS);
  region(R_STEPS,b.step_words,1); region(R_HELD,b.held,G2_HELD_WORDS); region(R_COVERS,room(Room::Covers),G2_COVER_WORDS);
  region(R_ARGS,9,1); region(R_ROOM,0,1); region(R_PIECES,room(Room::Pieces),G2_PIECE_WORDS);
  U* p = c.data()+C_PROMISE;
  std::fill_n(p,B_COUNT,UINT32_MAX);  // but for these nothing is proven, and what a pass takes is held against its room
  p[B_POINTS] = 4*nd, p[B_CLEARED] = 2*b.path_tiles+nt;
  p[B_VERBS] = b.verbs, p[B_TILES] = b.path_tiles, p[B_ROWS] = b.rows;
  p[B_ENTRIES] = p[B_ENTRY_CURSOR] = b.path_tiles;
  p[B_MAX_ENT] = G2_MAX_ENT;
  p[B_LIVE] = nt;
  p[B_STEP_WORDS] = b.step_words, p[B_HELD] = b.held;
  for (size_t k=0; k<kRooms.size(); ++k) p[kRooms[k]] = rooms[k];
  p[B_SEG_CURSOR] = room(Room::Segments);
  p[B_ROUGH] = 1;
  U cover = V_FIRST;
  const auto part = [&](U which, U words) {
    c[C_COVER+which] = cover;
    cover = plus(cover,words);
  };
  part(V_LISTS,0);
  part(V_RAW,times(SW_RAW_WORDS,room(Room::Covers)));
  part(V_PIXELS,room(Room::Near));
  part(V_HEADS,0), part(V_CHUNKS,0);
  return {work,cover,plus(room(Room::Looks),room(Room::DrawnLooks))};
}

static Swept refused(std::string why) {
  Swept out;
  out.refusal = std::move(why);
  return out;
}

Swept sweep(const scene::FrameDescription& frame, std::span<const scene::OverlayPart> parts, int width, int height, const CpuResources& resources,
            float tolerance, PathStore* kept, SoftStore* soft, const ResidentPlaces* resident) try {
  Swept out;
  if (parts.empty()) return out;
  const bool above = parts[0].pose[1]->above;
  scene::FrameDescription of = frame;
  of.overlay.clear();
  for (const auto& p : parts) of.overlay.push_back(p.pose[1]->base ? p.pose[1] : scene::with_base(p.pose[1],frame.view->background));
  std::vector<U> shown;
  for (size_t p=0; p<parts.size(); ++p) {
    Swept::Part& part = out.parts.emplace_back();
    part.upload = build(of,p,width,height,resources,tolerance,kept,true,soft,resident,nullptr,true,{},above,See::Never,false);
    if (!part.upload) return refused(part.upload.refusal);
    shown.push_back(shown_draws(*of.overlay[p]));
  }
  // The outlines at the parts' borders, each made once.
  std::map<const scene::OverlayStep*,std::pair<Upload,U>> outlines;
  const auto at = [&](const std::shared_ptr<const scene::OverlayStep>& pose) -> const std::pair<Upload,U>& {
    auto [it,fresh] = outlines.try_emplace(pose.get());
    if (fresh) {
      scene::FrameDescription one = frame;
      one.overlay = {pose};
      it->second = {outlines_of(one,0,width,height,resources,tolerance,kept),shown_draws(*pose)};
      if (!it->second.first) throw Refused{"P0 paths"};
    }
    return it->second;
  };
  const scene::Vec2 picture{float(width),float(height)};
  auto cuts = std::make_shared<Chunks>();  // the outlines that are cut anew
  std::vector<std::array<std::shared_ptr<Pose>,2>> ends(parts.size());
  for (size_t p=0; p<parts.size(); ++p) {
    Upload& mid = out.parts[p].upload;
    // A border that two parts share, whose draws lie there in the same way, is one.
    std::array<bool,2> any{};
    for (const size_t e : {0,1}) {
      if (parts[p].pose[2*e] == parts[p].pose[1]) continue;
      const auto& [there,count] = at(parts[p].pose[2*e]);
      if (count != shown[p]) continue;  // it shows other things: what moves there isn't known
      auto pose = std::make_shared<Pose>();
      pose->draws = mid.draws;
      pose->paths = there.paths, pose->path_words = there.path_words;
      out.held.insert(out.held.end(),there.held.begin(),there.held.end());
      std::map<U,U> held;  // paths of the middle that go along
      for (size_t d=0, i=0; d<mid.draws.size(); ++d) {
        Draw& to = pose->draws[d];
        while (i < there.draws.size() && there.draws[i].original < mid.draws[d].original) ++i;
        const Draw* is = i < there.draws.size() && there.draws[i].original == mid.draws[d].original && there.draws[i].paint.entity == mid.draws[d].paint.entity ? &there.draws[i] : nullptr;
        if (is) {
          to.path = is->path, to.map = is->map;
          any[e] = any[e] || !same_place(to,mid.draws[d]) || !std::ranges::equal(path_of(there.paths,is->path).words,path_of(mid.paths,mid.draws[d].path).words);
          continue;
        }
        const auto [known,fresh] = held.try_emplace(mid.draws[d].path,pose->path_words);
        if (fresh) {
          const PathWords& words = path_of(mid.paths,mid.draws[d].path);
          pose->paths.push_back({&words,known->second});
          pose->path_words = plus(pose->path_words,U(words.words.size()));
        }
        to.path = known->second;
      }
      ends[p][e] = std::move(pose);
    }
    // One draw's outline has the same verbs all the while, or it is cut into lines by its length, or it stays where it is.
    for (size_t d=0; d<mid.draws.size() && (ends[p][0] || ends[p][1]); ++d) {
      const Placed placed{mid,{ends[p][0].get(),ends[p][1].get()}};
      const auto of_ = placed.draws(d);
      const auto paths = placed.paths(d);
      if (alike(*paths[0],*paths[1]) && alike(*paths[2],*paths[1])) continue;
      const std::array<scene::Path32,3> were{outline_of(*paths[0],of_[0]->map),outline_of(*paths[1],of_[1]->map),outline_of(*paths[2],of_[2]->map)};
      const auto cut = scene::cut_alike(were,picture,parts[p].pose[1]->draws[mid.draws[d].original]->stroke.has_value());
      std::array<const PathWords*,3> now{};
      if (cut) {
        static constexpr std::array<U,1> kNoName{};
        for (size_t k=0; k<3; ++k) now[k] = &cuts->pack({0,kNoName},(*cut)[k])->path;
      }
      const auto put = [&](auto& in, Draw& draw, const PathWords* words, const LastMap& map) {
        draw.path = in.path_words, draw.map = map;
        in.paths.push_back({words,in.path_words});
        in.path_words = plus(in.path_words,U(words->words.size()));
      };
      const bool fits = cut && alike(*now[0],*now[1]) && alike(*now[2],*now[1]);
      const LastMap map = mid.draws[d].map;
      if (fits) {
        put(mid,mid.draws[d],now[1],kHere);
        mid.bounds.chords = plus(mid.bounds.chords,now[1]->words[0]);
      }
      for (const size_t e : {0,1})
        if (ends[p][e]) put(*ends[p][e],ends[p][e]->draws[d],fits ? now[2*e] : paths[1],fits ? kHere : map);
    }
    for (const size_t e : {0,1}) if (!any[e]) ends[p][e] = nullptr;
  }
  out.held.push_back(cuts);

  // What every part sweeps, and with that the tiles where nothing moves in the frame, which its first part draws alone.
  const Upload& first = out.parts[0].upload;
  const int R = int(first.constants[C_TX]), B = int(first.constants[C_TY]);
  const Rect whole{0,0,R,B};
  const size_t nt = size_t(R)*size_t(B);
  std::vector<uint8_t> moving(nt);
  std::vector<std::vector<Rect>> boxes(out.parts.size());
  const auto mark = [&](const Rect& r) { for (int y=r.y; y<r.b; ++y) std::fill_n(moving.begin()+ptrdiff_t(size_t(y)*size_t(R)+size_t(r.x)),r.width(),uint8_t(1)); };
  bool all_move = false;
  double met = 0;
  const auto groups_of_ = [](const Upload& u) {  // the levels' ends, by draw its groups, and the groups
    const U begin = u.constants[C_ENDS]-U(u.draws.size())*G2_DRAW_WORDS;
    const U end = u.constants[C_GROUPS]-U(u.draws.size())*G2_DRAW_WORDS;
    return std::span(u.tables).subspan(begin,end-begin);
  };
  for (size_t p=0; p<out.parts.size(); ++p) {
    const Upload& u = out.parts[p].upload;
    const Placed placed{u,{ends[p][0].get(),ends[p][1].get()}};
    const bool same_draws = u.draws.size() == first.draws.size(), same_tables = same_draws && u.tables == first.tables;
    all_move = all_move || !same_draws || !std::ranges::equal(groups_of_(u),groups_of_(first));
    for (size_t d=0; d<u.draws.size(); ++d) {
      const auto of_ = placed.draws(d);
      const auto paths = placed.paths(d);
      const Rect box = swept_tiles(of_,paths,whole,tolerance);
      boxes[p].push_back(box);
      if (box.size() && moves(of_,paths)) met += met_tiles(of_,paths,float(width),float(height));
      if (all_move) continue;
      const Draw &a = u.draws[d], &b = first.draws[d];
      const bool solid = (a.flags&G2_GRADIENT) == 0 && (a.flags&G2_TILED) == 0;
      const bool same = same_place(a,b) && a.flags == b.flags && a.original == b.original && std::memcmp(&a.paint,&b.paint,sizeof a.paint) == 0 &&
                        std::ranges::equal(path_of(u.paths,a.path).words,path_of(first.paths,b.path).words) && (solid || same_tables);
      if (moves(of_,paths) || !same) mark(box), mark(boxes[0].size() > d ? boxes[0][d] : box);
    }
  }
  if (met > kMostMet) return refused("P5 pieces");
  if (few_looks(U(nt),U(out.parts.size())) == 0) return refused("P5 looks");
  if (all_move) std::ranges::fill(moving,uint8_t(1));
  out.still = U(std::ranges::count(moving,0));
  if (out.still == nt) return {};
  std::vector<U> still((nt+31)/32);
  for (size_t t=0; t<nt; ++t) if (!moving[t]) still[t/32] |= 1u<<(t%32);

  for (size_t p=0; p<out.parts.size(); ++p) {
    Upload& u = out.parts[p].upload;
    Bounds& b = u.bounds;
    const U nd = U(u.draws.size());
    Bounds now;
    now.chords = b.chords, now.verbs = 0;
    std::vector<int64_t> counts((size_t(R)+1)*(size_t(B)+1));
    while (u.tables.size()%4) u.tables.push_back(0);
    const auto word = [&] { return nd*G2_DRAW_WORDS+U(u.tables.size()); };
    // The pictures' places follow the tables, whose words the paints' rows don't name by where they end.
    u.constants[C_SWEPT] = word();
    for (U d=0; d<nd; ++d) {
      const Rect& r = boxes[p][d];
      const U n = r.size();
      u.tables.push_back(n ? U(r.x)|U(r.y)<<16 : 0);
      u.tables.push_back(n ? r.width()|r.height()<<16 : 0);
      if (!n) continue;
      add(now.path_tiles,n,"P1 path tiles");
      add(now.rows,r.height(),"P1 rows");
      add(now.verbs,path_of(u.paths,u.draws[d].path).words[0],"P1 verbs");
      const size_t W = size_t(R)+1;
      counts[size_t(r.y)*W+size_t(r.x)] += 1, counts[size_t(r.y)*W+size_t(r.r)] -= 1;
      counts[size_t(r.b)*W+size_t(r.x)] -= 1, counts[size_t(r.b)*W+size_t(r.r)] += 1;
    }
    u.constants[C_STILL] = word();
    u.tables.insert(u.tables.end(),still.begin(),still.end());
    while (word()%4) u.tables.push_back(0);
    u.constants[C_PART] = U(p), u.constants[C_MOST_LOOKS] = SW_MOST_LOOKS/U(out.parts.size());
    const size_t W = size_t(R)+1;
    for (int y=0; y<B; ++y) {
      int64_t run = 0;
      for (int x=0; x<R; ++x) {
        run += counts[size_t(y)*W+size_t(x)];
        const int64_t n = run+(y ? counts[size_t(y-1)*W+size_t(x)] : 0);
        counts[size_t(y)*W+size_t(x)] = n;
        if (n > G2_MAX_ENT) throw Refused{"P6 entries"};
        now.max_entries = std::max(now.max_entries,U(n));
      }
    }
    // The borders of its groups, three a tile at most. Each of them holds a draw, and an outer one comes before those in it.
    U borders = 0;
    {
      const auto table = [&](U c) { return u.tables.data()+(u.constants[c]-nd*G2_DRAW_WORDS); };
      const U *of_draw = table(C_GROUP_OF), *groups = table(C_GROUPS);
      U n = 0;
      for (U d=0; d<nd; ++d) if (of_draw[2*d] != kNoGroup) n = std::max(n,of_draw[2*d]+1);
      for (U g=0; g<n; ++g) {
        const U* it = groups+G2_GROUP_WORDS*g;
        if (!(it[4]&GROUP_ISOLATED)) continue;
        Rect all{R,B,0,0};
        for (U d=it[0]; d<it[1]; ++d) if (const Rect& r = boxes[p][d]; r.size()) all = {std::min(all.x,r.x),std::min(all.y,r.y),std::max(all.r,r.r),std::max(all.b,r.b)};
        borders = plus(borders,times(3,all.size()));
      }
    }
    now.held = U(nt);
    now.step_words = plus(plus(times(5,now.path_tiles),borders),times(G2_SWEEP_STEPS,U(nt)));
    now.scan_blocks[0] = b.scan_blocks[0], now.scan_blocks[1] = b.scan_blocks[1];
    now.incidences = b.incidences, now.covers = b.covers, now.edged = b.edged, now.edge_pixels = b.edge_pixels;
    now.report_words = std::max(K_HARD+3,SW_MANY_ARGS+8);
    // Guesses: what goes on through the outline's length in the middle, and by how much more the way adds.
    const U edges = U(std::min<uint64_t>(b.edged,now.path_tiles));
    Rooms& r = out.parts[p].first;
    r[size_t(Room::Chords)] = r[size_t(Room::Pieces)] = plus(now.verbs,plus(times(5,b.chords)/4,1024));
    r[size_t(Room::Segments)] = plus(times(3,b.incidences),4096);
    r[size_t(Room::Covers)] = std::min(plus(times(2,edges),1024),plus(now.path_tiles,1));
    r[size_t(Room::Near)] = plus(times(1024/std::max(U(out.parts.size()),4u),edges),65536);
    const U tiles_ = p ? U(nt)-out.still : U(nt);
    const bool drawn = std::ranges::any_of(u.draws,[](const Draw& d) { return (d.flags&(G2_PAINTED|G2_GROUPED)) != 0; });
    r[size_t(Room::Looks)] = plus(times(1024/U(out.parts.size()),tiles_),65536);
    r[size_t(Room::DrawnLooks)] = drawn ? r[size_t(Room::Looks)] : 4096;
    const auto axis = [](U n, const char* why) {
      if (n > 65535*64) throw Refused{why};
      return std::max(1u,(n+63)/64);
    };
    now.groups = {axis(std::max({nd,U(nt),now.path_tiles}),"P0 groups"),1,axis(now.verbs,"P2 groups"),0,axis(now.rows,"P3 groups"),1,0};
    b = now;
    std::array<U,C_WORDS> trial = u.constants;
    const SweptSize size = lay_sweep(trial,u,r);
    if (size.work > kMostWorkWords) throw Refused{"P5 work"};
    if (size.cover > kMostCoverWords || size.looks > kMostLooks) throw Refused{"P5 cover"};
  }
  // Each path once, and a border that two parts show alike too.
  std::map<const PathWords*,U> offsets;
  const auto place = [&](Draw& d, const PathWords* words) {
    const auto [at_,fresh] = offsets.try_emplace(words,out.path_words);
    if (fresh) {
      out.paths.push_back({words,at_->second});
      add(out.path_words,U(words->words.size()),"P0 path offsets");
    }
    d.path = at_->second;
  };
  for (size_t p=0; p<out.parts.size(); ++p) {
    Upload& u = out.parts[p].upload;
    const Placed placed{u,{ends[p][0].get(),ends[p][1].get()}};
    std::vector<std::array<const PathWords*,3>> paths;
    for (size_t d=0; d<u.draws.size(); ++d) paths.push_back(placed.paths(d));
    for (size_t d=0; d<u.draws.size(); ++d) place(u.draws[d],paths[d][1]);
    for (const size_t e : {0,1}) {
      if (!ends[p][e]) continue;
      auto draws = std::make_shared<std::vector<Draw>>(std::move(ends[p][e]->draws));
      for (size_t d=0; d<draws->size(); ++d) place((*draws)[d],paths[d][2*e]);
      const auto& before = !e && p ? out.parts[p-1].ends[1] : nullptr;
      const auto alike_ = [](const Draw& a, const Draw& b) { return a.path == b.path && same_place(a,b); };
      out.parts[p].ends[e] = before && std::ranges::equal(*before,*draws,alike_) ? before : std::move(draws);
    }
    out.held.insert(out.held.end(),u.held.begin(),u.held.end());
    u.paths.clear(), u.path_words = 0, u.held.clear();
  }
  return out;
} catch (const Refused& failure) {
  return refused(failure.why);
}
}  // namespace palladion::render::coverage2d::bin
