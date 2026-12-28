#include "palladion/render/coverage2d/plane_draw.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

#include "palladion/render/coverage2d/maps.h"
#include "palladion/render/coverage2d/outline.h"
#include "palladion/render/coverage2d/paint_layout.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/scene/encoder.h"
#include "edge.h"
#include "path_input.h"

namespace palladion::render::coverage2d {
namespace {
using Row = PlaneMap::Row;
struct At { double x = 0, y = 0; };
double at(const Row& r, At p) { return r[0] * p.x + r[1] * p.y + r[2]; }
At mid(At a, At b) { return {.5 * (a.x + b.x), .5 * (a.y + b.y)}; }
// Of what is counted in the space before `m`.
Row before(const Row& r, const maps::Affine2d& m) { return {r[0] * m[0] + r[1] * m[1], r[0] * m[2] + r[1] * m[3], r[0] * m[4] + r[1] * m[5] + r[2]}; }

// A line or a curve from where the one before it ends: 1 to 3 points.
struct Piece {
  uint32_t points = 1;
  std::array<At, 3> p{};
  At end() const { return p[points - 1]; }
};
struct Loop {
  At start;
  std::vector<Piece> pieces;
  void clear() { pieces.clear(); }
};
// Its halves, `first` from `from`.
std::array<Piece, 2> halves(At from, const Piece& c) {
  std::array<Piece, 2> two{c, c};
  if (c.points == 2) {
    const At a = mid(from, c.p[0]), b = mid(c.p[0], c.p[1]), m = mid(a, b);
    two[0].p = {a, m}, two[1].p = {b, c.p[1]};
  } else if (c.points == 3) {
    const At a = mid(from, c.p[0]), b = mid(c.p[0], c.p[1]), d = mid(c.p[1], c.p[2]), e = mid(a, b), f = mid(b, d), m = mid(e, f);
    two[0].p = {a, e, m}, two[1].p = {f, d, c.p[2]};
  }
  return two;
}

struct Projector {
  Row x, y, w;
  std::vector<Row> keep;
  scene::Path32 out;
  std::array<double, 4> box{INFINITY, INFINITY, -INFINITY, -INFINITY};
  Loop loop, cut;
  int cut_depth = 10;

