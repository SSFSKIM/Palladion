// A draw's soft edge (scene/description.h EdgeUse), placed: its outline in pieces, by cells of pixels.
#include <algorithm>
#include <bit>
#include <cmath>
#include <optional>
#include <stdexcept>

#include "edge.h"
#include "palladion/render/coverage2d/maps.h"
#include "palladion/curve/flatten.h"
#include "palladion/render/coverage2d/image.h"
#include "palladion/render/coverage2d/soft.h"
#include "path_input.h"

namespace palladion::render::coverage2d {
namespace {
using namespace maps;
using curve::Segment;

uint32_t word(double v) { return std::bit_cast<uint32_t>(float(v)); }

struct Place {
  double x, y, half;  // in pixels
};
// The half softness at a point (edge_at's, but for its rounding).
double half_at(std::span<const Place> places, double x, double y) {
  double sum = 0, all = 0;
  for (const Place& p : places) {
    const double k = 1 / ((x - p.x) * (x - p.x) + (y - p.y) * (y - p.y) + 0x1p-20);
    sum += k * p.half, all += k;
  }
  return sum / all;
}
// The most that it is within `by` of a point: a mean is greatest where the places over some height count the most they can
// and the others the least.
double most_near(std::span<const Place> places, double x, double y, double by) {  // `places` by falling softness
  double sum = 0, all = 0, best = 0;
  const auto counts = [&](const Place& p, double d) { return 1 / (d * d + 0x1p-20); };
  for (const Place& p : places) {
    const double k = counts(p, std::hypot(x - p.x, y - p.y) + by);
    sum += k * p.half, all += k;
  }
  for (const Place& p : places) {
    const double d = std::hypot(x - p.x, y - p.y), more = counts(p, std::max(d - by, 0.)) - counts(p, d + by);
    sum += more * p.half, all += more;
    best = std::max(best, sum / all);
  }
  return best;
}

// A contour's pieces, those left out that a soft edge does not show: a chord's points lie within a hundredth of the softness
// of it, whose own ends then differ by less.
void simplify(std::span<const Segment> from, std::span<const Place> places, double half, std::vector<Segment>& out) {
  constexpr size_t kAhead = 24;
  const auto slack = [&](double x, double y) { return .02 * (places.empty() ? half : half_at(places, x, y)); };
  for (size_t i = 0; i < from.size();) {
    const double x = from[i].x0, y = from[i].y0;
    double least = slack(x, y);
    size_t next = i + 1;  // one past the last piece that the chord takes
    if (least > .05)
      for (size_t j = i + 1; j < std::min(from.size(), i + kAhead); ++j) {
        least = std::min({least, slack(from[j].x0, from[j].y0), slack(from[j].x1, from[j].y1)});
        const double ex = from[j].x1 - x, ey = from[j].y1 - y, l = ex * ex + ey * ey;
        bool fits = least > .05;
        for (size_t k = i + 1; fits && k <= j; ++k) {
          const double vx = from[k].x0 - x, vy = from[k].y0 - y, t = l > 0 ? std::clamp((vx * ex + vy * ey) / l, 0., 1.) : 0;
          fits = std::hypot(vx - t * ex, vy - t * ey) <= least;
        }
        if (!fits) break;
        next = j + 1;
      }
    const Segment one{from[i].x0, from[i].y0, from[next - 1].x1, from[next - 1].y1};
    if (one.x0 != one.x1 || one.y0 != one.y1) out.push_back(one);
    i = next;
  }
}

// The contours of an outline whose filled side is the winding 1 and the other 0, which edge_at's mean takes them to be: each
// turned to have what it fills on its left, and those left out that lie in what is filled on both of their sides. One that
// crosses another stays as it is: about the crossing, where both edges are in reach, the edge is softer than it should be.
std::vector<std::vector<Segment>> oriented(std::vector<std::vector<Segment>> of, bool even_odd) {
  if (of.size() < 2 && !even_odd) return of;
  const auto turns = [](const std::vector<Segment>& c, double x, double y) {
    int n = 0;
    for (const Segment& s : c)
      if ((s.y0 > y) != (s.y1 > y) && x < s.x0 + (y - s.y0) * (double(s.x1) - s.x0) / (double(s.y1) - s.y0)) n += s.y1 > s.y0 ? 1 : -1;
    return n;
  };
  const auto fills = [&](int n) { return even_odd ? (n & 1) != 0 : n != 0; };
  struct Box {  // out of its box a contour goes round nothing
    double x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
    bool holds(double x, double y) const { return x >= x0 && x <= x1 && y >= y0 && y <= y1; }
  };
  std::vector<Box> boxes(of.size());
  for (size_t k = 0; k < of.size(); ++k)
    for (const Segment& s : of[k])
      for (const auto& [x, y] : {std::pair{s.x0, s.y0}, std::pair{s.x1, s.y1}})
        boxes[k] = {std::min(boxes[k].x0, double(x)), std::min(boxes[k].y0, double(y)), std::max(boxes[k].x1, double(x)), std::max(boxes[k].y1, double(y))};
  std::vector<int> what(of.size(), 1);  // -1: turned about; 0: left out
  for (size_t k = 0; k < of.size(); ++k) {
    const auto& c = of[k];
    double area = 0;
    for (const Segment& s : c) area += (double(s.x0) - c[0].x0) * (double(s.y1) - c[0].y0) - (double(s.x1) - c[0].x0) * (double(s.y0) - c[0].y0);
    std::optional<int> about;  // the winding that the others give where it lies
    bool one = true;
    for (size_t i = 0; one && i < 4; ++i) {
      const Segment& s = c[i * c.size() / 4];
      int n = 0;
      for (size_t o = 0; o < of.size(); ++o)
        if (o != k && boxes[o].holds(.5 * (double(s.x0) + s.x1), .5 * (double(s.y0) + s.y1))) n += turns(of[o], .5 * (double(s.x0) + s.x1), .5 * (double(s.y0) + s.y1));
      one = !about || *about == n, about = n;
    }
    if (!one) continue;
    const int own = area > 0 ? 1 : -1;
    const bool in = fills(*about + own), out = fills(*about);
    what[k] = in == out ? 0 : (in ? own : -own);
  }
  std::vector<std::vector<Segment>> made;
  for (size_t k = 0; k < of.size(); ++k) {
    if (!what[k]) continue;
    if (what[k] < 0) {
      std::ranges::reverse(of[k]);
      for (Segment& s : of[k]) std::swap(s.x0, s.x1), std::swap(s.y0, s.y1);
    }
    made.push_back(std::move(of[k]));
  }
  return made;
}

double far_from(const Segment& s, double x, double y) {
  const double ex = double(s.x1) - s.x0, ey = double(s.y1) - s.y0, vx = x - s.x0, vy = y - s.y0;
  const double t = std::clamp((vx * ex + vy * ey) / (ex * ex + ey * ey), 0., 1.);
  return std::hypot(vx - t * ex, vy - t * ey);
}
}  // namespace

bool paint_edge(const scene::Draw2& d, const Affine2d& px, int width, int height, const CpuResources& resources, SoftStore& store,
                Placed& to, Paint& paint, const PlacedNet* net) {
  const scene::EdgeUse& e = *d.edge;
  if (d.stroke || d.geometry.kind == scene::GeometryRef::Kind::Whole) throw std::invalid_argument("coverage2d: a soft edge on a draw that is no fill");
  const double unit = std::sqrt(std::fabs(px[0] * px[3] - px[1] * px[2]));
  if (!(unit > 0) || !std::isfinite(unit)) return false;
  std::vector<Place> places;
  constexpr double kWidest = 0x1p19;  // in pixels: over a frame such an edge is one share
  double half = .5 * std::max(e.softness, 0.) * unit;
  for (const scene::EdgePlace& p : e.places) {
    const double v = half * std::max(p.softness, 0.), x = px[0] * p.at[0] + px[2] * p.at[1] + px[4], y = px[1] * p.at[0] + px[3] * p.at[1] + px[5];
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(v)) return false;
    places.push_back({std::clamp(x, -0x1p50, 0x1p50), std::clamp(y, -0x1p50, 0x1p50), std::min(v, kWidest)});  // far zoomed in it still counts
  }
  std::ranges::sort(places, [](const Place& a, const Place& b) { return a.half > b.half; });
  if (!places.empty()) half = places.front().half;
  if (!places.empty() && places.back().half == half) places.clear();
  if (!std::isfinite(half)) return false;
  half = std::min(half, kWidest);
  const double most = std::max(half, double(EDGE_LEAST));

