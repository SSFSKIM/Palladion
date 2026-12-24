#include "mix.h"

#include <algorithm>
#include <cmath>

namespace palladion::reference::mix {
namespace {

double decode(double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }
double encode(double v) { return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055; }
constexpr double kMostSquares = 100;  // of an image, half of what a pixel is wide: more are not looked at one by one
double held(double v) { return std::min(std::max(v, 0.0), 1.0); }

// Björn Ottosson's OKLab, from linear sRGB.
std::array<double, 3> to_oklab(std::array<double, 3> c) {
  const double l = std::cbrt(0.4122214708 * c[0] + 0.5363325363 * c[1] + 0.0514459929 * c[2]);
  const double m = std::cbrt(0.2119034982 * c[0] + 0.6806995451 * c[1] + 0.1073969566 * c[2]);
  const double s = std::cbrt(0.0883024619 * c[0] + 0.2817188376 * c[1] + 0.6299787005 * c[2]);
  return {0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s,
          1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
          0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s};
}
std::array<double, 3> from_oklab(std::array<double, 3> c) {
  const double l = c[0] + 0.3963377774 * c[1] + 0.2158037573 * c[2];
  const double m = c[0] - 0.1055613458 * c[1] - 0.0638541728 * c[2];
  const double s = c[0] - 0.0894841775 * c[1] - 1.2914855480 * c[2];
  const double l3 = l * l * l, m3 = m * m * m, s3 = s * s * s;
  return {4.0767416621 * l3 - 3.3077115913 * m3 + 0.2309699292 * s3,
          -1.2684380046 * l3 + 2.6097574011 * m3 - 0.3413193965 * s3,
          -0.0041960863 * l3 - 0.7034186147 * m3 + 1.7076147010 * s3};
}

// One premultiplied channel of the mode: (1 - ab) Cs + (1 - as) Cb + T. `Plus` may have left more colour than
// alpha, or colour where there is no alpha: the forms of T are the definition page's.
double blended(Blend mode, double s, double as, double b, double ab) {
  const double apart = (1 - ab) * s + (1 - as) * b;
  switch (mode) {
    case Blend::Normal: return s + (1 - as) * b;
    case Blend::Plus: return s + b;
    case Blend::Multiply: return apart + s * b;
    case Blend::Screen: return apart + s * ab + b * as - std::min(s * b, b * as);
    case Blend::Darken: return apart + std::min(s * ab, b * as);
    case Blend::Lighten: return apart + std::max(s * ab, b * as);
    case Blend::Atop: return s * ab + (1 - as) * b;
    case Blend::Overlay:
    case Blend::SoftLight: break;
  }
  if (as <= 0 || ab <= 0) return apart;
  const double cs = held(s / as), cb = held(b / ab);
  if (mode == Blend::Overlay) return apart + as * ab * (2 * cb <= 1 ? 2 * cs * cb : 1 - 2 * (1 - cb) * (1 - cs));
  if (2 * cs <= 1) return apart + as * ab * (cb - (1 - 2 * cs) * cb * (1 - cb));
  const double d = 4 * cb <= 1 ? ((16 * cb - 12) * cb + 4) * cb : std::sqrt(cb);
  return apart + as * ab * (cb + (2 * cs - 1) * (d - cb));
}
// In a layer in the world a colour above its alpha counts in these three by what is within the alpha, and by its rest.
double blended_above_white(Blend mode, double s, double as, double b, double ab) {
  if (mode != Blend::Screen && mode != Blend::Overlay && mode != Blend::SoftLight) return blended(mode, s, as, b, ab);
  const double s0 = std::min(s, as), b0 = std::min(b, ab), rs = s - s0, rb = b - b0;
  const double t = blended(mode, s0, as, b0, ab) - ((1 - ab) * s0 + (1 - as) * b0);
  return (1 - ab) * s + (1 - as) * b + t + rs * ab + rb * (mode == Blend::Screen ? as : s0);
}
void lay(Rgba& below, const Rgba& s, Blend mode, bool above_white) {
  const double ab = below.a;
  const auto one = [&](double c, double b) { return above_white ? blended_above_white(mode, c, s.a, b, ab) : std::min(1.0, blended(mode, c, s.a, b, ab)); };
  below.r = one(s.r, below.r);
  below.g = one(s.g, below.g);
  below.b = one(s.b, below.b);
  if (mode != Blend::Plus && mode != Blend::Atop) below.a = std::min(1.0, s.a + (1 - s.a) * ab);
}

}  // namespace

// ---- a paint --------------------------------------------------------------------------------------
Shader::Shader(const Draw& draw, const Shader* like) : draw_(&draw) {
  const Paint& p = draw.paint;
  constant_ = p.kind == Paint::Kind::Solid;
  if (constant_) {
    const double a = held(p.color[3]) * held(draw.alpha);
    solid_ = {held(p.color[0]) * a * p.bright, held(p.color[1]) * a * p.bright, held(p.color[2]) * a * p.bright, a};
    return;
  }
  if (p.kind == Paint::Kind::Soft) {
    field_ = like ? like->field_ : std::make_shared<const soft::Field>(p.source, p.sigma, p.space == Paint::Space::Linear);
    return;
  }
  if (p.kind == Paint::Kind::Image) {
    image_ = std::make_shared<const image::Reader>(p);
    return;
  }
  for (const Paint::Stop& s : p.stops) {
    std::array<double, 3> c{held(s.color[0]), held(s.color[1]), held(s.color[2])};
    const double alpha = held(s.color[3]);
    if (p.space != Paint::Space::Encoded)
      for (double& v : c) v = decode(v);
    if (p.space == Paint::Space::OkLab) c = to_oklab(c);
    const double k = p.premultiplied ? alpha : 1;
    mixed_.push_back({c[0] * k, c[1] * k, c[2] * k, alpha});
  }
  if (p.kind == Paint::Kind::Linear) {
    const double dx = p.to[0] - p.from[0], dy = p.to[1] - p.from[1], l2 = dx * dx + dy * dy;
    const auto& m = p.to_gradient;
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
  const auto& m = p.to_gradient;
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

Rgba Shader::color(double t) const {
  const Paint& p = draw_->paint;
  if (p.spread == Paint::Spread::Repeat) t -= std::floor(t);
  if (p.spread == Paint::Spread::Reflect) {
    t = std::fabs(t);
    t -= 2 * std::floor(t / 2);
    if (t > 1) t = 2 - t;
  }
  std::array<double, 4> c;
  if (t < p.stops.front().place) {
    c = mixed_.front();
  } else {
    // The last stop at or before t.
    auto after = std::upper_bound(p.stops.begin(), p.stops.end(), t,
                                  [](double v, const Paint::Stop& s) { return v < s.place; });
    const std::size_t i = std::size_t(after - p.stops.begin()) - 1;
    if (i + 1 == p.stops.size()) {
      c = mixed_.back();
    } else {
      const double k = (t - p.stops[i].place) / (p.stops[i + 1].place - p.stops[i].place);
      for (int q = 0; q < 4; ++q) c[std::size_t(q)] = (1 - k) * mixed_[i][std::size_t(q)] + k * mixed_[i + 1][std::size_t(q)];
    }
  }
  const double alpha = held(c[3]);
  if (alpha <= 0) return {};
  std::array<double, 3> v{c[0], c[1], c[2]};
  if (p.premultiplied)
    for (double& w : v) w /= c[3];
  if (p.space == Paint::Space::OkLab) v = from_oklab(v);
  for (double& w : v) w = held(w);
  if (p.space != Paint::Space::Encoded)
    for (double& w : v) w = encode(w);
  const double k = alpha * held(draw_->alpha), c_k = k * p.bright;
  return {v[0] * c_k, v[1] * c_k, v[2] * c_k, k};
}

// What a picture's or an image's colour becomes on the draw.
Rgba Shader::painted(Rgba v) const {
  const Paint& p = draw_->paint;
  const double k = held(p.fade) * held(draw_->alpha), b = p.bright;
  if (!p.tinted) return {v.r * k * b, v.g * k * b, v.b * k * b, v.a * k};
  const double a = held(p.inverse ? 1 - v.a : v.a) * k;
  return {held(p.color[0]) * a * b, held(p.color[1]) * a * b, held(p.color[2]) * a * b, a};
}

Rgba Shader::of_pixel(double i, double j, int level) const { return painted(image_->of_pixel(in_paint(i + 0.5, j + 0.5), level)); }

Rgba Shader::at(double x, double y, int level) const {
  if (constant_) return solid_;
  if (field_) return painted(field_->at(in_paint(x, y), level));
  if (image_) return painted(image_->at(in_paint(x, y)));
  double t;
  return coordinate(x, y, t) ? color(t) : Rgba{};
}

// Where in [lo, hi] the colour jumps or bends.
bool Shader::places(double lo, double hi, std::vector<double>& out) const {
  const Paint& p = draw_->paint;
  constexpr double kMost = 4;  // finer stripes than these are left to the integral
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
  const auto& m = p.to_gradient;
  const auto along = [&](int q, int size) {
    const bool ends = p.wrap[std::size_t(q)] == Paint::Spread::Pad;  // past them its edge's pixels go on
    const std::size_t k = std::size_t(q);
    return Lines{m[k], m[k + 2], m[k + 4], ends ? 1 : -INFINITY, ends ? size - 1.0 : INFINITY};
  };
  return {along(0, p.image->width), along(1, p.image->height)};
}

// The box of a rectangle in the picture's or the image's coordinates.
std::pair<P2, P2> Shader::box_in_paint(P2 low, P2 high) const {
  const auto& m = draw_->paint.to_gradient;
  const P2 half{0.5 * (high.x - low.x), 0.5 * (high.y - low.y)};
  return {in_paint(0.5 * (low.x + high.x), 0.5 * (low.y + high.y)),
          {std::fabs(m[0]) * half.x + std::fabs(m[2]) * half.y, std::fabs(m[1]) * half.x + std::fabs(m[3]) * half.y}};
}

bool Shader::nothing(P2 low, P2 high) const {
  if (!field_ || draw_->paint.inverse) return false;
  const auto [c, h] = box_in_paint(low, high);
  return !field_->reaches(c - h, c + h);
}

double Shader::seams(P2 low, P2 high, std::vector<Line>& lines, std::vector<Circle>& circles) const {
  if (constant_) return 0;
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
    const auto& m = p.to_gradient;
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
    if (r > 0) circles.push_back({{p.from[0] + t * (p.to[0] - p.from[0]), p.from[1] + t * (p.to[1] - p.from[1])}, r});
  }
  return many;
}

P2 Shader::to_pixels(P2 g) const {
  const auto& m = draw_->paint.to_gradient;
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
  if (!pixels_ || !shader.by_pixel()) return shader.at(x, y, level);
  const double i = std::floor(x), j = std::floor(y);
  auto last = std::find_if(read_.begin(), read_.end(), [&](const Read& r) { return r.draw == draw; });
  if (last == read_.end()) last = read_.insert(read_.end(), {draw, NAN, NAN, 0, {}});
  if (last->i != i || last->j != j || last->level != level) *last = {draw, i, j, level, shader.of_pixel(i, j, level)};
  return last->value;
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
