#include "seen.h"

#include <array>

#include "denorm.h"

namespace palladion::render::coverage2d::bin {
namespace {
// The extent of n points and of their differences.
Measured extent(const Point* q, int n) {
  Measured m;
  m.x0 = std::min(q[0].x,q[1].x), m.x1 = std::max(q[0].x,q[1].x);
  m.y0 = std::min(q[0].y,q[1].y), m.y1 = std::max(q[0].y,q[1].y);
  m.dx0 = m.dx1 = q[1].x-q[0].x, m.dy0 = m.dy1 = q[1].y-q[0].y;
  for (int i=2; i<n; ++i) {
    m.x0 = std::min(m.x0,q[i].x); m.x1 = std::max(m.x1,q[i].x);
    m.y0 = std::min(m.y0,q[i].y); m.y1 = std::max(m.y1,q[i].y);
    const float dx = q[i].x-q[i-1].x, dy = q[i].y-q[i-1].y;
    m.dx0 = std::min(m.dx0,dx); m.dx1 = std::max(m.dx1,dx);
    m.dy0 = std::min(m.dy0,dy); m.dy1 = std::max(m.dy1,dy);
  }
  m.chords = m.least = 1, m.depth = 0;
  return m;
}
float largest(const Measured& m) { return std::max({std::abs(m.x0),std::abs(m.y0),std::abs(m.x1),std::abs(m.y1)}); }
// The rest, by how far the kernel's rounding can move an end.
void clipped(Measured& m, int n, float err, float mag, const View& v) {
  m.margin = err+0x1p-9f+0x1p-22f*mag;  // the snap, and this code's own rounding
  m.longest = float(n-1)*std::max({-m.dx0,m.dx1,-m.dy0,m.dy1})/float(m.least);
  if (m.x0-err < v.outer.x0 || m.y0-err < v.outer.y0 || m.x1+err > v.outer.x1 || m.y1+err > v.outer.y1) {
    // Every split straddles one of the four outer-band planes AND
    // spans the gap to the inner band. Along a coordinate a dyadic
    // partition is monotone: <=4 splits at any depth. Reserve 1/8 px
    // per halving for midpoint rounding at <=2^20 px.
    if (!(mag+err <= 0x1p20f)) throw Refused{"P2 clip range"};
    double length = double(m.longest)+2*err+.25;
    while (length >= v.band-1) {
      if (++m.depth > G2_CLIP_DEPTH) throw Refused{"P2 clip depth"};
      length = length*.5+.125;
    }
  }
}
}  // namespace

Side side_of(const PathWords& path, const LastMap& m, const U* v) {
  const U* points = path.words.data()+path.words[1];
  const auto point = [&](U i) { return m.apply({real(points[2*i]),real(points[2*i+1])}); };
  Side s;
  const U c = v[2]&~G2_SIDE_BACK, back = v[2]&G2_SIDE_BACK, depth = G2_SIDE_DEPTH(v[0]), index = G2_SIDE_INDEX(v[0]);
  sides::SidesCurve whole;
  Point at = whole.from = point(c+(back ? 3 : 0));
  s.whole = std::max(std::abs(at.x),std::abs(at.y));
  for (U k=1; k<4; ++k) {
    const Point to = point(c+(back ? 3-k : k));
    whole.leg[k-1] = {to.x-at.x,to.y-at.y};
    at = to, s.whole = std::max({s.whole,std::abs(at.x),std::abs(at.y)});
  }
  if (!depth) s.whole = 0;
  s.curve = sides::sides_part(whole,depth,back ? (1u<<depth)-1-index : index);
  s.from = point(v[1]), s.to = point(v[1]+1);
  const float scale = sides::sides_scale(m.a,m.b);
  s.half = real(points[-1])*scale;
  s.chords = G2_SIDE_CHORDS(v[0]);
  s.ends = path.rounding()*scale;
  return s;
}
Measured measure(const Side& s, const View& v) {
  Point q[4]{s.curve.from};
  for (int k=0; k<3; ++k) q[k+1] = {q[k].x+s.curve.leg[k].x,q[k].y+s.curve.leg[k].y};
  Measured m = extent(q,4);
  m.away = sides::sides_away(s.curve,s.half,v.view.x0,v.view.y0,v.view.x1,v.view.y1);
  if (m.away) return m;
  // As in paths.cpp's group_lanes: how far the tangent turns in a step, by the legs' largest difference and the least way
  // that one of them goes. An inner end lies off the side by less than the tolerance, and the first and the last as they
  // were rounded.
  const Point* leg = s.curve.leg;
  const float wx = leg[0].x+leg[1].x+leg[2].x, wy = leg[0].y+leg[1].y+leg[2].y;
  float least = 1e30f, d = 0;
  for (int k=0; k<3; ++k) least = std::min(least,leg[k].x*wx+leg[k].y*wy);
  for (int k=0; k<2; ++k) {
    const float x = leg[k+1].x-leg[k].x, y = leg[k+1].y-leg[k].y;
    d = std::max(d,x*x+y*y);
  }
  const float turn = least > 0 ? std::min(std::sqrt(d*(wx*wx+wy*wy))/least,2.f)*(1+0x1p-10f) : 2, loose = v.tol+s.ends, grow = s.half+loose;
  const float more = (2*s.half*turn+2*loose*float(s.chords))*(1/3.f);
  m.dx0 -= more, m.dy0 -= more, m.dx1 += more, m.dy1 += more;
  m.x0 -= grow, m.y0 -= grow, m.x1 += grow, m.y1 += grow;
  m.chords = m.least = s.chords;
  const float mag = largest(m);
  clipped(m,4,0x1p-16f*mag+.001f+0x1p-20f*s.whole,mag,v);
  return m;
}
Measured measure(const Point* q, int n, const View& v) {
  Measured m = extent(q,n);
  m.away = n > 2 && (m.x1 < v.view.x0 || m.x0 > v.view.x1 || m.y1 < v.view.y0 || m.y0 > v.view.y1);
  if (m.away) return m;
  const float mag = largest(m);
  // A chord's end has positive weights in the control points and fewer
  // than 32 rounded operations, including the weights. 2^-16 covers their
  // absolute error relative to the largest control coordinate. A
  // midpoint stays in the hull. The snap moves an end by 2^-11 at most.
  float err = 0;
  if (n > 2) {
    err = 0x1p-16f*mag+.001f;
    auto second = [&](int i) {
      const float x = q[i].x-2*q[i+1].x+q[i+2].x, y = q[i].y-2*q[i+1].y+q[i+2].y;
      return x*x+y*y;
    };
    const float d = std::sqrt(n == 3 ? second(0)*(1/16.f) : std::max(second(0),second(1))*(9/16.f));
    // curve_steps takes the ceiling of this root. The kernel's arithmetic
    // and the direction it takes the points in move d by less than `off`;
    // the factors are for the roots and the division.
    const float off = 0x1p-19f*mag+0x1p-20f;
    const float steps = std::sqrt((d+off)/v.tol)*(1+0x1p-20f);
    const float fewest = std::sqrt(std::max(d-off,0.f)/v.tol)*(1-0x1p-20f);
    if (fewest > 1) {
      m.least = U(std::min(fewest,float(curve::kMaxCurveSteps)));
      if (float(m.least) < fewest) ++m.least;
      m.least = std::min(m.least,U(curve::kMaxCurveSteps));
    }
    if (steps < float(curve::kMaxCurveSteps)) {
      m.chords = U(steps)+1;
    } else {  // as the kernel counts them, for the estimate is near the limit
      Point p[4];
      std::copy_n(q,n,p);
      // The canonical orientation matters to rounded second differences.
      auto key = [](Point a) { return std::pair(tiny_to_zero(a.x),tiny_to_zero(a.y)); };
      for (int i=0; i<n/2; ++i) {
        auto l = key(p[i]), r = key(p[n-i-1]);
        if (r < l) std::reverse(p,p+n);
        if (l != r) break;
      }
      const double exact = curve::curve_steps(p,n,v.tol);
      if (!(exact <= curve::kMaxCurveSteps)) throw Refused{"P2 curve subdivision"};
      m.chords = U(exact);
    }
  }
  clipped(m,n,err,mag,v);
  return m;
}

namespace {
using Row = uint64_t;  // a bit a tile, W of them a row of tiles
using Map = std::vector<Row>;
int tile(float v) { return std::min(below(v),kGridLimit/16); }
// Columns from a up to b, of those of word w.
Row columns(int a, int b, int w) {
  a = std::max(a-64*w,0), b = std::min(b-64*w,64);
  if (a >= b) return 0;
  return (b == 64 ? ~Row(0) : (Row(1) << b)-1) & (~Row(0) << a);
}

struct Walk {
  const int R, B, W;
  const View& view;
  // Of the draw at hand, by the rows of its box: the tiles that an edge can meet, and of the others those inside it.
  Rect box{};
  Map edge, inside, turns;
  std::vector<int32_t> step;  // by tile, by how much the winding changes from the one before
  struct Met {                // tiles that up to n segments can lie in
    int x, y, r, b;
    U n;
    float once, way;  // pixels(), and how far they go
    int from_x, from_y;  // the tile that the piece before ends in, and with it this one begins: there both are one line
  };
  std::vector<Met> met;
  // By tile of the box, how many closed pixels the edges can touch there, by two ways to count them.
  struct Touched {
    float once = 0, way = 0;
    U n = 0;  // and the segments in it
    U pixels() const { return U(std::min({once,way,255.f})+1); }
  };
  std::vector<Touched> touched;
  std::vector<Point> chord_ends;
  int from_x = -1, from_y = -1;

