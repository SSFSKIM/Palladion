#include "mix.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "trace.h"

namespace palladion::reference::mix {
namespace {

constexpr std::size_t kMostEdges = 32;  // of a net and what lies on it, in a box: of more, points among them
constexpr double kMostSquares = 100;  // of an image, half of what a pixel is wide: more are not looked at one by one

// One premultiplied channel of the mode: (1 - ab) Cs + (1 - as) Cb + T. `Plus` may have left more colour than
// alpha, or colour where there is no alpha: the forms of T are the definition page's.
double blended(Blend mode, double s, double as, double b, double ab) {
  const double apart = (1 - ab) * s + (1 - as) * b;
  switch (mode) {
    case Blend::Normal: return s + (1 - as) * b;
    case Blend::Plus: return s + b;
    case Blend::PlusLighter: return std::min(1.0, s + b);
    case Blend::Multiply: return apart + s * b;
    case Blend::Screen: return apart + s * ab + b * as - std::min(s * b, b * as);
    case Blend::Darken: return apart + std::min(s * ab, b * as);
    case Blend::Lighten: return apart + std::max(s * ab, b * as);
    case Blend::Atop: return s * ab + (1 - as) * b;
    case Blend::Difference: return apart + std::fabs(s * ab - b * as);
    case Blend::Exclusion: return apart + s * ab + b * as - 2 * s * b;
    default: break;
  }
  if (as <= 0 || ab <= 0) return apart;
  const double cs = held(s / as), cb = held(b / ab);
  if (mode == Blend::Overlay) return apart + as * ab * (2 * cb <= 1 ? 2 * cs * cb : 1 - 2 * (1 - cb) * (1 - cs));
  if (mode == Blend::HardLight) return apart + as * ab * (2 * cs <= 1 ? 2 * cs * cb : 1 - 2 * (1 - cb) * (1 - cs));
  if (mode == Blend::ColorDodge) return apart + as * ab * (cb == 0 ? 0 : cs >= 1 ? 1 : std::min(1.0, cb / (1 - cs)));
  if (mode == Blend::ColorBurn) return apart + as * ab * (cb >= 1 ? 1 : cs == 0 ? 0 : 1 - std::min(1.0, (1 - cb) / cs));
  if (2 * cs <= 1) return apart + as * ab * (cb - (1 - 2 * cs) * cb * (1 - cb));
  const double d = 4 * cb <= 1 ? ((16 * cb - 12) * cb + 4) * cb : std::sqrt(cb);
  return apart + as * ab * (cb + (2 * cs - 1) * (d - cb));
}
// The four modes that take a colour's channels together, of straight colours held to 0 to 1.
bool together(Blend mode) { return mode >= Blend::Hue && mode != Blend::PlusLighter; }
using C3 = std::array<double, 3>;
double luminosity(const C3& c) { return .3 * c[0] + .59 * c[1] + .11 * c[2]; }
double saturation(const C3& c) { return std::ranges::max(c) - std::ranges::min(c); }
C3 with_luminosity(C3 c, double l) {
  const double by = l - luminosity(c);
  for (double& v : c) v += by;
  const double now = luminosity(c), least = std::ranges::min(c), most = std::ranges::max(c);
  if (least < 0)
    for (double& v : c) v = now + (v - now) * now / (now - least);
  if (most > 1)
    for (double& v : c) v = now + (v - now) * (1 - now) / (most - now);
  return c;
}
C3 with_saturation(C3 c, double s) {
  const double least = std::ranges::min(c), width = saturation(c);
  for (double& v : c) v = width > 0 ? (v - least) * s / width : 0;
  return c;
}
C3 mixed_together(Blend mode, const C3& cb, const C3& cs) {
  switch (mode) {
    case Blend::Hue: return with_luminosity(with_saturation(cs, saturation(cb)), luminosity(cb));
    case Blend::Saturation: return with_luminosity(with_saturation(cb, saturation(cs)), luminosity(cb));
    case Blend::Color: return with_luminosity(cs, luminosity(cb));
    default: return with_luminosity(cb, luminosity(cs));
  }
}
// In a layer in the world a colour above its alpha counts in the modes that take quotients by what is within the alpha, and
// by its rest. `of_all`: what mixed_together gave of the channel.
double blended_above_white(Blend mode, double s, double as, double b, double ab, double of_all) {
  const bool parts = mode == Blend::Screen || mode == Blend::Overlay || (mode >= Blend::SoftLight && mode != Blend::Atop && mode != Blend::Difference);
  if (!parts) return blended(mode, s, as, b, ab);
  const double s0 = std::min(s, as), b0 = std::min(b, ab), rs = s - s0, rb = b - b0;
  const double t = together(mode) ? of_all * as * ab : blended(mode, s0, as, b0, ab) - ((1 - ab) * s0 + (1 - as) * b0);
  return (1 - ab) * s + (1 - as) * b + t + rs * ab + rb * (mode == Blend::Screen || mode == Blend::PlusLighter ? as : s0);
}
void lay(Rgba& below, const Rgba& s, Blend mode, bool above_white) {
  const double ab = below.a;
  C3 all{};
  if (together(mode) && s.a > 0 && ab > 0)
    all = mixed_together(mode, {held(below.r / ab), held(below.g / ab), held(below.b / ab)}, {held(s.r / s.a), held(s.g / s.a), held(s.b / s.a)});
  const auto one = [&](double c, double b, double of_all) {
    if (above_white) return blended_above_white(mode, c, s.a, b, ab, of_all);
    return std::min(1.0, together(mode) ? (1 - ab) * c + (1 - s.a) * b + s.a * ab * of_all : blended(mode, c, s.a, b, ab));
  };
  below.r = one(s.r, below.r, all[0]);
  below.g = one(s.g, below.g, all[1]);
  below.b = one(s.b, below.b, all[2]);
  if (mode == Blend::PlusLighter) below.a = std::min(1.0, s.a + ab);
  else if (mode != Blend::Plus && mode != Blend::Atop) below.a = std::min(1.0, s.a + (1 - s.a) * ab);
}

}  // namespace

// ---- on a net -------------------------------------------------------------------------------------
struct Shader::Bent {
  NetReader net;
  std::vector<Draw> draws;    // the paint as each triangle has it
  std::vector<Shader> parts;  // of those
  explicit Bent(const Draw& draw) : net(*draw.paint.net) {
    draws.assign(net.size(), draw);
    parts.reserve(net.size());
    for (std::uint32_t k = 0; k < net.size(); ++k) {
      Paint& p = draws[k].paint;
      p.to_gradient = after(net.map(k), p.to_gradient);
      const bool gradient = p.kind == Paint::Kind::Linear || p.kind == Paint::Kind::Radial;
      if (!gradient || !p.image) p.to_gradient = after(p.from_rest, p.to_gradient);  // one with a grain goes from the rest by itself
      p.net = nullptr;
      draws[k].edge = nullptr;
      parts.emplace_back(draws[k], 1);
    }
  }
};

struct Shader::Base {
  Draw draw;
  Shader shader;
  explicit Base(const Paint& form) : draw{0, 0, 0, at(form), 1, {}, nullptr, {1, 0, 0, 1, 0, 0}}, shader(draw, 1) {}
  static Paint at(const Paint& form) {
    Paint p = *form.base;
    p.to_gradient = after(p.to_gradient, form.to_gradient);
    p.pointwise = p.pointwise || form.pointwise;
    return p;
  }
};

double Shader::square_seams(P2 low, P2 high, std::vector<Line>& lines) const {
  double many = 0;
  for (const Lines& l : between_squares()) {
    const double middle = 0.5 * (l.a * (low.x + high.x) + l.b * (low.y + high.y)) + l.c;
    const double half = 0.5 * (std::fabs(l.a) * (high.x - low.x) + std::fabs(l.b) * (high.y - low.y));
    if (2 * half > kMostEdges) {
      many = std::max(many, half);
      continue;
    }
    for (double n = std::max(l.first, std::ceil(middle - half)); n <= std::min(l.last, middle + half); ++n) lines.push_back({l.a, l.b, n - l.c});
  }
  return many;
}

// The triangles' edges in a box, and what each paints there.
double Shader::seams_on_net(P2 low, P2 high, int level, std::vector<Line>& lines, std::vector<Circle>& circles, std::vector<std::pair<P2, P2>>& chords) const {
  const std::size_t before = lines.size();
  const NetReader::Shown shown = bent_->net.shown(low, high, draw_->paint.to_gradient);
  // Outside of all triangles the paint goes on, by one or by another.
  double many = shown.beyond ? 1 : 0;
  for (const auto& [p, q] : shown.edges) lines.push_back(line_through(p, q));
  for (const std::uint32_t k : shown.triangles) {
    const Shader& part = bent_->parts[k];
    many = std::max(many, part.paint_seams(low, high, level, lines, circles, chords, nullptr));
    if (part.squares()) many = std::max(many, part.square_seams(low, high, lines));
  }
  if (const std::size_t n = lines.size() - before; n > kMostEdges) {
    lines.resize(before);
    circles.clear();
    many = std::max(many, std::sqrt(double(n)));
  }
  return many;
}
Shader::Line Shader::line_through(P2 p, P2 q) const {
  p = to_pixels(p), q = to_pixels(q);
  return {q.y - p.y, p.x - q.x, (q.y - p.y) * p.x + (p.x - q.x) * p.y};
}

// ---- a paint --------------------------------------------------------------------------------------
Shader::Shader(const Draw& draw, double near, const Shader* like, const Nine* back) : draw_(&draw), to_own_(draw.paint.to_gradient) {
  if (back) back_ = *back;
  const Paint& p = draw.paint;
  if (draw.edge) {
    // In the edge's coordinates a length is as long as this at least.
    const auto& m = draw.to_edge;
    const double least = std::fabs(m[0] * m[3] - m[1] * m[2]) / std::max(stretch(m), 1e-300);
    edge_ = like ? like->edge_ : std::make_shared<const edge::Reader>(*draw.edge, near * least);
  }
  constant_ = p.kind == Paint::Kind::Solid;
  if (p.kind == Paint::Kind::Field || p.kind == Paint::Kind::Form) {
    lit_ = std::make_shared<const lit::Reader>(p);
    if (p.base) {
      if (p.base->kind == Paint::Kind::Soft || p.base->kind == Paint::Kind::Form) throw std::invalid_argument("light on a blurred picture or on light");
      base_ = std::make_shared<const Base>(p);
    }
    return;
  }
  if (p.net) {
    if (constant_ || p.kind == Paint::Kind::Soft) throw std::invalid_argument("a net under a colour or a blurred picture");
    bent_ = std::make_shared<const Bent>(draw);
    return;
  }
  if (constant_) {
    const double a = held(p.color[3]) * held(draw.alpha);
    solid_ = {held(p.color[0]) * a * p.bright, held(p.color[1]) * a * p.bright, held(p.color[2]) * a * p.bright, a};
    return;
  }
  if (p.kind == Paint::Kind::Soft) {
    const bool light = p.space == Paint::Space::Linear;
    if (p.sigma[0] > 0 && p.sigma[1] > 0) {
      field_ = like ? like->field_ : std::make_shared<const soft::Field>(p.source, p.sigma, light);
    } else {
      const auto& m = p.to_gradient;  // in the source's coordinates a length is as long as this at least
      const double least = std::fabs(m[0] * m[3] - m[1] * m[2]) / std::max(stretch(m), 1e-300);
      streak_ = like ? like->streak_ : std::make_shared<const soft::Streak>(*p.source, p.sigma, light, near * least);
    }
    return;
  }
  if (code()) return;
  if (view()) {
    if (!p.seen) throw Refused("node " + std::to_string(draw.node) + ": a view in a picture whose views are not shown");
    return;
  }
  if (p.kind == Paint::Kind::Image) {
    image_ = std::make_shared<const image::Reader>(p);
    return;
  }
  ramp_ = std::make_shared<const Ramp>(p.stops, p.space, p.premultiplied);
  if (p.image) {
    to_own_ = after(p.from_rest, p.to_gradient);
    to_grain_ = after(p.to_image, p.to_gradient);
    grained_ = p.grain > 0;
    light_ = image::Light::of(p.image, p.wrap);
  }
  if (p.kind == Paint::Kind::Linear) {
    const double dx = p.to[0] - p.from[0], dy = p.to[1] - p.from[1], l2 = dx * dx + dy * dy;
    const auto& m = to_own_;
    ax_ = (m[0] * dx + m[1] * dy) / l2;
    ay_ = (m[2] * dx + m[3] * dy) / l2;
    a0_ = ((m[4] - p.from[0]) * dx + (m[5] - p.from[1]) * dy) / l2;
  }
}

// The gradient's coordinate at a point; false where nothing is painted.
bool Shader::coordinate(double x, double y, double& t) const {
  const Paint& p = draw_->paint;
  if (p.kind == Paint::Kind::Linear) {
    t = ax_ * x + ay_ * y + a0_;
    return true;
  }
  const auto& m = to_own_;
  // |g - from - t d| = r0 + t dr, the largest t with a radius that isn't negative.
  const double gx = m[0] * x + m[2] * y + m[4] - p.from[0], gy = m[1] * x + m[3] * y + m[5] - p.from[1];
  const double dx = p.to[0] - p.from[0], dy = p.to[1] - p.from[1], r0 = p.from[2], dr = p.to[2] - p.from[2];
  const double a = dx * dx + dy * dy - dr * dr, b = gx * dx + gy * dy + r0 * dr, c = gx * gx + gy * gy - r0 * r0;
  if (a == 0) {
    if (b == 0) return false;
    t = c / (2 * b);
    return r0 + t * dr >= 0;
  }
  const double d = b * b - a * c;
  if (d < 0) return false;
  const double root = std::sqrt(d);
  // The two roots without cancellation.
  const double q = b >= 0 ? b + root : b - root;
  double t0 = q / a, t1 = q != 0 ? c / q : 0;
  if (t0 < t1) std::swap(t0, t1);
  if (r0 + t0 * dr >= 0) {
    t = t0;
    return true;
  }
  t = t1;
  return r0 + t1 * dr >= 0;
}

double Shader::spread(double t) const {
  const Paint& p = draw_->paint;
  if (p.spread == Paint::Spread::Repeat) t -= std::floor(t);
  if (p.spread == Paint::Spread::Reflect) {
    t = std::fabs(t);
    t -= 2 * std::floor(t / 2);
    if (t > 1) t = 2 - t;
  }
  return t;
}
Ramp::Color Shader::grained(double x, double y, double t) const {
  const Paint& p = draw_->paint;
  const auto next = std::upper_bound(p.stops.begin(), p.stops.end(), t, [](double v, const Paint::Stop& s) { return v < s.place; });
  if (next == p.stops.begin() || next == p.stops.end()) return ramp_->at(t);
  const double from = std::prev(next)->place, way = next->place - from, f = (t - from) / way, s = held(p.grain);
  const double moved = f - 0.5 + s * (light_->at(on(to_grain_, {x, y})) - 0.5);
  return ramp_->between(std::size_t(next - p.stops.begin()) - 1, s < 1 ? held(0.5 + moved / (1 - s)) : moved < 0 ? 0 : 1);
}
Rgba Shader::color(double x, double y, double t) const {
  const Paint& p = draw_->paint;
  t = spread(t);
  const auto [v, alpha] = grained_ ? grained(x, y, t) : ramp_->at(t);
  const double k = alpha * held(draw_->alpha), c = k * p.bright;
  return {v[0] * c, v[1] * c, v[2] * c, k};
}

// What a picture's or an image's colour becomes on the draw.
Rgba Shader::painted(Rgba v) const {
  const Paint& p = draw_->paint;
  const double k = held(p.fade) * held(draw_->alpha), b = p.bright;
  if (!p.tinted) return {v.r * k * b, v.g * k * b, v.b * k * b, v.a * k};
  const double a = held(p.inverse ? 1 - v.a : v.a) * k;
  return {held(p.color[0]) * a * b, held(p.color[1]) * a * b, held(p.color[2]) * a * b, a};
}

bool Shader::has_beside() const {
  return lit_ && ((draw_->paint.image != nullptr && !draw_->paint.pointwise && !lit_->torn()) || (base_ && (base_->shader.by_pixel() || base_->shader.has_beside())));
}
bool Shader::known(P2 centre) const { return known(next(centre), centre); }
bool Shader::known(const std::array<double, 6>& next, P2 centre) const {
  if (view()) return true;
  if (lit_) return lit_->known(centre, after(draw_->paint.to_gradient, next)) && !(base_ && (base_->shader.by_pixel() || base_->shader.has_beside()) && !base_->shader.known(next, centre));
  if (bent_) return bent_->parts[bent_->net.triangle(on(to_own_, on(next, centre)))].known(next, centre);
  return image::Reader(*draw_->paint.image, draw_->paint.wrap, false, after(to_own_, next)).known();
}
Rgba Shader::of_pixel(double i, double j, int level) const { return of_pixel(next({i + 0.5, j + 0.5}), {i + 0.5, j + 0.5}, level); }
Rgba Shader::of_pixel(const std::array<double, 6>& next, P2 centre, int level) const {
  if (view()) {
    const Seen& s = *draw_->paint.seen;
    const std::size_t p = 3 * (std::size_t(centre.y) * std::size_t(s.width) + std::size_t(centre.x));
    return painted({s.rgb[p], s.rgb[p + 1], s.rgb[p + 2], 1});
  }
  if (bent_) return bent_->parts[bent_->net.triangle(on(to_own_, on(next, centre)))].of_pixel(next, centre, level);
  const auto to_image = after(to_own_, next);
  return painted(image::Reader(*draw_->paint.image, draw_->paint.wrap, false, to_image).of_pixel(on(to_image, centre), level));
}

lit::Beside Shader::beside(double i, double j, int level) const {
  return beside(next({i + 0.5, j + 0.5}), {i + 0.5, j + 0.5}, level);
}
lit::Beside Shader::beside(const std::array<double, 6>& next, P2 centre, int level) const {
  lit::Beside out;
  if (draw_->paint.image && !lit_->torn()) out = lit_->of_pixel(centre.x, centre.y, after(draw_->paint.to_gradient, next), level);
  if (base_ && base_->shader.by_pixel()) out.base = base_->shader.of_pixel(next, centre, level);
  if (base_ && base_->shader.has_beside()) out.base_grain = base_->shader.beside(next, centre, level).grain;
  return out;
}
Rgba Shader::at(double x, double y, const lit::Beside& beside, int level) const { return edged(lit(x, y, beside, true, level), x, y, level); }
// `pixels`: `beside` has what is read once for all of a pixel.
Rgba Shader::lit(double x, double y, const lit::Beside& beside, bool pixels, int level) const {
  if (!base_) return painted(lit_->at(in_paint(x, y), beside));
  const Shader& s = base_->shader;
  Rgba under;
  if (pixels && s.by_pixel()) {
    under = beside.base;
  } else if (pixels && s.has_beside()) {
    lit::Beside own;
    own.grain = beside.base_grain;
    under = s.at(x, y, own, level);
  } else {
    under = s.at(x, y, level);
  }
  return painted(lit_->at(in_paint(x, y), pixels && lit_->torn() ? lit_->beside(in_paint(x, y)) : beside, &under));
}

Rgba Shader::edged(Rgba v, double x, double y, int level) const {
  if (!edge_) return v;
  const auto [c, a] = edge_->at(on(draw_->to_edge, {x, y}), level);
  return {v.r * c[0] * a, v.g * c[1] * a, v.b * c[2] * a, v.a * a};
}

Rgba Shader::at(double x, double y, int level) const { return edged(fill(x, y, level), x, y, level); }
Rgba Shader::fill(double x, double y, int level) const {
  if (constant_) return solid_;
  if (lit_) return lit(x, y, lit_->beside(in_paint(x, y)), false, level);
  if (bent_) return bent_->parts[bent_->net.triangle(in_paint(x, y))].at(x, y, level);
  if (field_) return painted(field_->at(in_paint(x, y), level));
  if (streak_) return painted(streak_->at(in_paint(x, y), level));
  if (image_) return painted(image_->at(in_paint(x, y)));
  if (view()) throw Refused("node " + std::to_string(draw_->node) + ": a view in what isn't the frame's own pixels");
  if (code()) return painted(draw_->paint.code->at(in_paint(x, y), {to_own_[0], to_own_[1]}, {to_own_[2], to_own_[3]}, draw_->paint.box));
  double t;
  return coordinate(x, y, t) ? color(x, y, t) : Rgba{};
}

// Where in [lo, hi] the colour jumps or bends.
bool Shader::places(double lo, double hi, std::vector<double>& out) const {
  const Paint& p = draw_->paint;
  constexpr double kMost = 12;  // finer stripes than these are left to the integral, which says of them that it isn't sure (area.h, kMostPeriods)
  if (p.spread == Paint::Spread::Pad) {
    for (const auto& s : p.stops)
      if (s.place >= lo && s.place <= hi) out.push_back(s.place);
    return true;
  }
  if (!(hi - lo <= kMost)) return false;
  for (double k = std::floor(lo) - 1; k <= hi + 1; ++k) {
    out.push_back(k);
    const bool turned = p.spread == Paint::Spread::Reflect && std::fmod(std::fabs(k), 2) == 1;
    for (const auto& s : p.stops) out.push_back(turned ? k + 1 - s.place : k + s.place);
  }
  std::erase_if(out, [&](double t) { return !(t >= lo && t <= hi); });
  return true;
}

std::array<Shader::Lines, 2> Shader::between_squares() const {
  const Paint& p = draw_->paint;
  const auto m = lit_ ? after(p.to_image, to_own_) : to_own_;
  const auto along = [&](int q, int size) {
    const bool ends = p.wrap[std::size_t(q)] == Paint::Spread::Pad;  // past them its edge's pixels go on
    const std::size_t k = std::size_t(q);
    return Lines{m[k], m[k + 2], m[k + 4], ends ? 1 : -INFINITY, ends ? size - 1.0 : INFINITY};
  };
  return {along(0, p.image->width), along(1, p.image->height)};
}

// The box of a rectangle in the picture's or the image's coordinates.
std::pair<P2, P2> Shader::box_in_paint(P2 low, P2 high) const {
  const auto& m = to_own_;
  const P2 half{0.5 * (high.x - low.x), 0.5 * (high.y - low.y)};
  return {in_paint(0.5 * (low.x + high.x), 0.5 * (low.y + high.y)),
          {std::fabs(m[0]) * half.x + std::fabs(m[2]) * half.y, std::fabs(m[1]) * half.x + std::fabs(m[3]) * half.y}};
}

bool Shader::nothing(P2 low, P2 high) const {
  if (edge_ && edge_->nothing(low, high, draw_->to_edge)) return true;
  if (!(field_ || streak_) || draw_->paint.inverse) return false;
  const auto [c, h] = box_in_paint(low, high);
  return field_ ? !field_->reaches(c - h, c + h) : !streak_->reaches(c - h, c + h);
}

double Shader::seams(P2 low, P2 high, int level, int painted, std::vector<Line>& lines, std::vector<Circle>& circles, std::vector<std::pair<P2, P2>>& chords, const lit::Beside* beside) const {
  return std::max(paint_seams(low, high, level, lines, circles, chords, beside), edge_seams(low, high, painted, chords));
}
double Shader::edge_seams(P2 low, P2 high, int level, std::vector<std::pair<P2, P2>>& chords) const {
  return edge_ ? edge_->seams(low, high, draw_->to_edge, level, chords) : 0;
}

// Where the grain moves a gradient's coordinate off a stop, or over a whole way.
double Shader::grain_seams(P2 low, P2 high, int level, std::vector<std::pair<P2, P2>>& chords) const {
  const Paint& p = draw_->paint;
  const auto& m = to_grain_;
  const double fine = 0.5 * std::max(std::fabs(m[0]) * (high.x - low.x) + std::fabs(m[2]) * (high.y - low.y), std::fabs(m[1]) * (high.x - low.x) + std::fabs(m[3]) * (high.y - low.y));
  const double many = fine > 0.5 ? fine / 1.25 : 0;
  constexpr double kMostFine = 4;
  if (fine > kMostFine) return many;
  const auto value = [&](P2 at) {
    double t;
    return coordinate(at.x, at.y, t) ? spread(t) : -1;
  };
  const std::vector<double> nine = grid_of(low, high, 2, value);
  const auto [lo, hi] = std::minmax_element(nine.begin(), nine.end());
  const double pad = 0.5 * (*hi - *lo), s = held(p.grain);
  const std::size_t n = (std::size_t(8) << std::min(level, 3)) * std::size_t(std::max(1.0, std::ceil(fine))), before = chords.size();
  for (std::size_t k = 0; k + 1 < p.stops.size(); ++k) {
    const double from = p.stops[k].place, way = p.stops[k + 1].place - from;
    if (!(way > 0) || from > *hi + pad || from + way < *lo - pad) continue;
    const auto moved = [&](P2 at) { return (value(at) - from) / way - 0.5 + s * (light_->at(on(to_grain_, at)) - 0.5); };
    const std::vector<double> grid = grid_of(low, high, n, moved);
    std::vector<double> off(grid.size());
    for (const double v : s < 1 ? std::vector<double>{-0.5 * (1 - s), 0.5 * (1 - s)} : std::vector<double>{0}) {
      for (std::size_t q = 0; q < grid.size(); ++q) off[q] = grid[q] - v;
      trace(low, high, n, off, [&](P2 at) { return moved(at) - v; }, chords);
    }
  }
  if (chords.size() - before <= 24 * n) return many;
  chords.resize(before);
  return std::max(many, 2.0);
}

double Shader::paint_seams(P2 low, P2 high, int level, std::vector<Line>& lines, std::vector<Circle>& circles, std::vector<std::pair<P2, P2>>& chords, const lit::Beside* beside) const {
  if (constant_) return 0;
  if (code()) return 1e-3;  // the area renderer looks at it in parts, others at each level
  if (lit_) {
    const NetReader::Shown shown = lit_->net() ? lit_->net()->shown(low, high, draw_->paint.to_gradient) : NetReader::Shown{};
    if (shown.edges.size() <= kMostEdges)
      for (const auto& [p, q] : shown.edges) lines.push_back(line_through(p, q));
    double under = 0;
    if (base_ && !(beside != nullptr && base_->shader.by_pixel())) {
      lit::Beside own;
      if (beside != nullptr) own.grain = beside->base_grain;
      under = base_->shader.paint_seams(low, high, level, lines, circles, chords, beside != nullptr && base_->shader.has_beside() ? &own : nullptr);
      if (base_->shader.squares()) under = std::max(under, base_->shader.square_seams(low, high, lines));
    }
    std::vector<std::array<double, 3>> between;
    const double own = lit_->detail(low, high, draw_->paint.to_gradient, level, beside, chords, between);
    for (const auto& [a, b, c] : between) lines.push_back({a, b, c});
    return std::max({under, own, shown.beyond ? 1.0 : 0.0, shown.edges.size() > kMostEdges ? std::sqrt(double(shown.edges.size())) : 0.0});
  }
  if (bent_) return seams_on_net(low, high, level, lines, circles, chords);
  if (streak_) {
    const auto [c, h] = box_in_paint(low, high);
    const double across = streak_->sigmas(c - h, c + h);
    std::vector<std::pair<P2, P2>> found;
    const double unnamed = streak_->seams(c - h, c + h, level, found);
    for (const auto& [p, q] : found) chords.emplace_back(to_pixels(p), to_pixels(q));
    return std::max(across > 2 ? across / 10 : 0, unnamed);
  }
  if (field_ || image_) {
    const auto [c, h] = box_in_paint(low, high);
    if (image_) {
      const double most = std::max(h.x, h.y);
      return draw_->paint.pixelated ? (most > kMostSquares ? most : 0) : most > 0.5 ? most / 1.25 : 0;
    }
    // An edge spread by a small part of the rectangle can lie between a few points: parts of two sigmas find it.
    const double across = field_->sigmas(c - h, c + h);
    return across > 2 ? across / 10 : 0;
  }
  return std::max(gradient_seams(low, high, lines, circles), grained_ ? grain_seams(low, high, level, chords) : 0);
}

double Shader::gradient_seams(P2 low, P2 high, std::vector<Line>& lines, std::vector<Circle>& circles) const {
  const Paint& p = draw_->paint;
  std::vector<double> at;
  if (p.kind == Paint::Kind::Linear) {
    double lo = INFINITY, hi = -INFINITY;
    for (int c = 0; c < 4; ++c) {
      double t;
      coordinate(c & 1 ? high.x : low.x, c >> 1 ? high.y : low.y, t);
      lo = std::min(lo, t);
      hi = std::max(hi, t);
    }
    const double many = places(lo, hi, at) ? 0 : hi - lo;
    for (double t : at) lines.push_back({ax_, ay_, t - a0_});
    return many;
  }
  // Past the two lines that touch all its circles a radial gradient may paint nothing.
  const P2 d{p.to[0] - p.from[0], p.to[1] - p.from[1]};
  const double l = std::hypot(d.x, d.y), dr = p.to[2] - p.from[2];
  if (l > 0 && l >= std::fabs(dr)) {
    const auto& m = to_own_;
    const double sine = dr / l, cosine = std::sqrt(1 - sine * sine);
    for (double side : {-1.0, 1.0}) {
      // The unit normal n with n . centre(t) - radius(t) the same for all t.
      const P2 n{sine * d.x / l - side * cosine * d.y / l, sine * d.y / l + side * cosine * d.x / l};
      lines.push_back({n.x * m[0] + n.y * m[1], n.x * m[2] + n.y * m[3],
                       n.x * (p.from[0] - m[4]) + n.y * (p.from[1] - m[5]) - p.from[2]});
      lines.push_back({n.x * m[0] + n.y * m[1], n.x * m[2] + n.y * m[3],
                       n.x * (p.from[0] - m[4]) + n.y * (p.from[1] - m[5]) + p.from[2]});
    }
  }
  double lo = INFINITY, hi = -INFINITY;
  for (int c = 0; c < 81; ++c) {
    double t;
    if (!coordinate(low.x + 0.125 * (c % 9) * (high.x - low.x), low.y + 0.125 * (c / 9) * (high.y - low.y), t)) continue;
    lo = std::min(lo, t);
    hi = std::max(hi, t);
  }
  // The least of the coordinate lies at the point where its circles have shrunk to nothing, if that is here.
  if (dr != 0) {
    const double t = -p.from[2] / dr;
    const P2 q = to_pixels({p.from[0] + t * d.x, p.from[1] + t * d.y});
    if (q.x >= low.x && q.x <= high.x && q.y >= low.y && q.y <= high.y) {
      lo = std::min(lo, t);
      hi = std::max(hi, t);
    }
  }
  if (!(lo <= hi)) return 0;
  const double pad = 0.5 * (hi - lo) + 1e-9;
  const double many = places(lo - pad, hi + pad, at) ? 0 : hi - lo;
  for (double t : at) {
    const double r = p.from[2] + t * (p.to[2] - p.from[2]);
    if (r > 0) circles.push_back({{p.from[0] + t * (p.to[0] - p.from[0]), p.from[1] + t * (p.to[1] - p.from[1])}, r, this});
  }
  return many;
}

P2 Shader::to_pixels(P2 g) const {
  const auto& m = to_own_;
  const double det = m[0] * m[3] - m[1] * m[2], x = g.x - m[4], y = g.y - m[5];
  return {(m[3] * x - m[2] * y) / det, (m[0] * y - m[1] * x) / det};
}

// ---- draws and groups --------------------------------------------------------------------------------
void Mixer::close() {
  const Open done = open_.back();
  open_.pop_back();
  const Group& g = picture_.groups[done.group];
  const double k = held(g.opacity) * (!g.masked ? 1 : g.unmasked ? 1 - done.mask : done.mask);
  Rgba s{done.sum.r * k, done.sum.g * k, done.sum.b * k, done.sum.a * k};
  if (g.tinted) s = {held(g.tint[0]) * s.a, held(g.tint[1]) * s.a, held(g.tint[2]) * s.a, s.a};
  s = {s.r * g.bright, s.g * g.bright, s.b * g.bright, s.a};
  if (g.is_mask)
    open_.back().mask = g.luminance ? std::min(1.0, 0.2126 * s.r + 0.7152 * s.g + 0.0722 * s.b) : s.a;
  else
    lay(open_.back().sum, s, g.blend, picture_.above_white);
}

Rgba Mixer::color(std::uint32_t draw, double x, double y, int level) {
  const Shader& shader = shaders_[draw];
  const P2 own = shader.own({x, y});
  if (!pixels_ || !(shader.by_pixel() || shader.has_beside())) return shader.at(own.x, own.y, level);
  const double i = std::floor(x), j = std::floor(y);
  auto last = std::find_if(read_.begin(), read_.end(), [&](const Read& r) { return r.draw == draw; });
  if (last == read_.end()) last = read_.insert(read_.end(), {draw, NAN, NAN, 0, {}, {}});
  if (last->i != i || last->j != j || last->level != level) {
    *last = {draw, i, j, level, {}, {}};
    if (shader.by_pixel()) last->value = shader.of_pixel(i, j, level);
    else last->beside = shader.beside(i, j, level);
  }
  return shader.by_pixel() ? shader.edged(last->value, own.x, own.y, level) : shader.at(own.x, own.y, last->beside, level);
}

Rgba Mixer::operator()(std::span<const std::uint32_t> covering, double x, double y, bool on_background, int level) {
  open_.clear();
  const auto& b = picture_.background;
  open_.push_back({0, on_background ? Rgba{b[0], b[1], b[2], 1} : Rgba{}, 0});
  for (std::uint32_t d : covering) {
    const std::uint32_t group = picture_.draws[d].group;
    chain_.clear();
    for (std::uint32_t g = group; g != 0; g = picture_.groups[g].parent) chain_.push_back(g);
    // Groups that this draw isn't in are finished.
    while (open_.back().group != 0 && std::find(chain_.begin(), chain_.end(), open_.back().group) == chain_.end()) close();
    const std::uint32_t inmost = open_.back().group;
    std::size_t k = chain_.size();
    if (inmost != 0) k = std::size_t(std::find(chain_.begin(), chain_.end(), inmost) - chain_.begin());
    while (k > 0) open_.push_back({chain_[--k], {}, 0});
    lay(open_.back().sum, color(d, x, y, level), Blend::Normal, picture_.above_white);
  }
  while (open_.size() > 1) close();
  return open_.back().sum;
}

}  // namespace palladion::reference::mix