  // The outline in pixels. What lies out of the frame by more than an edge reaches may be cut short.
  scene::Path32 decoded;
  const scene::Path32* path = d.geometry.path.get();
  if (d.geometry.kind == scene::GeometryRef::Kind::Resource) decoded = resource_path(resources, d.geometry.hash), path = &decoded;
  if (!path) throw std::invalid_argument("coverage2d: a soft edge without its path");
  if (path->verbs.empty()) return false;
  std::vector<curve::Point> points;
  points.reserve(path->points.size());
  for (const auto& p : path->points)
    points.push_back({float(px[0] * p[0] + px[2] * p[1] + px[4]), float(px[1] * p[0] + px[3] * p[1] + px[5])});
  if (std::ranges::any_of(points, [](const curve::Point& p) { return !(std::fabs(p.x) < 0x1p22f && std::fabs(p.y) < 0x1p22f); })) return false;
  std::vector<curve::Verb> verbs(path->verbs.size());
  std::ranges::transform(path->verbs, verbs.begin(), [](uint8_t v) { return curve::Verb(v); });
  const float beside = float(most) + 2;
  const curve::Bounds view{-beside, -beside, float(width) + beside, float(height) + beside};
  std::vector<uint32_t> starts;
  std::vector<Segment> lines, pieces;
  const double least = places.empty() ? half : places.back().half;
  curve::flatten(curve::Path::from(verbs, points), {}, float(std::clamp(.01 * least, .03, double(curve::kMaxDeviceTolerance))), lines, {nullptr, &view, &starts});
  std::vector<std::vector<Segment>> contours;
  for (size_t k = 0; k < starts.size(); ++k) {
    const size_t from = starts[k], end = k + 1 < starts.size() ? starts[k + 1] : lines.size();
    if (from == end) continue;
    simplify(std::span(lines).subspan(from, end - from), places, half, contours.emplace_back());
    if (contours.back().empty()) contours.pop_back();
  }
  for (const auto& c : oriented(std::move(contours), d.fill_rule == schema::FillRule::EvenOdd)) pieces.insert(pieces.end(), c.begin(), c.end());

