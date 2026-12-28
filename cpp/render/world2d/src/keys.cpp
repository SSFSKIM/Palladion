#include "palladion/render/world2d/keys.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "nine.h"

namespace palladion::render::world2d {
namespace {

using Three = std::array<double, 3>;
double dot(const Three& a, const Three& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Three cross(const Three& a, const Three& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
Three unit(const Three& a) {
  const double l = std::sqrt(dot(a, a));
  return {a[0] / l, a[1] / l, a[2] / l};
}

/// The largest and the least that anything on the plane is seen larger from one place than from another: the least and the most
/// singular values of the map between what two eyes see about them, from any place of a step to the middle of it.
double worst_place() {
  static const double worst = [] {
    double least = 1;
    const double middle = std::sqrt(kKeyHeights), low = 1 / middle, side = .5 * kKeyAlong * low;
    const auto metric = [](const Three& eye, double x, double y) {  // of the directions, by the plane's x and y
      const Three d{x - eye[0], y - eye[1], -eye[2]};
      const double r = std::sqrt(dot(d, d));
      const double u = d[0] / r, v = d[1] / r;
      return Three{(1 - u * u) / (r * r), -u * v / (r * r), (1 - v * v) / (r * r)};
    };
    for (const double h : {low, 1., middle})
      for (const double sx : {-side, 0., side})
        for (const double sy : {-side, 0., side})
          for (double r = .02; r < 400; r *= 1.05)
            for (int j = 0; j < 16; ++j) {
              const double x = r * std::cos(j * std::numbers::pi / 8), y = r * std::sin(j * std::numbers::pi / 8);
              const Three a = metric({sx, sy, h}, x, y), b = metric({0, 0, 1}, x, y);
              const double area = a[0] * a[2] - a[1] * a[1], t = (b[0] * a[2] + b[2] * a[0] - 2 * b[1] * a[1]) / area, q = (b[0] * b[2] - b[1] * b[1]) / area;
              least = std::min(least, std::sqrt(std::max(0., .5 * (t - std::sqrt(std::max(0., t * t - 4 * q))))));
            }
    return least;
  }();
  return worst;
}

struct Point {
  double x = 0, y = 0;
};
std::vector<Point> corners(const std::array<double, 4>& box) { return {{box[0], box[1]}, {box[2], box[1]}, {box[2], box[3]}, {box[0], box[3]}}; }
/// What of a convex shape lies where a x + b y + c is not below 0.
std::vector<Point> cut(const std::vector<Point>& of, const Three& by) {
  std::vector<Point> out;
  const auto at = [&](const Point& p) { return by[0] * p.x + by[1] * p.y + by[2]; };
  for (std::size_t k = 0; k < of.size(); ++k) {
    const Point &p = of[k], &q = of[(k + 1) % of.size()];
    const double a = at(p), b = at(q);
    if (a >= 0) out.push_back(p);
    if ((a >= 0) != (b >= 0)) out.push_back({p.x + (q.x - p.x) * (a / (a - b)), p.y + (q.y - p.y) * (a / (a - b))});
  }
  return out;
}

/// What of a box of the plane the frame sees within its window, no nearer than `nearest`.
std::vector<Point> seen_of(const Nine& to, const std::array<double, 4>& box, const std::array<double, 4>& window, double nearest) {
  const auto row = [&](std::size_t r, double by, double less) { return Three{by * to[3 * r] - less * to[6], by * to[3 * r + 1] - less * to[7], by * to[3 * r + 2] - less * to[8]}; };
  auto out = cut(corners(box), {to[6], to[7], to[8] - nearest});
  out = cut(out, row(0, 1, window[0])), out = cut(out, row(1, 1, window[1]));
  return cut(cut(out, row(0, -1, -window[2])), row(1, -1, -window[3]));
}

}  // namespace

double nearest_seen(const std::array<double, 9>& to_pixels, const std::array<double, 4>& box, const std::array<double, 4>& window) {
  double out = HUGE_VAL;
  for (const Point& p : seen_of(to_pixels, box, window, 1e-6)) out = std::min(out, through(to_pixels, p.x, p.y)[2]);
  return out;
}

std::optional<PlaneKey> plane_key(const KeyAsk& ask) {
  const double height = std::fabs(ask.middle.at[2]);
  if (!(height > 0) || !(ask.box[0] < ask.box[2]) || !(ask.box[1] < ask.box[3])) return std::nullopt;
  PlaneKey out;
  // The place.
  const std::int32_t side = ask.middle.at[2] < 0 ? -1 : 1, rise = std::int32_t(std::floor(std::log(height) / std::log(kKeyHeights) + ask.stagger[0]));
  const double low = std::pow(kKeyHeights, rise - ask.stagger[0]), step = kKeyAlong * low;
  Three eye{0, 0, side * low * std::sqrt(kKeyHeights)};
  for (std::size_t i = 0; i < 2; ++i) {
    const double at = std::floor(ask.middle.at[i] / step + ask.stagger[1 + i]);
    if (!(std::fabs(at) < 1e9)) return std::nullopt;
    eye[i] = (at + .5 - ask.stagger[1 + i]) * step;
  }
  // The direction: the axis it is nearest to, the turns from that to the two others, and how the picture is rolled.
  const double turn = std::min(kKeyTurns, std::atan(ask.widest));
  const auto& [right, up, ahead] = ask.middle.axes;
  std::size_t axis = 0;
  for (std::size_t i = 1; i < 3; ++i)
    if (std::fabs(ahead[i]) > std::fabs(ahead[axis])) axis = i;
  const std::int32_t sign = ahead[axis] < 0 ? -1 : 1;
  const std::array<std::size_t, 2> others{(axis + 1) % 3, (axis + 2) % 3};
  std::array<std::int32_t, 2> turns;
  Three look{};
  look[axis] = sign;
  for (std::size_t i = 0; i < 2; ++i) {
    turns[i] = std::int32_t(std::lround(std::atan(ahead[others[i]] / std::fabs(ahead[axis])) / turn));
    look[others[i]] = std::tan(turns[i] * turn);
  }
  look = unit(look);
  Three upright{};
  upright[axis == 2 ? 1 : 2] = 1;
  const Three across = unit(cross(look, upright)), over = cross(across, look);
  const std::int32_t roll = std::int32_t(std::lround(std::atan2(dot(up, across), dot(up, over)) / kKeyTurns));
  const double c = std::cos(roll * kKeyTurns), s = std::sin(roll * kKeyTurns);
  Three key_up, key_right;
  for (std::size_t i = 0; i < 3; ++i) key_up[i] = c * over[i] + s * across[i], key_right[i] = c * across[i] - s * over[i];
  // One that passes a step in fewer than twelve frames is not worth making: by what it does while the shutter is open.
  constexpr double kFast = 1. / 24;
  double way = 0;
  for (std::size_t i = 0; i < 3; ++i) way = std::max(way, std::fabs(ask.closes.at[i] - ask.opens.at[i]) / step);
  for (std::size_t k = 0; k < 3; ++k) {
    const Three &a = ask.opens.axes[k], &b = ask.closes.axes[k];
    way = std::max(way, std::sqrt(dot(cross(a, b), cross(a, b))) / (k == 2 ? turn : kKeyTurns));
  }
  if (way > kFast || ask.opens.at[2] * ask.closes.at[2] <= 0) return std::nullopt;

  // The cells: enough for every eye of the step, however it looks. The lens is taken in eighths of a doubling.
  const double lens = std::exp2(std::ceil(8 * std::log2(ask.focal) - 1e-6) / 8), wide = std::atan(ask.widest), off = std::min(turn * std::numbers::sqrt2 / 2, wide);
  const double aside = std::cos(wide - off) / std::cos(wide);
  out.focal = ask.cells * lens * aside * aside / worst_place();
  const auto rows = [&](std::size_t r, const Three& by, double scale) { out.to_cells[3 * r] = scale * by[0], out.to_cells[3 * r + 1] = scale * by[1], out.to_cells[3 * r + 2] = -scale * dot(by, eye); };
  rows(0, key_right, out.focal), rows(1, key_up, -out.focal), rows(2, look, 1);
  out.nearest = .02 * std::fabs(eye[2]);

  // What the frame reads of the drawing: a convex shape of the plane.
  const Nine& to = ask.to_pixels;
  const std::vector<Point> shape = seen_of(to, ask.box, {ask.window[0] - 1, ask.window[1] - 1, ask.window[2] + 1, ask.window[3] + 1}, ask.nearest);
  if (shape.size() < 3) return std::nullopt;
  const Nine back = adjoint(to);
  const double size = determinant(to);
  if (!(size != 0) || !std::isfinite(size)) return std::nullopt;
  out.read = product(out.to_cells, back);
  for (double& v : out.read) v /= size;
  // Told along its outline, where each has its worst.
  std::vector<Point> cells;
  out.least = HUGE_VAL, out.seen = {HUGE_VAL, HUGE_VAL, -HUGE_VAL, -HUGE_VAL};
  constexpr int kEach = 4;
  for (std::size_t k = 0; k < shape.size(); ++k)
    for (int e = 0; e < kEach; ++e) {
      const Point &a = shape[k], &b = shape[(k + 1) % shape.size()];
      const Point p{a.x + (b.x - a.x) * e / kEach, a.y + (b.y - a.y) * e / kEach};
      const Three seen = through(to, p.x, p.y), kept = through(out.to_cells, p.x, p.y);
      const Three from{p.x - eye[0], p.y - eye[1], -eye[2]};
      if (!(kept[2] > .15 * std::sqrt(dot(from, from))) || !(kept[2] > 2 * out.nearest)) return std::nullopt;
      const double x = seen[0] / seen[2], y = seen[1] / seen[2], w = out.read[6] * x + out.read[7] * y + out.read[8];
      const double u = kept[0] / kept[2], v = kept[1] / kept[2];
      const std::array<double, 4> by{(out.read[0] - u * out.read[6]) / w, (out.read[1] - u * out.read[7]) / w, (out.read[3] - v * out.read[6]) / w, (out.read[4] - v * out.read[7]) / w};
      const double sum = by[0] * by[0] + by[1] * by[1] + by[2] * by[2] + by[3] * by[3], area = by[0] * by[3] - by[1] * by[2], apart = std::sqrt(std::max(0., sum * sum - 4 * area * area));
      out.least = std::min(out.least, std::sqrt(std::max(0., .5 * (sum - apart)))), out.most = std::max(out.most, std::sqrt(.5 * (sum + apart)));
      // The read takes a pixel's sides as leaning by less than half a cell a cell.
      if (!(std::fabs(by[1]) < .6 * std::fabs(by[3])) || !(std::fabs(by[2]) < .6 * std::fabs(by[0]))) return std::nullopt;
      cells.push_back({u, v});
      out.seen = {std::min(out.seen[0], x), std::min(out.seen[1], y), std::max(out.seen[2], x), std::max(out.seen[3], y)};
    }
  if (!(out.least > .9 * ask.cells) || !(out.most < 5 * ask.cells) || !(out.most < 9)) return std::nullopt;

  // Where the drawing ends in the key's picture, whatever the frame sees of it, and half a pixel more.
  const auto whole = cut(corners(ask.box), {out.to_cells[6], out.to_cells[7], out.to_cells[8] - out.nearest});
  std::array<double, 4> ends{HUGE_VAL, HUGE_VAL, -HUGE_VAL, -HUGE_VAL};
  for (const Point& p : whole) {
    const Three at = through(out.to_cells, p.x, p.y);
    const double u = at[0] / at[2], v = at[1] / at[2];
    ends = {std::min(ends[0], u), std::min(ends[1], v), std::max(ends[2], u), std::max(ends[3], v)};
  }
  for (std::size_t i = 0; i < 4; ++i) out.cover[i] = std::int32_t(std::clamp(i < 2 ? std::floor((ends[i] - 8) / 16) : std::ceil((ends[i] + 8) / 16), -1e7, 1e7));

  // The parts that it reaches into, by what separates a rectangle and a convex shape.
  const double reach = .75 * out.most + 4, part = 16 * kKeyPart;
  std::array<double, 4> over_all{HUGE_VAL, HUGE_VAL, -HUGE_VAL, -HUGE_VAL};
  double turned = 0;
  for (std::size_t k = 0; k < cells.size(); ++k) {
    const Point &p = cells[k], &q = cells[(k + 1) % cells.size()];
    over_all = {std::min(over_all[0], p.x), std::min(over_all[1], p.y), std::max(over_all[2], p.x), std::max(over_all[3], p.y)};
    turned += p.x * q.y - p.y * q.x;
  }
  std::array<std::int32_t, 4> range;
  for (std::size_t i = 0; i < 4; ++i) {
    const double at = std::floor((over_all[i] + (i < 2 ? -reach : reach)) / part);
    if (!(std::fabs(at) < 4096)) return std::nullopt;
    range[i] = std::int32_t(at);
  }
  for (std::int32_t j = range[1]; j <= range[3]; ++j)
    for (std::int32_t i = range[0]; i <= range[2]; ++i) {
      const std::array<double, 4> r{i * part - reach, j * part - reach, (i + 1) * part + reach, (j + 1) * part + reach};
      bool apart = false;
      for (std::size_t k = 0; k < cells.size() && !apart; ++k) {
        const Point &p = cells[k], &q = cells[(k + 1) % cells.size()];
        const double nx = (turned > 0 ? 1 : -1) * (p.y - q.y), ny = (turned > 0 ? 1 : -1) * (q.x - p.x);  // into the shape
        apart = nx * ((nx > 0 ? r[2] : r[0]) - p.x) + ny * ((ny > 0 ? r[3] : r[1]) - p.y) < 0;
      }
      if (apart || i * kKeyPart >= out.cover[2] || (i + 1) * kKeyPart <= out.cover[0] || j * kKeyPart >= out.cover[3] || (j + 1) * kKeyPart <= out.cover[1]) continue;
      out.parts.push_back({i, j});
    }
  if (out.parts.empty()) return std::nullopt;
  return out;
}

}  // namespace palladion::render::world2d
