#include "reach.h"

#include <algorithm>
#include <bit>
#include <cmath>

#include "palladion/render/coverage2d/paint_layout.h"

namespace palladion::render::coverage2d {
namespace {
using Row = std::array<double, 3>;
double at(const Row& r, double x, double y) { return r[0] * x + r[1] * y + r[2]; }
Row sum(double a, const Row& x, double b, const Row& y) { return {a * x[0] + b * y[0], a * x[1] + b * y[1], a * x[2] + b * y[2]}; }
struct Box3 {
  std::array<double, 3> lo, hi;
};
// Four numbers times the place, whose fourth is one.
Row of(const double* m, const std::array<Row, 4>& p) {
  Row out{};
  for (size_t k = 0; k < 4; ++k)
    for (size_t i = 0; i < 3; ++i) out[i] += m[k] * p[k][i];
  return out;
}
}  // namespace

// Every step from a pixel to the place in the picture is a central projection or an affine map, so their product is one 3 by 3 matrix: a cell
// goes to the hull of where its corners go, and what is a quotient of two forms is largest at one of them.
CastReach::CastReach(const scene::FormPiece* plane, const scene::Affine2d& t, double lift, double strays, const PlacedNet* net) : strays_(strays) {
  const Row x{t[0], t[2], t[4]}, y{t[1], t[3], t[5]}, one{0, 0, 1};
  if (plane) {  // onGround's, times its divisor
    const auto &n = plane->from, &e = plane->to;
    const double k = e[2], both = n[2] + k * (n[0] * e[0] + n[1] * e[1] + n[3]);
    Row z, d;
    for (size_t i = 0; i < 3; ++i) {
      z[i] = -(n[0] * x[i] + n[1] * y[i] + n[3] * one[i]);
      d[i] = (n[2] + k * (n[0] * e[0] + n[1] * e[1])) * one[i] - k * (n[0] * x[i] + n[1] * y[i]);
    }
    place_ = {sum(both, x, k * e[0], z), sum(both, y, k * e[1], z), z, d};
  } else {
    place_ = {x, y, Row{}, one};
  }
  place_[2] = sum(1, place_[2], lift, place_[3]);
  if (net && net->leans) {
    const auto word = [&](size_t i) { return double(std::bit_cast<float>(net->words[i])); };
    const Row q{word(PLANE_Q), word(PLANE_Q + 1), word(PLANE_Q + 2)}, u{word(PLANE_U), word(PLANE_U + 1), word(PLANE_U + 2)}, v{word(PLANE_V), word(PLANE_V + 1), word(PLANE_V + 2)};
    // One over Q at the pixel that sees a place: the third row of the inverse of (U, V, Q).
    const Row back{v[0] * q[1] - v[1] * q[0], u[1] * q[0] - u[0] * q[1], u[0] * v[1] - u[1] * v[0]};
    const double det = u[2] * back[0] + v[2] * back[1] + q[2] * back[2];
    leans_ = {{u, v, q, {back[0] / det, back[1] / det, back[2] / det}}};
    strays_ += .5;  // a place there is in the cell of the number below it
  }
}

bool CastReach::sheet(const scene::FormCaster& c, const scene::FormLight& lamp, const scene::Affine2d& read, const std::vector<PictureShows>& levels,
                      const ReachCells& cells, const std::function<void(size_t)>& at_cell) const {
  return over(c, lamp, read, levels, cells, 1, [&](const std::array<int, 4>& of, const Blurs&) { at_cell(size_t(of[1]) * size_t(cells.columns) + size_t(of[0])); });
}

std::optional<CastReach::Blurs> CastReach::blurs(const scene::FormCaster& c, const scene::FormLight& lamp, const scene::Affine2d& read,
                                                 const std::vector<PictureShows>& levels, const ReachCells& cells) const {
  Blurs all{INFINITY, 0};
  const auto more = [&](const std::array<int, 4>&, const Blurs& b) { all = {std::min(all.lo, b.lo), std::max(all.hi, b.hi)}; };
  if (!over(c, lamp, read, levels, cells, 1, more)) return std::nullopt;
  return all;
}

// `at_block`: for the cells from (x0, y0) up to (x1, y1), and how much is blurred there.
bool CastReach::over(const scene::FormCaster& c, const scene::FormLight& lamp, const scene::Affine2d& read, const std::vector<PictureShows>& levels,
                     const ReachCells& cells, int step, const std::function<void(const std::array<int, 4>&, const Blurs&)>& at_block) const {
  if (!c.stands || c.over_all || c.inverse || levels.empty()) return false;
  const double* s = c.stands->data();
  const auto& p = place_;
  // The meeting of the way to the lamp with the sheet, times what makes it so, that being above 0 where they meet.
  const Row off = of(s, p);  // of a place from the sheet
  const double there = s[0] * lamp.lamp[0] + s[1] * lamp.lamp[1] + s[2] * lamp.lamp[2] + (lamp.far ? 0 : s[3]);
  if (!(std::fabs(there) > 1e-9)) return false;
  const double side = there > 0 ? 1 : -1;
  std::array<Row, 4> h;
  for (size_t k = 0; k < 4; ++k) h[k] = sum(std::fabs(there), p[k], k < 3 ? -side * lamp.lamp[k] : lamp.far ? 0 : -side, off);
  const Row X = of(s + 4, h), Y = of(s + 8, h), D = of(s + 12, h);
  const Row U = sum(1, sum(read[0], X, read[2], Y), read[4], D), V = sum(1, sum(read[1], X, read[3], Y), read[5], D);
  const double crisp = s[17], gains = s[18], turns = maps::widths(read[0], read[1], read[2], read[3])[0];
  const double way = lamp.lamp[0] * lamp.lamp[0] + lamp.lamp[1] * lamp.lamp[1] + lamp.lamp[2] * lamp.lamp[2];  // of a far one
  const double bends = leans_ ? .5 * std::hypot((*leans_)[2][0], (*leans_)[2][1]) * std::hypot((*leans_)[3][0], (*leans_)[3][1]) : 0;
  // What of the picture one that blurs by the k-th reads: also all that the sharper ones have.
  std::vector<PictureShows> upto = levels;
  for (size_t k = 1; k < upto.size(); ++k) {
    auto& b = upto[k].box;
    const auto& a = upto[k - 1].box;
    b = {std::min(a[0], b[0]), std::min(a[1], b[1]), std::max(a[2], b[2]), std::max(a[3], b[3])};
  }

  struct Corner {
    double u, v, over, under;  // of the picture; one over D; the least of what is to be above 0
    double before, slope, open, foot, way;
    double off;  // from the sheet towards the lamp, over D
    std::array<double, 3> here;
  };
  const auto corner = [&](double x, double y) {
    Corner o;
    const double d = at(D, x, y), w = at(h[3], x, y), f = at(off, x, y), one = at(p[3], x, y), by = 1 / one;
    o.over = 1 / d, o.open = w * o.over, o.u = at(U, x, y) * o.over, o.v = at(V, x, y) * o.over;
    const std::array<double, 3> here{at(p[0], x, y) * by, at(p[1], x, y) * by, at(p[2], x, y) * by};
    // How far before the sheet: beyond it nothing is read, but rounding may not say so.
    o.before = -side * f * by + 1e-5 * (1 + std::fabs(s[3]) + std::fabs(s[0] * here[0]) + std::fabs(s[1] * here[1]) + std::fabs(s[2] * here[2]));
    if (one <= 2 * PLANE_HORIZON) o.before = INFINITY;
    o.under = one <= 2 * PLANE_HORIZON ? 0 : std::min(d, w);
    double square = way;
    if (!lamp.far) {
      square = 0;
      for (size_t k = 0; k < 3; ++k) square += (lamp.lamp[k] - here[k]) * (lamp.lamp[k] - here[k]);
    }
    o.off = -side * f * o.over, o.way = std::sqrt(square), o.here = here;
    // What X over D and Y over D gain by a pixel, times D squared: linear in the pixel.
    const double a = at(X, x, y), b = at(Y, x, y);
    double all = 0;
    for (size_t k = 0; k < 2; ++k) {
      const double i = X[k] * d - a * D[k], j = Y[k] * d - b * D[k];
      all += i * i + j * j;
    }
    o.slope = std::sqrt(all), o.foot = 1;
    if (leans_) {
      const auto& [lu, lv, q, over] = *leans_;
      const double i = x - .5, j = y - .5;  // a pixel's number
      double gains = 0;
      for (size_t k = 0; k < 2; ++k) gains += (lu[k] - i * q[k]) * (lu[k] - i * q[k]) + (lv[k] - j * q[k]) * (lv[k] - j * q[k]);
      o.foot = std::fabs(at(over, i, j)) * std::sqrt(gains);
    }
    return o;
  };
  // How far beside them the middle of a pixel can lie that shows a part of the outermost: on a plane that leans as much as it covers there.
  double beside = 2;
  if (leans_)
    for (int turn = 0; turn < 2; ++turn) {
      double foot = 0;
      for (const double y : {cells.y - beside, cells.y + cells.rows * cells.side + beside})
        for (const double x : {cells.x - beside, cells.x + cells.columns * cells.side + beside}) foot = std::max(foot, corner(x, y).foot);
      beside = 2 + .75 * std::min(foot, 1e6);
    }
  // Whether a pixel of the cells from (x0, y0) up to (x1, y1) may, and with what blur.
  const auto may = [&](int x0, int y0, int x1, int y1) -> std::optional<Blurs> {
    // The outermost cells are of what lies past them too, as a border's pixels do. A stroke has its light from beside it.
    const auto edge = [&](double from, int k, int most, double side) { return from + k * cells.side + side * (strays_ + (k == 0 || k == most ? beside : 0)); };
    double under = INFINITY, before = -INFINITY, over = 0, foot = 0, slope = 0, open = 0;
    double least_open = INFINITY, near = INFINITY, away = -INFINITY, way = 0;
    Box3 lies{{INFINITY, INFINITY, INFINITY}, {-INFINITY, -INFINITY, -INFINITY}};
    std::array<double, 4> b{INFINITY, INFINITY, -INFINITY, -INFINITY};
    for (const double y : {edge(cells.y, y0, cells.rows, -1), edge(cells.y, y1, cells.rows, 1)})
      for (const double x : {edge(cells.x, x0, cells.columns, -1), edge(cells.x, x1, cells.columns, 1)}) {
        const Corner o = corner(x, y);
        under = std::min(under, o.under), before = std::max(before, o.before), over = std::max(over, o.over), open = std::max(open, o.open);
        foot = std::max(foot, o.foot), slope = std::max(slope, o.slope);
        least_open = std::min(least_open, o.open), near = std::min(near, o.off), away = std::max(away, o.off), way = std::max(way, o.way);
        for (size_t k = 0; k < 3; ++k) lies.lo[k] = std::min(lies.lo[k], o.here[k]), lies.hi[k] = std::max(lies.hi[k], o.here[k]);
        b = {std::min(b[0], o.u), std::min(b[1], o.v), std::max(b[2], o.u), std::max(b[3], o.v)};
      }
    if (!(before > 0)) return std::nullopt;  // all of it lies behind the sheet
    if (!(under > 0)) return Blurs{0, INFINITY};  // some of it goes through the lamp's or the eye's own plane
    // What a pixel of the picture gains is not linear along a cell: by its second differences it is at most so much more between the corners.
    const double long_ = cells.side * std::max(x1 - x0, y1 - y0) + 2 * (beside + strays_), pixel = foot + bends * long_ * long_, gain = slope * over * over;
    // The blur is the larger of two products whose parts are each largest at a corner.
    const double blur = std::max(1.01 * std::max(crisp * open, gains * std::max(away, 0.) * way), .3 * pixel * gain);
    const auto level = std::ranges::find_if(upto, [&](const PictureShows& l) { return l.width >= blur; });
    const auto& shows = (level == upto.end() ? upto.back() : *level).box;
    const double more = .51 * pixel * gain * turns;
    if (b[2] + more < shows[0] || b[3] + more < shows[1] || b[0] - more > shows[2] || b[1] - more > shows[3]) return std::nullopt;
    // And no less than this: nothing between the corners is nearer to the lamp than the farthest is by more than they lie apart.
    const double least_way = lamp.far ? way : std::max(0., way - std::hypot(lies.hi[0] - lies.lo[0], lies.hi[1] - lies.lo[1], lies.hi[2] - lies.lo[2]));
    return Blurs{.99 * std::max(crisp * least_open, gains * std::max(near, 0.) * least_way), blur};
  };
  const auto mark = [&](const auto& self, int x0, int y0, int x1, int y1) -> void {
    const auto read_with = may(x0, y0, x1, y1);
    if (!read_with) return;
    if (x1 - x0 <= step && y1 - y0 <= step) return at_block({x0, y0, x1, y1}, *read_with);
    const int x = x1 - x0 > 1 ? (x0 + x1) / 2 : x1, y = y1 - y0 > 1 ? (y0 + y1) / 2 : y1;
    self(self, x0, y0, x, y);
    if (x < x1) self(self, x, y0, x1, y);
    if (y < y1) self(self, x0, y, x, y1);
    if (x < x1 && y < y1) self(self, x, y, x1, y1);
  };
  mark(mark, 0, 0, cells.columns, cells.rows);
  return true;
}

}  // namespace palladion::render::coverage2d