  Box box{INFINITY, INFINITY, -INFINITY, -INFINITY};
  for (const Segment& s : pieces)
    box = {std::min({box[0], double(s.x0), double(s.x1)}), std::min({box[1], double(s.y0), double(s.y1)}), std::max({box[2], double(s.x0), double(s.x1)}),
           std::max({box[3], double(s.y0), double(s.y1)})};
  box = {std::max(std::floor(box[0] - most), 0.), std::max(std::floor(box[1] - most), 0.), std::min(std::ceil(box[2] + most), double(width)), std::min(std::ceil(box[3] + most), double(height))};
  if (!(box[0] < box[2] && box[1] < box[3])) return false;

  PlacedEdge out;
  auto& w = out.words;
  w.assign(EDGE_HEADER, 0);
  if (const auto [at, strength] = place_grain(e.grain, net ? net->frame : px, resources, store, to.pictures); strength > 0)
    w[EDGE_GRAIN] = 1 + at * (PICTURE_WORDS / 4), w[EDGE_STRENGTH] = word(strength);

  // The cells, large enough that a soft edge, which many pieces reach, is not listed more finely than it is read.
  int shift = 4;
  const auto over = [&](int s) { return std::array{int(box[0]) >> s, int(box[1]) >> s, (int(box[2]) - 1) >> s, (int(box[3]) - 1) >> s}; };
  const auto work = [&](int s) {
    const auto [x0, y0, x1, y1] = over(s);
    double n = double(x1 - x0 + 1) * (y1 - y0 + 1) * 4;
    const double cell = 1 << s, more = 2 * most + 2 * cell;
    for (const Segment& p : pieces) n += (std::fabs(p.x1 - p.x0) + more) * (std::fabs(p.y1 - p.y0) + more) / (cell * cell);
    return n;
  };
  while (shift < 8 && work(shift) > 1 << 17) ++shift;
  const auto [x0, y0, x1, y1] = over(shift);
  const int columns = x1 - x0 + 1, rows = y1 - y0 + 1, cell = 1 << shift;
  const size_t cells = size_t(columns) * rows;
  const double by = .7072 * cell + 1;  // from its middle to all that a cell's pixels ask for
  const auto middle = [&](int c, float offset) { return float(c * cell + cell / 2) + offset; };
  std::vector<float> reach(cells, float(most));
  if (!places.empty())
    for (int cy = 0; cy < rows; ++cy)
      for (int cx = 0; cx < columns; ++cx)
        reach[size_t(cy) * columns + cx] = float(std::max(most_near(places, middle(x0 + cx, 0), middle(y0 + cy, 0), by), double(EDGE_LEAST)));

