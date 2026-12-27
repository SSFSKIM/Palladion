// A draw's soft edge (scene/description.h EdgeUse), placed: its outline in pieces, by cells of pixels.
#include <algorithm>
#include <bit>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <utility>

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
// The most that it is within `by` of each point of a row, `n` of them from `x` on, `step` apart: a mean is greatest where the
// places over some height count the most they can and the others the least. In floats, and a little more for them.
void most_near(std::span<const Place> places, float x, float y, float step, float by, std::span<float> out) {  // `places` by falling softness
  const size_t n = out.size();
  std::vector<float> all(places.size() * n + 2 * n);
  float *const sum = all.data(), *const share = sum + n, *const far = share + n;
  const auto counts = [](float d) { return 1 / (d * d + 0x1p-20f); };
  for (size_t p = 0; p < places.size(); ++p) {
    const float px = float(places[p].x), py = float(places[p].y), half = float(places[p].half);
    for (size_t i = 0; i < n; ++i) {
      const float dx = x + float(int(i)) * step - px, d = std::sqrt(dx * dx + (y - py) * (y - py)), k = counts(d + by);
      far[p * n + i] = d, sum[i] += k * half, share[i] += k;
    }
  }
  std::ranges::fill(out, 0.f);
  for (size_t p = 0; p < places.size(); ++p) {
    const float half = float(places[p].half);
    for (size_t i = 0; i < n; ++i) {
      const float d = far[p * n + i], near = d > by ? d - by : 0, more = counts(near) - counts(d + by);
      sum[i] += more * half, share[i] += more;
      const float mean = sum[i] / share[i];
      out[i] = out[i] > mean ? out[i] : mean;
    }
  }
  for (float& r : out) r = r * 1.00001f + .01f;
}

int below(double v) { return int(v) - (v < int(v)); }  // floor, of what an int holds

// The shortest way from one colour to another across an edge, as a share of its softness: 1 without colours of its own.
double shortest(const scene::EdgeUse& e) {
  double out = 1;
  if (e.stops)
    for (size_t i = 1; i < e.stops->stops.size(); ++i)
      if (const auto &a = e.stops->stops[i - 1], &b = e.stops->stops[i]; a.color != b.color) out = std::min(out, (b.place - a.place) * (e.to - e.from));
  return out;
}

// How far from its outline an edge's pieces may lie: by a hundredth of the way between two colours, where that is more than
// the tenth of a pixel that a hard edge's may.
double slack_of(double half, double way) { return std::max(.02 * half * way, std::min(.02 * half, .1)); }