  Walk(int across, int down, const View& v) : R(across), B(down), W((across+63)/64), view(v) {}
  size_t row(int y) const { return size_t(y-box.y)*size_t(W); }

  void meet(const Rect& r, U n, float once, float way) {
    for (int y=r.y; y<r.b; ++y) for (int w=r.x>>6; w<=(r.r-1)>>6; ++w) edge[row(y)+size_t(w)] |= columns(r.x,r.r,w);
    met.push_back({r.x,r.y,r.r,r.b,n,once,way,from_x,from_y});
  }
  // The winding of what lies in row y from column x on.
  void turn(int y, int x, bool down) {
    x = std::max(x,box.x);
    if (x >= box.r) return;
    step[size_t(y-box.y)*size_t(R)+size_t(x)] += down ? 1 : -1;
    turns[row(y)+size_t(x>>6)] |= Row(1) << (x&63);
  }
  // The closed pixels of a tile that a line without a break can meet. In less than a pixel along both axes together it
  // meets four, so on a way of that length 4 (way + 1), with whatever goes on where it ends (`touch`). One that never turns
  // back along an axis meets four where it begins, and at each line of the pixels' grid it comes to two more, or four
  // through a corner. So `once`: with the lines that lie within its extent and within the tile, 2 (dx + dy) + 8.
  static constexpr float kSide = 16.5f;
  static float once(float dx, float dy) { return 2*(std::min(dx,kSide)+std::min(dy,kSide))+8; }
  static float way(float dx, float dy) { return std::min(dx,kSide)+std::min(dy,kSide); }
  static float middle(int y) { return 16.f*float(y)+8; }
  // A piece from a to b which lies within these px, with n chords at most. A tile that it doesn't meet lies on one side of
  // it all along, so its middle tells for all of it, and on which side of the middle the two ends lie is all that counts.
  void piece(const Box& in, float margin, Point a, Point b, U n, float once, float way) {
    const Rect r = tiles(in,margin,box);
    if (r.width() && r.height()) meet(r,n,once,way);
    ends(b,margin);
    if (a.y == b.y) return;
    const float lo = std::min(a.y,b.y), hi = std::max(a.y,b.y);
    const int right = tile(in.x1+margin)+1;
    for (int y=std::max(box.y,above(lo-8)); y<box.b && middle(y) < hi; ++y) if (middle(y) >= lo) turn(y,right,b.y > a.y);
  }
  // Where the next piece begins, if that is a tile for certain and not one beside it.
  void ends(Point p, float margin) {
    from_x = tile(p.x-margin), from_y = tile(p.y-margin);
    if (from_x != tile(p.x+margin) || from_y != tile(p.y+margin)) from_x = -1;
  }
  void line(Point p, Point q, const Measured& m) {
    const float margin = m.margin, dx = m.x1-m.x0, dy = m.y1-m.y0;
    const int from = std::max(tile(m.y0-margin),box.y), to = std::min(tile(m.y1+margin)+1,box.b);
    if (from >= to) return void(from_x = -1);
    if (to-from == 1 || tile(m.x0-margin) == tile(m.x1+margin) || m.depth || p.y == q.y) return piece({m.x0,m.y0,m.x1,m.y1},margin,p,q,1+4*m.depth,once(dx,dy),way(dx,dy));
    // A long line meets few tiles of its box: row by row, as Summary::verb.
    const double slope = double(q.x-p.x)/(double(q.y)-p.y);
    const float wide = float(margin*(2+2*std::abs(slope))), here = std::min(dx,float(17*std::abs(slope)));  // of it in a row
    for (int y=from; y<to; ++y) {
      const double top = std::clamp(16.*y-margin,double(m.y0),double(m.y1)), end = std::clamp(16.*(y+1)+margin,double(m.y0),double(m.y1));
      const double a = p.x+(top-p.y)*slope, b = p.x+(end-p.y)*slope;
      const int l = tile(std::max(float(std::min(a,b))-wide,m.x0-margin)), r = tile(std::min(float(std::max(a,b))+wide,m.x1+margin))+1;
      const Rect in{std::max(l,box.x),y,std::min(r,box.r),y+1};
      if (in.width()) meet(in,1,once(here,dy),way(here,dy));
      if (middle(y) >= m.y0 && middle(y) < m.y1) turn(y,r,q.y > p.y);
    }
    ends(q,margin);
  }
  // A curve meets few tiles of its box too: by halves, down to a sixteenth. A chord lies within its own extent of its ends,
  // which are off the curve by less than the tolerance, so within that of each part it has one in.
  void curve(const Point* p, int n, const Measured& m, float margin, int depth) {
    Box in;
    for (int i=0; i<n; ++i) {
      in.x0 = std::min(in.x0,p[i].x); in.x1 = std::max(in.x1,p[i].x);
      in.y0 = std::min(in.y0,p[i].y); in.y1 = std::max(in.y1,p[i].y);
    }
    const Rect r = tiles(in,margin,box);
    if (r.size() <= 4 || depth == 4 || (m.chords >> depth) < 4 || m.depth) {
      const U part = depth ? std::min(m.chords,(m.chords >> depth)+2) : m.chords;
      float all = 0;  // no longer than that of its points, one after another
      std::array<bool,4> goes{};  // left, right, up, down
      for (int i=1; i<n; ++i) {
        const float dx = p[i].x-p[i-1].x, dy = p[i].y-p[i-1].y;
        all += std::abs(dx)+std::abs(dy);
        goes = {goes[0] || dx < 0,goes[1] || dx > 0,goes[2] || dy < 0,goes[3] || dy > 0};
      }
      const float dx = std::abs(p[n-1].x-p[0].x), dy = std::abs(p[n-1].y-p[0].y);
      const bool turns = (goes[0] && goes[1]) || (goes[2] && goes[3]);
      return piece(in,margin,p[0],p[n-1],times(part,1+4*m.depth),turns ? 4*(all+1) : once(dx,dy),turns ? all : way(dx,dy));
    }
    Point w[4], a[4], b[4];
    std::copy_n(p,n,w);
    for (int k=0; k<n; ++k) {
      a[k] = w[0];
      b[n-1-k] = w[n-1-k];
      for (int i=0; i+1<n-k; ++i) w[i] = {.5f*w[i].x+.5f*w[i+1].x,.5f*w[i].y+.5f*w[i+1].y};
    }
    const float wide = m.margin+m.longest+1.01f*view.tol;
    curve(a,n,m,wide,depth+1);
    curve(b,n,m,wide,depth+1);
  }

