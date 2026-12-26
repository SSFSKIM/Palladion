#include "lines.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

#include "world.h"

namespace palladion::reference::scene {
namespace {
Vec mixed(const Vec& a, const Vec& b, double t) { return a * (1 - t) + b * t; }
double mixed(double a, double b, double t) { return a * (1 - t) + b * t; }
Vec encoded(const Vec& c) { return {encode(c.x), encode(c.y), encode(c.z)}; }
double& of(Vec& v, int k) { return k == 0 ? v.x : k == 1 ? v.y : v.z; }

/// The least way between two straight pieces.
double apart(const Vec& a0, const Vec& a1, const Vec& b0, const Vec& b1) {
  const Vec u = a1 - a0, v = b1 - b0, w = a0 - b0;
  const double uu = dot(u, u), uv = dot(u, v), vv = dot(v, v), uw = dot(u, w), vw = dot(v, w), d = uu * vv - uv * uv;
  double least = 1e300;
  const auto take = [&](double s, double t) { least = std::min(least, length(w + u * std::clamp(s, 0.0, 1.0) - v * std::clamp(t, 0.0, 1.0))); };
  if (d > 1e-14 * uu * vv) {
    const double s = (uv * vw - vv * uw) / d, t = (uu * vw - uv * uw) / d;
    if (s >= 0 && s <= 1 && t >= 0 && t <= 1) take(s, t);
  }
  // Else one of the four ends is nearest.
  for (const double s : {0.0, 1.0}) take(s, vv > 0 ? (vw + s * uv) / vv : 0);
  for (const double t : {0.0, 1.0}) take(uu > 0 ? (t * uv - uw) / uu : 0, t);
  return least;
}
}  // namespace

Line::Point between(const Line& line, const Line::Point& a, const Line::Point& b, double t) {
  Line::Point out{.at = mixed(a.at, b.at, t), .width = mixed(a.width, b.width, t), .opacity = mixed(a.opacity, b.opacity, t), .much = mixed(a.much, b.much, t)};
  if (line.encoded) out.color = decode(mixed(encoded(a.color), encoded(b.color), t));
  else if (out.opacity > 0) out.color = mixed(a.color * a.opacity, b.color * b.opacity, t) / out.opacity;
  return out;
}

Lines::Lines(const std::vector<Line>& lines, const Camera& camera)
    : lines_(lines), perspective_(camera.perspective), height_(camera.height), pixel_(camera.pixel), near_(std::max(camera.near, 1e-9)), far_(camera.far), focus_(std::max(camera.focus, camera.near)) {
  if (!perspective_) near_ = camera.near;
  for (std::uint32_t l = 0; l < lines_.size(); ++l) {
    const Line& line = lines_[l];
    const std::uint32_t first = std::uint32_t(corners_.size()), many = std::uint32_t(line.points.size());
    if (line.dot && many != 1) throw std::runtime_error(line.name + ": a point in space is one");
    for (const Line::Point& p : line.points) {
      if (!finite(p.at) || !finite(p.color) || !std::isfinite(p.width) || !std::isfinite(p.opacity) || !std::isfinite(p.much)) throw std::runtime_error(line.name + ": a line's point is not finite");
      const Vec in = p.at - camera.place.at;
      // Light goes with its opacity, so what is mixed is the two together.
      corners_.push_back({{dot(in, camera.place.x), dot(in, camera.place.y), -dot(in, camera.place.z)}, std::max(p.width, 0.0), line.encoded ? encoded(p.color) : p.color * p.opacity, p.opacity, p.much});
    }
    firsts_.push_back(first);
    const std::uint32_t pieces = many < 2 ? many : line.closed && many > 2 ? many : many - 1;
    for (std::uint32_t k = 0; k < pieces; ++k) pieces_.push_back(piece(l, k));
  }
  if (!pieces_.empty()) box(0, std::uint32_t(pieces_.size()));
}

Lines::Piece Lines::piece(std::uint32_t l, std::uint32_t k) const {
  const std::uint32_t first = firsts_[l], many = std::uint32_t(lines_[l].points.size());
  const bool round = lines_[l].closed && many > 2;
  return {l, k, first + k, first + (k + 1) % many, !round && k == 0, !round && k + 2 >= many};
}

std::uint32_t Lines::box(std::uint32_t from, std::uint32_t to) {
  const std::uint32_t here = std::uint32_t(boxes_.size());
  Box b{{1e300, 1e300, 1e300}, {-1e300, -1e300, -1e300}};
  double wide = 0, share = pixel_;  // the widest in metres and in the picture
  for (std::uint32_t k = from; k < to; ++k)
    for (const std::uint32_t c : {pieces_[k].a, pieces_[k].b}) {
      const Corner& p = corners_[c];
      for (int i = 0; i < 3; ++i) of(b.low, i) = std::min(b.low[i], p.at[i]), of(b.high, i) = std::max(b.high[i], p.at[i]);
      double& most = lines_[pieces_[k].line].in_picture ? share : wide;
      most = std::max(most, p.width);
    }
  // As far out as anything of them is drawn: half the width, or half a pixel, there where they are farthest; and a square end's corner.
  const double deep = (perspective_ ? std::max(b.high.z, 0.0) : 1) * height_;
  const double out = 0.75 * std::max(wide, share * deep);
  b.low = b.low - Vec{out, out, 0}, b.high = b.high + Vec{out, out, 0};
  boxes_.push_back(b);
  if (to - from <= 4) {
    boxes_[here].from = from, boxes_[here].many = to - from;
    return here;
  }
  const Vec size = b.high - b.low;
  const int k = size.x >= size.y && size.x >= size.z ? 0 : size.y >= size.z ? 1 : 2;
  const std::uint32_t half = from + (to - from) / 2;
  const auto middle = [&](const Piece& p) { return corners_[p.a].at[k] + corners_[p.b].at[k]; };
  std::nth_element(pieces_.begin() + from, pieces_.begin() + half, pieces_.begin() + to, [&](const Piece& p, const Piece& q) {
    const double a = middle(p), b_ = middle(q);
    return a != b_ ? a < b_ : p.line != q.line ? p.line < q.line : p.number < q.number;
  });
  box(from, half);
  const std::uint32_t right = box(half, to);
  boxes_[here].right = right;
  return here;
}

bool Lines::placed(const Piece& piece, double lens_x, double lens_y, Placed& p) const {
  const Vec &a = corners_[piece.a].at, &b = corners_[piece.b].at;
  p.from = 0, p.to = 1;
  const double deeper = b.z - a.z;
  for (const auto& [clip, side] : {std::pair{near_, 1.0}, std::pair{far_, -1.0}}) {
    const double at_a = (a.z - clip) * side, at_b = (b.z - clip) * side;
    if (at_a < 0 && at_b < 0) return false;
    if (at_a < 0) p.from = std::max(p.from, (clip - a.z) / deeper);
    else if (at_b < 0) p.to = std::min(p.to, (clip - a.z) / deeper);
  }
  if (p.from > p.to) return false;
  const Vec c = p.from > 0 ? mixed(a, b, p.from) : a, d = p.to < 1 ? mixed(a, b, p.to) : b;
  if (perspective_) {
    p.qa = 1 / c.z, p.qb = 1 / d.z;
    const double over_x = lens_x / focus_, over_y = lens_y / focus_;
    p.ax = ((c.x - lens_x) * p.qa + over_x) / height_, p.ay = ((c.y - lens_y) * p.qa + over_y) / height_;
    p.bx = ((d.x - lens_x) * p.qb + over_x) / height_, p.by = ((d.y - lens_y) * p.qb + over_y) / height_;
  } else p.qa = p.qb = 1, p.ax = c.x / height_, p.ay = c.y / height_, p.bx = d.x / height_, p.by = d.y / height_;
  return true;
}

namespace {
/// Which share of the way in space lies at a share of it in the picture, where one over the depth goes evenly from qa to qb.
double in_space(double s, double qa, double qb) { return s <= 0 ? 0 : s >= 1 ? 1 : s * qb / (s * qb + (1 - s) * qa); }
}  // namespace

double Lines::width(const Piece& piece, const Placed& p, double s) const {
  const double t = mixed(p.from, p.to, in_space(s, p.qa, p.qb)), w = mixed(corners_[piece.a].width, corners_[piece.b].width, t);
  return lines_[piece.line].in_picture ? w : w * mixed(p.qa, p.qb, s) / height_;
}

bool Lines::off(const Piece& piece, const Placed& p, double x, double y, Off& out) const {
  if (!nearest(piece, p, x, y, out)) return false;
  if (p.from > 0) out.at_a = 1e300;  // the camera's clips part it there
  if (p.to < 1) out.at_b = 1e300;
  return true;
}

bool Lines::nearest(const Piece& piece, const Placed& p, double x, double y, Off& out) const {
  const Line& line = lines_[piece.line];
  const double ux = p.bx - p.ax, uy = p.by - p.ay, long2 = ux * ux + uy * uy;
  const double px = x - p.ax, py = y - p.ay, foot = long2 > 0 ? (px * ux + py * uy) / long2 : 0;
  const auto drawn = [&](double s) { return std::max(width(piece, p, s), pixel_); };
  const auto share = [&](double s) { return std::hypot(px - ux * s, py - uy * s) / (drawn(s) / 2); };
  out.at_a = share(0), out.at_b = share(1);
  const double beside = long2 > 0 ? std::fabs(px * uy - py * ux) / std::sqrt(long2) : 0;
  out.least = out.at_a, out.along = 0;
  const auto take = [&](double s) {
    if (const double d = share(s); d < out.least) out.least = d, out.along = s;
  };
  take(1);
  if (!(long2 > 0)) return out.least < 1;
  // It is as wide as a pixel, or its own width goes evenly along the picture, but for one stated in the picture under perspective.
  const double wa = width(piece, p, 0), wb = width(piece, p, 1);
  take(std::clamp(foot, 0.0, 1.0));
  if (wa != wb) {
    if (!line.in_picture || p.qa == p.qb) {
      // d² / w² is least where the way past the foot is k h² / c, c the width at the foot.
      const double c = mixed(wa, wb, foot), k = wb - wa;
      if (c > 0) take(std::clamp(foot + k * beside * beside / (long2 * c), 0.0, 1.0));
      if ((wa - pixel_) * (wb - pixel_) < 0) take((pixel_ - wa) / k);
    } else {
      double low = 0, high = 1;
      for (int i = 0; i < 100; ++i) {
        const double a = low + (high - low) / 3, b = high - (high - low) / 3;
        if (share(a) < share(b)) high = b;
        else low = a;
      }
      take((low + high) / 2);
    }
  }
  return out.least < 1;
}

Lines::Beyond Lines::beyond(std::uint32_t l, bool last, double x, double y, double lens_x, double lens_y) const {
  Beyond out;
  const std::uint32_t many = std::uint32_t(lines_[l].points.size()), pieces = many < 2 ? many : many - 1;
  bool turned = false;  // a piece with a direction has been met
  Placed p;
  for (; out.pieces < pieces; ++out.pieces) {
    const Piece at = piece(l, last ? pieces - 1 - out.pieces : out.pieces);
    if (!placed(at, lens_x, lens_y, p) || p.from > 0 || p.to < 1) break;  // parted by the camera's clips
    const double ux = p.bx - p.ax, uy = p.by - p.ay, length = std::hypot(ux, uy);
    if (!(length > 0)) continue;  // two points in one place: beyond it is beyond the next
    const double past = (last ? (x - p.bx) * ux + (y - p.by) * uy : (p.ax - x) * ux + (p.ay - y) * uy) / length;
    if (!(past > 0)) break;
    if (std::exchange(turned, true)) continue;
    const double half = std::max(width(at, p, last), pixel_) / 2, beside = std::fabs((x - p.ax) * uy - (y - p.ay) * ux) / length;
    if (lines_[l].cap == Line::Cap::Square && past <= half && beside < half) out.square = true, out.piece = at.number, out.beside = beside / half;
  }
  return out;
}

bool Lines::touch(const Strip& a, const Strip& b) const {
  const Piece p = piece(a.line, a.piece), q = piece(b.line, b.piece);
  if (p.line == q.line) {  // two that follow one another always do, at their joint; there they are one, and elsewhere the nearer is
    const std::uint32_t apart_by = p.number < q.number ? q.number - p.number : p.number - q.number;
    if (apart_by == 1 || (lines_[p.line].closed && apart_by + 1 == lines_[p.line].points.size())) return false;
  }
  constexpr double kTouch = 1e-4;
  return apart(corners_[p.a].at, corners_[p.b].at, corners_[q.a].at, corners_[q.b].at) <= kTouch * std::min(a.at, b.at);
}

void Lines::at(double x, double y, double lens_x, double lens_y, std::vector<Strip>& out) const {
  out.clear();
  if (pieces_.empty()) return;
  struct Hit {
    Piece piece;
    Off off;
  };
  thread_local std::vector<Hit> hits;
  thread_local std::vector<std::uint32_t> squares;  // the lines at whose square ends the place may be
  thread_local std::vector<std::uint32_t> todo;
  hits.clear(), squares.clear(), todo.assign(1, 0);
  // The ray, by depth: where it starts on the lens, and its way for a metre of depth.
  const Vec start = perspective_ ? Vec{lens_x, lens_y, 0} : Vec{x * height_, y * height_, 0};
  const Vec way = perspective_ ? Vec{x * height_ - lens_x / focus_, y * height_ - lens_y / focus_, 1} : Vec{0, 0, 1};
  Placed placed_;
  while (!todo.empty()) {
    const Box& b = boxes_[todo.back()];
    const std::uint32_t here = todo.back();
    todo.pop_back();
    double from = std::max(b.low.z, near_), to = std::min(b.high.z, far_);
    for (int k = 0; k < 2; ++k) {
      if (way[k] == 0) {
        if (start[k] < b.low[k] || start[k] > b.high[k]) to = -1e300;
        continue;
      }
      const double p = (b.low[k] - start[k]) / way[k], q = (b.high[k] - start[k]) / way[k], stray = 1e-12 * (std::fabs(p) + std::fabs(q));
      from = std::max(from, std::min(p, q) - stray), to = std::min(to, std::max(p, q) + stray);
    }
    if (from > to) continue;
    if (!b.many) {
      todo.push_back(here + 1), todo.push_back(b.right);
      continue;
    }
    for (std::uint32_t k = b.from; k < b.from + b.many; ++k) {
      const Piece& piece = pieces_[k];
      if (Off o; placed(piece, lens_x, lens_y, placed_) && off(piece, placed_, x, y, o)) hits.push_back({piece, o});
      if ((piece.first || piece.last) && !lines_[piece.line].dot && lines_[piece.line].cap == Line::Cap::Square) squares.push_back(piece.line);
    }
  }
  std::sort(squares.begin(), squares.end()), squares.erase(std::unique(squares.begin(), squares.end()), squares.end());
  const auto by_line = [](const Hit& a, const Hit& b) { return a.piece.line != b.piece.line ? a.piece.line < b.piece.line : a.piece.number < b.piece.number; };
  std::sort(hits.begin(), hits.end(), by_line);
  // An end that isn't round leaves off what lies beyond the last point: what the pieces from there on are near to, which all end
  // before the place. They still tell what hangs together. A square one has its square there.
  const auto ends = [&](std::uint32_t l, std::size_t from, std::size_t to) {
    if (lines_[l].dot || lines_[l].cap == Line::Cap::Round || (lines_[l].closed && lines_[l].points.size() > 2)) return;
    const std::uint32_t many = std::uint32_t(lines_[l].points.size()), pieces = many < 2 ? many : many - 1;
    for (const bool last : {false, true}) {
      const Beyond b = beyond(l, last, x, y, lens_x, lens_y);
      Hit* there = nullptr;
      for (std::size_t k = from; k < to; ++k) {
        const std::uint32_t number = hits[k].piece.number;
        if (last ? pieces - 1 - number < b.pieces : number < b.pieces) hits[k].off.least = 1e300;
        if (number == b.piece) there = &hits[k];
      }
      if (!b.square) continue;
      Off o{.least = b.beside, .along = double(last), .at_a = 0, .at_b = 0};
      if (there) there->off = o;
      else hits.push_back({piece(l, b.piece), o});
    }
  };
  const std::size_t round = hits.size();
  std::size_t square = 0;
  for (std::size_t from = 0; from < round;) {
    const std::uint32_t l = hits[from].piece.line;
    std::size_t to = from;
    while (to < round && hits[to].piece.line == l) ++to;
    for (; square < squares.size() && squares[square] < l; ++square) ends(squares[square], 0, 0);
    if (square < squares.size() && squares[square] == l) ++square;
    ends(l, from, to), from = to;
  }
  for (; square < squares.size(); ++square) ends(squares[square], 0, 0);
  if (hits.size() > round) std::sort(hits.begin(), hits.end(), by_line);
  // What of a line hangs together there counts once, by its nearest point.
  const auto joined = [&](const Hit& a, const Hit& b) {
    const Piece &p = a.piece, &q = b.piece;
    return p.line == q.line && p.b == q.a && !p.last && !q.first && a.off.at_b < 1 && b.off.at_a < 1;
  };
  for (std::size_t from = 0; from < hits.size();) {
    std::size_t line_end = from;
    while (line_end < hits.size() && hits[line_end].piece.line == hits[from].piece.line) ++line_end;
    const std::size_t many = line_end - from;
    // Round a closed line a run may go on over its seam: begin after a gap.
    std::size_t begin = 0;
    if (many > 1 && joined(hits[line_end - 1], hits[from]))
      while (begin < many && joined(hits[from + (begin + many - 1) % many], hits[from + begin])) ++begin;
    if (begin == many) begin = 0;
    for (std::size_t k = 0; k < many;) {
      const Hit* best = &hits[from + (begin + k) % many];
      const Hit* last = best;
      for (++k; k < many; ++k) {
        const Hit& next = hits[from + (begin + k) % many];
        if (!joined(*last, next)) break;
        last = &next;
        if (next.off.least < best->off.least) best = &next;
      }
      if (!(best->off.least < 1)) continue;
      const Piece& piece = best->piece;
      const Line& line = lines_[piece.line];
      Placed p;
      placed(piece, lens_x, lens_y, p);
      const double s = best->off.along, t = mixed(p.from, p.to, in_space(s, p.qa, p.qb));
      const double own = pixel_ > 0 ? std::min(1.0, width(piece, p, s) / pixel_) : 1;
      if (!(own > 0)) continue;
      const Corner &a = corners_[piece.a], &b = corners_[piece.b];
      Strip strip;
      strip.at = mixed(a.at.z, b.at.z, t), strip.line = piece.line, strip.piece = piece.number;
      strip.opacity = std::clamp(mixed(a.opacity, b.opacity, t), 0.0, 1.0);
      strip.color = mixed(a.color, b.color, t);
      if (line.encoded) strip.color = decode(strip.color);
      else if (const double o = mixed(a.opacity, b.opacity, t); o > 0) strip.color = strip.color / o;
      strip.color = strip.color * line.times * mixed(a.much, b.much, t);
      strip.thin = line.dot ? own * own : own;
      const double mx = mixed(p.ax, p.bx, s), my = mixed(p.ay, p.by, s);
      strip.x = own < 1 ? mx + (x - mx) * own : x, strip.y = own < 1 ? my + (y - my) * own : y;
      if (strip.opacity > 0) out.push_back(strip);
    }
    from = line_end;
  }
  const auto later = [&](const Strip& a, const Strip& b) {
    const std::uint64_t p = lines_[a.line].order(), q = lines_[b.line].order();
    return p != q ? p > q : a.piece > b.piece;
  };
  std::stable_sort(out.begin(), out.end(), [&](const Strip& a, const Strip& b) { return a.at != b.at ? a.at > b.at : later(b, a); });
  for (std::size_t i = 1; i < out.size(); ++i)
    for (std::size_t j = i; j && later(out[j - 1], out[j]) && touch(out[j - 1], out[j]); --j) std::swap(out[j - 1], out[j]);
}

}  // namespace palladion::reference::scene
