#include "lit.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "image.h"
#include "trace.h"

namespace palladion::reference::lit {
namespace {

using Affine = std::array<double, 6>;
using mix::after;
using mix::held;
using mix::on;
using Piece = Paint::Form::Piece;
constexpr double kLeast = 0x1p-20;  // of an edge's width, as the page has it

struct Read {
  double v;
  P2 slope;     // by cells, at the nearest place that is read
  bool x, y;    // whether that is the point itself, along each axis
};
// A channel at a point given in cells.
Read spline(const Numbers& n, int channel, P2 p) {
  const auto axis = [](double at, int size, int& first, std::array<double, 3>& w, std::array<double, 3>& d) {
    const double u = std::clamp(at, 1.0, size - 1.0);
    first = std::min(int(u), size - 2) - 1;
    const double f = u - (first + 1.5);  // from the middle cell's centre
    w = {0.5 * (0.5 - f) * (0.5 - f), 0.75 - f * f, 0.5 * (0.5 + f) * (0.5 + f)};
    d = {f - 0.5, -2 * f, f + 0.5};
    return u == at;
  };
  int x, y;
  std::array<double, 3> wx, dx, wy, dy;
  Read r{0, {0, 0}, axis(p.x, n.width, x, wx, dx), axis(p.y, n.height, y, wy, dy)};
  for (std::size_t j = 0; j < 3; ++j)
    for (std::size_t i = 0; i < 3; ++i) {
      const std::size_t at = ((std::size_t(y) + j) * std::size_t(n.width) + std::size_t(x) + i) * std::size_t(n.channels) + std::size_t(channel);
      const double v = n.v[at] / 65535.0;
      r.v += wx[i] * wy[j] * v;
      r.slope = r.slope + v * P2{dx[i] * wy[j], wx[i] * dy[j]};
    }
  return r;
}

// A slope over what `m` gives, as one over what it is given.
P2 back_through(const double* m, P2 s) { return {m[0] * s.x + m[1] * s.y, m[2] * s.x + m[3] * s.y}; }

// Where the strokes tear what goes over at 0 of t: `wide` is what is left of its width.
double turned_over(double t, double strength, double g, double wide) { return (t + strength * (g - 0.5) * std::max(1 - 4 * t * t, 0.0)) / wide; }
double left_of(double torn) { return 1 - 0.9 * torn; }
double shifted(double t, double strength, double g) { return std::fabs(t) < 0.5 ? t + strength * (g - 0.5) * (1 - 4 * t * t) : t; }

Affine inverse(const Affine& m) {
  const double det = m[0] * m[3] - m[1] * m[2];
  const Affine l{m[3] / det, -m[1] / det, -m[2] / det, m[0] / det, 0, 0};
  const P2 o = on(l, {m[4], m[5]});
  return {l[0], l[1], l[2], l[3], -o.x, -o.y};
}

}  // namespace

Reader::Reader(const Paint& paint) : paint_(paint), back_(inverse(paint.from_rest)) {
  if (paint.net) net_.emplace(*paint.net);
  const auto ramp = [&](const std::vector<Paint::Stop>& stops, Paint::Space space, bool premultiplied) {
    ramps_.emplace_back(stops, space, premultiplied);
    auto& bends = bends_.emplace_back();
    for (const Paint::Stop& p : stops) bends.push_back(p.place);
  };
  if (paint.kind == Paint::Kind::Field) {
    ramp(paint.stops, paint.space, paint.premultiplied);
  } else {
    const Paint::Form& f = *paint.form;
    share_ = f.stroke_share + f.torn * (1 - f.stroke_share);
    if (!f.pieces.empty() && f.pieces.front().shape == Piece::Shape::Plane) plane_ = &f.pieces.front();
    for (const auto& l : f.lights) ramp(l.stops, l.space, l.premultiplied);
    for (const auto& c : f.casters) {
      const double scale = std::sqrt(std::fabs(c.place[0] * c.place[3] - c.place[1] * c.place[2]));
      const Affine across = after({scale, 0, 0, scale, 0, 0}, inverse(c.place));
      for (const Piece& q : c.capsules) {
        const auto mark = [&](const std::array<double, 4>& m) { return std::array{scale * m[0], scale * m[1], scale * m[2] / q.flat}; };
        rounds_.push_back({across, c.rise, q.flat, c.alpha, mark(q.from), mark(q.to), scale * q.from[3], scale * q.to[3]});
      }
    }
    for (std::size_t k = 0; k < f.lights.size(); ++k) {
      const auto& l = f.lights[k];
      shades_.push_back(-1);
      if (!(l.shadowed > 0) || rounds_.empty()) continue;
      const auto same = std::ranges::find_if(shaded_, [&](std::size_t o) { return f.lights[o].far == l.far && f.lights[o].lamp == l.lamp; });
      shades_.back() = same - shaded_.begin();
      if (same == shaded_.end()) shaded_.push_back(k);
    }
  }
}

// ---- a form ------------------------------------------------------------------------------------------
Reader::Where Reader::where(std::uint32_t k, P2 now, P2 rest) const {
  const Affine& f = paint_.from_rest;
  Where w{on(f, now), on(f, rest)};
  if (net_) {
    const Affine m = after(f, after(net_->map(k), back_));
    w.turn = {m[0], m[1], m[2], m[3]};
  }
  return w;
}

Reader::Height Reader::height(const Where& w) const {
  const Paint::Form& form = *paint_.form;
  const P2 p = w.now;
  Height sum;
  bool any = false;
  for (const Piece& c : form.pieces) {
    if (c.shape == Piece::Shape::Swell) {
      const P2 q = p - P2{c.from[0], c.from[1]};
      const double r2 = c.from[3] * c.from[3], k = 1 - dot(q, q) / r2;
      if (!any || !(k > 0)) continue;
      sum.h += c.from[2] * k * k * k;
      sum.slope = sum.slope + (-6 * c.from[2] * k * k / r2) * q;
      continue;
    }
    Height v;
    if (c.shape == Piece::Shape::Picture) {
      const Read r = spline(*c.picture, c.channel, on(c.to_picture, w.rest));
      const P2 cells{r.x ? r.slope.x : 0, r.y ? r.slope.y : 0};
      v = {c.from[2] + c.low + r.v * (c.high - c.low), (c.high - c.low) * back_through(w.turn.data(), back_through(c.to_picture.data(), cells))};
    } else {
      const P2 a{c.from[0], c.from[1]}, b{c.to[0], c.to[1]};
      const double most = std::max(c.from[3], c.to[3]), length = std::hypot(b.x - a.x, b.y - a.y);
      double z, r;
      P2 dz, dr, off;  // off: from the nearest point of the line
      if (length <= 1e-6 * most) {
        const auto& m = c.to[2] + c.flat * c.to[3] > c.from[2] + c.flat * c.from[3] ? c.to : c.from;
        z = m[2], r = m[3];
        off = p - P2{m[0], m[1]};
      } else {
        const P2 e = (1 / length) * (b - a);
        const double u = dot(p - a, e), round = std::max(std::min(most, length / 2), length / 1000);
        const auto rounded = [&](double v) { return v <= -round ? std::pair(0.0, 0.0) : v < round ? std::pair((v + round) * (v + round) / (4 * round), (v + round) / (2 * round)) : std::pair(v, 1.0); };
        auto [s, ds] = u <= length / 2 ? rounded(u) : rounded(length - u);
        if (u > length / 2) s = length - s;
        off = p - (a + std::clamp(u, 0.0, length) * e);
        z = c.from[2] + s / length * (c.to[2] - c.from[2]);
        r = c.from[3] + s / length * (c.to[3] - c.from[3]);
        dz = (ds / length * (c.to[2] - c.from[2])) * e;
        dr = (ds / length * (c.to[3] - c.from[3])) * e;
      }
      static const double kFall = 2.25, kPast = std::sqrt(1 + kFall * kFall);
      const double d = std::sqrt(dot(off, off));
      if (d < kFall / kPast * r) {
        const double root = std::sqrt(r * r - d * d);
        v = {z + c.flat * root, dz + (c.flat / root) * (r * dr - off)};
      } else {
        v = {z + c.flat * (kPast * r - kFall * d), dz + c.flat * (kPast * dr - (d > 0 ? kFall / d : 0) * off)};
      }
    }
    if (!any) {
      any = true;
      sum = v;
      continue;
    }
    const double apart = sum.h - v.h, m = form.melt;
    Height top = apart >= 0 ? sum : v;
    if (const double in = m - std::fabs(apart); in > 0) {
      const P2 fall = (apart >= 0 ? 1 : -1) * (sum.slope - v.slope);
      top.h += in * in / (4 * m);
      top.slope = top.slope - (in / (2 * m)) * fall;
    }
    sum = top;
  }
  return sum;
}

std::array<double, 3> Reader::normal(const Where& w) const {
  const P2 s = height(w).slope;
  const double l = std::sqrt(1 + dot(s, s));
  return {-s.x / l, -s.y / l, 1 / l};
}

// ---- the image beside it -------------------------------------------------------------------------------
P2 Reader::way_of(const Rgba& c) const {
  const auto one = [&](double v) { return paint_.form->stroke_reach * (255 * v - 128) / 127; };
  return {one(c.r), one(c.g)};
}
Beside Reader::from(const Rgba& c, std::uint32_t k, P2 p) const {
  Beside out;
  if (paint_.kind == Paint::Kind::Field) {
    out.grain = (c.r + c.g + c.b) / 3;
    return out;
  }
  out.grain = c.b;
  const Paint::Form& f = *paint_.form;
  if (share_ == 0 || plane_) return out;  // the same normal at every stroke's middle
  const P2 way = way_of(c);
  const Where middle = where(k, p + (net_ ? net_->way_now(k, way) : way), rest(k, p) + way);
  out.middle = normal(middle);
  out.stroke = middle.now, out.stroke_height = height(middle).h;
  for (double& v : out.middle) v *= share_;
  return out;
}
Affine Reader::to_image(P2 p, const Affine& m) const {
  return after(paint_.to_image, net_ && paint_.kind == Paint::Kind::Form ? after(net_->map(triangle(p)), m) : m);
}
Beside Reader::beside(P2 p) const {
  if (!paint_.image) return {};
  const std::uint32_t k = triangle(p);
  const P2 lies = paint_.kind == Paint::Kind::Form ? rest(k, p) : p;
  return from(image::Reader(*paint_.image, paint_.wrap, torn(), paint_.to_image).at(on(paint_.to_image, lies)), k, p);
}
Beside Reader::of_pixel(double x, double y, const Affine& m, int level) const {
  const P2 p = on(m, {x, y});
  const Affine to = to_image(p, m);
  return from(image::Reader(*paint_.image, paint_.wrap, false, to).of_pixel(on(to, {x, y}), level), triangle(p), p);
}
bool Reader::known(P2 centre, const Affine& m) const {
  return !paint_.image || torn() || image::Reader(*paint_.image, paint_.wrap, false, to_image(on(m, centre), m)).known();
}

// ---- at a point ----------------------------------------------------------------------------------------
double Reader::field(P2 p, const Beside& beside) const {
  const Paint::Field& f = *paint_.field;
  const P2 q = on(paint_.from_rest, rest(triangle(p), p));
  double d = f.offset, s = f.softness, slopes = 0;
  P2 slope;
  for (const auto& set : f.sets) {
    const Numbers& n = *set.picture;
    const P2 per{n.width / f.width, -n.height / f.height}, cell{q.x * per.x, n.height + q.y * per.y};
    const Read r = spline(n, set.distance, cell);
    d += set.weight * (set.low + r.v * (set.high - set.low));
    const P2 g = (set.weight * (set.high - set.low)) * P2{r.slope.x * per.x, r.slope.y * per.y};
    slope = slope + g;
    slopes += std::sqrt(dot(g, g));
    if (set.softness >= 0) s += std::fabs(set.weight) * spline(n, set.softness, cell).v * set.softness_high;
  }
  constexpr double e = 0x1p-10;
  const double r = f.sets.size() < 2 || !f.keeps_width ? 1 : std::clamp((std::sqrt(dot(slope, slope)) + e) / (slopes + e), 0.125, 1.0);
  const double t = shifted(d / std::max(std::max(s, 0.0) * r, kLeast), f.grain, beside.grain);
  return (t - f.from) / (f.to - f.from);
}

// ---- the shadow of one part on another -------------------------------------------------------------------
double Reader::Ball::shadow() const { return held(in) * held(wide) * held(on) * held(near) * held(off); }

// On the way from a place to the light's lamp.
void Reader::balls(const std::array<double, 3>& p, const Paint::Form::Light& light, std::vector<Ball>& out) const {
  using V = std::array<double, 3>;
  const Paint::Form& f = *paint_.form;
  const auto dot3 = [](const V& a, const V& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
  const auto going = [](const V& a, double t, const V& v) { return V{a[0] + t * v[0], a[1] + t * v[1], a[2] + t * v[2]}; };
  const V way = light.far ? light.lamp : going(light.lamp, -1, p);
  for (const Round& c : rounds_) {
    const P2 q = on(c.across, {p[0], p[1]});
    const V from{q.x, q.y, (p[2] - c.rise) / c.flat};
    V to{c.across[0] * way[0] + c.across[2] * way[1], c.across[1] * way[0] + c.across[3] * way[1], way[2] / c.flat};
    const double length = std::sqrt(dot3(to, to));
    if (!(length > 0)) {  // the lamp is here, or nowhere
      out.insert(out.end(), 3, Ball{0, 0, 0, 0, 0});
      continue;
    }
    for (double& v : to) v /= length;
    const double over = std::hypot(way[0], way[1]) / length;  // of the form's space across the plane, for one along the way here
    const auto ball = [&](const V& centre, double r) {
      const V off = going(centre, -1, from);
      const double along = std::min(dot3(off, to), light.far ? INFINITY : length), at = std::max(along, 0.0);
      const V miss = going(off, -at, to);
      const double d2 = dot3(miss, miss), far = (at - std::sqrt(std::max(r * r - d2, 0.0))) * over;
      const double w = std::max(f.shadow_softness + f.shadow_spread * at * over, kLeast);
      const V left = going(off, -length, to);  // from the lamp, if it isn't far
      out.push_back({(r - std::sqrt(d2)) / w + 0.5, along / std::max(f.shadow_softness, kLeast), f.shadow_reach > 0 ? (f.shadow_reach - far) / (0.6 * f.shadow_reach) : 1, 2 * r / w,
                     light.far || !(r > 0) ? 1 : (dot3(left, left) / (r * r) - 1) / 8,
                     f.shadow_reach > 0 ? r * over / (0.6 * f.shadow_reach) : 0, r - std::sqrt(d2), w});
    };
    ball(c.a, c.ra);
    ball(c.b, c.rb);
    // The axis' point nearest to the whole line: both seen along the line.
    const V e = going(c.b, -1, c.a), off = going(from, -1, c.a);
    const V flat_e = going(e, -dot3(e, to), to), flat_off = going(off, -dot3(off, to), to);
    const double e2 = dot3(flat_e, flat_e), u = e2 > 0 ? std::clamp(dot3(flat_off, flat_e) / e2, 0.0, 1.0) : 0;
    ball(going(c.a, u, e), c.ra + u * (c.rb - c.ra));
  }
}

void Reader::states(P2 p, const Beside& beside, States& all) const {
  std::vector<State>& out = all.lights;
  out.clear(), all.balls.clear();
  if (paint_.kind == Paint::Kind::Field) {
    out.push_back({field(p, beside), 1, 1});
    return;
  }
  const Paint::Form& f = *paint_.form;
  const std::uint32_t k = triangle(p);
  const Where w = where(k, p, rest(k, p));
  P2 here = w.now;
  double z;
  std::array<double, 3> n;
  if (plane_) {
    // From the drawing towards the eye, per unit of height. Do not go through infinity and back past the horizon.
    const auto& a = plane_->from;
    const auto& eye = plane_->to;
    const P2 up = eye[2] * (P2{eye[0], eye[1]} - here), xy{a[0], a[1]};
    z = -(dot(xy, here) + a[3]) / std::max(a[2] + dot(xy, up), 1e-6);
    here = here + z * up;
    n = {a[0], a[1], a[2]};
  } else {
    const Height h = height(w);
    z = h.h;
    const double own = (paint_.image ? 1 - share_ : 1) / std::sqrt(1 + dot(h.slope, h.slope));
    n = {beside.middle[0] - own * h.slope.x, beside.middle[1] - own * h.slope.y, beside.middle[2] + own};
  }
  struct Taken {
    double all, there;  // what the casters take together, and how much of them there is, by what each takes
  };
  std::vector<Taken> shadows;
  if (!shaded_.empty()) {
    std::array<double, 3> from{here.x, here.y, z};
    if (paint_.image && share_ > 0 && !plane_) {
      const auto part = [&](double own, double there) { return own + share_ * (there - own); };
      from = {part(from[0], beside.stroke.x), part(from[1], beside.stroke.y), part(from[2], beside.stroke_height)};
    }
    from[2] += f.shadow_lift;
    for (const std::size_t l : shaded_) {
      const std::size_t first = all.balls.size();
      balls(from, f.lights[l], all.balls);
      double left = 1, sum = 0, squares = 0;
      for (std::size_t c = 0; c < rounds_.size(); ++c) {
        const Ball* b = &all.balls[first + 3 * c];
        const double alpha = rounds_[c].alpha, takes = alpha * std::max({b[0].shadow(), b[1].shadow(), b[2].shadow()});
        left *= 1 - takes, sum += takes, squares += alpha * takes;
      }
      shadows.push_back({1 - left, sum > 0 ? std::max(1 - left, squares / sum) : 1});
    }
  }
  for (std::size_t k = 0; k < f.lights.size(); ++k) {
    const auto& l = f.lights[k];
    std::array<double, 3> to = l.lamp;
    double fall = 1;
    if (!l.far) {
      to = {to[0] - here.x, to[1] - here.y, to[2] - z};
      const double far = std::sqrt(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
      if (l.reach > 0) fall = 1 / (1 + (far / l.reach) * (far / l.reach));
      for (double& v : to) v = far > 0 ? v / far : 0;
    }
    const double q = n[0] * to[0] + n[1] * to[1] + n[2] * to[2];
    const double in = (l.at - q) / std::max(l.softness, kLeast), wide = left_of(f.torn);
    const double t = f.torn > 0 ? turned_over(in, l.grain, beside.grain, wide) : shifted(in, l.grain, beside.grain);
    double taken = 0, turn = 0;
    if (shades_[k] >= 0) {
      const auto [all_of_it, there] = shadows[std::size_t(shades_[k])];
      taken = all_of_it;
      if (f.torn > 0) {
        turn = turned_over(std::min(taken / there - 0.5, 0.5), f.torn * l.grain, beside.grain, wide) + 0.5;
        taken = there * held(turn);
      }
    }
    out.push_back({(t - l.from) / (l.to - l.from), l.gain * fall - l.cut,
                   l.rim_from == 0 && l.rim_to == 0 ? 1 : (1 - n[2] - l.rim_from) / (l.rim_to - l.rim_from), l.shadowed * taken, turn});
  }
}

Rgba Reader::at(P2 p, const Beside& beside, const Rgba* under) const {
  thread_local States all;
  states(p, beside, all);
  const std::vector<State>& now = all.lights;
  if (paint_.kind == Paint::Kind::Field) {
    const auto [v, a] = ramps_[0].at(now[0].place);
    return {v[0] * a, v[1] * a, v[2] * a, a};
  }
  const Paint::Form& form = *paint_.form;
  std::array<double, 3> own{held(paint_.color[0]), held(paint_.color[1]), held(paint_.color[2])};
  double cover = held(paint_.color[3]), shine = 0;
  const auto lit = [&](const std::array<double, 3>& factor, double sheen) {  // the base's colour as light, and what becomes of it
    std::array<double, 3> v;
    for (std::size_t q = 0; q < 3; ++q) v[q] = mix::encode(std::min(factor[q] * (own[q] + sheen * shine), 1.0));
    return v;
  };
  Rgba c;
  if (under != nullptr) {
    const double k = under->a > 0 ? 1 / under->a : 0;
    own = {mix::decode(held(under->r * k)), mix::decode(held(under->g * k)), mix::decode(held(under->b * k))};
    const double y = std::min(20 * (0.2126 * own[0] + 0.7152 * own[1] + 0.0722 * own[2]), 1.0);
    shine = y * y;
    cover *= under->a;
    const auto v = lit(form.shade, form.shade_sheen);
    c = {v[0] * cover, v[1] * cover, v[2] * cover, cover};
  } else {
    c = {own[0] * cover, own[1] * cover, own[2] * cover, cover};
  }
  for (std::size_t k = 0; k < now.size(); ++k) {
    const double share = held(now[k].strength) * held(now[k].rim) * (1 - now[k].shadow);
    if (share == 0) continue;
    auto [v, alpha] = ramps_[k].at(now[k].place);
    const Paint::Form::Light& l = form.lights[k];
    const double a = alpha * share;
    if (l.on_base) {
      v = lit(l.factor, l.sheen);
      const double left = l.add ? 1 : 1 - a, on = a * c.a;
      c = {on * v[0] + left * c.r, on * v[1] + left * c.g, on * v[2] + left * c.b, c.a};
    } else if (l.add) {
      c = {c.r + a * v[0], c.g + a * v[1], c.b + a * v[2], c.a};
    } else {
      c = {a * v[0] + (1 - a) * c.r, a * v[1] + (1 - a) * c.g, a * v[2] + (1 - a) * c.b, a + (1 - a) * c.a};
    }
  }
  return {std::min(c.r, c.a), std::min(c.g, c.a), std::min(c.b, c.a), c.a};
}

// The outlines and axes of what is thin against the box and in it: none of a few points need fall on it.
void Reader::outline_small(P2 low, P2 high, const Affine& m, int level, std::vector<std::pair<P2, P2>>& chords, double& many) const {
  if (plane_) return;
  const Affine to = after(paint_.from_rest, m), back = inverse(to);
  const P2 centre = on(to, 0.5 * (low + high));
  const double wide = high.x - low.x, high_ = high.y - low.y;
  const double reach = 0.5 * std::hypot(std::fabs(to[0]) * wide + std::fabs(to[2]) * high_, std::fabs(to[1]) * wide + std::fabs(to[3]) * high_);
  static const double kRound = 2.25 / std::sqrt(1 + 2.25 * 2.25);  // of a radius: past it a capsule falls evenly
  struct Small {
    P2 a, b;
    double ra, rb;
  };
  std::vector<Small> small;
  double thinnest = INFINITY;
  for (const Piece& c : paint_.form->pieces) {
    if (c.shape == Piece::Shape::Picture) continue;
    const bool swell = c.shape == Piece::Shape::Swell;
    const P2 a{c.from[0], c.from[1]}, b = swell ? a : P2{c.to[0], c.to[1]}, e = b - a;
    const double ra = c.from[3], rb = swell ? ra : c.to[3], most = std::max(ra, rb), l2 = dot(e, e);
    if (!(most > 0) || most > 2 * reach) continue;
    const P2 off = centre - (a + (l2 > 0 ? std::clamp(dot(centre - a, e) / l2, 0.0, 1.0) : 0.0) * e);
    if (std::sqrt(dot(off, off)) > most + reach) continue;
    const double k = swell ? 1 : kRound;
    small.push_back({a, b, k * ra, k * rb});
    thinnest = std::min(thinnest, std::max(most, 1e-9 * reach));
  }
  constexpr std::size_t kMost = 6;
  if (small.size() > kMost) {  // points among so many, unless they are too fine for that
    const double ratio = reach / thinnest;
    many = std::max(many, ratio > 10 ? INFINITY : std::max(ratio, 1.0));
    return;
  }
  const auto chord = [&](P2 p, P2 q) { chords.emplace_back(on(back, p), on(back, q)); };
  for (const Small& c : small) {
    const P2 e = c.b - c.a;
    const double length = std::sqrt(dot(e, e));
    const P2 along = length > 0 ? (1 / length) * e : P2{1, 0}, n{-along.y, along.x};
    for (const double side : {-1.0, -0.5, 0.0, 0.5, 1.0}) chord(c.a - c.ra * along + side * c.ra * n, c.b + c.rb * along + side * c.rb * n);
    const int parts = 8 << std::min(level, 3);
    for (const auto& [at, radius] : {std::pair(c.a, c.ra), std::pair(c.b, c.rb)}) {
      const auto point = [&](int q) {
        const double t = 2 * std::numbers::pi * q / parts;
        return at + radius * P2{std::cos(t), std::sin(t)};
      };
      for (int q = 0; q < parts; ++q) chord(point(q), point(q + 1));
      if (length == 0) {
        chord(at - radius * n, at + radius * n);
        break;
      }
    }
  }
}

double Reader::bends(P2 low, P2 high, const Affine& m, int level, const std::function<void(P2, States&)>& look, std::vector<std::pair<P2, P2>>& chords) const {
  const auto place = [&](double u, double v) { return P2{low.x + u * (high.x - low.x), low.y + v * (high.y - low.y)}; };
  using Grid = std::vector<States>;
  const auto grid_of = [&](std::size_t n) {
    Grid grid((n + 1) * (n + 1));
    for (std::size_t k = 0; k < grid.size(); ++k) look(on(m, place(double(k % (n + 1)) / double(n), double(k / (n + 1)) / double(n))), grid[k]);
    return grid;
  };
  const Grid nine = grid_of(2);  // of the box, to its sides

  // Where a light passes one of its stops, or its share 0 or 1, its colour bends or jumps.
  struct Bend {
    std::size_t light;  // or ball
    double State::*of;
    double at;
    double Ball::*ball = nullptr;
    double less(const States& s) const { return (ball != nullptr ? s.balls[light].*ball : s.lights[light].*of) - at; }
  };
  std::vector<Bend> bends;
  double many = 0;
  for (std::size_t l = 0; l < nine[0].lights.size(); ++l) {
    bool uneven = false;
    const auto range = [&](double State::*of, double much) {
      std::array<double, 9> v;
      for (std::size_t k = 0; k < 9; ++k) v[k] = nine[k].lights[l].*of;
      const auto [lo, hi] = std::minmax_element(v.begin(), v.end());
      const double wide = *hi - *lo;
      for (std::size_t k = 0; k < 3; ++k)
        uneven |= std::max(std::fabs(v[k] - 2 * v[k + 3] + v[k + 6]), std::fabs(v[3 * k] - 2 * v[3 * k + 1] + v[3 * k + 2])) > std::max(0.3 * wide, much);
      return std::pair(*lo - 0.1 * wide, *hi + 0.1 * wide);
    };
    const auto strength = range(&State::strength, 0.05), rim = range(&State::rim, 0.05);
    if (strength.second <= 0 || rim.second <= 0) continue;
    const auto stops = range(&State::place, 0.05);
    const auto& at = bends_[l];
    const auto within = [](std::pair<double, double> r, double v) { return r.first < v && r.second > v; };
    if (uneven && stops.second > at.front() && stops.first < at.back()) many = std::max(many, 1.0);
    // Where it goes so slowly that the bend is slight, a few points do: the integral sees what they miss.
    constexpr double kSlow = 0.2;
    const auto slow = [&](std::pair<double, double> r) { return r.second - r.first < kSlow; };
    for (const double v : {0.0, 1.0}) {
      if (within(strength, v) && !slow(strength)) bends.push_back({l, &State::strength, v});
      if (within(rim, v) && !slow(rim)) bends.push_back({l, &State::rim, v});
    }
    constexpr double kStep = 1e4;  // of all its stops: so much narrower than the box it is a step
    if (torn() && shades_[l] >= 0) {
      const auto turn = range(&State::turn, INFINITY);
      for (const double v : {0.0, 1.0})
        if (within(turn, v) && !slow(turn)) bends.push_back({l, &State::turn, v});
    }
    if (stops.second - stops.first > kStep * (at.back() - at.front())) {
      if (stops.second > at.front() && stops.first < at.back()) bends.push_back({l, &State::place, 0.5 * (at.front() + at.back())});
    } else {
      for (std::size_t k = 0; k < at.size(); ++k)
        if (!(slow(stops) && (k == 0 || at[k] - at[k - 1] > kSlow) && (k + 1 == at.size() || at[k + 1] - at[k] > kSlow)) && within(stops, at[k]) && (k == 0 || at[k] != at[k - 1])) bends.push_back({l, &State::place, at[k]});
    }
  }
  // And where a ball's shadow begins and where it is full. None of a few points need fall on a small one.
  constexpr std::size_t kMostShadows = 24;
  const std::size_t of_lights = bends.size();
  for (std::size_t b = 0; b < nine[0].balls.size(); ++b) {
    const Round& c = rounds_[b % (3 * rounds_.size()) / 3];
    if (b % 3 != 0 && c.a == c.b && c.ra == c.rb) continue;
    const auto range = [&](double Ball::*of) {
      double lo = INFINITY, hi = -INFINITY;
      for (const States& s : nine) lo = std::min(lo, s.balls[b].*of), hi = std::max(hi, s.balls[b].*of);
      return std::pair(lo, hi);
    };
    // Between the points one that is small may be all that it is at its middle.
    auto near = range(&Ball::near), in = range(&Ball::in);
    const auto depth = range(&Ball::depth), edge = range(&Ball::edge);
    const auto way = range(&Ball::on), size = range(&Ball::wide), off = range(&Ball::off);
    const double wide = depth.second - depth.first;
    in.second += in.second - in.first;
    near.second += range(&Ball::nearer).second;
    const auto none = [](std::pair<double, double> r) { return !(r.second + 0.1 * (r.second - r.first) > 0); };
    if (none(way) || none(near) || none(size) || none(off) || !(depth.second + wide + 0.5 * edge.second > 0)) continue;
    const double across = 2 * std::max(c.ra, c.rb) + edge.first;
    if (const double times = across > 0 ? wide / across : 0; times > 2) many = std::max(many, times > 20 ? INFINITY : times / 2);
    constexpr double kSlow = 0.2, kStep = 1e4;
    struct One {
      std::pair<double, double> r;
      double Ball::*of;
      bool step;  // whether it goes over in no way at all
    };
    const auto is_step = [](std::pair<double, double> r) { return r.second - r.first > kStep; };
    for (const auto& [r, of, step] : {One{in, &Ball::in, wide > kStep * edge.second}, One{way, &Ball::on, is_step(way)}, One{near, &Ball::near, is_step(near)}, One{size, &Ball::wide, false},
                                      One{off, &Ball::off, false}}) {
      const double change = r.second - r.first, lo = r.first - 0.1 * change, hi = r.second + 0.1 * change;
      if (change < kSlow) continue;
      if (step) {
        if (lo < 0.5 && hi > 0.5) bends.push_back({b, nullptr, 0.5, of});
        continue;
      }
      for (const double v : {0.0, 1.0})
        if (lo < v && hi > v) bends.push_back({b, nullptr, v, of});
    }
  }
  if (bends.size() - of_lights > kMostShadows) {
    many = std::max(many, double(bends.size() - of_lights) / 8);
    bends.resize(of_lights);
  }
  constexpr std::size_t kMost = 12;
  if (of_lights > kMost) {
    many = std::max(many, double(of_lights) / 4);
  } else if (!bends.empty()) {
    // Chords of those curves between the sides of small squares, twice as many of them at each level.
    const std::size_t n = std::size_t(8) << std::min(level, 3);
    const Grid grid = grid_of(n);
    States here;
    std::vector<double> values(grid.size());
    for (const Bend& b : bends) {
      for (std::size_t k = 0; k < grid.size(); ++k) values[k] = b.less(grid[k]);
      trace(low, high, n, values, [&](P2 p) {
        look(on(m, p), here);
        return b.less(here);
      }, chords);
    }
  }
  return many;
}

// Of a torn one, for each pixel of the strokes' image that lies in the box: one and its triangle say how all goes on there.
double Reader::bends_by_stroke(P2 low, P2 high, const Affine& m, int level, std::vector<std::pair<P2, P2>>& chords, std::vector<std::array<double, 3>>& lines) const {
  // Of more cells in a box the integral takes many points in each (area.h); in one that is a line each is named.
  const std::size_t kMostCells = low.x == high.x || low.y == high.y ? 256 : 12;
  constexpr double kMostLines = 16, kMostAcross = 64;
  const std::vector<std::uint32_t> shown = [&] {
    if (!net_) return std::vector<std::uint32_t>{0};
    NetReader::Shown s = net_->shown(low, high, m);
    if (s.beyond) s.triangles.push_back(net_->triangle(on(m, 0.5 * (low + high))));
    return s.triangles;
  }();
  struct Cell {
    std::uint32_t k;
    P2 pixel, low, high;
  };
  std::vector<Cell> cells;
  double many = 0;
  const std::array<int, 2> size{paint_.image->width, paint_.image->height};
  for (const std::uint32_t k : shown) {
    const Affine to = after(paint_.to_image, net_ ? after(net_->map(k), m) : m), back = inverse(to);
    std::array<double, 2> lo, hi;
    for (std::size_t q = 0; q < 2; ++q) {
      const double middle = 0.5 * (to[q] * (low.x + high.x) + to[q + 2] * (low.y + high.y)) + to[q + 4];
      const double half = 0.5 * (std::fabs(to[q]) * (high.x - low.x) + std::fabs(to[q + 2]) * (high.y - low.y));
      lo[q] = middle - half, hi[q] = middle + half;
      if (!(2 * half < kMostAcross)) return INFINITY;
      if (!net_) continue;
      if (2 * half > kMostLines) {
        many = std::max(many, half);
        continue;
      }
      const bool ends = paint_.wrap[q] == Paint::Spread::Pad;  // past them its edge's pixels go on
      for (double n = ends ? std::max(1.0, std::ceil(lo[q])) : std::ceil(lo[q]); n <= (ends ? std::min(size[q] - 1.0, hi[q]) : hi[q]); ++n) lines.push_back({to[q], to[q + 2], n - to[q + 4]});
    }
    if (cells.size() > kMostCells) continue;
    const auto range = [&](std::size_t q) {
      const bool ends = paint_.wrap[q] == Paint::Spread::Pad;
      const double last = size[q] - 1;
      return ends ? std::pair(std::clamp(std::floor(lo[q]), 0.0, last), std::clamp(std::floor(hi[q]), 0.0, last)) : std::pair(std::floor(lo[q]), std::floor(hi[q]));
    };
    const auto [u0, u1] = range(0);
    const auto [v0, v1] = range(1);
    if ((u1 - u0 + 1) * (v1 - v0 + 1) + double(cells.size()) > double(kMostCells)) {
      cells.resize(kMostCells + 1);
      continue;
    }
    for (double v = v0; v <= v1; ++v)
      for (double u = u0; u <= u1; ++u) {
        // What of the box may lie in it.
        P2 least{INFINITY, INFINITY}, most{-INFINITY, -INFINITY};
        for (int c = 0; c < 4; ++c) {
          const P2 p = on(back, {(c & 1) != 0 ? (u == u1 ? hi[0] : u + 1) : (u == u0 ? lo[0] : u), (c & 2) != 0 ? (v == v1 ? hi[1] : v + 1) : (v == v0 ? lo[1] : v)});
          least = {std::min(least.x, p.x), std::min(least.y, p.y)}, most = {std::max(most.x, p.x), std::max(most.y, p.y)};
        }
        least = {std::max(least.x, low.x), std::max(least.y, low.y)}, most = {std::min(most.x, high.x), std::min(most.y, high.y)};
        if ((least.x < most.x || low.x == high.x) && (least.y < most.y || low.y == high.y) && least.x <= most.x && least.y <= most.y) cells.push_back({k, {u + 0.5, v + 0.5}, least, most});
      }
  }
  outline_small(low, high, m, level, chords, many);
  if (cells.size() > kMostCells) return std::max(many, 1.0);
  const image::Reader image(*paint_.image, paint_.wrap, true, paint_.to_image);
  for (const Cell& c : cells) {
    const Rgba stroke = image.at(c.pixel);
    const P2 way = way_of(stroke), now = net_ ? net_->way_now(c.k, way) : way;
    if (share_ > 0 && !(way == P2{})) outline_small(c.low, c.high, {m[0], m[1], m[2], m[3], m[4] + now.x, m[5] + now.y}, level, chords, many);
    many = std::max(many, bends(c.low, c.high, m, level, [&](P2 p, States& out) { states(p, from(stroke, c.k, p), out); }, chords));
  }
  return many;
}

double Reader::detail(P2 low, P2 high, const Affine& m, int level, const Beside* given, std::vector<std::pair<P2, P2>>& chords, std::vector<std::array<double, 3>>& lines) const {
  const P2 centre = on(m, 0.5 * (low + high));
  double many = 0;
  if (torn() && !paint_.form->lights.empty()) {
    many = bends_by_stroke(low, high, m, level, chords, lines);
  } else {
    if (paint_.form && !paint_.form->lights.empty()) outline_small(low, high, m, level, chords, many);
    many = std::max(many, bends(low, high, m, level, [&](P2 p, States& out) { states(p, given != nullptr ? *given : beside(p), out); }, chords));
  }
  // A picture's cells that are smaller than the box.
  const Affine to = after(paint_.from_rest, net_ ? after(net_->map(triangle(centre)), m) : m);
  const auto cells = [&](const Affine& c) {
    const Affine a = after(c, to);
    const double half = 0.5 * std::max(std::fabs(a[0]) * (high.x - low.x) + std::fabs(a[2]) * (high.y - low.y), std::fabs(a[1]) * (high.x - low.x) + std::fabs(a[3]) * (high.y - low.y));
    if (half > 0.5) many = std::max(many, half);
  };
  if (paint_.field)
    for (const auto& s : paint_.field->sets) cells({s.picture->width / paint_.field->width, 0, 0, -s.picture->height / paint_.field->height, 0, 0});
  if (paint_.form)
    for (const Piece& c : paint_.form->pieces)
      if (c.shape == Piece::Shape::Picture) cells(c.to_picture);
  // The image that each point reads for itself, as a smoothed one: two and a half of its pixels are a period.
  if (paint_.image && given == nullptr && !torn()) {
    const Affine a = to_image(centre, m);
    const double half = 0.5 * std::max(std::fabs(a[0]) * (high.x - low.x) + std::fabs(a[2]) * (high.y - low.y), std::fabs(a[1]) * (high.x - low.x) + std::fabs(a[3]) * (high.y - low.y));
    if (half > 0.5) many = std::max(many, half / 1.25);
  }
  return many;
}

}  // namespace palladion::reference::lit