  // A side of a stroke by its chords themselves, as the kernels make them. Those that stay well within a tile go together.
  void side(const Side& s) {
    const U n = sides::sides_away(s.curve,s.half,view.view.x0,view.view.y0,view.view.x1,view.view.y1) ? 1 : s.chords;
    chord_ends.resize(n+1);
    Point* p = chord_ends.data();
    p[0] = s.from, p[n] = s.to;
    sides::sides_ends(s.curve,s.half,n,p+1);
    constexpr float kIn = 0x1p-7f;  // more than the margin of a line that lies within a frame
    for (U j=0; j<n;) {
      const Point a = p[j];
      const float x = std::floor(a.x*(1/16.f))*16, y = std::floor(a.y*(1/16.f))*16;
      const auto in = [&](Point q) { return (q.x > x+kIn) & (q.x < x+16-kIn) & (q.y > y+kIn) & (q.y < y+16-kIn); };
      Box all;
      float far = 0;
      bool left = false, right = false, up = false, down = false;
      U k = j;
      if (in(a)) for (all = {a.x,a.y,a.x,a.y}; k < n && in(p[k+1]); ++k) {
        const Point q = p[k+1];
        const float dx = q.x-p[k].x, dy = q.y-p[k].y;
        all = {std::min(all.x0,q.x),std::min(all.y0,q.y),std::max(all.x1,q.x),std::max(all.y1,q.y)};
        far += std::abs(dx)+std::abs(dy);
        left |= dx < 0, right |= dx > 0, up |= dy < 0, down |= dy > 0;
      }
      if (k < j+2) {
        line(a,p[j+1],measure(p+j,2,view));
        ++j;
        continue;
      }
      const bool turns = (left && right) || (up && down);
      const float dx = std::abs(p[k].x-a.x), dy = std::abs(p[k].y-a.y);
      piece(all,.5f*kIn,a,p[k],k-j,turns ? 4*(far+1) : once(dx,dy),turns ? far : way(dx,dy));
      j = k;
    }
  }