  At seen(At p) const {
    const double over = 1 / at(w, p);
    return {at(x, p) * over, at(y, p) * over};
  }
  void point(At q) {
    out.points.push_back({float(q.x), float(q.y)});
    box = {std::min(box[0], q.x), std::min(box[1], q.y), std::max(box[2], q.x), std::max(box[3], q.y)};
  }
  void put(At from, const Piece& c, int depth = 0) {
    if (c.points > 1) {
      // How far it goes from the curve of the same points whose weights are one.
      const double w0 = at(w, from), w1 = at(w, c.p[0]), end = at(w, c.end());
      double off;
      if (c.points == 2) {
        const At a = seen(from), b = seen(c.p[0]), e = seen(c.p[1]);
        const double middle = w1 / std::sqrt(w0 * end);
        off = std::hypot(b.x - .5 * (a.x + e.x), b.y - .5 * (a.y + e.y)) * std::fabs(middle - 1) / (2 * (1 + middle));
      } else {
        const At a = seen(from), b = seen(c.p[0]), d = seen(c.p[1]), e = seen(c.p[2]);
        const double k = std::cbrt(end / w0), one = w1 / (w0 * k), two = at(w, c.p[1]) / (w0 * k * k);
        const double size = std::max({std::hypot(b.x - a.x, b.y - a.y), std::hypot(d.x - a.x, d.y - a.y), std::hypot(e.x - a.x, e.y - a.y)});
        off = .75 * size * std::max(std::fabs(one - 1), std::fabs(two - 1));
      }
      if (off > kOffCurve && depth < 12) {
        const auto two = halves(from, c);
        put(from, two[0], depth + 1), put(two[0].end(), two[1], depth + 1);
        return;
      }
    }
    out.verbs.push_back(uint8_t(c.points));
    for (uint32_t k = 0; k < c.points; ++k) point(seen(c.p[k]));
  }
  // Only what isn't cut may stay a curve: what is outside for sure becomes a line, and so does a very short piece that is cut.
  void add(At from, const Piece& c, int depth = 0) {
    bool whole = true, none = false;
    if (c.points > 1)
      for (const Row& k : keep) {
        uint32_t in = at(k, from) >= 0;
        for (uint32_t i = 0; i < c.points; ++i) in += at(k, c.p[i]) >= 0;
        whole = whole && in == c.points + 1, none = none || !in;
      }
    if (whole) loop.pieces.push_back(c);
    else if (none || depth == cut_depth) loop.pieces.push_back({1, {c.end()}});
    else {
      const auto two = halves(from, c);
      add(from, two[0], depth + 1), add(two[0].end(), two[1], depth + 1);
    }
  }
  // One side of a line, of a loop: what goes around on the other side goes along the line instead.
  void side(const Row& k) {
    cut.clear();
    bool begun = false;
    const auto to = [&](At p) {
      if (begun) cut.pieces.push_back({1, {p}});
      else cut.start = p, begun = true;
    };
    At from = loop.start;
    double here = at(k, from);
    if (here >= 0) to(from);
    for (const Piece& c : loop.pieces) {
      const At end = c.end();
      const double there = at(k, end);
      if (c.points > 1) {  // it lies inside, all of it
        cut.pieces.push_back(c);
      } else if (here >= 0 || there >= 0) {
        if ((here >= 0) != (there >= 0)) {  // from the point inside, so that two paths that share a line cut it at one place
          const At &in = here >= 0 ? from : end, &past = here >= 0 ? end : from;
          const double a = std::max(here, there), t = a / (a - std::min(here, there));
          to({in.x + (past.x - in.x) * t, in.y + (past.y - in.y) * t});
        }
        if (there >= 0) to(end);
      }
      from = end, here = there;
    }
    std::swap(loop, cut);
    close();
  }
  void close() {
    if (loop.pieces.empty()) return;
    const At end = loop.pieces.back().end();
    if (end.x != loop.start.x || end.y != loop.start.y) loop.pieces.push_back({1, {loop.start}});
  }
  void finish(std::span<const uint32_t> cuts) {
    if (loop.pieces.empty()) return;
    close();
    for (const uint32_t k : cuts)
      if (side(keep[k]); loop.pieces.empty()) return;
    out.verbs.push_back(uint8_t(curve::Verb::Move));
    point(seen(loop.start));
    At from = loop.start;
    for (const Piece& c : loop.pieces) put(from, c), from = c.end();
    out.verbs.push_back(uint8_t(curve::Verb::Close));
  }
  // False: none of it shows.
  bool draw(const scene::Path32& path) {
    std::array<double, 4> b{INFINITY, INFINITY, -INFINITY, -INFINITY};
    for (const auto& p : path.points) b = {std::min(b[0], double(p[0])), std::min(b[1], double(p[1])), std::max(b[2], double(p[0])), std::max(b[3], double(p[1]))};
    if (!(b[0] <= b[2])) return false;
    std::vector<uint32_t> cuts;
    for (uint32_t k = 0; k < keep.size(); ++k) {
      const Row& r = keep[k];
      const double most = r[2] + std::max(r[0] * b[0], r[0] * b[2]) + std::max(r[1] * b[1], r[1] * b[3]);
      const double least = r[2] + std::min(r[0] * b[0], r[0] * b[2]) + std::min(r[1] * b[1], r[1] * b[3]);
      if (!(most > 0)) return false;
      if (least < 0) cuts.push_back(k);
    }
    size_t i = 0;
    At from{};
    loop.clear();
    for (const uint8_t verb : path.verbs) {
      const auto next = [&] {
        const auto& p = path.points[i++];
        return At{p[0], p[1]};
      };
      if (verb == uint8_t(curve::Verb::Move)) {
        finish(cuts), loop.clear(), loop.start = from = next();
      } else if (verb == uint8_t(curve::Verb::Close)) {
        finish(cuts), loop.clear(), from = loop.start;
      } else {
        Piece c{verb, {}};
        for (uint32_t k = 0; k < verb; ++k) c.p[k] = next();
        if (cuts.empty()) loop.pieces.push_back(c);
        else add(from, c);
        from = c.end();
      }
    }
    finish(cuts), loop.clear();
    return true;
  }
};

// The corners of what is kept of a box.
std::vector<At> corners(const std::vector<Row>& keep, const std::array<double, 4>& box) {
  std::vector<At> some{{box[0], box[1]}, {box[2], box[1]}, {box[2], box[3]}, {box[0], box[3]}}, next;
  for (const Row& k : keep) {
    next.clear();
    for (size_t i = 0; i < some.size(); ++i) {
      const At a = some[i], b = some[(i + 1) % some.size()];
      const double u = at(k, a), v = at(k, b);
      if (u >= 0) next.push_back(a);
      if ((u >= 0) != (v >= 0)) next.push_back({a.x + (b.x - a.x) * u / (u - v), a.y + (b.y - a.y) * u / (u - v)});
    }
    std::swap(some, next);
  }
  return some;
}
// How large a unit of the drawing is shown there: the longer side of what it becomes, and the shorter.
std::array<double, 2> shown_at(const PlaneMap& map, At p) {
  const double over = 1 / at(map.w, p), px = at(map.x, p) * over, py = at(map.y, p) * over;
  return maps::widths((map.x[0] - px * map.w[0]) * over, (map.y[0] - py * map.w[0]) * over, (map.x[1] - px * map.w[1]) * over, (map.y[1] - py * map.w[1]) * over);
}
// And at most, of what is kept of a box.
double largest(const PlaneMap& map, const std::vector<Row>& keep, const std::array<double, 4>& box) {
  double most = 0;  // the slopes over w squared are greatest at a corner
  for (const At p : corners(keep, box)) most = std::max(most, shown_at(map, p)[0]);
  return most;
}

Row cross(const Row& a, const Row& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }

// The draw as its paint is laid out (scene::OnPlane): in the drawing's axes, as large as the picture shows its nearest part.
// Null: the picture shows nothing of it.
std::shared_ptr<const scene::OnPlane> on_plane(const scene::Draw2& d, const PlaneMap& map, const std::vector<Row>& keep, const CpuResources& resources, scene::Path32* rim) {
  const auto box = draw_box(d, resources);
  if (!box) return nullptr;
  const auto some = corners(keep, *box);
  if (some.empty()) return nullptr;
  auto out = std::make_shared<scene::OnPlane>();
  std::array<double, 4> b{INFINITY, INFINITY, -INFINITY, -INFINITY}, seen = b;
  double scale = 0, least = INFINITY, near = INFINITY, far = 0;
  for (const At p : some) {
    const auto [longer, shorter] = shown_at(map, p);
    const double w = at(map.w, p), x = at(map.x, p) / w, y = at(map.y, p) / w;
    b = {std::min(b[0], p.x), std::min(b[1], p.y), std::max(b[2], p.x), std::max(b[3], p.y)};
    seen = {std::min(seen[0], x), std::min(seen[1], y), std::max(seen[2], x), std::max(seen[3], y)};
    scale = std::max(scale, longer), least = std::min(least, longer), near = std::min(near, w), far = std::max(far, w);
  }
  constexpr double kAround = 2, kWidest = 0x1p20;
  scale = std::min(scale, (kWidest - 2 * kAround) / std::max({b[2] - b[0], b[3] - b[1], 1e-300}));
  if (!(scale > 0) || !std::isfinite(scale) || !(near > 0)) return nullptr;
  out->of = std::make_shared<const scene::Draw2>(d);
  out->frame = {scale, 0, 0, -scale, kAround - scale * b[0], kAround + scale * b[3]};
  out->width = int(std::ceil(scale * (b[2] - b[0]) + 2 * kAround)), out->height = int(std::ceil(scale * (b[3] - b[1]) + 2 * kAround));
  out->fine = std::clamp(scale / std::max(least, 1e-300), 1., double(PLANE_MOST)), out->shown = seen;
  // Back from a place of the picture: these times its places, summed, are the drawing's place and 1, times `det` over w.
  const std::array<Row, 3> back{cross(map.y, map.w), cross(map.w, map.x), cross(map.x, map.y)};
  const double det = map.x[0] * back[0][0] + map.x[1] * back[0][1] + map.x[2] * back[0][2];
  if (det == 0 || !std::isfinite(1 / det)) return nullptr;
  const double by = near / det;  // so that the third is 1 where it is nearest
  for (size_t k = 0; k < 3; ++k) {
    const double x = back[k][0] * by, y = back[k][1] * by, one = back[k][2] * by;
    out->back[k] = out->frame[0] * x + out->frame[4] * one, out->back[3 + k] = out->frame[3] * y + out->frame[5] * one, out->back[6 + k] = one;
  }
  if (rim) {
    // Clip the reach, not the soft shape a second time. A cut in the drawing is a line in the picture too.
    std::vector<Row> cuts{{out->back[6], out->back[7], out->back[8]}};
    for (const Row& k : keep) {
      Row cut;
      for (size_t i = 0; i < 3; ++i) cut[i] = by * (k[0] * back[i][0] + k[1] * back[i][1] + k[2] * back[i][2]);
      cuts.push_back(cut);
    }
    for (const At p : corners(cuts, maps::widened(seen, 1, 1))) {
      rim->verbs.push_back(uint8_t(rim->points.empty() ? curve::Verb::Move : curve::Verb::Line));
      rim->points.push_back({float(p.x), float(p.y)});
    }
    if (!rim->points.empty()) rim->verbs.push_back(uint8_t(curve::Verb::Close));
  }
  out->least = .25 * near / far;
  // A pixel covers as much of the drawing as w cubed over the determinant. One in which the draw shows may have its middle beside it.
  const double* const q = out->back.data() + 6;
  const double farthest = near / std::max(near / far - .5 * (std::fabs(q[0]) + std::fabs(q[1])), out->least);
  out->covers = scale * scale * std::fabs(farthest * farthest * farthest / det);
  return out;
}
}  // namespace

scene::Path32 clipped_edge(const scene::Path32& path, const scene::Affine2d& px, int width, int height, double margin) {
  check_path(path);
  Projector p{};
  p.x = {px[0], px[2], px[4]}, p.y = {px[1], px[3], px[5]}, p.w = {0, 0, 1};
  p.keep = {before({1, 0, margin}, px), before({-1, 0, width + margin}, px),
            before({0, 1, margin}, px), before({0, -1, height + margin}, px)};
  // A curve crossing a cut can be millions of pixels long. Each split quarters its departure from the chord.
  p.cut_depth = 28;
  p.draw(path);
  return std::move(p.out);
}

std::optional<PlaneDrawing> plane_drawing(const scene::PictureContent& content, const PlaneMap& map, const std::array<double, 4>& window, const CpuResources& resources) {
  std::vector<Row> keep = map.keep;
  for (size_t c = 0; c < 2; ++c) {
    const Row& v = c ? map.y : map.x;
    Row low, high;
    for (size_t k = 0; k < 3; ++k) low[k] = v[k] - window[c] * map.w[k], high[k] = window[2 + c] * map.w[k] - v[k];
    keep.push_back(low), keep.push_back(high);
  }
  scene::Encoder e("palladion.coverage2d.plane.v2");
  e.hash(content.hash).raw(map.x.data(), sizeof map.x).raw(map.y.data(), sizeof map.y).raw(map.w.data(), sizeof map.w).raw(keep.data(), keep.size() * sizeof(Row));
  PlaneDrawing out;
  out.box = {INFINITY, INFINITY, -INFINITY, -INFINITY};
  auto made = std::make_shared<scene::PictureContent>();
  made->hash = e.done(), made->groups = content.groups;
  // A path's name: the drawing's, and its number in it.
  const auto name = [&](uint64_t i) {
    ir::Hash h = made->hash;
    uint64_t first;
    std::memcpy(&first, h.bytes.data(), sizeof first);
    first ^= (i + 1) * 0x9e3779b97f4a7c15u;
    std::memcpy(h.bytes.data(), &first, sizeof first);
    return h;
  };
  // One that shows nothing, but may be what clips a group.
  const auto unpainted = [](scene::Draw2& d) {
    if (d.paint == scene::PaintKind::Solid && !d.edge) return;
    d.paint = scene::PaintKind::Solid, d.color = {}, d.gradient = nullptr, d.picture = nullptr, d.field = nullptr, d.form = nullptr, d.edge = nullptr;
  };
  std::optional<double> scale;
  made->draws.reserve(content.draws.size());
  for (size_t i = 0; i < content.draws.size(); ++i) {
    const scene::Draw2& d = content.draws[i];
    if (d.place != scene::Place::Direct) return std::nullopt;
    // What a paint, or a soft edge, is laid out in. A whole paint gets the plane's outline.
    std::shared_ptr<const scene::Rest> rest;
    if (d.paint != scene::PaintKind::Solid || d.edge) {
      auto rim = whole_pixels(d) ? std::make_shared<scene::Path32>() : nullptr;
      auto plane = d.color[3] * d.opacity > 0 ? on_plane(d, map, keep, resources, rim.get()) : nullptr;
      if (plane && rim) out.box = {std::min(out.box[0], plane->shown[0]), std::min(out.box[1], plane->shown[1]), std::max(out.box[2], plane->shown[2]), std::max(out.box[3], plane->shown[3])};
      if (plane) {
        auto r = std::make_shared<scene::Rest>();
        r->plane = std::move(plane), r->hash = name(i);
        rest = std::move(r);
      }
      if (!rest && content.groups.empty()) continue;
      if (rim) {
        scene::Draw2 drawn = d;
        rim->hash = name(i);
        drawn.geometry = scene::GeometryRef::generated(std::move(rim));
        drawn.transform = {1, 0, 0, 1, 0, 0}, drawn.stroke.reset(), drawn.rest = rest;
        if (!rest) unpainted(drawn);
        made->draws.push_back(std::move(drawn));
        continue;
      }
    }
    maps::Affine2d to = maps::widen(d.transform);
    scene::Path32 own;
    const scene::Path32* path = d.geometry.path.get();
    if (!path) own = resource_path(resources, d.geometry.hash), path = &own;
    schema::FillRule rule = d.fill_rule;
    if (d.stroke) {
      if (!(d.stroke->width > 0) || path->verbs.empty()) own = {};
      else {
        if (!scale) {
          const auto all = content_box(content, resources);
          scale = all ? std::max(1e-9, largest(map, keep, *all)) : 1;
        }
        // As cells_frame has it: the outline in the drawing's own space, y down.
        const double step = camera_step(*scale);
        StrokePlan plan;
        plan_stroke(d, std::nullopt, *path, 1, 0, 0, float(tier0::kFlattenTolerance / step), plan);
        plan.key.shape.closing = float(plan.key.shape.closing / step);
        own = build_outline(plan.key, *path);
        to = {1, 0, 0, -1, to[4], to[5]}, rule = schema::FillRule::NonZero;
      }
      path = &own;
    }
    check_path(*path);
    Projector p{before(map.x, to), before(map.y, to), before(map.w, to), keep, {}, out.box, {}, {}};
    for (Row& k : p.keep) k = before(k, to);
    if (!p.draw(*path) && content.groups.empty()) continue;
    out.box = p.box;
    scene::Draw2 drawn = d;
    p.out.hash = name(i);
    drawn.geometry = {scene::GeometryRef::Kind::Generated, p.out.hash, std::make_shared<const scene::Path32>(std::move(p.out))};
    drawn.transform = {1, 0, 0, 1, 0, 0}, drawn.stroke.reset(), drawn.fill_rule = rule, drawn.rest = rest;
    if (!rest) unpainted(drawn);
    made->draws.push_back(std::move(drawn));
  }
  out.content = std::move(made);
  return out;
}

namespace {
Row sum(double a, const Row& x, double b, const Row& y, double c = 0, const Row& z = {}) {
  return {a * x[0] + b * y[0] + c * z[0], a * x[1] + b * y[1] + c * z[1], a * x[2] + b * y[2] + c * z[2]};
}
}  // namespace

double PlaneStrips::first(size_t i) const { return std::floor(at + (side > 0 ? all[i].from - kOver : -all[i].to - kOver)); }
double PlaneStrips::cells_down(size_t i) const { return all[i].cells * (std::ceil(at + (side > 0 ? all[i].to + kOver : -all[i].from + kOver)) - first(i)); }
PlaneMap PlaneStrips::rest(const PlaneMap& m) const {
  PlaneMap out = m;
  const Row &along = turned ? m.y : m.x, &over = turned ? m.x : m.y;
  if (!all.empty()) out.keep.push_back(sum(side, over, -side * slope, along, -side * at - (all[0].to - kOver), m.w));
  return out;
}
PlaneMap PlaneStrips::of(const PlaneMap& m, size_t i) const {
  const Row &along = turned ? m.y : m.x, &over = turned ? m.x : m.y;
  const double n = all[i].cells;
  PlaneMap out{along, sum(n, over, -n * slope, along, -n * first(i), m.w), m.w, m.keep};
  for (const double k : {1., -1.})
    out.keep.push_back(sum(k * side, over, -k * side * slope, along, -k * side * at + (k > 0 ? kOver - all[i].from : kOver + all[i].to), m.w));
  return out;
}

PlaneStrips plane_strips(const scene::PictureContent& content, const PlaneMap& map, const std::array<double, 4>& window, const CpuResources& resources) {
  PlaneStrips out;
  // From a pixel (x, y, 1) back to the drawing: these times its places, summed, are the place and 1, times `det` over w.
  const std::array<Row, 3> back{cross(map.y, map.w), cross(map.w, map.x), cross(map.x, map.y)};
  const double det = map.x[0] * back[0][0] + map.x[1] * back[0][1] + map.x[2] * back[0][2];
  const double A = back[0][2], B = back[1][2], C = back[2][2];
  if (det == 0 || !(std::hypot(A, B) * 1e6 > std::fabs(C))) return out;  // no horizon, or one too far off to matter
  out.turned = std::fabs(A) > std::fabs(B);
  const double down = out.turned ? A : B;
  out.slope = -(out.turned ? B : A) / down, out.at = -C / down, out.side = down / det > 0 ? 1 : -1;
  const size_t along = out.turned, over = !out.turned;
  // d px from the horizon, at x, the drawing's place is a + b(x) / d: so a pixel there is |b| / d^2 deep, and |b'| / d wide.
  const auto far = [&](double x) {
    const double y = out.at + out.slope * x;
    std::array<double, 2> b;
    for (size_t r = 0; r < 2; ++r) b[r] = (back[along][r] * x + back[over][r] * y + back[2][r]) / down;
    return b;
  };
  const double low = window[along], high = window[2 + along], wide = high - low;
  const auto left = far(low), right = far(high), middle = far(.5 * (low + high));
  const double deep = std::max(std::hypot(left[0], left[1]), std::hypot(right[0], right[1])), mean = std::hypot(middle[0], middle[1]);
  const double lateral = std::hypot(right[0] - left[0], right[1] - left[1]) / wide;
  if (!(deep > 0 && mean > 0 && lateral > 0) || !std::isfinite(deep)) return out;
  const std::array<double, 2> way{std::fabs(middle[0]) / mean, std::fabs(middle[1]) / mean};

  // How much of a row's area, by its distance, what needs so many cells covers: thin lines far from one another, of which a
  // pixel has a few that hardly overlap, are right without. Rows by the root of two: bin k is from 2^((k-1)/2)
  // to 2^(k/2) px, the first from the horizon on.
  constexpr int kBins = 21, kLevels = std::countr_zero(kMostCells);
  std::array<std::array<double, kLevels + 1>, kBins> covered{};
  const auto end = [](int k) { return k < 0 ? 0. : std::exp2(.5 * k); };
  const Row &x = out.turned ? map.y : map.x;
  for (const scene::Draw2& d : content.draws) {
    if (d.geometry.kind == scene::GeometryRef::Kind::Whole || !(d.color[3] * d.opacity > 0)) continue;
    maps::Box b{INFINITY, INFINITY, -INFINITY, -INFINITY};
    const auto take = [&](double u, double v) { b = {std::min(b[0], u), std::min(b[1], v), std::max(b[2], u), std::max(b[3], v)}; };
    if (d.geometry.path) for (const auto& p : d.geometry.path->points) take(p[0], p[1]);
    else if (const auto* data = resource_data(resources, d.geometry.hash); data && data->points())
      for (uint32_t k = 0; k + 1 < data->points()->size(); k += 2) take(double(data->points()->Get(k)), double(data->points()->Get(k + 1)));
    if (!(b[0] <= b[2])) continue;
    b = maps::mapped(maps::widen(d.transform), b);
    if (d.stroke) b = maps::widened(b, .5 * d.stroke->width, .5 * d.stroke->width);
    const double w = b[2] - b[0], h = b[3] - b[1];
    if (!(w > 0 && h > 0)) continue;
    const double depth = std::min(w / std::max(way[0], 1e-9), h / std::max(way[1], 1e-9)), across = w * way[1] + h * way[0];
    const double length = w * way[0] + h * way[1], broad = w * h / length;  // from the eye on, and its mean width there
    const At c{.5 * (b[0] + b[2]), .5 * (b[1] + b[3])};
    const double z = at(map.w, c);
    if (!(z > 0)) continue;  // its middle is behind the eye, so it is large
    const double away = std::fabs(det / (z * down)), t = mean / away;  // t: how far along the drawing from below the eye
    const double nearest = mean / (t + .5 * length), farthest = t > .5 * length ? mean / (t - .5 * length) : INFINITY;
    const double needs = std::sqrt(2 * deep / depth);  // where a pixel is half as deep as it
    if (nearest >= needs) continue;
    if (const double place = at(x, c) / z, half = .5 * across * away / lateral; place + half < low || place - half > high) continue;
    for (int k = 0; k < kBins && end(k - 1) < std::min(needs, farthest); ++k) {
      const double from = end(k - 1), to = end(k), part = std::min(to, farthest) - std::max(from, nearest);
      if (!(part > 0)) continue;
      const double there = std::sqrt(std::max(from, .5) * to);
      const int level = std::clamp(int(std::ceil(std::log2(2 * deep / (there * there * depth)))), 0, kLevels);
      double share = part / (to - from) * std::min(1., broad * there / lateral / wide);
      if (nearest <= from && farthest >= to) {  // it goes through all of these rows, maybe aslant: so much of some of them
        share = 0;
        for (const double row : {.125, .375, .625, .875}) {
          const double d = out.side * (from + row * (to - from));
          double in = 0, until = 1;
          for (size_t a = 0; a < 2; ++a) {
            const double p = back[over][a] / down + left[a] / d, q = (right[a] - left[a]) / d;
            const double u = (b[a] - p) / q, v = (b[2 + a] - p) / q;
            if (q != 0) in = std::max(in, std::min(u, v)), until = std::min(until, std::max(u, v));
            else if (p < b[a] || p > b[2 + a]) until = 0;
          }
          share += .25 * std::max(0., until - in);
        }
      }
      covered[size_t(k)][size_t(level)] += share;
    }
  }
  constexpr double kEnough = .15;
  int most = 0;
  for (int k = kBins; k-- > 0;) {
    double more = 0;
    int level = kLevels;
    for (; level > most && more + covered[size_t(k)][size_t(level)] <= kEnough; --level) more += covered[size_t(k)][size_t(level)];
    if (level > most || out.all.empty()) {
      if (level) out.all.push_back({1u << level, end(k - 1), end(k)});
      most = level;
    } else {
      out.all.back().from = end(k - 1);
    }
  }
  // And of them what the window has, else a horizon far over the picture would have rows drawn that nobody sees.
  double nearest = INFINITY, farthest = -INFINITY;
  for (const double a : {low, high})
    for (const double b : {window[over], window[2 + over]}) {
      const double d = out.side * (b - out.at - out.slope * a);
      nearest = std::min(nearest, d), farthest = std::max(farthest, d);
    }
  std::erase_if(out.all, [&](const PlaneStrips::Strip& s) { return s.to <= nearest || s.from >= farthest; });
  if (!out.all.empty()) {
    out.all.front().to = std::min(out.all.front().to, std::ceil(farthest));
    out.all.back().from = std::max(out.all.back().from, std::floor(nearest));
  }
  return out;
}

}  // namespace palladion::render::coverage2d