  std::vector<std::vector<uint32_t>> in(cells);
  std::vector<int> turns(size_t(columns + 1) * rows);  // what the winding gains from a cell to the next
  for (uint32_t i = 0; i < pieces.size(); ++i) {
    const Segment& s = pieces[i];
    const auto first = [&](double lo, int from) { return std::max(int(std::floor((lo - most - by) / cell)) - from, 0); };
    const auto last = [&](double hi, int from, int n) { return std::min(int(std::floor((hi + most + by) / cell)) - from, n - 1); };
    for (int cy = first(std::min(s.y0, s.y1), y0); cy <= last(std::max(s.y0, s.y1), y0, rows); ++cy)
      for (int cx = first(std::min(s.x0, s.x1), x0); cx <= last(std::max(s.x0, s.x1), x0, columns); ++cx) {
        const size_t at = size_t(cy) * columns + cx;
        if (far_from(s, middle(x0 + cx, 0), middle(y0 + cy, 0)) <= reach[at] + by) in[at].push_back(i);
      }
    // The side of the cells' middles, by the arithmetic of the kernel, along each row that the piece crosses.
    const float ex = s.x1 - s.x0, ey = s.y1 - s.y0;
    const auto side = [&](int cx, float my) { return ex * (my - s.y0) - ey * (middle(x0 + cx, EDGE_MIDDLE_X) - s.x0) > 0.f; };
    const int from = std::max((int(std::floor(std::min(s.y0, s.y1))) >> shift) - y0 - 1, 0), to_ = std::min((int(std::floor(std::max(s.y0, s.y1))) >> shift) - y0 + 1, rows - 1);
    for (int cy = from; cy <= to_; ++cy) {
      const float my = middle(y0 + cy, EDGE_MIDDLE_Y);
      if ((s.y0 > my) == (s.y1 > my)) continue;
      const bool before = ey > 0.f;  // the side of all that lies far to the left
      const double x = s.x0 + (double(my) - s.y0) * ex / ey;
      int k = std::clamp(int(std::floor((x - EDGE_MIDDLE_X - cell / 2) / cell)) - x0, -1, columns - 1);  // the last middle left of it
      while (k >= 0 && side(k, my) != before) --k;
      while (k + 1 < columns && side(k + 1, my) == before && middle(x0 + k + 1, EDGE_MIDDLE_X) < x + 1) ++k;
      turns[size_t(cy) * (columns + 1) + k + 1] += before ? -1 : 1;
    }
  }