  size_t place(int x, int y) const { return size_t(y-box.y)*box.width()+size_t(x-box.x); }
  // `touched`, from the last draw's `met`; and back to nothing.
  void touch() {
    if (touched.size() < box.size()) touched.resize(box.size());
    for (const Met& m : met) for (int y=m.y; y<m.b; ++y) for (int x=m.x; x<m.r; ++x) {
      Touched& p = touched[place(x,y)];
      p.n = plus(p.n,m.n), p.once += m.once, p.way += 4*(m.way+(x == m.from_x && y == m.from_y ? 0.f : 1.f));
    }
  }
  void untouch() {
    for (const Met& m : met) for (int y=m.y; y<m.b; ++y) for (int x=m.x; x<m.r; ++x) touched[place(x,y)] = {};
  }

  Rect box_of(const Draw& d, const PathWords& p) const { return drawn_tiles(d,p,{0,0,R,B}); }
  void lie(const Draw& d, const PathWords& path) {
    const size_t h = box.height(), words = h*size_t(W);
    edge.assign(words,0), inside.assign(words,0), turns.assign(words,0), met.clear();
    from_x = -1;
    U ended = UINT32_MAX;  // the point that the verb before ends in
    if (step.size() < h*size_t(R)) step.resize(h*size_t(R));  // all of it zero between two draws
    const std::span<const U> w = path.words;
    const auto point = [&](U i) { return d.map.apply({real(w[w[1]+2*i]),real(w[w[1]+2*i+1])}); };
    for (U i=0; i<w[0]; ++i) {
      const U* v = w.data()+G2_HEADER+i*G2_VERB_WORDS;
      if (v[1] != ended) from_x = -1;
      if (v[0]&G2_SIDE) {
        side(side_of(path,d.map,v));
        ended = v[1]+1;
        continue;
      }
      const int n = int(v[0]);
      Point q[4]{point(v[1])};
      for (int j=1; j<n; ++j) q[j] = point(v[2]+U(j)-1);
      Measured m = measure(q,n,view);
      ended = v[2]+U(n)-2;
      if (m.away) {  // one chord
        const Point ends[2] = {q[0],q[n-1]};
        line(ends[0],ends[1],measure(ends,2,view));
      } else if (n == 2) {
        line(q[0],q[1],m);
      } else {
        curve(q,n,m,m.margin,0);
      }
    }
    const bool even = d.flags&1;
    for (size_t y=0; y<h; ++y) {
      int32_t winding = 0;
      int from = box.x;
      int32_t* s = step.data()+y*size_t(R);
      Row* in = inside.data()+y*size_t(W);
      const auto fill = [&](int to) {
        if (to > from && (even ? winding&1 : winding != 0)) for (int k=from>>6; k<=(to-1)>>6; ++k) in[k] |= columns(from,to,k);
        from = to;
      };
      for (int k=0; k<W; ++k)
        for (Row left=turns[y*size_t(W)+size_t(k)]; left; left&=left-1) {
          const int at = 64*k+std::countr_zero(left);
          fill(at);
          winding += s[at];
          s[at] = 0;
        }
      fill(box.r);
      for (int k=0; k<W; ++k) in[k] &= ~edge[y*size_t(W)+size_t(k)];
    }
  }
};
}  // namespace

Rect drawn_tiles(const Draw& d, const PathWords& path, Rect frame) {
  Box a;
  for (U i : {2,4}) for (U j : {3,5}) a.point(d.map.apply({real(path.words[i]),real(path.words[j])}));
  const float mag = std::max({a.mag(),std::abs(d.map.at.x),std::abs(d.map.at.y)});
  return tiles(a,1+mag*0x1p-16f,frame);
}

Seen see(std::span<const Draw> draws, std::span<const PathWords* const> paths, const GroupTable& t, int R, int B, const View& view, const TileWindow& window) {
  Walk walk(R,B,view);
  const size_t W = size_t(walk.W), all = W*size_t(B), nt = size_t(R)*size_t(B);
  const auto masked = [&](U g) { return t.groups[g].mask != MaskKind::None; };

  // The clips around the draws of a group: where none of them misses a tile, where each holds all of it, and how many
  // pixels their edges can touch there. A clip that misses a tile drops all of its group. But inside a mask no clip around
  // it narrows a draw (Fold::run), so there they begin anew.
  struct Clips {
    Map shows, holds;
    Rect box;
    std::vector<uint16_t> pixels;  // by tile of the box
    U at(int x, int y) const { return pixels[size_t(y-box.y)*box.width()+size_t(x-box.x)]; }
  };
  constexpr U kNone = UINT32_MAX;
  std::vector<Clips> clips;
  std::vector<U> shown_by(t.groups.size(),kNone), held_by(t.groups.size(),kNone);  // of `clips`, by group, for its content
  for (size_t g=0; g<t.groups.size(); ++g) {
    const Group& it = t.groups[g];
    const U up = t.parent[g];
    const U shown = up == kNoGroup ? kNone : shown_by[up];
    const U held = up == kNoGroup || (masked(up) && it.first >= t.groups[up].mask_first) ? kNone : held_by[up];
    shown_by[g] = shown, held_by[g] = held;
    if (!it.clipped) continue;
    Clips c{Map(all),Map(all),{},{}};
    walk.box = walk.box_of(draws[it.first],*paths[it.first]);
    if (walk.box.size()) {
      walk.lie(draws[it.first],*paths[it.first]);
      const size_t from = size_t(walk.box.y)*W;
      for (size_t i=0; i<walk.edge.size(); ++i) c.shows[from+i] = walk.edge[i]|walk.inside[i], c.holds[from+i] = walk.inside[i];
      c.box = walk.box;
      walk.touch();
      c.pixels.resize(walk.box.size());
      for (size_t i=0; i<c.pixels.size(); ++i) c.pixels[i] = walk.touched[i].way > 0 ? uint16_t(walk.touched[i].pixels()) : 0;
      walk.untouch();
    }
    if (shown != kNone) for (size_t i=0; i<all; ++i) c.shows[i] &= clips[shown].shows[i];
    if (held != kNone) {
      const Clips& o = clips[held];
      for (size_t i=0; i<all; ++i) c.holds[i] &= o.holds[i];
      for (int y=std::max(c.box.y,o.box.y); y<std::min(c.box.b,o.box.b); ++y) for (int x=std::max(c.box.x,o.box.x); x<std::min(c.box.r,o.box.r); ++x) {
        uint16_t& p = c.pixels[size_t(y-c.box.y)*c.box.width()+size_t(x-c.box.x)];
        p = uint16_t(std::min(256u,p+o.at(x,y)));
      }
    }
    shown_by[g] = held_by[g] = U(clips.size());
    clips.push_back(std::move(c));
  }

  Seen out;
  out.of.resize(draws.size());
  out.depth.resize(nt), out.segments.resize(nt), out.clip_edges.resize(nt);
  // The covered tiles of each level that is open, that of the frame first: what lies out of the window counts as covered.
  std::vector<Map> covered{Map(all)};
  if (window[2])
    for (int y=0; y<B; ++y) for (int k=0; k<walk.W; ++k)
      covered[0][size_t(y)*W+size_t(k)] = ~(y >= int(window[1]) && y < int(window[3]) ? columns(int(window[0]),int(window[2]),k) : 0);
  struct Open {
    U group;
    bool in_mask;  // which comes last in paint order, so first here
    Map below;     // of one with a mask: what is covered where its level begins
    Map seen;      // the tiles where any of its draws is
  };
  std::vector<Open> open;
  const auto close = [&] {
    const Open o = std::move(open.back());
    open.pop_back();
    const Group& it = t.groups[o.group];
    if (it.isolated()) {
      const Map own = std::move(covered.back());
      covered.pop_back();
      // What hides all below in its own level, hides it in the one around it too, where nothing thins the group.
      if (it.plain()) for (size_t i=0; i<all; ++i) covered.back()[i] |= own[i];
    }
    if (!open.empty()) for (size_t i=0; i<all; ++i) open.back().seen[i] |= o.seen[i];
  };
  std::vector<U> inner;
  for (U d=U(draws.size()); d-- > 0;) {
    while (!open.empty() && d < t.groups[open.back().group].first) close();
    // From a mask on to what it masks: a level that begins like the mask's own. The groups inside the mask are closed.
    if (!open.empty() && open.back().in_mask && d < t.groups[open.back().group].mask_first) open.back().in_mask = false, covered.back() = open.back().below;
    const U g = t.group_of(d);
    inner.clear();
    for (U k=g; k != kNoGroup && (open.empty() || k != open.back().group); k = t.parent[k]) inner.push_back(k);
    for (size_t i=inner.size(); i-- > 0;) {
      const bool mask = masked(inner[i]);
      open.push_back({inner[i],mask && d >= t.groups[inner[i]].mask_first,mask ? covered.back() : Map{},Map(all)});
      if (t.groups[inner[i]].isolated()) covered.push_back(Map(covered.back()));
    }
    const bool clip = t.is_clip(d);
    walk.box = walk.box_of(draws[d],*paths[d]);
    const Rect box = walk.box;
    if (!box.size()) continue;
    Map& hidden = covered.back();
    const U shown = g == kNoGroup || clip ? kNone : shown_by[g];
    const Map* shows = shown == kNone ? nullptr : &clips[shown].shows;
    const Clips* held = g == kNoGroup || clip || (masked(g) && d >= t.groups[g].mask_first) || held_by[g] == kNone ? nullptr : &clips[held_by[g]];
    // Of a word of the frame's rows, where the draw can be seen, whatever its shape. A clip is needed where any of its
    // group is seen, also where it holds the whole tile: where it has no entry, folding takes the group to be missed.
    const auto may = [&](size_t at) { return (clip ? open.back().seen[at] : ~hidden[at]) & (shows ? (*shows)[at] : ~Row(0)); };
    bool any = false;
    for (int y=box.y; y<box.b && !any; ++y) for (int k=box.x>>6; k<=(box.r-1)>>6; ++k) any |= (may(size_t(y)*W+size_t(k)) & columns(box.x,box.r,k)) != 0;
    if (!any) continue;

    walk.lie(draws[d],*paths[d]);
    Seen::Of& of = out.of[d];
    of.box = {R,B,0,0};
    of.row = U(out.rows.size());
    const bool hides = !clip && (draws[d].flags&2) != 0;
    const size_t before = out.rows.size();
    size_t filled = before;  // `rows` up to the last that has a run
    for (int y=box.y; y<box.b; ++y) {
      if (of.tiles || out.rows.size() > before) out.rows.push_back(U(out.runs.size()));
      for (int k=box.x>>6; k<=(box.r-1)>>6; ++k) {
        const size_t at = size_t(y)*W+size_t(k), own = walk.row(y)+size_t(k);
        const Row in = walk.inside[own], seen = (walk.edge[own]|in) & may(at), edges = seen & walk.edge[own];
        if (hides) hidden[at] |= in & (held ? held->holds[at] : ~Row(0));
        walk.edge[own] = seen;  // from here on
        if (!seen) continue;
        if (!open.empty() && !clip) open.back().seen[at] |= seen;
        if (!of.tiles) {  // the first row with any
          out.rows.push_back(U(out.runs.size()));
          of.box.y = y;
        }
        of.edges += U(std::popcount(edges));
        for (Row left=seen; left;) {
          const int from = std::countr_zero(left), n = std::countr_one(left >> from);
          const U x = U(64*k+from), end = x+U(n);
          left = n == 64 ? 0 : left & ~(((Row(1) << n)-1) << from);
          of.box.x = std::min(of.box.x,int(x)), of.box.r = std::max(of.box.r,int(end));
          of.tiles += U(n);
          for (U i=x; i<end; ++i) ++out.depth[size_t(y)*size_t(R)+i];
          if (out.runs.size() > out.rows.back() && out.runs.back().end == x) out.runs.back().end = end;
          else out.runs.push_back({x,end,out.tiles,d,U(y)});
          add(out.tiles,U(n),"P1 path tiles");
          of.widest = std::max(of.widest,end-out.runs.back().x);
        }
        of.box.b = y+1;
        filled = out.rows.size();
        if (clip) for (Row left=edges; left; left&=left-1) out.clip_edges[size_t(y)*size_t(R)+size_t(64*k+std::countr_zero(left))] = 1;
      }
    }
    out.rows.resize(filled);
    if (!of.tiles) {
      of.box = {0,0,0,0};
      continue;
    }
    for (const Walk::Met& m : walk.met) for (int y=m.y; y<m.b; ++y) {
      const Row* seen = walk.edge.data()+walk.row(y);
      U in = 0;
      for (int x=m.x; x<m.r; ++x) if (seen[x>>6] >> (x&63) & 1) {
        U& n = out.segments[size_t(y)*size_t(R)+size_t(x)];
        n = plus(n,m.n), ++in;
      }
      out.incidences = plus(out.incidences,times(in,m.n));
    }
    walk.touch();
    for (int y=of.box.y; y<of.box.b; ++y) for (int k=of.box.x>>6; k<=(of.box.r-1)>>6; ++k)
      for (Row left=walk.edge[walk.row(y)+size_t(k)]; left; left&=left-1) {
        const int x = 64*k+std::countr_zero(left);
        const Walk::Touched& at = walk.touched[walk.place(x,y)];
        out.most = std::max(out.most,at.n);
        const U own = at.way > 0 ? at.pixels() : 0;
        const U clipped = held && !(held->holds[size_t(y)*W+size_t(k)]>>(x&63)&1) ? held->at(x,y) : 0;
        of.pixels += own, of.layers += (own|clipped) != 0, of.laid += std::min(256u,own+clipped);
      }
    walk.untouch();
  }
  out.rows.push_back(U(out.runs.size()));
  return out;
}

}  // namespace palladion::render::coverage2d::bin