// A contour's pieces, those left out that a soft edge does not show: a chord's points lie within the slack of it, whose own
// ends then differ by less.
void simplify(std::span<const Segment> from, std::span<const Place> places, double half, double way, std::vector<Segment>& out) {
  constexpr size_t kAhead = 24;
  std::vector<double> slack(from.size() + 1, slack_of(half, way));  // where each piece begins, and where the last ends
  if (!places.empty()) {
    for (size_t i = 0; i < from.size(); ++i) slack[i] = slack_of(half_at(places, from[i].x0, from[i].y0), way);
    slack.back() = slack_of(half_at(places, from.back().x1, from.back().y1), way);
  }
  for (size_t i = 0; i < from.size();) {
    const double x = from[i].x0, y = from[i].y0;
    double least = slack[i];
    size_t next = i + 1;  // one past the last piece that the chord takes
    if (least > .05)
      for (size_t j = i + 1; j < std::min(from.size(), i + kAhead); ++j) {
        least = std::min({least, slack[j], slack[j + 1]});
        const double ex = from[j].x1 - x, ey = from[j].y1 - y, l = ex * ex + ey * ey, per = l > 0 ? 1 / l : 0;
        bool fits = least > .05;
        for (size_t k = i + 1; fits && k <= j; ++k) {
          const double vx = from[k].x0 - x, vy = from[k].y0 - y, t = std::clamp((vx * ex + vy * ey) * per, 0., 1.), dx = vx - t * ex, dy = vy - t * ey;
          fits = dx * dx + dy * dy <= least * least;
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

// What lies within `by` of a piece, row by row: the disc about each end, and the strip between them.
struct Near {
  double x0, y0, x1, y1, by, ex, ey, wide = 0, slope = 0;  // the strip's sides cross a row `wide` left and right of the piece's line
  Near(const Segment& s, double by_) : x0(s.x0), y0(s.y0), x1(s.x1), y1(s.y1), by(by_), ex(x1 - x0), ey(y1 - y0) {
    if (ey != 0) slope = ex / ey, wide = by * std::sqrt(ex * ex + ey * ey) / std::fabs(ey);
  }
  std::array<double, 2> on(double y) const {
    double lo = INFINITY, hi = -INFINITY;
    for (const auto& [cx, cy] : {std::pair{x0, y0}, std::pair{x1, y1}})
      if (const double rest = by * by - (y - cy) * (y - cy); rest >= 0) lo = std::min(lo, cx - std::sqrt(rest)), hi = std::max(hi, cx + std::sqrt(rest));
    if (ey != 0)
      for (const double side : {-wide, wide}) {  // where the row meets that side of the strip, if it does between its ends
        const double x = x0 + (y - y0) * slope + side, along = ((x - x0) * ex + (y - y0) * ey) / (ex * ex + ey * ey);
        if (along >= 0 && along <= 1) lo = std::min(lo, x), hi = std::max(hi, x);
      }
    return {lo, hi};
  }
};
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
  const float hard = EDGE_LEAST * float(net && net->leans ? net->fine : 1);  // as wide as a pixel is, at most
  const double most = std::max(half, double(hard));

  // The outline in pixels. What lies out of the frame by more than an edge reaches may be cut short.
  scene::Path32 decoded;
  const scene::Path32* path = d.geometry.path.get();
  if (d.geometry.kind == scene::GeometryRef::Kind::Resource) decoded = resource_path(resources, d.geometry.hash), path = &decoded;
  if (!path) throw std::invalid_argument("coverage2d: a soft edge without its path");
  if (path->verbs.empty()) return false;
  std::vector<curve::Point> points;
  points.reserve(path->points.size());
  const auto fits = [](double x, double y) { return std::fabs(x) < 0x1p22 && std::fabs(y) < 0x1p22; };
  for (const auto& p : path->points) {
    const double x = px[0] * p[0] + px[2] * p[1] + px[4], y = px[1] * p[0] + px[3] * p[1] + px[5];
    if (net && net->leans && !fits(x, y)) {
      // Cut the original loops, not their rounded vertices: the winding may come from far beyond the frame.
      decoded = clipped_edge(*path, px, width, height, most + 2);
      path = &decoded;
      if (path->verbs.empty()) return false;
      points.clear();
      for (const auto& q : path->points) points.push_back({q[0], q[1]});
      break;
    }
    points.push_back({float(x), float(y)});
  }
  if (std::ranges::any_of(points, [&](const curve::Point& p) { return !fits(p.x, p.y); })) {
    if (net && net->leans) throw std::invalid_argument("coverage2d: a soft edge too large for its plane");
    return false;
  }
  std::vector<curve::Verb> verbs(path->verbs.size());
  std::ranges::transform(path->verbs, verbs.begin(), [](uint8_t v) { return curve::Verb(v); });
  const float beside = float(most) + 2;
  const curve::Bounds view{-beside, -beside, float(width) + beside, float(height) + beside};
  std::vector<uint32_t> starts;
  std::vector<Segment> lines, pieces;
  const double least = places.empty() ? half : places.back().half, way = shortest(e);
  curve::flatten(curve::Path::from(verbs, points), {}, float(std::clamp(.5 * slack_of(least, way), .03, double(curve::kMaxDeviceTolerance))), lines, {nullptr, &view, &starts});
  std::vector<std::vector<Segment>> contours;
  for (size_t k = 0; k < starts.size(); ++k) {
    const size_t from = starts[k], end = k + 1 < starts.size() ? starts[k + 1] : lines.size();
    if (from == end) continue;
    simplify(std::span(lines).subspan(from, end - from), places, half, way, contours.emplace_back());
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
  if (const auto [at, strength] = place_grain(e.grain, net ? net->frame : px, resources, store, to.pictures, net); strength > 0)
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
  while (shift < (net && net->leans ? 16 : 8) && work(shift) > 1 << 17) ++shift;
  const auto [x0, y0, x1, y1] = over(shift);
  const int columns = x1 - x0 + 1, rows = y1 - y0 + 1, cell = 1 << shift;
  const size_t cells = size_t(columns) * rows;
  const double by = .7072 * cell + 1;  // from its middle to all that a cell's pixels ask for
  const auto middle = [&](int c, float offset) { return float(c * cell + cell / 2) + offset; };
  std::vector<float> reach;  // squared, where it is not the same everywhere
  if (!places.empty()) {
    reach.resize(cells);
    for (int cy = 0; cy < rows; ++cy) {
      const std::span<float> row = std::span(reach).subspan(size_t(cy) * columns, size_t(columns));
      most_near(places, middle(x0, 0), middle(y0 + cy, 0), float(cell), float(by), row);
      for (float& r : row) r = std::max(r, hard) + float(by), r *= r;
    }
  }

  // Each piece with each cell that it is near enough to, the pieces in their order.
  std::vector<std::array<uint32_t, 2>> near;
  size_t found = 0;
  const double per_cell = 1. / cell;
  std::vector<uint32_t> counts(cells);
  std::vector<int> turns(size_t(columns + 1) * rows);  // what the winding gains from a cell to the next
  for (uint32_t i = 0; i < pieces.size(); ++i) {
    const Segment& s = pieces[i];
    const Near about(s, most + by);
    const auto first = [&](double lo, int from) { return std::max(-below((cell / 2 - lo) * per_cell) - from, 0); };
    const auto last = [&](double hi, int from, int n) { return std::min(below((hi - cell / 2) * per_cell) - from, n - 1); };
    const double per = 1 / (about.ex * about.ex + about.ey * about.ey);
    for (int cy = first(std::min(about.y0, about.y1) - about.by, y0), end = last(std::max(about.y0, about.y1) + about.by, y0, rows); cy <= end; ++cy) {
      const double my = middle(y0 + cy, 0);
      const auto [lo, hi] = about.on(my);
      if (!(lo <= hi)) continue;
      const int from = first(lo, x0), to_ = last(hi, x0, columns);
      if (from > to_) continue;
      if (near.size() < found + size_t(columns)) near.resize(2 * near.size() + size_t(columns));
      const uint32_t row = uint32_t(cy) * uint32_t(columns);
      for (int cx = from; cx <= to_; ++cx) {
        const uint32_t at = row + uint32_t(cx);
        bool is = true;
        if (!reach.empty()) {
          const double vx = middle(x0 + cx, 0) - about.x0, vy = my - about.y0, t = std::clamp((vx * about.ex + vy * about.ey) * per, 0., 1.);
          const double dx = vx - t * about.ex, dy = vy - t * about.ey;
          is = dx * dx + dy * dy <= reach[at];
        }
        near[found] = {at, i}, found += is, counts[at] += is;
      }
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
      w[EDGE_HEADER + 2 * at + 1] = counts[at] << 8 | uint32_t(std::clamp(turn, -128, 127) + 128);
      if (counts[at] || inside(turn)) shows = {std::min(shows[0], cx), std::min(shows[1], cy), std::max(shows[2], cx), std::max(shows[3], cy)};
      listed += std::exchange(counts[at], listed);  // from here on, where the cell's next piece goes
    }
  if (shows[2] < 0) {
    if (w[EDGE_GRAIN]) to.pictures.pop_back();
    return false;
  }
  w.reserve(w.size() + listed + 4 * (pieces.size() + places.size() + 1));
  const size_t list = w.size();
  w.resize((list + listed + 3) / 4 * 4);
  for (size_t k = 0; k < found; ++k) w[list + counts[near[k][0]]++] = near[k][1];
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
                        std::vector<PlacedPicture>& pictures, const PlacedNet* net) {
  const bool leans = net && net->leans;
  if (grain.image.is_zero()) return {};
  const Affine2d map = after(px, grain.place);
  // An image seen so small that a pixel holds several of its own has no grain left to break anything up with.
  const double wide = std::sqrt(std::fabs(map[0] * map[3] - map[1] * map[2]));
  const float strength = float(std::min(grain.strength, 1.) * (leans ? 1. : std::min(2 * wide, 1.)));  // on a plane that differs (grain_at)
  if (!(strength > 0)) return {};
  auto of = place_image({grain.image, grain.wrap_u, grain.wrap_v}, false, map, resources, store.images(), leans, net && net->within);
  if (!of) return {};
  pictures.push_back(std::move(*of));
  return {uint32_t(pictures.size() - 1), strength};
}

}  // namespace palladion::render::coverage2d