  w.resize(EDGE_HEADER + 2 * cells);
  w[EDGE_LIST] = uint32_t(w.size());
  uint32_t listed = 0;
  std::array<int, 4> shows{columns, rows, -1, -1};
  const auto inside = [&](int turn) { return d.fill_rule == schema::FillRule::EvenOdd ? (turn & 1) != 0 : turn != 0; };
  for (int cy = 0; cy < rows; ++cy)
    for (int cx = 0, turn = 0; cx < columns; ++cx) {
      const size_t at = size_t(cy) * columns + cx;
      turn += turns[size_t(cy) * (columns + 1) + cx];
      w[EDGE_HEADER + 2 * at] = listed;
      w[EDGE_HEADER + 2 * at + 1] = uint32_t(in[at].size()) << 8 | uint32_t(std::clamp(turn, -128, 127) + 128);
      listed += uint32_t(in[at].size());
      if (!in[at].empty() || inside(turn)) shows = {std::min(shows[0], cx), std::min(shows[1], cy), std::max(shows[2], cx), std::max(shows[3], cy)};
    }
  if (shows[2] < 0) {
    if (w[EDGE_GRAIN]) to.pictures.pop_back();
    return false;
  }
  w.reserve(w.size() + listed + 4 * (pieces.size() + places.size() + 1));
  for (const auto& l : in) w.insert(w.end(), l.begin(), l.end());
  w.resize((w.size() + 3) / 4 * 4);
  w[EDGE_PIECES] = uint32_t(w.size());
  for (const Segment& s : pieces) w.insert(w.end(), {word(s.x0), word(s.y0), word(s.x1), word(s.y1)});
  w[EDGE_PLACES] = uint32_t(w.size()), w[EDGE_COUNT] = uint32_t(places.size());
  for (const Place& p : places) w.insert(w.end(), {word(p.x), word(p.y), word(p.half), 0});
  w[EDGE_CORNER] = uint32_t(x0 * cell), w[EDGE_CORNER + 1] = uint32_t(y0 * cell);
  w[EDGE_COLUMNS] = uint32_t(columns), w[EDGE_ROWS] = uint32_t(rows), w[EDGE_SHIFT] = uint32_t(shift);
  w[EDGE_HALF] = word(half);
  w[EDGE_FLAGS] = d.fill_rule == schema::FillRule::EvenOdd ? EDGE_EVEN_ODD : 0;
  if (e.stops) {
    if (!(e.from < e.to)) throw std::invalid_argument("coverage2d: an edge's colours with ends out of order");
    out.list = colour_list(*e.stops, schema::Spread::Pad);
    const double per = 1 / (e.to - e.from);
    w[EDGE_FLAGS] |= EDGE_STOPS, w[EDGE_BITS] = out.list->bits;
    w[EDGE_PER] = word(per), w[EDGE_START] = word(-e.from * per);
    w[EDGE_PLAIN] = word(std::min(2. * double(out.list->fine), std::ldexp(1, -int(out.list->bits))));
  }
  out.reach = {std::max((x0 + shows[0]) * cell, int(box[0])), std::max((y0 + shows[1]) * cell, int(box[1])), std::min((x0 + shows[2] + 1) * cell, int(box[2])),
               std::min((y0 + shows[3] + 1) * cell, int(box[3]))};
  to.edges.push_back(std::move(out));
  paint.edge = uint32_t(to.edges.size());
  paint.what = (paint.what & ~PAINT_OPAQUE) | PAINT_EDGE | PAINT_RARE | (paint.kind() == PAINT_SOLID ? PAINT_SOFT : 0);
  return true;
}

PlacedGrain place_grain(const scene::Grain& grain, const Affine2d& px, const CpuResources& resources, SoftStore& store,
                        std::vector<PlacedPicture>& pictures) {
  if (grain.image.is_zero()) return {};
  const Affine2d map = after(px, grain.place);
  // An image seen so small that a pixel holds several of its own has no grain left to break anything up with.
  const double wide = std::sqrt(std::fabs(map[0] * map[3] - map[1] * map[2]));
  const float strength = float(std::min(grain.strength, 1.) * std::min(2 * wide, 1.));
  if (!(strength > 0)) return {};
  auto of = place_image({grain.image, grain.wrap_u, grain.wrap_v}, false, map, resources, store.images());
  if (!of) return {};
  pictures.push_back(std::move(*of));
  return {uint32_t(pictures.size() - 1), strength};
}

}  // namespace palladion::render::coverage2d
