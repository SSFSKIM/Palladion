#include "world.h"

#include <atomic>
#include <bit>
#include <exception>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <thread>
#include <utility>

namespace palladion::reference::scene {

namespace {
Vec held(const Vec& c) { return {std::clamp(c.x, 0.0, 1.0), std::clamp(c.y, 0.0, 1.0), std::clamp(c.z, 0.0, 1.0)}; }
}  // namespace

double Lamp::cone(const Vec& at) const {
  if (angle >= 2 * kPi && !(softness > 0)) return 1;
  const double rim = std::min(angle, 2 * kPi) / 2, cos = dot(unit(at - middle), unit(way)), out = std::cos(rim), in = std::cos((1 - softness) * rim);
  if (!(rim > 0)) return 0;
  if (!(in > out)) return cos >= out ? 1 : 0;
  const double t = std::clamp((cos - out) / (in - out), 0.0, 1.0);
  return t * t * (3 - 2 * t);
}

SkyPicture::SkyPicture(std::uint32_t width, std::uint32_t height, std::vector<float> colors, const std::vector<Cap>& caps) : width_(width), height_(height), colors_(std::move(colors)) {
  if (!width || !height || colors_.size() != std::size_t(width) * height * 3) throw std::runtime_error("a picture of the sky that lacks some");
  if (!caps.empty()) {
    capped_ = colors_;
    for (std::uint32_t y = 0; y < height; ++y)
      for (std::uint32_t x = 0; x < width; ++x) {
        const double turn = 2 * kPi * ((x + 0.5) / width - 0.5), down = kPi * (y + 0.5) / height;
        const Vec to{std::sin(down) * std::sin(turn), std::sin(down) * std::cos(turn), std::cos(down)};
        float* const t = &capped_[(std::size_t(y) * width + x) * 3];
        const double bright = luminance({t[0], t[1], t[2]});
        double least = bright;
        for (const Cap& c : caps) {
          const Vec middle = unit(c.to);
          if (std::atan2(length(cross(to, middle)), dot(to, middle)) <= c.half) least = std::min(least, c.level);
        }
        if (least < bright)
          for (int k = 0; k < 3; ++k) t[k] = float(t[k] * (least / bright));
      }
  }
  // Along a row what is linear between its texels has their mean; from row to row it counts by the ring's width.
  const std::vector<float>& of = capped_.empty() ? colors_ : capped_;
  std::vector<Vec> rows(height);
  for (std::uint32_t y = 0; y < height; ++y)
    for (std::uint32_t x = 0; x < width; ++x) {
      const float* t = &of[(std::size_t(y) * width + x) * 3];
      rows[y] += Vec{t[0], t[1], t[2]} / width;
    }
  for (std::uint32_t y = 0; y < height; ++y) {
    // A row's part of the mean: a triangle from the row before to the one after, times sin / 2; the ends keep to the pole.
    const auto cumulative = [&](double from, double to, double a, double b) {  // of (a + (b - a) (t - from) / (to - from)) sin t / 2
      const double slope = (b - a) / (to - from), at = a - slope * from;
      const auto F = [&](double t) { return -at * std::cos(t) + slope * (std::sin(t) - t * std::cos(t)); };
      return (F(to) - F(from)) / 2;
    };
    const double step = kPi / height, middle = (y + 0.5) * step;
    double part = 0;
    if (height == 1) part = 1;
    else {
      part += y ? cumulative(middle - step, middle, 0, 1) : cumulative(0, middle, 1, 1);
      part += y + 1 < height ? cumulative(middle, middle + step, 1, 0) : cumulative(middle, kPi, 1, 1);
    }
    mean_ += rows[y] * part;
  }
}

Vec SkyPicture::at(const Vec& d, const std::vector<float>& of) const {
  const double x = (0.5 + std::atan2(d.x, d.y) / (2 * kPi)) * width_ - 0.5, y = std::acos(std::clamp(d.z, -1.0, 1.0)) / kPi * height_ - 0.5;
  const double a = std::floor(x), b = std::floor(y), p = x - a, q = y - b;
  const auto texel = [&](double i, double j) {
    // Past the top or the bottom row the way goes on over the pole, half the picture further round.
    double round = i;
    if (j < 0) j = -1 - j, round += width_ / 2.0;
    else if (j >= height_) j = 2.0 * height_ - 1 - j, round += width_ / 2.0;
    const double low = std::floor(round), part = round - low;  // between two of an uneven number of columns
    const auto one = [&](double c) {
      const float* t = &of[(std::size_t(j) * width_ + std::size_t(c - width_ * std::floor(c / width_))) * 3];
      return Vec{t[0], t[1], t[2]};
    };
    return part > 0 ? one(low) * (1 - part) + one(low + 1) * part : one(low);
  };
  return (texel(a, b) * (1 - p) + texel(a + 1, b) * p) * (1 - q) + (texel(a, b + 1) * (1 - p) + texel(a + 1, b + 1) * p) * q;
}

std::array<Vec, 3> SkyPicture::halves(const Vec& up) const {
  // By places no wider than its texels: each stands for as much round itself as a texel's own light does.
  const std::uint32_t across = (1023 + width_) / width_, down = (511 + height_) / height_, wide = width_ * across, high = height_ * down;
  const std::vector<float>& of = capped_.empty() ? colors_ : capped_;
  std::array<Vec, 3> out{};
  std::array<double, 2> all{};
  std::vector<std::array<double, 2>> round(wide);
  for (std::uint32_t x = 0; x < wide; ++x) round[x] = {std::sin(2 * kPi * ((x + 0.5) / wide - 0.5)), std::cos(2 * kPi * ((x + 0.5) / wide - 0.5))};
  for (std::uint32_t y = 0; y < high; ++y) {
    const double v = kPi * (y + 0.5) / high, solid = std::cos(kPi * y / high) - std::cos(kPi * (y + 1) / high), flat = std::sin(v), z = std::cos(v);
    for (std::uint32_t x = 0; x < wide; ++x) {
      const Vec d{flat * round[x][0], flat * round[x][1], z};
      const float* t = across * down == 1 ? &of[(std::size_t(y) * width_ + x) * 3] : nullptr;
      const Vec light = t ? Vec{t[0], t[1], t[2]} : at(d, of);
      const double u = dot(d, up);
      if (u > 0) out[0] += light * solid, out[1] += light * (solid * u), all[0] += solid;
      else out[2] += light * solid, all[1] += solid;
    }
  }
  return {out[0] / all[0], out[1] / all[0], out[2] / all[1]};
}

std::array<Vec, 3> Sky::as_three() const {
  std::array<Vec, 3> out{overhead, horizon, ground};
  if (pictures.empty()) return out;
  Vec mean, floor, below;  // of the upper half its mean, and that by the height's sine; of the lower half its mean
  for (const Pictured& p : pictures) {
    const auto [upper, by_sine, lower] = p.picture->halves({p.x.z, p.y.z, p.z.z});
    const auto of = [&](const Vec& c) { return lit_in(p.primaries, c * p.color); };
    mean += of(upper), floor += of(by_sine), below += of(lower);
  }
  const auto fit = [&](double Vec::* c) {
    const double m = mean.*c, f = floor.*c, level = std::clamp(4 * m - 6 * f, 0.0, std::max(2 * m, 0.0));
    out[0].*c += 2 * m - level, out[1].*c += level, out[2].*c += below.*c;
  };
  fit(&Vec::x), fit(&Vec::y), fit(&Vec::z);
  return out;
}

Fill::Sent Fill::sent(const Vec& at) const {
  Sent out{};
  double all = 0;
  // Each reaches 4.5 times its reach; where none does, all of them count.
  for (const bool far : {false, true}) {
    for (const Place& p : places) {
      const double nearness = 1 / std::pow(4.5 * p.reach, 2), off = nearness * dot(at - p.at, at - p.at);
      const double v = nearness * (far ? std::pow(1 + off, -4) : std::pow(std::max(1 - off, 0.0), 3));
      all += v;
      for (std::size_t c = 0; c < 3; ++c)
        for (std::size_t k = 0; k < 5; ++k) out[c][k] += v * p.sent[c][k];
    }
    if (all > 0) break;
  }
  if (all > 0)
    for (auto& c : out)
      for (double& x : c) x /= all;
  return out;
}

Vec Fill::along(const Sent& sent, const Vec& to) {
  const auto one = [&](std::size_t c) { return std::max(sent[c][0] + sent[c][1] * to.x + sent[c][2] * to.y + sent[c][3] * to.z, 0.3 * sent[c][0]); };
  return {one(0), one(1), one(2)};
}

Vec Fill::along(const Sent& sent, const Vec& to, const Vec& n, double alpha) {
  const auto one = [&](std::size_t c) {
    const auto comes = [&](const Vec& way) { return std::max(sent[c][0] + sent[c][1] * way.x + sent[c][2] * way.y + sent[c][3] * way.z, 0.0); };
    return std::min(comes(to), (2 - alpha) * comes(n));
  };
  return {one(0), one(1), one(2)};
}

Vec Fill::even(const Sent* sent, double open, const Vec& toward, const Vec& normal, const Vec& color) const {
  const auto one = [&](std::size_t c, double stated, double color) {
    // What stands near is of the same colour and sends light on too, over and over.
    const double lifted = 1 / (1 - 0.9 * std::clamp(color, 0.0, 1.0) * (1 - open)), keeps = open * lifted;
    double out = stated * keeps;
    if (sent) {
      const auto& [all, x, y, z, lacks] = (*sent)[c];
      const double comes = all + lifted * (x * toward.x + y * toward.y + z * toward.z) - (1 - keeps) * lacks;
      if (rule == Rule::First) out += std::min(open / 0.1, 1.0) * std::max(comes, 0.1 * keeps * all);
      else out += opened(open) * std::max(std::min(comes, lifted * std::max(all + x * normal.x + y * normal.y + z * normal.z, 0.0)), 0.0);
    }
    return out;
  };
  return {one(0, radiance.x, color.x), one(1, radiance.y, color.y), one(2, radiance.z, color.z)};
}

namespace {
// Björn Ottosson's OKLab, from linear light over sRGB's primaries.
Vec to_oklab(const Vec& c) {
  const double l = std::cbrt(0.4122214708 * c.x + 0.5363325363 * c.y + 0.0514459929 * c.z), m = std::cbrt(0.2119034982 * c.x + 0.6806995451 * c.y + 0.1073969566 * c.z),
               s = std::cbrt(0.0883024619 * c.x + 0.2817188376 * c.y + 0.6299787005 * c.z);
  return {0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s, 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
          0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s};
}
Vec from_oklab(const Vec& c) {
  const double l = std::pow(c.x + 0.3963377774 * c.y + 0.2158037573 * c.z, 3), m = std::pow(c.x - 0.1055613458 * c.y - 0.0638541728 * c.z, 3),
               s = std::pow(c.x - 0.0894841775 * c.y - 1.2914855480 * c.z, 3);
  return {4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s, -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
          -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s};
}
}  // namespace

Vec Palette::color(double value, const Vec& base) const {
  double at;
  std::size_t k = 0;  // the first stop past it
  if (!scale) {
    at = high > low ? std::clamp((value - low) / (high - low), 0.0, 1.0) : value > high ? 1 : 0;
    while (k < stops.size() && stops[k].place <= at) ++k;
  } else {
    constexpr double kMost = 1e30;
    const auto number = [](double v) { return std::fabs(v) <= kMost; };
    const bool one_side = !scale->by_ratio || low == high || (low > 0) == (high > 0);
    const bool placed = number(value) && number(low) && number(high) && one_side && (low == high || !scale->by_ratio || (low != 0 && high != 0 && (value == 0 || (value > 0) == (low > 0))));
    if (!placed) return scale->none ? base * (1 - share) + decode(*scale->none) * share : base;
    if (low == high) {
      at = 0.5;
      while (k < stops.size() && stops[k].place <= at) ++k;
    } else {
      // By ratio 0 lies beyond the end that is nearer to it.
      at = !scale->by_ratio ? (value - low) / (high - low) : value == 0 ? (std::fabs(low) < std::fabs(high) ? 0 : 1) : std::log(value / low) / std::log(high / low);
      at = std::clamp(at, 0.0, 1.0);
      const float v = float(value);
      const auto reached = [&](double place) {
        const float number = float(scale->by_ratio ? low * std::pow(high / low, place) : low + place * (high - low));
        return high > low ? v >= number : v < number;
      };
      while (k < stops.size() && reached(stops[k].place)) ++k;
    }
  }
  const auto in_space = [&](const Vec& c) { return space == Space::Encoded ? c : space == Space::Linear ? decode(c) : to_oklab(decode(c)); };
  Vec c;
  if (k == 0 || k == stops.size()) c = decode(stops[k ? k - 1 : 0].color);
  else {
    const double t = std::clamp((at - stops[k - 1].place) / (stops[k].place - stops[k - 1].place), 0.0, 1.0);
    c = in_space(stops[k - 1].color) * (1 - t) + in_space(stops[k].color) * t;
    c = space == Space::Encoded ? decode(c) : space == Space::Linear ? c : from_oklab(c);
    if (scale) c = {std::clamp(c.x, 0.0, 1.0), std::clamp(c.y, 0.0, 1.0), std::clamp(c.z, 0.0, 1.0)};  // who takes it as an encoded colour has the same
  }
  return base * (1 - share) + c * share;
}

std::array<double, 4> SurfaceImage::at(double u, double v) const {
  const std::array<double, 6>& m = place;
  const double det = m[0] * m[3] - m[1] * m[2], du = u - m[4], dv = v - m[5];
  const double x = (m[3] * du - m[2] * dv) / det * image->width, y = (1 - (m[0] * dv - m[1] * du) / det) * image->height;
  const auto wrapped = [](double k, std::uint32_t n, Wrap w) {  // the texel that stands at whole place k
    if (w == Wrap::Pad) return std::uint32_t(std::clamp(k, 0.0, double(n - 1)));
    const double round = w == Wrap::Repeat ? n : 2.0 * n, in = k - round * std::floor(k / round);
    return std::uint32_t(in < n ? in : round - 1 - in);
  };
  const auto texel = [&](double i, double j) -> std::array<double, 4> {
    const std::uint8_t* t = &image->texels[(std::size_t(wrapped(j, image->height, wrap_v)) * image->width + wrapped(i, image->width, wrap_u)) * 4];
    static const auto light = [] {
      std::array<double, 256> a;
      for (std::size_t k = 0; k < 256; ++k) a[k] = decode(double(k) / 255);
      return a;
    }();
    if (kind == Kind::Color || kind == Kind::Emission) return {light[t[0]], light[t[1]], light[t[2]], t[3] / 255.0};
    if (kind == Kind::Sheen) return {light[t[0]], light[t[1]], light[t[2]], t[3] / 255.0};
    if (kind != Kind::Normal && kind != Kind::CoatNormal) return {t[0] / 255.0, t[1] / 255.0, t[2] / 255.0, t[3] / 255.0};
    const Vec n = unit({t[0] / 127.5 - 1, t[1] / 127.5 - 1, t[2] / 127.5 - 1});  // of odd parts of 255: never of no length
    return {n.x, n.y, n.z, 1};
  };
  if (nearest) return texel(std::floor(x), std::floor(y));
  const double i = std::floor(x - 0.5), j = std::floor(y - 0.5), a = x - 0.5 - i, b = y - 0.5 - j;
  const auto p = texel(i, j), q = texel(i + 1, j), r = texel(i, j + 1), s = texel(i + 1, j + 1);
  std::array<double, 4> out;
  for (std::size_t k = 0; k < 4; ++k) out[k] = (p[k] * (1 - a) + q[k] * a) * (1 - b) + (r[k] * (1 - a) + s[k] * a) * b;
  return out;
}

std::uint64_t& Stage::rays() {
  thread_local std::uint64_t n = 0;
  return n;
}

namespace {
void check(const Body& body) {
  const Shape& s = *body.shape;
  if ((!s.normals.empty() && s.normals.size() != s.points.size()) || (!s.colors.empty() && s.colors.size() != s.points.size()) ||
      (!s.alphas.empty() && s.alphas.size() != s.points.size()))
    throw std::runtime_error(body.name + ": normals or colours that are not one for each corner");
  for (const SurfaceImage& i : body.images) {
    if (!i.image || !i.image->width || !i.image->height || i.image->texels.size() != std::size_t(i.image->width) * i.image->height * 4)
      throw std::runtime_error(body.name + ": an image without its texels");
    if (!(std::fabs(i.place[0] * i.place[3] - i.place[1] * i.place[2]) > 0)) throw std::runtime_error(body.name + ": an image pressed to a line");
    if (!s.formula && (s.uvs[std::size_t(i.set)].size() != s.points.size() ||
                       ((i.kind == SurfaceImage::Kind::Normal || i.kind == SurfaceImage::Kind::CoatNormal || i.kind == SurfaceImage::Kind::Anisotropy) && !(s.tangents.empty() && s.turns.empty() && !s.uvs[0].empty()) && (s.tangents.size() != s.points.size() || s.turns.size() != s.points.size()))))
      throw std::runtime_error(body.name + ": an image on corners without their places");
  }
  if (body.written && (body.anisotropy > 0 || body.coat > 0 || largest(body.sheen) > 0 || body.strand))
    throw std::runtime_error(body.name + ": a coat, a sheen, gloss drawn out one way or a thread, of a material that is written as a shader");
  if ((body.anisotropy > 0 || body.strand) && !s.formula) {
    const std::string what = body.name + (body.strand ? ": a thread" : ": gloss drawn out one way");
    if (s.tangents.size() != s.points.size() || s.turns.size() != s.points.size()) throw std::runtime_error(what + " on corners that have no tangents");
    for (const auto& t : s.triangles)
      for (const std::uint32_t k : t) {
        const Vec n = !s.normals.empty() && dot(s.normals[k], s.normals[k]) > 0 ? s.normals[k] : cross(s.points[t[1]] - s.points[t[0]], s.points[t[2]] - s.points[t[0]]), side = cross(s.tangents[k], n);
        if (!(dot(side, side) > 1e-12 * dot(n, n) * dot(s.tangents[k], s.tangents[k]))) throw std::runtime_error(what + " on a corner whose tangent is no way in the surface");
      }
  }
  if (body.clear) {
    const std::string what = body.name + ": a clear body";
    if (!body.cut_by.empty() || body.written || body.lines || !body.images.empty() || body.palette || body.inside || body.through || body.strand || body.display_referred || body.coat > 0 || largest(body.sheen) > 0 || body.anisotropy > 0 || !s.colors.empty() || !s.alphas.empty())
      throw std::runtime_error(what + " that is cut, or is anything else besides");
    if (!(body.clear->index > 0) || !std::isfinite(body.clear->index) || !(body.clear->depth >= 0)) throw std::runtime_error(what + " of no index or depth");
  }
  if (body.strand) {
    // What light goes into is told by the front. Around a thread, its ends open or not, the front looks out where this is over 0.
    double out = 0;
    for (const auto& t : s.triangles) out += dot(s.points[t[0]] - s.points[s.triangles[0][0]], cross(s.points[t[1]] - s.points[t[0]], s.points[t[2]] - s.points[t[0]]));
    if (out < 0) throw std::runtime_error(body.name + ": a thread whose front looks inwards");
  }
  for (const auto& t : s.triangles)
    for (const std::uint32_t k : t)
      if (k >= s.points.size() || !finite(body.place.point(s.points[k]))) throw std::runtime_error(body.name + ": a corner that is no point");
}
void add(std::vector<Triangle>& all, const Shape& s, const Place& p, std::uint32_t node) {
  for (std::uint32_t i = 0; i < s.triangles.size(); ++i) {
    const auto& t = s.triangles[i];
    all.push_back({p.point(s.points[t[0]]), p.point(s.points[t[1]]), p.point(s.points[t[2]]), node, i});
  }
}
}  // namespace

bool Trees::still(const Body& body) const { return std::binary_search(nodes_.begin(), nodes_.end(), body.node); }

Trees::Trees(std::span<const World> instants) {
  struct Seen {
    const Body* first;
    std::size_t times;
    bool same;
  };
  std::map<std::uint32_t, Seen> seen;
  std::set<const Shape*> looked;
  for (const World& w : instants)
    for (const Body& b : w.bodies) {
      check(b);
      if (b.clear && !b.clear->thin && !b.shape->triangles.empty() && looked.insert(b.shape.get()).second && !closed(*b.shape)) throw std::runtime_error(b.name + ": a clear body with an open edge, and not thin");
      const auto it = seen.try_emplace(b.node, Seen{&b, 0, true}).first;
      ++it->second.times;
      if (!b.cut_by.empty() || b.clear || !(it->second.first->shape == b.shape && it->second.first->place == b.place)) it->second.same = false;
    }
  std::vector<Triangle> all;
  for (const auto& [node, s] : seen)
    if (s.same && s.times == instants.size()) nodes_.push_back(node), add(all, *s.first->shape, s.first->place, node);
  still_ = std::make_shared<const Tree>(std::move(all));
  for (const World& w : instants)
    for (const Body& b : w.bodies)
      if (!still(b) && !moving_.contains(b.shape.get())) {
        std::vector<Triangle> own;
        add(own, *b.shape, {}, 0);
        moving_[b.shape.get()] = std::make_shared<const Tree>(std::move(own));
      }
}

namespace {
bool rough_by_image(const Body& b) {
  return b.written || std::any_of(b.images.begin(), b.images.end(), [](const SurfaceImage& i) { return i.kind == SurfaceImage::Kind::MetalRoughness; });
}
bool coated_by_image(const Body& b) {
  return std::any_of(b.images.begin(), b.images.end(), [](const SurfaceImage& i) { return i.kind == SurfaceImage::Kind::Coat; });
}
bool drawn_by_image(const Body& b) {
  return rough_by_image(b) || std::any_of(b.images.begin(), b.images.end(), [](const SurfaceImage& i) { return i.kind == SurfaceImage::Kind::Anisotropy; });
}
/// Where on a body's image a ray meets it.
std::array<double, 4> read(const Shape& s, const SurfaceImage& image, const Meeting& m) {
  const auto& corner = s.triangles[m.triangle->index];
  const auto& of = s.formula ? s.places : s.uvs[std::size_t(image.set)];
  const auto along = [&](std::size_t k) { return of[corner[0]][k] * (1 - m.b - m.c) + of[corner[1]][k] * m.b + of[corner[2]][k] * m.c; };
  const double u = along(0), v = along(1);
  if (!s.formula) return image.at(u, v);
  return image.at((u - s.domain[0]) / (s.domain[1] - s.domain[0]), (v - s.domain[2]) / (s.domain[3] - s.domain[2]));
}
/// A world made by hand has no package's nodes: each of its bodies is one, and each of its cards after them.
World& numbered(World& w) {
  for (std::uint32_t b = 0; b < w.bodies.size(); ++b) w.bodies[b].node = b;
  for (std::uint32_t c = 0; c < w.cards.size(); ++c) w.cards[c].node = std::uint32_t(w.bodies.size()) + c;
  return w;
}
}  // namespace

void stand_apart(World& world) {
  if (std::exchange(world.stands_apart, true)) return;
  const auto holds = [](const Body& b) { return b.clear && !b.clear->thin && b.shape && !b.shape->formula && !b.shape->triangles.empty(); };
  if (std::ranges::none_of(world.bodies, holds)) return;
  const Camera& cam = world.camera;
  struct Flat {
    std::array<Vec, 3> at;
    Vec low, high, normal;  // unit, or nothing for one without an area
  };
  const auto flat = [](const Vec& a, const Vec& b, const Vec& c) {
    Flat f{{a, b, c}, {}, {}, cross(b - a, c - a)};
    if (const double l = length(f.normal); l > 0) f.normal = f.normal / l;
    f.low = {std::min({a.x, b.x, c.x}), std::min({a.y, b.y, c.y}), std::min({a.z, b.z, c.z})};
    f.high = {std::max({a.x, b.x, c.x}), std::max({a.y, b.y, c.y}), std::max({a.z, b.z, c.z})};
    return f;
  };
  // Seen from the eye, how far apart along their normal two such planes still touch (Stage::near_to), at the box about the triangle.
  const Vec to_right = cam.place.direction({1, 0, 0}), to_up = cam.place.direction({0, 1, 0}), ahead = cam.place.direction({0, 0, -1});
  const auto hair = [&](const Flat& f) {
    const Vec& e = cam.place.at;
    const Vec at{std::clamp(e.x, f.low.x, f.high.x), std::clamp(e.y, f.low.y, f.high.y), std::clamp(e.z, f.low.z, f.high.z)}, to = at - e;
    const double far = length(to), deep = std::max(cam.perspective ? far : std::fabs(dot(to, ahead)), cam.near), side = cam.pixel * cam.height * (cam.perspective ? far : 1);
    const double upright = std::fabs(dot(f.normal, cam.perspective && far > 0 ? to / far : ahead));
    return std::max({side * (std::fabs(dot(f.normal, to_right)) + std::fabs(dot(f.normal, to_up))) * 0x1p-8, deep * upright * 0x1p-18, 1e-12 * std::max(largest(f.low), largest(f.high))});
  };
  // Whether two lie in one plane but for a hair, and over one another there by more than an edge.
  const auto touch = [](const Flat& a, const Flat& b, double hair) {
    for (const auto k : {&Vec::x, &Vec::y, &Vec::z})
      if (a.low.*k > b.high.*k + hair || b.low.*k > a.high.*k + hair) return false;
    if (!(std::fabs(dot(a.normal, b.normal)) > 0.999)) return false;
    const auto within = [&](const Flat& p, const Flat& q) { return std::ranges::all_of(q.at, [&](const Vec& v) { return std::fabs(dot(v - p.at[0], p.normal)) <= hair; }); };
    if (!within(a, b) && !within(b, a)) return false;
    for (const Flat* f : {&a, &b})
      for (std::size_t k = 0; k < 3; ++k) {
        const Vec out = cross(f->normal, f->at[(k + 1) % 3] - f->at[k]);  // into the triangle
        const double size = length(out);
        if (!(size > 0)) return false;
        double most = -std::numeric_limits<double>::infinity();
        for (const Vec& v : (f == &a ? b : a).at) most = std::max(most, dot(v - f->at[k], out) / size);
        if (most <= 1e-7 * size) return false;
      }
    return true;
  };
  std::vector<std::vector<Flat>> all(world.bodies.size());  // of those asked for so far
  const auto of = [&](std::size_t b) -> const std::vector<Flat>& {
    const Body& body = world.bodies[b];
    if (all[b].empty())
      for (const auto& t : body.shape->triangles) all[b].push_back(flat(body.place.point(body.shape->points[t[0]]), body.place.point(body.shape->points[t[1]]), body.place.point(body.shape->points[t[2]])));
    return all[b];
  };
  std::vector<Flat> cards;
  for (const Card& c : world.cards) {
    const auto at = [&](int i, int j) { return c.place.point({c.box[std::size_t(i)], c.box[std::size_t(j)], 0}); };
    cards.push_back(flat(at(0, 1), at(2, 1), at(2, 3))), cards.push_back(flat(at(0, 1), at(2, 3), at(0, 3)));
  }
  std::vector<std::pair<std::size_t, std::shared_ptr<const Shape>>> put;
  for (std::size_t b = 0; b < world.bodies.size(); ++b) {
    if (!holds(world.bodies[b])) continue;
    const Body& body = world.bodies[b];
    const std::vector<Flat>& own = of(b);
    Vec low = own[0].low, high = own[0].high;
    double most = 0;
    for (const Flat& f : own) {
      low = {std::min(low.x, f.low.x), std::min(low.y, f.low.y), std::min(low.z, f.low.z)}, high = {std::max(high.x, f.high.x), std::max(high.y, f.high.y), std::max(high.z, f.high.z)};
      most = std::max(most, hair(f));
    }
    // What of others comes near the box about it, by where it begins along x; and how long the longest is there.
    struct Beside {
      std::vector<const Flat*> all;
      double longest = 0;
    } things, clears;
    const auto take = [&](const std::vector<Flat>& from, Beside& to) {
      for (const Flat& f : from)
        if (!(f.low.x > high.x + most || f.low.y > high.y + most || f.low.z > high.z + most || f.high.x < low.x - most || f.high.y < low.y - most || f.high.z < low.z - most))
          to.all.push_back(&f), to.longest = std::max(to.longest, f.high.x - f.low.x);
    };
    for (std::size_t o = 0; o < world.bodies.size(); ++o)
      if (o != b && world.bodies[o].shape && !(world.bodies[o].clear && world.bodies[o].clear->thin)) take(of(o), world.bodies[o].clear ? clears : things);
    take(cards, things);
    if (things.all.empty()) continue;
    for (Beside* s : {&things, &clears}) std::ranges::sort(s->all, {}, [](const Flat* f) { return f->low.x; });
    const auto met = [&](const Beside& s, const Flat& f, double hair) {
      for (auto i = std::ranges::lower_bound(s.all, f.low.x - hair - s.longest, {}, [](const Flat* o) { return o->low.x; }); i != s.all.end() && (*i)->low.x <= f.high.x + hair; ++i)
        if (touch(f, **i, hair)) return true;
      return false;
    };
    // The corners of its triangles that lie on something else, but not where they lie on another clear body too: by place, since the faces
    // that meet there have corners of their own, and must stay joined.
    struct Less {
      bool operator()(const Vec& a, const Vec& b) const { return std::tie(a.x, a.y, a.z) < std::tie(b.x, b.y, b.z); }
    };
    struct Back {
      Vec along;
      double by = 0;
    };
    std::map<Vec, Back, Less> back;
    const double side = held_by(*body.shape) * body.place.determinant() < 0 ? 1 : -1;  // inwards, by its fronts
    // By no more than a part of how thick it is, so that a film isn't turned inside out.
    const double thin = mean_thickness(*body.shape) * std::cbrt(std::fabs(body.place.determinant())) / 16;
    for (std::size_t i = 0; i < own.size(); ++i) {
      const double h = hair(own[i]);
      if (!met(things, own[i], h) || met(clears, own[i], h)) continue;
      for (const std::uint32_t c : body.shape->triangles[i]) {
        Back& k = back[body.shape->points[c]];
        k.along += own[i].normal * side, k.by = std::max(k.by, std::min(2 * h, thin));
      }
    }
    if (back.empty()) continue;
    auto shape = std::make_shared<Shape>(*body.shape);
    const Place into = body.place.inverse();
    for (Vec& p : shape->points)
      if (const auto k = back.find(p); k != back.end() && length(k->second.along) > 0) p = into.point(body.place.point(p) + unit(k->second.along) * k->second.by);
    put.emplace_back(b, std::move(shape));
  }
  for (auto& [b, shape] : put) world.bodies[b].shape = std::move(shape);
}

namespace {
World& ready(World& w) {
  stand_apart(numbered(w));
  return w;
}
}  // namespace
Stage::Stage(World world, int threads) : Stage(ready(world), Trees(std::span(&ready(world), 1)), threads) {}

Stage::Stage(World world, const Trees& trees, int threads) : world_(std::move(world)), still_(trees.all_still()) {
  for (const Cutter& c : world_.cutters) into_.push_back(c.place.inverse());
  volumes_.resize(world_.bodies.size());
  std::set<double> by_roughness;
  bool mapped = false;  // an image gives a roughness
  int fading = 0;       // clear bodies
  for (std::uint32_t b = 0; b < world_.bodies.size(); ++b) {
    const Body& body = world_.bodies[b];
    if (body.clear) by_roughness.insert(1);  // `lobes_` has one for each body
    if (body.strand && world_.surfaces != Surfaces::Defined) throw std::runtime_error(body.name + ": a thread has no matte part and no mirror to be drawn alone");
    if (body.node >= body_of_.size()) body_of_.resize(body.node + 1);
    body_of_[body.node] = b;
    if (body.matter) mapped = true;  // its faces', by what it says there
    if (rough_by_image(body)) mapped = true;
    else if (!body.clear) by_roughness.insert(std::clamp(body.roughness, 0.0, 1.0));
    if (body.coat > 0) {
      if (coated_by_image(body)) mapped = true;
      else by_roughness.insert(std::clamp(body.coat_roughness, 0.0, 1.0));
    }
    double grain = 0;
    if (const Shape& s = *body.shape; s.formula)
      for (const auto& t : s.triangles)
        for (std::size_t k = 0; k < 3; ++k) grain = std::max(grain, length(body.place.direction(s.points[t[k]] - s.points[t[(k + 1) % 3]])));
    grain_.push_back(4 * grain);
    if (!body.cut_by.empty()) {
      for (const std::uint32_t c : body.cut_by)
        if (c >= world_.cutters.size()) throw std::runtime_error(body.name + ": cut by what is not there");
      if (body.solid && rough_by_image(body)) mapped = true;  // its faces have the roughness that is stated
    }

    if (trees.still(body) || body.shape->triangles.empty()) continue;
    Mover m{b, trees.of(body.shape), body.place.inverse(), {1e300, 1e300, 1e300}, {-1e300, -1e300, -1e300}};
    Place place = body.place;
    if (!(finite(m.back.x) && finite(m.back.y) && finite(m.back.z) && finite(m.back.at))) {
      // Pressed flat, it has no way back into its own space: its corners are put into the world, for this instant.
      std::vector<Triangle> put;
      add(put, *body.shape, body.place, body.node);
      m.tree = std::make_shared<const Tree>(std::move(put)), m.back = place = {};
    }
    const Vec low = m.tree->low(), high = m.tree->high();
    for (int k = 0; k < 8; ++k) {
      const Vec p = place.point({k & 1 ? high.x : low.x, k & 2 ? high.y : low.y, k & 4 ? high.z : low.z});
      const double stray = 1e-13 * (1 + largest(p));
      m.low = {std::min(m.low.x, p.x - stray), std::min(m.low.y, p.y - stray), std::min(m.low.z, p.z - stray)};
      m.high = {std::max(m.high.x, p.x + stray), std::max(m.high.y, p.y + stray), std::max(m.high.z, p.z + stray)};
    }
    if (!body.clear) {
      movers_.push_back(std::move(m));
      continue;
    }
    Glass g{.mover = std::move(m), .index = body.clear->index, .alpha = std::pow(std::clamp(body.roughness, 0.0, 1.0), 2), .sheet = body.clear->thin, .opacity = std::clamp(body.opacity, 0.0, 1.0)};
    const double much = std::fabs(body.place.determinant()), grown = std::cbrt(much);
    if (!(g.opacity > 0) || body.shape->triangles.empty() || (!g.sheet && !(much > 0))) continue;  // it isn't there, or holds nothing
    if (g.opacity < 1) g.fades = fading++;
    if (fading > 16) throw std::runtime_error("more than 16 clear bodies that fade at once");
    const Vec color = lit_in(world_.primaries, held(body.color));
    if (g.sheet) g.through = {std::max(color.x, 0.0), std::max(color.y, 0.0), std::max(color.z, 0.0)};
    else {
      const double depth = body.clear->depth > 0 ? body.clear->depth : mean_thickness(*body.shape), within = held_by(*body.shape);
      if (!(depth > 0)) throw std::runtime_error(body.name + ": a clear body that holds nothing");
      const Vec size = trees.of(body.shape)->high() - trees.of(body.shape)->low();
      g.takes = taken_by(color, depth * grown), g.side = within < 0 ? -1 : 1, g.size = size.x * size.y * size.z * much;
    }
    glasses_.push_back(std::move(g));
  }
  // What flows gives way to all others. The later in the scene before others as small.
  std::stable_sort(glasses_.begin(), glasses_.end(), [&](const Glass& a, const Glass& b) {
    const auto flows = [&](const Glass& g) { return world_.bodies[g.mover.body].clear->flows; };
    if (flows(a) != flows(b)) return flows(b);
    return std::fabs(a.size - b.size) > 1e-9 * std::max(a.size, b.size) ? a.size < b.size : world_.bodies[a.mover.body].order() > world_.bodies[b.mover.body].order();
  });
  // Those that bound a body together are one, under the first of them where that is drawn.
  std::map<std::uint32_t, std::size_t> firsts;  // by body, in carved_
  for (std::uint32_t k = 0; k < movers_.size(); ++k)
    if (const Body& b = world_.bodies[movers_[k].body]; !b.cut_by.empty() && b.with < 0) firsts[movers_[k].body] = carved_.size(), carved_.push_back({k});
  for (std::uint32_t k = 0; k < movers_.size(); ++k)
    if (const Body& b = world_.bodies[movers_[k].body]; !b.cut_by.empty() && b.with >= 0) {
      if (const auto of = firsts.find(std::uint32_t(b.with)); of == firsts.end()) carved_.push_back({k});
      else {
        if (world_.bodies[std::size_t(b.with)].cut_by != b.cut_by) throw std::runtime_error(b.name + ": bounds a body with what is cut by others");
        carved_[of->second].push_back(k);
      }
    }
  for (const auto& parts : carved_) {
    // Each part's share is taken about one point: a surface that is open has no volume by itself.
    std::optional<Vec> about;
    double volume = 0;
    for (const std::uint32_t k : parts) {
      const Body& b = world_.bodies[movers_[k].body];
      const double side = b.place.determinant() < 0 ? -1 : 1;
      const auto at = [&](std::uint32_t corner) { return b.place.point(b.shape->points[corner]); };
      for (const auto& t : b.shape->triangles) {
        if (!about) about = at(t[0]);
        volume += side * dot(at(t[0]) - *about, cross(at(t[1]) - *about, at(t[2]) - *about)) / 6;
      }
    }
    volumes_[movers_[parts[0]].body] = volume;
  }
  if (!world_.cards.empty()) by_roughness.insert(1);
  // A lobe's table costs a second or two, and is the same for every scene.
  static std::mutex mutex;
  static std::map<double, std::shared_ptr<const Lobe>> made;
  const std::scoped_lock lock(mutex);
  std::vector<std::pair<double, std::shared_ptr<const Lobe>*>> todo;
  for (const double r : by_roughness)
    if (!made.contains(r)) todo.push_back({r, &made[r]});
  std::atomic<std::size_t> next = 0;
  {
    std::vector<std::jthread> pool;
    for (std::size_t i = 0; i < std::min(todo.size(), std::size_t(std::max(1, threads))); ++i)
      pool.emplace_back([&] {
        for (std::size_t k; (k = next++) < todo.size();) *todo[k].second = std::make_shared<const Lobe>(todo[k].first);
      });
  }
  for (const Body& body : world_.bodies) lobes_.push_back(rough_by_image(body) ? nullptr : made.at(body.clear ? 1.0 : std::clamp(body.roughness, 0.0, 1.0)));
  static std::shared_ptr<const Widths> all_widths;
  if (mapped && !all_widths) all_widths = std::make_shared<const Widths>(threads);
  widths_ = all_widths;
  if (!world_.cards.empty()) paper_ = made.at(1);
  static std::map<std::array<double, 2>, std::shared_ptr<const DrawnOut>> drawn;  // of one lobe each, and at (-1, -1) of all
  for (const Body& body : world_.bodies) {
    coats_.push_back(body.coat > 0 && !coated_by_image(body) ? made.at(std::clamp(body.coat_roughness, 0.0, 1.0)) : nullptr);
    drawn_.push_back(nullptr);
    if (!(body.anisotropy > 0) || body.strand) continue;
    const bool by_image = drawn_by_image(body);
    const double r = std::clamp(body.roughness, 0.0, 1.0), a = std::min(body.anisotropy, 1.0);
    std::shared_ptr<const DrawnOut>& one = drawn[by_image ? std::array{-1.0, -1.0} : std::array{r, a}];
    if (!one) one = by_image ? std::make_shared<const DrawnOut>(threads) : std::make_shared<const DrawnOut>(r, a, threads);
    drawn_.back() = one;
  }
  if (world_.sky_mirrored && !world_.fill_mirrored) world_.fill_mirrored = world_.fill.radiance;
  if (world_.fill_mirrored && !world_.sky_mirrored) world_.sky_mirrored = world_.sky;
  for (const Sky* s : {&world_.sky, world_.sky_mirrored ? &*world_.sky_mirrored : nullptr})
    if (s && (!s->pictures.empty() || largest(s->overhead) > 0 || largest(s->horizon) > 0 || largest(s->ground) > 0)) skylit_ = true;
  filled_ = world_.fill.some() || (world_.fill_mirrored && largest(*world_.fill_mirrored) > 0);
  layered_ = std::any_of(world_.bodies.begin(), world_.bodies.end(), [](const Body& b) { return b.display_referred; }) ||
             std::any_of(world_.cards.begin(), world_.cards.end(), [](const Card& c) { return c.display_referred; }) ||
             std::any_of(world_.air.begin(), world_.air.end(), [](const Density& d) { return d.display_referred; }) ||
             std::any_of(world_.lines.begin(), world_.lines.end(), [](const Line& l) { return l.display_referred; }) ||
             std::any_of(world_.bodies.begin(), world_.bodies.end(), [](const Body& b) { return b.written && b.written->painted(); });
  lines_ = Lines(world_.lines, world_.camera);
  if (!world_.all_light && std::ranges::any_of(world_.air, &Density::spreads)) throw std::runtime_error("a mist that spreads light is drawn by all the light alone");
  // A written light's part goes by all that it is seen through, which a mist that is met by chance doesn't say.
  if (std::ranges::any_of(world_.air, &Density::spreads) && std::ranges::any_of(world_.air, [](const Density& d) { return d.display_referred && !d.covers; }))
    throw std::runtime_error("a mist that spreads light beside light that is shown as it is written");
  for (const Body& b : world_.bodies)
    if ((b.inside || b.through) && ((b.inside && b.through) || b.written || b.strand)) throw std::runtime_error(b.name + ": light goes into what is a sheet, a thread or a shader's too");
  if (world_.all_light && !world_.air.empty()) {
    for (const Density& d : world_.air)
      if (d.covers || !d.pictures) {
        lighting_.push_back(d);
        if (d.kind != Density::Kind::Haze) lighting_far_.push_back(d), far_of_.push_back(std::uint32_t(&d - world_.air.data()));
      }
    for (const Density& d : world_.air) spreads_ = spreads_ || d.spreads();
    for (const Lamp& l : world_.lamps) {
      mists_.emplace_back();
      for (std::uint32_t a = 0; a < world_.air.size(); ++a)
        if (const Density& d = world_.air[a]; d.covers && l.casts.mist(a) && !std::binary_search(l.stands_in_air.begin(), l.stands_in_air.end(), a) && !(l.kind == Lamp::Kind::Sun && d.kind == Density::Kind::Haze))
          mists_.back().push_back(d);
    }
  }
  glow_.resize(world_.bodies.size()), lamps_.resize(world_.bodies.size());
  for (const Lamp& l : world_.lamps)
    for (const std::uint32_t b : l.stands_in) {
      if (b >= lamps_.size() || !std::is_sorted(l.stands_in.begin(), l.stands_in.end())) throw std::runtime_error(l.name + ": stands in what is not there");
      lamps_[b] = 1;
    }
  passed_ = !world_.cards.empty() || !std::ranges::all_of(world_.bodies, [](const Body& b) { return casts(b); });
  double upto = 0;
  for (std::uint32_t k = 0; (world_.all_light || world_.steps) && k < world_.bodies.size(); ++k) {
    const Body& b = world_.bodies[k];
    const Vec sent{std::max(b.emission.x, 0.0), std::max(b.emission.y, 0.0), std::max(b.emission.z, 0.0)};
    if (b.display_referred || b.clear || !b.cut_by.empty() || !(luminance(sent) > 0) || !std::isfinite(luminance(sent)) || !(b.opacity > 0)) continue;
    glow_[k] = luminance(sent) * std::max(b.lights_others, 1.0);
    std::vector<Triangle> own;
    add(own, *b.shape, b.place, b.node);
    for (const Triangle& t : own)
      if (const double much = length(cross(t.b - t.a, t.c - t.a)) / 2 * glow_[k]; much > 0) glowing_.push_back({t, k, upto += much});
  }
  if (glasses_.empty()) return;
  if (!world_.lines.empty()) throw std::runtime_error("lines beside a clear body");
  if (spreads_) throw std::runtime_error("a mist that spreads light beside a clear body");
  for (const Body& b : world_.bodies)
    if (b.strand || (b.written && b.written->painted())) throw std::runtime_error(b.name + ": a thread or a painted surface beside a clear body");
  for (const Lamp& l : world_.lamps) {
    std::vector<char> those(glasses_.size()), beside = those;
    for (std::size_t g = 0; g < those.size(); ++g) {
      const std::uint32_t b = glasses_[g].mover.body;
      beside[g] = !l.holds(b), those[g] = beside[g] && l.casts_shadows && world_.bodies[b].casts_shadows && l.casts.body(b);
      uncast_ = uncast_ || !world_.bodies[b].casts_shadows;
    }
    for (std::vector<char>* some : {&those, &beside})
      if (std::all_of(some->begin(), some->end(), [](char c) { return c; })) some->clear();
    in_way_.push_back(std::move(those)), beside_.push_back(std::move(beside));
  }
  for (Glass& g : glasses_) g.keeps.resize(kStores), uncast_ = uncast_ || !world_.bodies[g.mover.body].casts_shadows;
  if (filled_ && !world_.all_light) {
    std::atomic<std::uint32_t> one = 0;
    std::exception_ptr fault;
    std::mutex faults;
    {
      std::vector<std::jthread> kept;
      for (int t = 0; t < std::max(1, threads); ++t)
        kept.emplace_back([&] {
          try {
            for (std::uint32_t k; (k = one++) < glasses_.size() * kStores;) glasses_[k / kStores].keeps[k % kStores] = kept_of(k / kStores, k % kStores);
          } catch (...) {
            const std::scoped_lock held(faults);
            fault = std::current_exception();
          }
        });
    }
    if (fault) std::rethrow_exception(fault);
  }
  throw_light(std::max(1, threads));
}

namespace {
/// The one stretch of a ray, in a cutter's own space, that lies in it, and the cutter's normals at its ends, inward.
struct Stretch {
  double from = -std::numeric_limits<double>::infinity(), to = std::numeric_limits<double>::infinity();
  Vec in, out;
  void between(double a, const Vec& at_a, double b, const Vec& at_b) {
    if (a > from) from = a, in = at_a;
    if (b < to) to = b, out = at_b;
  }
  /// |p·axis| < 1/2
  void slab(const Vec& axis, const Ray& r) {
    const double p = dot(axis, r.from), d = dot(axis, r.along);
    if (d == 0) {
      if (!(std::fabs(p) < 0.5)) from = 1, to = 0;
      return;
    }
    const double a = (-0.5 - p) / d, b = (0.5 - p) / d;
    if (d > 0) between(a, axis, b, -axis);
    else between(b, -axis, a, axis);
  }
  /// |p| < 1/2, of a ray whose parts along some axis may be left out
  void round(const Vec& p, const Vec& d) {
    const double a = dot(d, d), half = dot(p, d), c = dot(p, p) - 0.25;
    if (a == 0) {
      if (!(c < 0)) from = 1, to = 0;
      return;
    }
    // The distance's square to the ray's nearest point, without the difference of two large numbers.
    const Vec nearest = p - d * (half / a);
    const double under = (0.25 - dot(nearest, nearest)) * a;
    if (!(under > 0)) {
      from = 1, to = 0;
      return;
    }
    const double root = std::sqrt(under), q = half > 0 ? -half - root : -half + root;
    const double t0 = half > 0 ? q / a : c / q, t1 = half > 0 ? c / q : q / a;
    between(t0, -(p + d * t0), t1, -(p + d * t1));
  }
};
Stretch stretch(Cutter::Shape shape, const Ray& r) {
  Stretch s;
  using Shape = Cutter::Shape;
  if (shape == Shape::HalfSpace) {
    const double p = r.from.z, d = r.along.z;
    constexpr double kAll = std::numeric_limits<double>::infinity();
    if (d > 0) s.between(-p / d, {0, 0, 1}, kAll, {});
    else if (d < 0) s.between(-kAll, {}, -p / d, {0, 0, 1});
    else if (!(p > 0)) s.from = 1, s.to = 0;
  } else if (shape == Shape::Box) {
    s.slab({1, 0, 0}, r), s.slab({0, 1, 0}, r), s.slab({0, 0, 1}, r);
  } else if (shape == Shape::Ball) {
    s.round(r.from, r.along);
  } else {
    s.round({r.from.x, r.from.y, 0}, {r.along.x, r.along.y, 0}), s.slab({0, 0, 1}, r);
  }
  return s;
}
}  // namespace

void Stage::carve(const std::vector<std::uint32_t>& parts, const Ray& ray, std::vector<Meeting>& met) const {
  const std::uint32_t first = movers_[parts[0]].body;
  const Body& body = world_.bodies[first];
  struct Change {
    double at;
    int winds;   // of the surface: what is added past it
    int cutter;  // or which begins or ends, by its place in `cut_by`
    std::size_t meeting;
  };
  thread_local std::vector<Change> changes;
  thread_local std::vector<Meeting> skin;
  thread_local std::vector<Stretch> stretches;
  changes.clear(), skin.clear(), stretches.clear();
  int winds = 0;
  for (const std::uint32_t part : parts) {
  const Mover& mover = movers_[part];
  const Ray own{mover.back.point(ray.from), mover.back.direction(ray.along)};
  const Frame beside(unit(own.along));
  mover.tree->walk(own, std::numeric_limits<double>::infinity(), [&](Meeting m, double&) {
    m.body = mover.body;
    const int add = passed(m, own.along, beside);
    if (!add) return;
    changes.push_back({m.at, add, -1, skin.size()}), skin.push_back(m), winds -= add;  // far away it winds around nothing
  });
  }
  if (skin.empty()) return;
  // Points this close are one: a cutter's surface that lies in the body's own is met there and not beside it.
  const double close = 1e-11 * (1 + largest(ray.from) / length(ray.along));
  std::uint32_t cut = 0;  // by which, where the ray is
  for (std::size_t k = 0; k < body.cut_by.size(); ++k) {
    const std::uint32_t c = body.cut_by[k];
    const Place& into = into_[c];
    stretches.push_back({1, 0, {}, {}});
    if (!(finite(into.x) && finite(into.y) && finite(into.z) && finite(into.at))) continue;
    const Stretch s = stretches.back() = stretch(world_.cutters[c].shape, {into.point(ray.from), into.direction(ray.along)});
    if (!(s.to > s.from) || !(s.to > 0)) continue;
    if (s.from <= 0) cut |= 1u << k;
    else changes.push_back({s.from, 0, int(k), 0});
    if (s.to < std::numeric_limits<double>::infinity()) changes.push_back({s.to, 0, int(k), 0});
  }
  std::sort(changes.begin(), changes.end(), [](const Change& a, const Change& b) { return a.at < b.at; });
  for (std::size_t i = 0; i < changes.size();) {
    const std::uint32_t cut_before = cut;
    const bool left_before = winds > 0 && !cut;
    int by = -1;
    bool own_surface = false;
    std::size_t end = i;
    for (; end < changes.size() && changes[end].at <= changes[i].at + close * (1 + changes[i].at); ++end) {
      const Change& c = changes[end];
      if (c.cutter < 0) winds += c.winds, own_surface = true;
      else cut ^= 1u << c.cutter, by = by < 0 ? c.cutter : by;
    }
    const bool left = winds > 0 && !cut;
    if (own_surface) {
      // A solid's surface shows where it bounds something that is left, a sheet's where it lies in no cutter.
      if (body.solid ? left || left_before : !(cut && cut_before))
        for (std::size_t k = i; k < end; ++k)
          if (changes[k].cutter < 0) met.push_back(skin[changes[k].meeting]);
    } else if (body.solid && left != left_before) {
      const Stretch& s = stretches[std::size_t(by)];
      const Cutter& c = world_.cutters[body.cut_by[std::size_t(by)]];
      const double at = changes[i].at;
      met.push_back({.at = at, .body = first, .cutter = int(body.cut_by[std::size_t(by)]), .on = ray.from + ray.along * at,
                     .normal = unit(c.place.normal(at == s.from ? s.in : s.out))});
    }
    i = end;
  }
}

/// Whether a ray goes through the box about it before `far`.
bool Stage::reaches(const Mover& o, const Ray& ray, double far) {
  double near = 0;
  for (int k = 0; k < 3; ++k) {
    const double d = std::fabs(ray.along[k]) < 1e-300 ? 1e-300 : ray.along[k], a = (o.low[k] - ray.from[k]) / d, b = (o.high[k] - ray.from[k]) / d;
    near = std::max(near, std::min(a, b)), far = std::min(far, std::max(a, b));
  }
  return near <= far;
}

template <class F>
void Stage::walk(const Ray& ray, double reach, F&& met) const {
  still_->walk(ray, reach, [&](Meeting m, double& r) {
    m.body = body_of_[m.triangle->node];
    met(m, r), reach = r;
  });
  std::vector<Meeting> left;  // of those that are cut; `met` may send rays of its own
  for (const auto& parts : carved_)
    if (std::any_of(parts.begin(), parts.end(), [&](std::uint32_t k) { return reaches(movers_[k], ray, std::numeric_limits<double>::infinity()); })) carve(parts, ray, left);
  for (const Mover& o : movers_) {
    if (!world_.bodies[o.body].cut_by.empty() || !reaches(o, ray, reach)) continue;
    // Its own space keeps the ray's distances: the direction is carried there with its length.
    o.tree->walk({o.back.point(ray.from), o.back.direction(ray.along)}, reach, [&](Meeting m, double& r) {
      m.body = o.body;
      met(m, r), reach = r;
    });
  }
  for (const Meeting& m : left) {
    if (!(m.at > 0 && m.at < reach)) continue;
    // Where several bodies have a face at one place, by one cutter or by two that lie alike, that of the smallest shows, and of equal
    // ones the later one's.
    const bool hidden = m.cutter >= 0 && std::any_of(left.begin(), left.end(), [&](const Meeting& o) {
      const double a = volumes_[m.body], b = volumes_[o.body];
      const bool equal = std::fabs(a - b) <= 1e-9 * std::max(std::fabs(a), std::fabs(b));  // but for rounding, as where one is turned
      return o.cutter >= 0 && std::fabs(o.at - m.at) <= 1e-11 * (largest(ray.from) / length(ray.along) + m.at) && o.body != m.body && (equal ? world_.bodies[o.body].order() > world_.bodies[m.body].order() : b < a);
    });
    if (!hidden) met(m, reach);
  }
}

double Stage::opacity(const Body& body, const Meeting& m) const {
  double o = body.opacity;
  if (m.cutter >= 0) return std::clamp(o, 0.0, 1.0);
  if (const Shape& s = *body.shape; !s.alphas.empty() && o < 1) {
    const auto& corner = s.triangles[m.triangle->index];
    o *= s.alphas[corner[0]] * (1 - m.b - m.c) + s.alphas[corner[1]] * m.b + s.alphas[corner[2]] * m.c;
  }
  for (const SurfaceImage& i : body.images) {
    if (i.kind == SurfaceImage::Kind::Color && i.alpha) o *= read(*body.shape, i, m)[3];
    if (i.kind == SurfaceImage::Kind::Cut && read(*body.shape, i, m)[3] < body.cut) return 0;
  }
  return std::clamp(o, 0.0, 1.0);
}

/// From where a thing is seen, for what has its size in the picture: the camera, or behind mirrors its image in them.
struct Stage::Eye {
  Vec at, x, y, z;  // it looks along -z
  bool in_mirror = false;
  std::uint16_t there = 0xFFFF;  // of the clear bodies that are there for a part of all light, those that are for this
  int only = -1;                 // of all things this clear body alone
  bool matte = false;            // along a way that is no picture of anything, to which clear bodies that cast no shadows are nothing
  std::uint32_t store = 0;       // of the light that lamps threw through clear things, that which it is shown
  /// Its image in a mirror at `p` that throws what comes along `in` on along `out`, both unit.
  Eye mirrored(const Vec& p, const Vec& in, const Vec& out) const {
    const Vec turn = out - in;
    const double much = dot(turn, turn);
    if (!(much > 0)) return *this;
    const auto over = [&](const Vec& d) { return d - turn * (2 * dot(d, turn) / much); };
    return {p + over(at - p), over(x), over(y), over(z), true, there, only, matte, store};
  }
};

namespace {
/// Whether the body's shader says how it looks there.
bool wears(const Body& body, const Meeting& m) { return body.written && (m.cutter < 0 || body.looks_at_base || !(body.cut_stated || body.matter)); }
}  // namespace

struct Stage::On {
  Vec p, g, n;  // in the world, both towards the front, unit
  Vec own;
  double value = 0;
  std::array<double, 2> place{};  // a formula's parameters
};

namespace {
Vec about(const Vec& way, double cosine, double turn) {
  const double side = std::sqrt(std::max(0.0, 1 - cosine * cosine));
  return Frame(way).out({side * std::cos(2 * kPi * turn), side * std::sin(2 * kPi * turn), cosine});
}
/// Henyey and Greenstein's cosine between a way and the one after it, and how densely ways lie at such a cosine.
double leant_on(double g, double u) {
  if (std::fabs(g) < 1e-4) return 1 - 2 * u;
  if (std::fabs(g) > 1 - 1e-9) return g > 0 ? 1 : -1;
  const double q = (1 - g * g) / (1 - g + 2 * g * u);
  return std::clamp((1 + g * g - q * q) / (2 * g), -1.0, 1.0);
}
double leaning(double g, double cosine) {
  if (std::fabs(g) < 1e-4) return 1 / (4 * kPi);
  const double under = 1 + g * g - 2 * g * cosine;
  return (1 - g * g) / (4 * kPi * under * std::sqrt(under));
}
}  // namespace

namespace {
/// By how much a mirror of this roughness is lit by what glows as a matte surface is.
double as_matte(double roughness) {
  const double t = std::clamp((roughness - 0.1) / 0.3, 0.0, 1.0);
  return t * t * (3 - 2 * t);
}
}  // namespace

/// A point of a surface as its light needs it.
struct Stage::Spot {
  Vec at;       // where rays start: on the viewer's side, off the surface by rounding's reach
  Vec g;        // the true surface's normal
  Frame frame{{0, 0, 1}};  // of the shading normal
  Vec v;        // towards the viewer, in `frame`
  double nv = 0;  // n·v, at least kLeastFacing
  Vec from;     // `v` where the mirrored lobe is sampled from: above the surface
  Vec f0, matte;
  double white = 1, f90 = 1;  // times the white gloss of what is no metal; and what is mirrored at a glance
  Vec bounce;      // B(v)
  const Lobe* kept = nullptr;
  std::optional<Lobe> own;  // or one of its own
  const Lobe& lobe() const { return own ? *own : *kept; }
  double shaded = 1;        // what an occlusion leaves of the light from all round
  std::uint32_t body = ~0u, card = ~0u;  // one of the two
  bool alone = false;  // `emission` is all that it sends
  std::array<double, 2> place{};  // a formula's parameters
  double grain = std::numeric_limits<double>::infinity();  // and the longest edge of its triangle there
  Vec color, emission;
  Vec beneath{1, 1, 1};  // what all that mirrors leaves to the matte part, and
  Vec sends;           // the colour by which what stands near it sends light on
  Vec own_matte;       // that part's own colour: `matte` is the two together
  /// Of a body that light goes into; `sent` is what of it comes to the viewer, beside what is matte.
  struct Inside {
    Vec sent, on, rate;  // the light that goes on at each meeting; meetings for a metre
    double forward;
  };
  std::optional<Inside> inside;
  std::optional<Vec> through;  // as matte as the other side is seen through it
  /// Or a place of the air, which throws light on about its way, by this g: `matte` is then the share that goes on.
  std::optional<double> puff;
  std::uint32_t mist = ~0u;
  /// Whether light comes to it from all round.
  bool round() const { return hair || puff; }
  bool lit_by(const Lamp& l) const { return puff ? l.lights.mist(mist) : card != ~0u ? l.lights.card(card) : l.lights.body(body); }
  Eye eye;  // that sees it

  /// A clear coat over all that is above: its own normal's frame, given in the spot's, and `v` in it, never under it.
  struct Coat {
    Frame in;
    Vec v;
    double nv;
    double much;       // its weight times its bounces
    double roughness;
    const Lobe* kept = nullptr;
    std::optional<Lobe> own;  // or one of its own
    const Lobe& lobe() const { return own ? *own : *kept; }
  };
  std::optional<Coat> coat;
  std::optional<Cloth> cloth;  // over the coat
  Vec sheen;                   // its colour times what a white one sends back
  std::array<double, 3> chosen{1, 0, 0};  // how often a direction is the lobe's own, the coat's and the cloth's
  double gloss = 0;                       // where there is one of the two: what all three send back of an even light
  /// Or it is a place on a thread, which is this alone. `frame`'s x runs along it.
  std::optional<Hair> hair;
  double front = 1;  // -1 where it is seen from the back of its triangle
  double roughness = 0;

  /// Whether any part of it may send on what comes from `l`: a coat has a normal of its own, and a thread takes light all round.
  bool takes(const Vec& l) const { return l.z > 0 || round() || (coat && dot(coat->in.z, l) > 0); }
  /// f (n·l) of what mirrors, part by part, each with the roughness of what sends it, its lobe's width and its normal in `frame`: a cloth, no mirror at any, has 1
  /// and none, and a thread has none.
  template <class F>
  void each_mirrored(const Vec& l, F&& part) const {
    if (puff) return;
    if (hair) return part(roughness, 1.0, hair->outside(l), nullptr);
    constexpr Vec up{0, 0, 1};
    part(roughness, lobe().alpha(), own_gloss(l), &up);
    if (coat)
      if (const Vec c = coat->in.in(l); c.z > 0) {
        const double e = 1 - std::clamp(dot(coat->v, unit(coat->v + c)), 0.0, 1.0), e2 = e * e, sent = coat->much * coat->lobe().shape(coat->v, coat->nv, c) * (0.04 + 0.96 * (e2 * e2 * e));
        part(coat->roughness, coat->lobe().alpha(), Vec{sent, sent, sent}, &coat->in.z);
      }
    if (cloth) part(1.0, 1.0, sheen * cloth->density(l), nullptr);
  }
  /// What of a glow from `l` that lights `k` times what it shows is mirrored, over what that is where it lights as it shows: whole
  /// in a polished part, and in one that is rough as on what is matte.
  Vec thrown(const Vec& l, double k) const {
    if (k == 1) return {1, 1, 1};
    Vec all, some;
    each_mirrored(l, [&](double r, double, const Vec& sent, const Vec*) {
      all += sent, some += sent * (1 + (k - 1) * as_matte(r));
    });
    const auto part = [](double of, double all) { return all > 0 ? of / all : 1; };
    return {part(some.x, all.x), part(some.y, all.y), part(some.z, all.z)};
  }
  Vec mirrored(const Vec& l) const {
    if (puff) return {};
    if (!coat && !cloth && !hair) return own_gloss(l);
    Vec out;
    each_mirrored(l, [&](double, double, const Vec& sent, const Vec*) { out += sent; });
    return out;
  }
  /// The same of what it sends on evenly; or of what went into a thread and comes out of it.
  Vec dull(const Vec& l) const { return puff ? matte * density_dull(l) : hair ? hair->inside(l) : l.z > 0 ? matte * (l.z / kPi) : Vec{}; }
  bool dulls() const { return hair ? hair->inside_share() > 0 : largest(matte) > 0; }
  /// A direction as likely as light from it is mirrored, about, and with what density it is chosen.
  Vec toward_mirrored(Pair p) const {
    if (puff) return {0, 0, 1};  // it has no such part
    if (hair) return hair->toward_outside(p);
    if (!coat && !cloth) return lobe().direction(from, p);
    std::size_t k = 0;
    double u = p.a;
    for (; k < 2 && u >= chosen[k]; ++k) u -= chosen[k];
    while (!(chosen[k] > 0)) --k;
    p.a = std::clamp(u / chosen[k], 1e-15, 1 - 1e-15);
    return k == 0 ? lobe().direction(from, p) : k == 1 ? coat->in.out(coat->lobe().direction(coat->v, p)) : cloth->direction(p);
  }
  double density_mirrored(const Vec& l) const {
    if (puff) return 0;
    if (hair) return hair->density_outside(l);
    if (!coat && !cloth) return lobe().density(from, l);
    return (chosen[0] > 0 ? chosen[0] * lobe().density(from, l) : 0) + (chosen[1] > 0 ? chosen[1] * coat->lobe().density(coat->v, coat->in.in(l)) : 0) +
           (chosen[2] > 0 ? chosen[2] * cloth->density(l) : 0);
  }
  /// And as it is sent on evenly.
  Vec toward_dull(Pair p) const {
    if (puff) return about(-v, leant_on(*puff, p.a), p.b);
    if (hair) return hair->toward_inside(p);
    const double r = std::sqrt(p.a), turn = 2 * kPi * p.b;
    return {r * std::cos(turn), r * std::sin(turn), std::sqrt(1 - p.a)};
  }
  double density_dull(const Vec& l) const { return puff ? leaning(*puff, -dot(l, v)) : hair ? hair->density_inside(l) : std::max(l.z, 0.0) / kPi; }
  /// Of directions of both kinds, how often it is one of what mirrors.
  double by_mirrored() const {
    if (puff) return 0;
    if (hair) return hair->inside_share() > 0 ? hair->outside_share() > 0 ? std::clamp(hair->outside_share() / (hair->outside_share() + hair->inside_share()), 0.1, 0.9) : 0 : 1;
    const double even = std::max(std::fabs(matte.x), std::max(std::fabs(matte.y), std::fabs(matte.z))), shine = coat || cloth ? gloss : largest(f0) * largest(bounce);
    return !(shine > 0) ? 0 : !(even > 0) ? 1 : std::clamp(shine / (shine + even), 0.2, 0.9);
  }
  /// Where a lamp is looked for besides on the lamp itself: where it is mirrored, and from a thread, all of whose light goes
  /// more some ways than others, where any of it goes.
  Vec toward_lamps(Pair p) const {
    if (!round()) return toward_mirrored(p);
    const double by = by_mirrored();
    return p.a < by ? toward_mirrored({std::clamp(p.a / by, 1e-15, 1 - 1e-15), p.b}) : toward_dull({std::clamp((p.a - by) / (1 - by), 1e-15, 1 - 1e-15), p.b});
  }
  double density_lamps(const Vec& l) const {
    if (!round()) return density_mirrored(l);
    const double by = by_mirrored();
    return (by > 0 ? by * density_mirrored(l) : 0) + (by < 1 ? (1 - by) * density_dull(l) : 0);
  }
  /// Seen from under a shading normal the lobe's own directions miss most of the light, and even ones share it.
  bool odd() const { return !round() && v.z < kLeastFacing; }

  /// The way in which what bars the light from `l` is looked for: along the triangle where `l` runs under it, but in through a
  /// thread.
  Vec way(const Vec& l) const {
    const Vec w = frame.out(l);
    const double under = dot(g, w);
    return under < 0 && !hair ? unit(w - g * under) : w;
  }
  /// Whether `way` runs into a thread, from whichever side the place is seen; and where a ray along it starts.
  bool in(const Vec& way) const { return hair && dot(g, way) * front < 0; }
  bool under(const Vec& way) const { return hair && dot(g, way) < 0; }
  Vec start(const Vec& way) const { return under(way) ? at - g * (2e-9 * (1 + largest(at))) : at; }

 private:
  Vec own_gloss(const Vec& l) const {  // F D V n·l times B
    const double shape = lobe().shape(v, nv, l);
    if (!(shape > 0)) return {};
    const Vec h = unit(v + l);
    const double e = 1 - std::clamp(dot(v, h), 0.0, 1.0), e2 = e * e;
    return (f0 + (Vec{f90, f90, f90} - f0) * (e2 * e2 * e)) * bounce * shape;
  }
};

bool Stage::leaves(const Meeting& m, const Vec& way) const {
  const Body& b = world_.bodies[m.body];
  const auto& t = b.shape->triangles[m.triangle->index];
  const auto& p = b.shape->points;
  return dot(b.place.normal(cross(p[t[1]] - p[t[0]], p[t[2]] - p[t[0]])), way) > 0;
}

double Stage::far_side(const Spot& s, const Vec& way) const {
  if (!s.in(way)) return -1;
  ++rays();
  double nearest = std::numeric_limits<double>::infinity();
  bool within = false;
  walk({s.start(way), way}, nearest, [&](const Meeting& m, double& r) {
    if (m.body != s.body || !(m.at < nearest) || own_grain(s, way, m)) return;
    nearest = m.at;
    within = m.cutter < 0 && leaves(m, way);
    r = std::min(r, nearest * (1 + 1e-12));
  });
  return within ? nearest : -1;
}

double Stage::edge(const Meeting& m) const {
  const Body& body = world_.bodies[m.body];
  const auto& t = body.shape->triangles[m.triangle->index];
  double most = 0;
  for (std::size_t k = 0; k < 3; ++k) most = std::max(most, length(body.place.direction(body.shape->points[t[k]] - body.shape->points[t[(k + 1) % 3]])));
  return most;
}

/// Whether a ray from a formula's own point meets one of its triangles only because they lie a little beside the formula.
bool Stage::own_grain(const Spot& s, const Vec& way, const Meeting& m) const {
  if (m.body != s.body || m.cutter >= 0 || !(m.at < grain_[s.body])) return false;
  // Of triangles that aren't alike in size those here count.
  const double grain = std::min(grain_[s.body], 4 * std::max(s.grain, edge(m)));
  if (!(m.at < grain)) return false;
  // The formula met from there (Newton): another place on it, ahead, or the ray's own start. Where it is the start, the
  // other place may still be a little farther on, so the search begins there too.
  // Into a thread the triangles stand before the way as well as behind it: it goes in through one of them after its start on the
  // formula. There a second place is always ahead, the far side; such a triangle is another one's only where the formula nearest
  // to it is gone into too.
  const bool in = s.in(way);
  if (in && leaves(m, way)) return false;
  const Body& body = world_.bodies[s.body];
  const Shape& shape = *body.shape;
  const auto& corner = shape.triangles[m.triangle->index];
  const auto &a = shape.places[corner[0]], &b = shape.places[corner[1]], &c = shape.places[corner[2]];
  const auto place = [&](std::size_t k) { return a[k] * (1 - m.b - m.c) + b[k] * m.b + c[k] * m.c; };
  const double u0 = place(0), v0 = place(1);
  for (const double far : {1.0, 2.0, 4.0, 8.0}) {
    double u = s.place[0] + (u0 - s.place[0]) * far, v = s.place[1] + (v0 - s.place[1]) * far, t = m.at * far;
    for (int i = 0; i < 12; ++i) {
      const auto own = shape.formula->moves(u, v);
      const Vec p = body.place.point(own[0]), du = body.place.direction(own[1]), dv = body.place.direction(own[2]);
      const Vec off = s.at + way * t - p, side = cross(du, dv);  // du δu + dv δv − way δt = off
      const double det = -dot(side, way);
      if (!(std::fabs(det) > 0) || !finite(off)) break;
      const double dt = dot(side, off) / det;
      u -= dot(cross(off, dv), way) / det, v -= dot(cross(du, off), way) / det, t += dt;
      if (!(std::fabs(dt) < 1e-12 * (1 + largest(p)))) continue;
      if (t > 1e-6 * grain && shape.formula->has(u, v) && !(in && dot(body.place.normal(shape.formula->at(u, v).normal), way) > 0)) return false;
      break;
    }
    if (in) break;
  }
  return true;
}

/// Surfaces that a ray meets this close together, as a share of the way, are met at one depth.
constexpr double kSame = 1e-12;

namespace {
/// Numbers for a way of any length, each from the last.
struct Luck {
  std::uint64_t state;
  double operator()() { return (double(mix(state++) >> 11) + 0.5) * 0x1p-53; }
};
/// So far off a clear face, as a share of where it is, ways go on from it: nearer than what lies in the face is taken for lying in it (touching).
constexpr double kOff = 2.5e-10;
/// For a lamp, which may have no width, the last clear face before it is at least as dull as this.
constexpr double kNarrowest = 0.002;
/// How often a way goes on after so many turns in clear things, for so much more: what brings little seldom. Light may also go round in one
/// for very long and lose nothing, and there each turn that is left to chance makes the few that come out weigh more without an end: so
/// that begins only where next to none is left.
double goes_on(int turns, double left) { return turns < 8 ? 1 : std::min(turns >= 1 << 14 ? 0.999 : 1.0, 10 * left); }
/// Of Landed::One::on: a card.
constexpr std::uint32_t kCard = 1u << 31;
}  // namespace

/// Numbers for a way through clear things: its first are a point's own, which lie evenly among other points', and the rest by chance.
struct Stage::Draws {
  static constexpr std::uint32_t kEven = 4;
  Point point;
  std::uint32_t pair, had = 0;
  Luck luck;
  Draws(const Point& p, std::uint32_t k) : point(p), pair(k), luck{0} {
    const Pair seed = p.pair(k + kEven);
    luck.state = mix(std::uint64_t(seed.a * 0x1p53)) ^ mix(std::uint64_t(seed.b * 0x1p53) + 1);
  }
  Pair operator()() {
    if (had < kEven) return point.pair(pair + had++);
    const double a = luck();
    return {a, luck()};
  }
};

struct Stage::Track {
  struct Leg {
    Ray ray;
    double length;
    bool airy;        // in no clear body
    Vec left, glint;  // what the way before it leaves of what comes along it, where that begins; and what lamps send on from the face there
  };
  std::vector<Leg> legs;
  Vec left{1, 1, 1};  // of what it ends on, without the air's part
  Vec way;            // its last
  bool turned = false;                 // it was mirrored somewhere
  bool any = false, display = false;  // it ends on a thing, which is shown and not lit
  Met met{};
  Spot spot;
  Vec asked_at;
  std::vector<std::uint32_t> mirrors;  // of glasses_: those that mirrored it
  double dulled = 0;                   // how far these did so as something matte does
  int asked = -1;  // of glasses_: at whose face lamps were asked last, but for smooth sheets that it went through
};

Vec Stage::open(const Spot& s, const Vec& way, double reach, const Lamp& lamp) const {
  ++rays();
  double left = 1;
  Vec clears{1, 1, 1};
  if (!glasses_.empty()) {
    const std::vector<char>& those = in_way_[std::size_t(&lamp - world_.lamps.data())];
    clears = past({s.start(way), way}, reach, s.eye, those.empty() ? nullptr : &those);
    if (!(largest(clears) > 0)) return {};
  }
  const double own = far_side(s, way);
  walk({s.start(way), way}, reach, [&](const Meeting& m, double& r) {
    const Body& b = world_.bodies[m.body];
    if (m.body == s.body && m.at <= own) return;
    if (!lamp.casts_shadows || !b.casts_shadows || b.display_referred || lamp.holds(m.body) || !lamp.casts.body(m.body) || own_grain(s, way, m)) return;
    left *= 1 - opacity(b, m);
    if (left <= 0) r = 0;
  });
  return clears * left;
}

double Stage::clear(const Spot& s, const Vec& way, double reach, const Lamp& lamp) const {
  if (mists_.empty()) return 1;
  const std::vector<Density>& mists = mists_[std::size_t(&lamp - world_.lamps.data())];
  if (mists.empty()) return 1;
  if (!glasses_.empty()) {  // there is none in a clear body, and light that comes straight to a place in one comes from there
    Faces f;
    faces({s.start(way), way}, reach, s.eye, f);
    if (f.start >= 0) return 1;
  }
  Air air(mists, {s.start(way), way});
  air.to(reach);
  return air.through();
}

Stage::Around Stage::around(const Spot& s, const Vec& way, bool lamps, bool matte) const {
  ++rays();
  Eye eye = s.eye;
  eye.matte = matte;
  const double reach = world_.fill.ends();
  double nearest = std::numeric_limits<double>::infinity();
  thread_local std::vector<std::pair<double, double>> thin;  // see-through ones: how far off, how opaque
  thin.clear();
  Faces clears;
  faces({s.start(way), way}, std::numeric_limits<double>::infinity(), eye, clears);
  const Face* const first = clears.first();
  const double upto = first ? touching(*first, {s.start(way), way}) : std::numeric_limits<double>::infinity();
  // Past the fill's reach it matters only whether anything stands there, and that only for the sky, which past a clear face comes another way.
  const double own = far_side(s, way);
  walk({s.start(way), way}, (skylit_ && world_.sky_kept_off) || first ? nearest : reach, [&](const Meeting& m, double& r) {
    const Body& b = world_.bodies[m.body];
    if (m.body == s.body && m.at <= own) return;
    if (b.display_referred || !b.casts_shadows || own_grain(s, way, m)) return;
    const double o = opacity(b, m);
    if (o >= 1) nearest = std::min(nearest, m.at), r = std::max(filled_ ? std::min(m.at, reach) : 0, first && nearest > upto ? upto : 0);
    else if (o > 0) thin.push_back({m.at, o});
  });
  Around out;
  if (lamps) {
    const auto bits = [](double x) { return std::bit_cast<std::uint64_t>(x); };
    out.glint = lamps_by_themselves(s, {s.start(way), way}, eye, Point(mix(bits(way.x) ^ mix(bits(way.y) ^ mix(bits(s.at.x) ^ bits(s.at.y)))), 1), 1);
  }
  std::erase_if(thin, [&](const auto& t) { return !(t.first < nearest); });
  std::sort(thin.begin(), thin.end());
  // What each thing met gives back of the fill by its distance, times what the ones before it let through.
  const auto gives = [&](double at) { return world_.fill.gives(at); };
  double fill = 0, through = 1, sky = nearest < 1e299 ? 0 : 1;
  if (clears.all.empty()) {
    for (const auto& [at, opacity] : thin) {
      if (!world_.fill.whole) fill += gives(at) * opacity * through;
      if (!world_.fill.whole || at < reach) through *= 1 - opacity;
    }
    fill += gives(nearest) * through;
    for (const auto& t : thin) sky *= 1 - t.second;
    if (!world_.sky_kept_off) sky = 1;
    out.fill = Vec{1, 1, 1} * fill, out.sky = Vec{1, 1, 1} * sky;
    return out;
  }
  // A sky that nothing keeps off is everywhere, and straight.
  const auto freed = [&] {
    if (!world_.sky_kept_off) out.sky = {1, 1, 1}, out.to.reset();
    return out;
  };
  // The fill bends nowhere: a clear body lies in its way once, by the share of it that it keeps.
  const Vec one{1, 1, 1};
  std::vector<std::pair<double, Vec>> layers;
  for (const auto& [at, opacity] : thin) layers.push_back({at, one * opacity});
  std::vector<char> had(glasses_.size());
  for (const Face& f : clears.all)
    if (f.at < nearest && !had[f.of] && world_.bodies[glasses_[f.of].mover.body].casts_shadows) had[f.of] = 1, layers.push_back({f.at, glasses_[f.of].keeps[s.eye.store]});
  std::sort(layers.begin(), layers.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  Vec left = one;
  out.fill = {};
  for (const auto& [at, much] : layers) {
    if (!world_.fill.whole) out.fill += much * left * gives(at);
    if (!world_.fill.whole || at < reach) left = left * (one - much);
  }
  out.fill += left * gives(nearest);
  // The sky comes by the ways that light goes.
  const Ray ray{s.start(way), way};
  out.sky = {};
  if ((nearest < 1e299 && nearest <= upto) || !(skylit_ || (lamps && first))) return freed();
  for (const auto& t : thin)
    if (t.first <= upto) through *= 1 - t.second;
  out.sky = within(clears, ray, first ? first->at : std::numeric_limits<double>::infinity()) * through;
  if (!first || !(largest(out.sky) > 0)) return freed();
  const auto bits = [](double x) { return std::bit_cast<std::uint64_t>(x); };
  const Point point(mix(bits(way.x) ^ mix(bits(way.y) ^ mix(bits(way.z) ^ mix(bits(s.at.x) ^ bits(s.at.y))))), 0);
  Track t;
  track(ray, first, eye, {.things = false, .lamps = lamps, .from = &s}, point, 1, t);
  for (const Track::Leg& leg : t.legs) out.glint += out.sky * leg.glint;
  out.sky = t.any ? Vec{} : out.sky * t.left, out.to = t.way;
  return freed();
}

Stage::Filled Stage::filled(const Spot& s, std::uint64_t seed) const {
  const Fill& fill = world_.fill;
  if (!filled_ || world_.all_light || s.round() || !fill.some()) return {};
  // The second rule asks it of what mirrors as well.
  if (!(largest(s.matte) > 0) && !s.cloth && (fill.places.empty() || fill.rule == Fill::Rule::First)) return {};
  std::optional<Fill::Sent> sent;
  if (!fill.places.empty()) sent = fill.sent(s.at);
  // The answer is no sum over directions but follows from two of them: how much of even light arrives, and from where. From a few
  // directions it is wrong in the mean too, so what twice as many change is added, by a number of doublings that is drawn by
  // lot, and as many times as it is seldom drawn: in the mean that is the answer of directions without end.
  struct Sums {
    double ways = 0;
    Vec open;
    std::array<Vec, 3> lost{};  // by colour, as clear things in the way are dyed
    void take(const Vec& to, const Vec& gives, double of) {
      open += gives, lost[0] += to * (of - gives.x), lost[1] += to * (of - gives.y), lost[2] += to * (of - gives.z), ways += of;
    }
    Sums with(const Sums& o) const { return {ways + o.ways, open + o.open, {lost[0] + o.lost[0], lost[1] + o.lost[1], lost[2] + o.lost[2]}}; }
  };
  const auto asked = [&](std::uint32_t pair, std::uint32_t from, std::uint32_t to, std::uint32_t of) {
    Sums out;
    for (std::uint32_t j = from; j < to; ++j) {
      const Vec l = s.toward_dull(Point(seed, 0).pair(pair, j, of));
      out.take(s.frame.out(l), around(s, s.way(l), false, true).fill, 1);
    }
    return out;
  };
  const auto answer = [&](const Sums& a) {
    const auto toward = [&](std::size_t c) { return s.frame.z - a.lost[c] * (1.5 / a.ways); };
    const Vec open = a.open / a.ways;
    const std::array<Vec, 3> from{toward(0), toward(1), toward(2)};
    return Filled{fill.even(sent ? &*sent : nullptr, open, from, s.frame.z, s.sends), s.cloth ? fill.even(nullptr, open, from, s.frame.z, s.sends) : Vec{}, {Fill::opened(open.x), Fill::opened(open.y), Fill::opened(open.z)}};
  };
  constexpr std::uint32_t kFew = 4, kMost = 16;  // of half a million no more is asked
  const double on = std::exp2(-1.5), lot = Point(seed, 0).pair(3).a;
  std::uint32_t times = 0;
  double often = 1 - on, below = often;  // of this many doublings, and of so many or fewer
  while (lot >= below && times < kMost) ++times, often *= on, below += often;
  if (times == kMost) often /= 1 - on;  // it stands for all that are more
  const std::uint32_t half = kFew << times;
  const Sums first = asked(2, 0, half, 2 * half), second = asked(2, half, 2 * half, 2 * half);
  const Sums both = first.with(second);
  const Filled few = answer(asked(1, 0, kFew, kFew)), all = answer(both), one = answer(first), other = answer(second);
  return {few.even + (all.even - (one.even + other.even) / 2) / often, few.stated + (all.stated - (one.stated + other.stated) / 2) / often, few.opened + (all.opened - (one.opened + other.opened) / 2) / often};
}

namespace {

/// A panel's directions from a point, even over the solid angle it fills (Ureña, Fajardo and King 2013).
struct Window {
  Vec x, y, z;
  double x0, y0, x1, y1, z0, b0, b1, k, solid;
  Window(const Vec& from, const Lamp& l) {
    const double w = length(l.right), h = length(l.up);
    x = l.right / w, y = l.up / h, z = cross(x, y);
    const Vec d = l.middle - l.right * 0.5 - l.up * 0.5 - from;
    z0 = dot(d, z);
    if (z0 > 0) z = -z, z0 = -z0;
    x0 = dot(d, x), y0 = dot(d, y), x1 = x0 + w, y1 = y0 + h;
    const Vec a{x0, y0, z0}, b{x1, y0, z0}, c{x1, y1, z0}, e{x0, y1, z0};
    const Vec n0 = unit(cross(a, b)), n1 = unit(cross(b, c)), n2 = unit(cross(c, e)), n3 = unit(cross(e, a));
    const auto corner = [](const Vec& p, const Vec& q) { return std::acos(std::clamp(-dot(p, q), -1.0, 1.0)); };
    b0 = n0.z, b1 = n2.z;
    k = 2 * kPi - corner(n2, n3) - corner(n3, n0);
    solid = corner(n0, n1) + corner(n1, n2) - k;
  }
  /// Seen this small, its angle is what rounding leaves of a difference; points even over its area serve.
  bool small() const { return !(solid > 1e-4); }
  Vec point(Pair p) const {  // in its own axes, from the point it is seen from
    if (small()) return {x0 + p.a * (x1 - x0), y0 + p.b * (y1 - y0), z0};
    const double au = p.a * solid + k, fu = (std::cos(au) * b0 - b1) / std::sin(au);
    const double cu = std::clamp(std::copysign(1 / std::sqrt(fu * fu + b0 * b0), fu), -1.0, 1.0);
    const double xu = std::clamp(-(cu * z0) / std::sqrt(std::max(1e-300, 1 - cu * cu)), x0, x1), d = std::sqrt(xu * xu + z0 * z0);
    const double h0 = y0 / std::sqrt(d * d + y0 * y0), h1 = y1 / std::sqrt(d * d + y1 * y1), hv = h0 + p.b * (h1 - h0);
    return {xu, hv * hv < 1 - 1e-14 ? std::clamp(hv * d / std::sqrt(1 - hv * hv), y0, y1) : y1, z0};
  }
  double density(const Vec& q) const {  // over solid angle, of a point `q` in its own axes
    const double r2 = dot(q, q);
    return small() ? r2 * std::sqrt(r2) / ((x1 - x0) * (y1 - y0) * -z0) : 1 / solid;
  }
  Vec out(const Vec& q) const { return x * q.x + y * q.y + z * q.z; }
};

/// A lamp as a place sees it: the directions in which it stands, chosen evenly but for a panel that is very small, and its light.
class Shining {
 public:
  struct Way {
    Vec to;          // unit, in the world
    double light;    // over the density: of a direction that is chosen; or of one that is met, by itself. Cones and colours apart
    double density;  // over solid angle; 0 of a lamp without a width
    double reach;    // as far as it is to its near side
  };
  Shining(const Lamp& l, const Vec& at) : lamp_(l), axis_({0, 0, 1}) {
    if (l.kind == Lamp::Kind::Sun && l.wide > 0) {
      // An even rectangle that faces the place from 1 away, upright: its sides are level and its other two go up.
      const Vec side = unit(cross(std::abs(l.to.z) < 0.999 ? Vec{0, 0, 1} : Vec{0, 1, 0}, l.to));
      const double a = std::tan(l.wide / 2), b = std::tan(l.high / 2), p = std::hypot(1, a), q = std::hypot(1, b);
      Lamp seen;
      seen.middle = l.to, seen.right = side * (2 * a), seen.up = cross(l.to, side) * (2 * b);
      window_.emplace(Vec{}, seen), point_ = false, some_ = true;
      radiance_ = l.lux / (2 * (a / p * std::atan(b / p) + b / q * std::atan(a / q)));  // `lux` on what faces it
    } else if (l.kind == Lamp::Kind::Sun) {
      axis_ = Frame(l.to), half_ = l.across / 2, whole_ = 2 * std::pow(std::sin(half_ / 2), 2);  // 1 - cos(half)
      point_ = !(half_ > 1e-7), some_ = true;
      // Even over the disc, and `lux` on what faces it.
      light_ = point_ ? l.lux : l.lux * 2 * whole_ / (whole_ * (2 - whole_)), density_ = point_ ? 0 : 1 / (2 * kPi * whole_);
    } else if (l.kind == Lamp::Kind::Ball) {
      const Vec to = l.middle - at;
      const double r = l.radius;
      d_ = length(to), cone_ = d_ > 0 ? l.cone(at) : 0;
      if (!(cone_ > 0) || !(l.lumens > 0)) return;
      axis_ = Frame(to / d_), some_ = true;
      // The half angle that it fills: its sine, and one less its cosine. From within it is half of all directions.
      sine_ = d_ > r ? r / d_ : 1, whole_ = d_ > r ? sine_ * sine_ / (1 + std::sqrt((1 - sine_) * (1 + sine_))) : 1;
      point_ = !(sine_ > 1e-7), density_ = point_ ? 0 : 1 / (2 * kPi * whole_), radiance_ = point_ ? 0 : l.lumens / (4 * kPi * kPi * r * r);
      light_ = point_ ? l.lumens / (4 * kPi * d_ * d_) : radiance_ / density_;
    } else {
      const double w = length(l.right), h = length(l.up), sides = l.two_sided ? 2 : 1, before = dot(at - l.middle, l.way);
      radiance_ = l.lumens / (kPi * w * h * sides), point_ = false;
      if (!(l.two_sided ? before != 0 : before > 0) || !(w * h > 0)) return;
      window_.emplace(at, l), some_ = true;
    }
  }
  /// Whether it gives this place any light; what its cone leaves of it; whether it has a width.
  bool some() const { return some_; }
  double cone() const { return cone_; }
  bool wide() const { return !point_; }
  Way toward(Pair p) const {
    if (window_) {
      const Vec q = window_->point(p);
      const double distance = length(q), density = window_->density(q);
      return {window_->out(q) / distance, radiance_ / density, density, lamp_.kind == Lamp::Kind::Sun ? 1e300 : distance};
    }
    const double c = p.a * whole_, side = point_ ? 0 : std::sqrt(c * (2 - c)), turn = 2 * kPi * p.b;
    return {axis_.out({side * std::cos(turn), side * std::sin(turn), 1 - (point_ ? 0 : c)}), light_, density_, lamp_.kind == Lamp::Kind::Sun ? 1e300 : near(side)};
  }
  /// What stands along `way`, if it does.
  std::optional<Way> met(const Vec& way) const {
    if (window_) {
      const double down = dot(way, window_->z);
      if (!(down < 0)) return {};
      const double t = window_->z0 / down;
      const Vec q{t * dot(way, window_->x), t * dot(way, window_->y), window_->z0};
      if (!(q.x >= window_->x0 && q.x <= window_->x1 && q.y >= window_->y0 && q.y <= window_->y1)) return {};
      return Way{way, radiance_, window_->density(q), lamp_.kind == Lamp::Kind::Sun ? 1e300 : t};
    }
    const Vec w = axis_.in(way);
    if (lamp_.kind == Lamp::Kind::Sun) {
      const double edge = std::sin(half_);
      if (!(w.z > 0 ? half_ >= kPi / 2 || w.x * w.x + w.y * w.y <= edge * edge : false)) return {};
      return Way{way, light_ * density_, density_, 1e300};
    }
    const double off = std::hypot(w.x, w.y);
    if (!(w.z > 0 && off <= sine_)) return {};
    return Way{way, radiance_, density_, near(off)};
  }
  /// The way to its middle; and what falls on a surface square to that, with nothing in the way.
  Vec middle(const Vec& at) const { return lamp_.kind == Lamp::Kind::Sun ? lamp_.to : unit(lamp_.middle - at); }
  double falls(const Vec& at) const {
    if (lamp_.kind == Lamp::Kind::Sun) return lamp_.lux;
    if (lamp_.kind == Lamp::Kind::Ball) return cone_ * lamp_.lumens / (4 * kPi * std::pow(std::max(d_, lamp_.radius), 2));
    // Lambert's sum over the sides of the panel, of what of it stands before the surface.
    const Vec m = middle(at), a = lamp_.middle - at, r = lamp_.right * 0.5, u = lamp_.up * 0.5;
    const std::array corner{a - r - u, a + r - u, a + r + u, a - r + u};
    std::vector<Vec> kept;
    for (std::size_t k = 0; k < 4; ++k) {
      const Vec &p = corner[k], &q = corner[(k + 1) % 4];
      const double x = dot(p, m), y = dot(q, m);
      if (x > 0) kept.push_back(p);
      if ((x > 0) != (y > 0)) kept.push_back(p + (q - p) * (x / (x - y)));
    }
    double sum = 0;
    for (std::size_t k = 0; k < kept.size(); ++k) {
      const Vec p = unit(kept[k]), q = unit(kept[(k + 1) % kept.size()]), n = cross(p, q);
      if (const double much = length(n); much > 0) sum += std::atan2(much, dot(p, q)) * dot(m, n) / much;
    }
    return radiance_ * std::fabs(sum) / 2;
  }

 private:
  // How far it is to a ball's near side along a direction so far from its middle's.
  double near(double off) const {
    const double r = lamp_.radius, d = d_;
    return d > r ? std::max(0.0, d * std::sqrt((1 - off) * (1 + off)) - std::sqrt(std::max(0.0, (r - d * off) * (r + d * off)))) : 0;
  }
  const Lamp& lamp_;
  Frame axis_;
  std::optional<Window> window_;
  bool some_ = false, point_ = true;
  double half_ = 0, whole_ = 0, light_ = 0, density_ = 0, radiance_ = 0, cone_ = 1, d_ = 0, sine_ = 0;
};

/// Of two ways of finding the same, the share of the one (Veach's power heuristic).
double share(double mine, double other) { return mine * mine / (mine * mine + other * other); }

}  // namespace

/// One lamp's light sent to the viewer: by one direction chosen from the lamp and one from the lobe, which share the
/// mirrored part, and all that a thread sends, between them by how likely each was to find it (Veach's power heuristic).
Vec Stage::lamp_light(const Spot& s, const Lamp& lamp, Pair pair, const Vec& mirrored_way, double mirrored_density, bool misty) const {
  Vec out;
  if (!s.lit_by(lamp)) return out;
  const auto arrive = [&](const Vec& l, double distance) {
    if (!lamp.casts_shadows && glasses_.empty()) return Vec{1, 1, 1};
    const Vec left = open(s, s.way(l), distance, lamp);
    return largest(left) > 0 && misty && lamp.casts_shadows ? left * clear(s, s.way(l), distance, lamp) : left;
  };
  // What the lamp's own direction brings, where the other finds the same as often as `density` says beside its own; and the other.
  const auto by_lamp = [&](const Vec& l, double density) {
    const double part = density > 0 ? share(density, s.density_lamps(l)) : 1;
    return s.dull(l) * ((s.round() ? part : 1) * lamp.diffuse) + s.mirrored(l) * (part * lamp.specular);
  };
  const auto by_lobe = [&](const Vec& l) { return s.round() ? s.dull(l) * lamp.diffuse + s.mirrored(l) * lamp.specular : s.mirrored(l) * lamp.specular; };
  const Shining from(lamp, s.at);
  if (!from.some()) return out;
  {
    const Shining::Way w = from.toward(pair);
    const Vec l = s.frame.in(w.to);
    if (s.takes(l)) {
      const Vec sent = by_lamp(l, w.density);
      if (largest(sent) > 0) out += sent * (w.light * arrive(l, w.reach));
    }
  }
  if (from.wide() && s.takes(mirrored_way))
    if (const auto w = from.met(s.frame.out(mirrored_way)))
      out += by_lobe(mirrored_way) * (w->light / mirrored_density * share(mirrored_density, w->density) * arrive(mirrored_way, w->reach));
  out = out * from.cone();
  return out * lamp.color;
}

void Stage::put_cards(const Ray& ray, double end, bool mirrored, std::vector<Met>& met, bool eyes) const {
  for (std::uint32_t c = 0; c < world_.cards.size(); ++c) {
    const Card& card = world_.cards[c];
    if (mirrored && !card.mirrored) continue;
    const Vec n = cross(card.place.x, card.place.y);
    const double t = dot(card.place.at - ray.from, n) / dot(ray.along, n);
    if (!(t >= 0 && t <= end)) continue;  // edge on, or no plane at all, it is not seen
    const Vec in = ray.from + ray.along * t - card.place.at, to_x = cross(card.place.y, n), to_y = cross(n, card.place.x);
    const double px = dot(to_x, in) / dot(n, n), py = dot(to_y, in) / dot(n, n);
    if (px >= card.box[0] && py >= card.box[1] && px <= card.box[2] && py <= card.box[3]) met.push_back({t, std::uint64_t(card.node) << 32, c, true, {}, px, py, 0});
  }
  lay(ray, eyes, met);
}

double Stage::near_to(const Vec& normal, const Ray& ray, double at, bool eyes) const {
  const Camera& cam = world_.camera;
  const double far = length(ray.along), depth = eyes ? cam.near + at : at;
  // A pixel's side there, and how much deeper the surface lies one to the right and one down.
  const double side = cam.pixel * cam.height * (cam.perspective ? eyes ? depth : depth * far : 1);
  const double upright = std::fabs(dot(normal, ray.along));
  double along = 0;
  if (eyes) along = std::fabs(dot(normal, cam.place.direction({1, 0, 0}))) + std::fabs(dot(normal, cam.place.direction({0, 1, 0})));
  else along = length(normal - ray.along * (dot(normal, ray.along) / (far * far)));
  const double slope = upright > 0 ? side * along / upright : std::numeric_limits<double>::infinity();
  return std::max(slope * 0x1p-8, depth * 0x1p-18);
}

double Stage::near_to(const Met& m, const Ray& ray, bool eyes) const {
  if (m.card) return near_to(unit(cross(world_.cards[m.of].place.x, world_.cards[m.of].place.y)), ray, m.at, eyes);
  if (m.surface.cutter >= 0) return near_to(m.surface.normal, ray, m.at, eyes);
  const Body& body = world_.bodies[m.of];
  const auto& t = body.shape->triangles[m.surface.triangle->index];
  const auto& p = body.shape->points;
  return near_to(unit(body.place.normal(cross(p[t[1]] - p[t[0]], p[t[2]] - p[t[0]]))), ray, m.at, eyes);
}

void Stage::lay(const Ray& ray, bool eyes, std::vector<Met>& met) const {
  std::stable_sort(met.begin(), met.end(), [](const Met& a, const Met& b) { return a.at < b.at; });
  // Of those that touch the first of a group, which isn't handed on from one to the next, the later draw is in front, and the later copy; and
  // cards before all solids.
  const auto above = [](const Met& a, const Met& b) { return a.card != b.card ? a.card : a.order != b.order ? a.order > b.order : a.card && b.card && a.of > b.of; };
  for (std::size_t i = 0, last; i < met.size(); i = last) {
    last = i + 1;
    met[i].first = met[i].at;
    if (last == met.size() || !(met[last].at - met[i].at <= near_to(met[i], ray, eyes))) continue;
    const double own = near_to(met[i], ray, eyes);
    // By the lesser slope of two: a sheet that is seen on edge doesn't touch what stands behind it.
    while (last < met.size() && met[last].at - met[i].at <= std::min(own, near_to(met[last], ray, eyes))) met[last++].first = met[i].at;
    for (std::size_t k = i + 1; k < last; ++k)
      for (std::size_t j = k; j > i && above(met[j], met[j - 1]); --j) std::swap(met[j], met[j - 1]);
  }
}

bool Stage::shown(const Met& m, const Ray& ray, const Vec& v, const Eye& eye, Spot& s, double& opacity, bool& display) const {
  if (!m.card) {
    const Body& body = world_.bodies[m.of];
    opacity = m.opacity, display = body.display_referred;
    if (wears(body, m.surface) && body.written->painted() && !eye.in_mirror) {
      const Shown shows = painted(m.surface, v, eye);
      s = {}, s.eye = eye, s.body = m.of, s.alone = true, display = !shows.light;
      (display ? s.color : s.emission) = display ? shows.color : lit_in(world_.primaries, shows.color);
      return true;
    }
    s = spot(m.surface, v, eye);
    return true;
  }
  const Card& card = world_.cards[m.of];
  const Paint paint = card.sheet->at(m.x, m.y);
  if (!(paint.alpha > 0)) return false;
  opacity = std::min(paint.alpha, 1.0), display = card.display_referred;
  const Vec color = decode(paint.past_white ? paint.color / paint.alpha : held(paint.color / paint.alpha));
  if (display) s.color = color;
  else s = spot(card, ray.from + ray.along * m.at, lit_in(world_.primaries, color), v), s.eye = eye, s.card = m.of;
  return true;
}

Stage::Eye Stage::ahead(const Spot& s, const Vec& way, std::vector<Met>& met, Faces& clears, bool matte) const {
  ++rays();
  met.clear();
  const Ray ray{s.start(way), way};
  Eye eye = s.eye.mirrored(s.at, -s.frame.out(s.v), way);
  eye.matte = matte;
  double end = 1e300;
  if (!glasses_.empty()) {
    faces(ray, std::numeric_limits<double>::infinity(), eye, clears);
    if (const Face* const first = clears.first()) end = touching(*first, ray);
  }
  const double own = far_side(s, way);
  walk(ray, end, [&](const Meeting& m, double& reach) {
    if (own_grain(s, way, m) || (m.body == s.body && m.at <= own)) return;
    const Body& body = world_.bodies[m.body];
    if (matte && body.display_referred) return;
    const double o = seen_opacity(body, m, -way, eye);
    if (!(o > 0)) return;
    met.push_back({m.at, body.order(), m.body, false, m, 0, 0, o});
    if (o >= 1) reach = end = std::min(end, m.at + near_to(met.back(), ray, false));
  });
  put_cards(ray, end, true, met);
  return eye;
}

double Stage::own_glow(const Spot& s, const Vec& way, std::uint32_t body) const {
  double out = 1;
  if (!lamps_[body]) return out;
  for (const Lamp& l : world_.lamps) {
    if (l.kind != Lamp::Kind::Ball || !(l.radius > 0) || !l.holds(body)) continue;
    const Vec to = l.middle - s.at, beside = cross(to, way);
    const bool within = dot(to, to) <= l.radius * l.radius;
    if (within || (dot(to, way) > 0 && dot(beside, beside) <= l.radius * l.radius)) out *= 1 - (s.lit_by(l) ? l.cone(s.at) : 1);
  }
  return out;
}

bool Stage::aim(const Spot& s, Pair pick, Pair place, Vec& along, Vec& light, double& density, Vec& dull, Vec& mirrored) const {
  if (glowing_.empty()) return false;
  const double all = glowing_.back().upto;
  const auto it = std::upper_bound(glowing_.begin(), glowing_.end() - 1, pick.a * all, [](double x, const Glowing& g) { return x < g.upto; });
  const Triangle& t = it->triangle;
  Meeting m{.triangle = &t, .body = it->body};
  const double root = std::sqrt(place.a);
  m.b = root * (1 - place.b), m.c = root * place.b;
  Vec to = t.a * (1 - root) + t.b * m.b + t.c * m.c - s.at;
  const Vec normal = cross(t.b - t.a, t.c - t.a), start = s.start(to);
  if (s.under(to)) to = to + s.at - start;
  m.at = length(to);
  if (!(m.at > 0)) return false;
  const Vec way = to / m.at;
  const double facing = std::fabs(dot(normal, way)) / length(normal);
  along = s.frame.in(way);
  if (!(facing > 0) || !s.takes(along) || (!s.round() && !(dot(s.g, way) > 0))) return false;
  const double own = far_side(s, way);
  if (it->body == s.body && m.at <= own * (1 + 1e-6)) return false;  // it is that side
  density = glow_[it->body] / all * m.at * m.at / facing;
  Eye eye = s.eye.mirrored(s.at, -s.frame.out(s.v), way);
  eye.matte = false;
  const Body& body = world_.bodies[it->body];
  double left = seen_opacity(body, m, -way, eye);
  if (!(left > 0)) return false;
  // What lies behind a clear face is found by the ways through it alone.
  struct Clears {
    Vec left{1, 1, 1};
    bool airy = true;
  } clears, to_matte;
  if (!glasses_.empty()) {
    const auto of = [&](bool matte) -> Clears {
      Faces f;
      Eye its = eye;
      its.matte = matte, faces({start, way}, m.at * (1 - 1e-9), its, f);
      return {f.first() ? Vec{} : within(f, {start, way}, m.at), f.start < 0};
    };
    clears = of(false), to_matte = uncast_ ? of(true) : clears;
    if (!(largest(clears.left) > 0) && !(largest(to_matte.left) > 0)) return false;
  }
  ++rays();
  walk({start, way}, m.at * (1 - 1e-9), [&](const Meeting& o, double& r) {
    if (own_grain(s, way, o) || (o.body == s.body && o.at <= own)) return;
    left *= 1 - seen_opacity(world_.bodies[o.body], o, -way, eye);
    if (left <= 0) r = 0;
  });
  if (!world_.cards.empty()) {
    thread_local std::vector<Met> cards;
    cards.clear(), put_cards({start, way}, m.at, true, cards);
    for (const Met& c : cards) left *= 1 - std::clamp(world_.cards[c.of].sheet->at(c.x, c.y).alpha, 0.0, 1.0);
  }
  if (!(left > 0)) return false;
  mirrored = s.mirrored(along) * clears.left;
  if (!world_.air.empty() && clears.airy) {
    Air between(world_.air, {start, way});
    between.to(m.at);
    mirrored = mirrored * ((Vec{1, 1, 1} - between.glare()) * between.through());
  }
  // A lamp stands for what that sends which it stands in.
  dull = {};
  if (!lamps_[it->body]) {
    dull = to_matte.left * body.lights_others, mirrored = mirrored * s.thrown(along, body.lights_others);
    if (!lighting_.empty() && to_matte.airy) {
      Air between(lighting_, {start, way});
      between.to(m.at);
      dull = dull * ((Vec{1, 1, 1} - between.glare()) * between.through());
    }
  }
  light = spot(m, -way, eye).emission * (left * own_glow(s, way, it->body) / density);
  return true;
}

double Stage::own_share(const Spot& s, const Vec& along, const Met& met, const Vec& way, double density) const {
  if (met.card || met.surface.cutter >= 0 || !(glow_[met.of] > 0) || glowing_.empty()) return 1;
  if (!s.round() && !(dot(s.g, s.frame.out(along)) > 0)) return 1;  // turned aside, as none that is aimed is
  const Body& body = world_.bodies[met.of];
  const auto& corner = body.shape->triangles[met.surface.triangle->index];
  const auto at = [&](std::size_t k) { return body.place.point(body.shape->points[corner[k]]); };
  const Vec a = at(0), normal = cross(at(1) - a, at(2) - a);
  const double much = length(normal), facing = std::fabs(dot(normal, way));
  if (!(much > 0) || !(facing > 0)) return 1;
  return share(density, glow_[met.of] / glowing_.back().upto * met.at * met.at * much / facing);
}

namespace {
/// What the air sends along a mirrored way as far as it has come, `shown` what is display-referred counts as light, and what it
/// leaves of what stands there.
struct Hazed {
  Vec sends, leaves{1, 1, 1};
  Hazed() = default;
  Hazed(const Air& air, double shown, Primaries primaries) {
    for (const Air::Stretch& s : air.stretches()) sends += s.lit + lit_in(primaries, s.shown) * shown;
    const Vec glare = air.glare(), left = Vec{1, 1, 1} - glare;
    sends = sends * left + lit_in(primaries, glare) * shown, leaves = left * air.through();
  }
};
}  // namespace

Vec Stage::neighbours(const Spot& s, const Vec& along, double density, const Point& point, std::uint32_t k, int steps, Vec& light, Vec& out) const {
  thread_local std::vector<std::vector<Met>> kept;  // by steps: each thing met asks for what stands about it in turn
  if (kept.size() <= std::size_t(world_.steps)) kept.resize(std::size_t(world_.steps) + 1);
  std::vector<Met>& met = kept[std::size_t(steps)];
  const Vec way = s.way(along);
  Faces clears;
  const Eye eye = ahead(s, way, met, clears);
  const Ray ray{s.start(way), way};
  double left = 1;
  // Each thing is seen through the air before it, and so is what stands behind all.
  Air air(world_.air, ray);
  const bool airy = !world_.air.empty() && clears.start < 0;
  const auto through_air = [&](double at) {
    if (!airy) return Hazed{};
    air.to(at);
    return Hazed(air, 1 / world_.camera.exposure(), world_.primaries);
  };
  for (std::size_t i = 0; i < met.size() && left > 0; ++i) {
    double opacity;
    bool display;
    Spot y;
    if (!shown(met[i], ray, -way, eye, y, opacity, display)) continue;
    Hazed hazed = through_air(met[i].at);
    hazed.leaves = hazed.leaves * within(clears, ray, clears.first() ? std::min(met[i].at, clears.first()->at) : met[i].at);
    // What is not lit by the scene has white at 1 after the exposure.
    light += (hazed.sends + hazed.leaves * (display ? lit_in(world_.primaries, y.color) / world_.camera.exposure() : y.emission * (own_share(s, along, met[i], way, density) * (met[i].card ? 1 : own_glow(s, way, met[i].of))) * (met[i].card || lamps_[met[i].of] ? Vec{1, 1, 1} : s.thrown(along, world_.bodies[met[i].of].lights_others)) + shade(y, point, k, {}, steps))) * (left * opacity);
    left *= 1 - opacity, k += 4 + std::uint32_t(world_.lamps.size());
  }
  light += lamps_by_themselves(s, ray, eye, point, k + 16);
  if (!(left > 0)) return {};
  if (const Face* const first = clears.first()) {
    const Hazed before = through_air(first->at);
    light += before.sends * left;
    Vec on = within(clears, ray, first->at) * before.leaves * left;  // what is left of all that comes from farther along
    Track t;
    track(ray, first, eye, {.from = &s}, point, k, t);
    for (const Track::Leg& leg : t.legs) {
      light += on * leg.glint;
      if (world_.air.empty() || !leg.airy) continue;
      Air here(world_.air, leg.ray);
      here.to(std::min(leg.length, world_.camera.far));
      const Hazed hazed(here, 1 / world_.camera.exposure(), world_.primaries);
      light += on * leg.left * hazed.sends, on = on * hazed.leaves;
    }
    on = on * t.left, out = t.way;
    if (!t.any) return on;
    light += on * (t.display ? lit_in(world_.primaries, t.spot.color) / world_.camera.exposure() : t.spot.emission * glows(t, t.met.card ? Vec{1, 1, 1} : s.thrown(along, world_.bodies[t.met.of].lights_others)) * (t.asked < 0 && !t.met.card ? own_glow(s, way, t.met.of) : own_glow(t, &s)) + shade(t.spot, point, k + 5, {}, 0));
    return {};
  }
  const Hazed hazed = through_air(world_.camera.far);
  light += hazed.sends * left;
  return hazed.leaves * within(clears, ray, std::numeric_limits<double>::infinity()) * left;
}

Vec Stage::gathered(const Spot& from, const Vec& along, double density, const Vec& mirrored_share, const Point& point, std::uint32_t k) const {
  thread_local std::vector<Met> met;
  Vec light, left{1, 1, 1};  // what the path has brought, and what it lets through of what it still meets
  Vec glint = mirrored_share;  // the part of `left` that the last thing mirrors
  Vec straight{1, 1, 1};       // the share of `left` that has come from the eye by mirrors alone as far as the last thing
  Spot s = from;
  Vec l = along;
  for (int depth = 0;; ++depth) {
    const Vec way = s.way(l);
    Faces clears;
    bool matte = false;
    if (passed_ && largest(left - glint) > 0) {
      // The matte part's way and the mirrored one's may part, here or past a face, and one of them is gone.
      const Vec dull = left - glint;
      const double by = largest(glint) / (largest(glint) + largest(dull));
      matte = !(largest(glint) > 0) || !(point.pair(k++).a < by);
      if (matte) left = dull / (1 - by), glint = {};
      else left = glint = glint / by;
    }
    const Eye eye = ahead(s, way, met, clears, matte);
    if (!in_way_.empty() && largest(glint) > 0) light += glint * lamps_by_themselves(s, {s.start(way), way}, eye, point, k), k += 5;
    // Of what is see-through one thing is met, as often as it is opaque.
    const Pair luck = point.pair(k++);
    double u = luck.a;
    Spot y;
    bool display = false, any = false, lamps = false;
    double glows = 1, at = 0, throws = 1, dulled = 0;  // by dull glass on the way
    for (std::size_t i = 0; i < met.size() && !any; ++i) {
      double opacity;
      if (!shown(met[i], {s.start(way), way}, -way, eye, y, opacity, display) || (matte && display)) continue;
      if (u < opacity) {
        any = true, at = met[i].at, glows = own_share(s, l, met[i], way, density), lamps = !met[i].card && lamps_[met[i].of];
        if (lamps) glows *= own_glow(s, way, met[i].of);
        else if (!met[i].card) throws = world_.bodies[met[i].of].lights_others;
      }
      else u = (u - opacity) / (1 - opacity);
    }
    // To a matte part the sky comes by a way of its own past what keeps no light off, where this one may have met such a thing.
    const bool aside = matte && (clears.first() || std::ranges::any_of(met, [&](const Met& m) { return !casts(m); }));
    if (aside) {
      Track t;
      track({s.start(way), way}, nullptr, eye, {.casting = true, .lamps = false, .from = &s}, point, k, t), k += 5;
      if (!t.any && largest(t.left) > 0) {
        Vec sky = left * t.left * world_.sky.from(t.way);
        for (const Track::Leg& leg : t.legs)
          if (!world_.air.empty() && leg.airy) {
            Air air(lighting_far_, leg.ray);
            air.to(leg.length < 1e299 ? leg.length : 1e300);
            sky = sky * Hazed(air, 1 / world_.camera.exposure(), world_.primaries).leaves;
          }
        light += sky;
      }
    }
    const Face* const first = any ? nullptr : clears.first();
    if (!clears.all.empty() || clears.start >= 0) {
      const Vec on = within(clears, {s.start(way), way}, std::min(any ? at : std::numeric_limits<double>::infinity(), clears.first() ? clears.first()->at : std::numeric_limits<double>::infinity()));
      left = left * on, glint = glint * on;
    }
    std::optional<Thrown> last;  // where in the air the light was thrown, before what stands there
    if (spreads_) {
      Vec dull = left - glint;
      if (!any && largest(glint) > 0 && largest(dull) > 0) {  // their ways through a haze part here, and one of them is gone
        const double by = largest(glint) / (largest(glint) + largest(dull));
        if (point.pair(k++).a < by) left = glint = glint / by;
        else left = dull / (1 - by), glint = {};
      }
      const std::vector<Density>& those = any || largest(glint) > 0 ? world_.air : lighting_far_;
      const Pair seed = point.pair(k++);
      Luck luck{mix(std::uint64_t(seed.a * 0x1p53)) ^ mix(std::uint64_t(seed.b * 0x1p53) + 1)};
      last = thrown(those, {s.start(way), way}, any ? at : largest(glint) > 0 ? world_.camera.far : 1e300, std::ref(luck));
      if (last) {
        at = last->at, any = true;
        if (&those == &lighting_far_) last->by = far_of_[last->by];
      }
    }
    if (!world_.air.empty() && clears.start < 0) {
      // What is mirrored is seen through all of the air, and where nothing stands there as far as the camera sees; a matte part is
      // lit through what is no lamp's picture, and by a sky that is stated as it arrives.
      const auto through_air = [&](const std::vector<Density>& those, double end, Vec& part) {
        if (those.empty() || !(largest(part) > 0)) return;
        // What of the mists that spread light is not met by the one place there is needs no other word.
        Air air(those, {s.start(way), way}, false, spreads_);
        air.to(end);
        const Hazed hazed(air, 1 / world_.camera.exposure(), world_.primaries);
        light += part * hazed.sends, part = part * hazed.leaves;
      };
      Vec dull = left - glint;
      through_air(world_.air, any ? at : first ? first->at : world_.camera.far, glint);
      through_air(any || first ? lighting_ : lighting_far_, any ? at : first ? first->at : 1e300, dull);
      left = dull + glint;
    }
    std::optional<Vec> turned;  // the way as it goes on past clear things
    if (first) {
      Track t;
      track({s.start(way), way}, first, eye, {.from = &s}, point, k, t), k += 5;
      Vec dull = left - glint;
      for (const Track::Leg& leg : t.legs) {
        light += glint * leg.glint;  // what is matte has light from there as it lands (thrown_on)
        if (world_.air.empty() || !leg.airy) continue;
        const bool far = !(leg.length < 1e299);
        const auto through_air = [&](const std::vector<Density>& those, double end, Vec& part) {
          if (those.empty() || !(largest(part) > 0)) return;
          Air air(those, leg.ray);
          air.to(end);
          const Hazed hazed(air, 1 / world_.camera.exposure(), world_.primaries);
          light += part * leg.left * hazed.sends, part = part * hazed.leaves;
        };
        through_air(world_.air, std::min(leg.length, world_.camera.far), glint), through_air(far ? lighting_far_ : lighting_, far ? 1e300 : leg.length, dull);
      }
      glint = glint * t.left, left = dull * t.left + glint, turned = t.way;
      if (!(largest(left) > 0)) return light;
      if (t.any) {
        any = true, y = std::move(t.spot), display = t.display, lamps = !t.met.card && lamps_[t.met.of];
        glows = !lamps ? 1 : t.asked < 0 ? own_glow(s, way, t.met.of) : own_glow(t, &s), dulled = t.dulled, throws = lamps || t.met.card ? 1 : world_.bodies[t.met.of].lights_others;
      }
    }
    if (last) y = spread(s.start(way) + way * at, -way, last->by, eye), display = lamps = false, throws = 1, glows = 1;
    if (!any && aside) return light;
    if (!any) {
      const Vec out = turned ? *turned : s.frame.out(l);
      return light + (world_.sky_mirrored ? (left - glint) * world_.sky.from(out) + glint * world_.sky_mirrored->from(out) : left * world_.sky.from(out));
    }
    if (display) return light + left * lit_in(world_.primaries, y.color) / world_.camera.exposure();  // white at 1 after the exposure
    light += (lamps ? glint : throws == 1 ? left : (left - glint) * throws + glint * (s.thrown(l, throws) * (1 - dulled) + Vec{1, 1, 1} * (throws * dulled))) * y.emission * glows;
    if (world_.surfaces_send != 1 && !last) {
      const Vec dull = left - glint, shown = glint * straight;
      left = glint + dull * (Vec{1, 1, 1} + straight * (world_.surfaces_send - 1));
      if (!(largest(left) > 0)) return light;
      const auto over = [](double a, double b) { return b != 0 ? a / b : 0; };
      straight = {over(shown.x, left.x), over(shown.y, left.y), over(shown.z, left.z)};
    }
    if (y.inside || y.through) {  // on from where light came in, or from the other side, or from here, by what each sends
      const double shine = y.coat || y.cloth ? y.gloss : largest(y.f0) * largest(y.bounce), here = largest(y.matte) + shine, there = y.inside ? largest(y.inside->sent) : largest(*y.through);
      const double by = here > 0 ? std::clamp(there / (here + there), 0.1, 0.9) : 1;
      if (point.pair(k++).a < by) {
        left = left / by;
        if (y.inside) {
          auto from_there = wandered(y, point, k);
          k += 3;
          if (!from_there) return light;
          y = std::move(*from_there);
        } else y = behind(y);
      } else left = left / (1 - by);
    }
    if (!world_.lamps.empty()) {
      const Vec mirrored = y.toward_lamps(point.pair(k++));
      const double by = y.density_lamps(mirrored);
      for (const Lamp& lamp : world_.lamps) light += left * lamp_light(y, lamp, point.pair(k++), mirrored, by);
      if (!landed_.empty()) light += left * thrown_on(y);
    }
    // On by one direction, of the lobe's or an even one, by about what each part sends; each stands for both parts.
    const double by_lobe = y.by_mirrored();
    const auto sends = [&](const Vec& l) { return (y.dull(l) + y.mirrored(l)) * y.shaded; };
    const auto chosen = [&](const Vec& l) { return (by_lobe > 0 ? by_lobe * y.density_mirrored(l) : 0) + (y.round() ? (1 - by_lobe) * y.density_dull(l) : (1 - by_lobe) * std::max(l.z, 0.0) / kPi); };
    if (!glowing_.empty()) {
      const Pair pick = point.pair(k++), place = point.pair(k++);
      Vec to, sent, mirrored, dull;
      if (double by; aim(y, pick, place, to, sent, by, dull, mirrored)) light += left * ((mirrored + y.dull(to) * dull) * y.shaded) * sent * share(by, chosen(to));
    }
    const Pair which = point.pair(k++), p = point.pair(k++);
    l = which.a < by_lobe ? y.toward_mirrored(p) : y.toward_dull(p);
    if (!y.takes(l)) return light;
    density = chosen(l);
    if (!(density > 0)) return light;
    glint = left * y.mirrored(l) * (y.shaded / density);
    left = left * sends(l) / density;
    // A path that brings little goes on as seldom, and for so much more.
    const double most = std::max({std::fabs(left.x), std::fabs(left.y), std::fabs(left.z)});
    if (!(most > 0)) return light;
    if (depth >= 3) {
      const double on = std::min(0.98, most);
      if (!(luck.b < on)) return light;
      left = left / on, glint = glint / on;
    }
    s = std::move(y);
  }
}

namespace {
std::uint64_t bits_of(const Pair& p) { return std::bit_cast<std::uint64_t>(p.a) ^ std::rotl(std::bit_cast<std::uint64_t>(p.b), 32); }
}  // namespace

void Stage::faces(const Ray& ray, double end, const Eye& eye, Faces& out, const std::vector<char>* but) const {
  out.start = -1, out.all.clear();
  if (glasses_.empty()) return;
  constexpr double kFar = std::numeric_limits<double>::infinity();
  struct Crossing {
    double at;
    std::uint32_t of;
    int winds;
    Meeting surface;
  };
  thread_local std::vector<Crossing> met;
  thread_local std::vector<int> winds;
  met.clear(), winds.assign(glasses_.size(), 0);
  for (std::uint32_t k = 0; k < glasses_.size(); ++k) {
    const Glass& g = glasses_[k];
    if ((eye.only >= 0 && eye.only != int(k)) || (g.fades >= 0 && !(eye.there >> g.fades & 1)) || (but && !(*but)[k]) || (eye.matte && !world_.bodies[g.mover.body].casts_shadows)) continue;
    const double far = g.sheet ? end : kFar;  // where a ray begins is told by all that it goes through
    if (!reaches(g.mover, ray, far)) continue;
    const Ray own{g.mover.back.point(ray.from), g.mover.back.direction(ray.along)};
    const Frame beside(unit(own.along));
    g.mover.tree->walk(own, far, [&](Meeting m, double&) {
      m.body = g.mover.body;
      const int in = passed(m, own.along, beside) * g.side;
      if (!in) return;
      met.push_back({m.at, k, g.sheet ? 0 : in, m});
      if (!g.sheet) winds[k] -= in;
    });
  }
  if (met.empty()) return;
  const auto rules = [&] {
    for (std::size_t k = 0; k < winds.size(); ++k)
      if (winds[k] > 0) return int(k);
    return -1;
  };
  const auto index = [&](int of) { return of < 0 ? 1.0 : glasses_[std::size_t(of)].index; };
  std::sort(met.begin(), met.end(), [](const Crossing& a, const Crossing& b) { return a.at < b.at || (a.at == b.at && a.of < b.of); });
  // Faces this close together are at one place, as a cutter's and a body's own are.
  const double close = 1e-11 * (1 + largest(ray.from) / length(ray.along));
  int now = out.start = rules();
  for (std::size_t i = 0; i < met.size() && met[i].at < end;) {
    std::size_t last = i;
    for (; last < met.size() && met[last].at <= met[i].at + close * (1 + met[i].at); ++last) winds[met[last].of] += met[last].winds;
    const int then = rules();
    if (then != now) {
      const Crossing* face = nullptr;  // that of the smaller of the two, where both have one here
      for (std::size_t k = i; k < last; ++k)
        if (met[k].winds && (int(met[k].of) == now || int(met[k].of) == then) && (!face || met[k].of < face->of)) face = &met[k];
      if (face) out.all.push_back({face->at, face->of, now, then, std::fabs(index(then) / index(now) - 1) > 1e-6 ? Face::Does::Bends : Face::Does::Nothing, face->surface});
    }
    for (std::size_t k = i; k < last; ++k)
      if (const Glass& g = glasses_[met[k].of]; g.sheet) out.all.push_back({met[k].at, met[k].of, then, then, g.alpha > 0 && std::fabs(g.index / index(then) - 1) > 1e-6 ? Face::Does::Bends : Face::Does::Sheets, met[k].surface});
    now = then, i = last;
  }
}

std::array<Vec, 2> Stage::normals(const Face& f, const Vec& v) const {
  const Body& body = world_.bodies[f.surface.body];
  const auto& t = body.shape->triangles[f.surface.triangle->index];
  const auto& p = body.shape->points;
  Vec g = unit(body.place.normal(cross(p[t[1]] - p[t[0]], p[t[2]] - p[t[0]]))), n = on(body, f.surface).n;
  if (dot(g, v) < 0) g = -g;
  if (dot(n, g) < 0) n = -n;
  // Seen from under its shading normal a face is seen along it.
  constexpr double kLeast = 1e-6;
  if (const double over = dot(n, v); over < kLeast) n = unit(n + v * (kLeast - over));
  return {g, n};
}

double Stage::touching(const Face& f, const Ray& ray) const {
  const double far = length(ray.along);
  const Vec along = ray.along / far, p = ray.from + ray.along * f.at;
  return f.at + 5e-10 * (1 + largest(p)) / std::max(std::fabs(dot(normals(f, -along)[0], along)), 1e-3) / far;
}

Vec Stage::within(const Faces& f, const Ray& ray, double end) const {
  Vec out{1, 1, 1}, taken;
  if (f.start < 0 && f.all.empty()) return out;
  const double unit_ = length(ray.along);
  double at = 0;
  int now = f.start;
  const auto upto = [&](double to) {
    if (now >= 0 && to > at) taken += glasses_[std::size_t(now)].takes * ((to - at) * unit_);
    at = to;
  };
  for (const Face& face : f.all) {
    if (!(face.at < end)) break;
    upto(face.at), now = face.after;
    if (face.does != Face::Does::Sheets) continue;
    const Glass& g = glasses_[face.of];
    const Vec v = -ray.along / unit_;
    out = out * sheeted(dot(normals(face, v)[1], v), g.index / (now < 0 ? 1 : glasses_[std::size_t(now)].index), g.through).through;
  }
  upto(end);
  return out * Vec{std::exp(-taken.x), std::exp(-taken.y), std::exp(-taken.z)};
}

Vec Stage::past(const Ray& ray, double reach, const Eye& eye, const std::vector<char>* but) const {
  Faces f;
  faces(ray, reach, eye, f, but);
  for (const Face& face : f.all)
    if (face.does == Face::Does::Bends) return {};
  const Vec out = within(f, ray, reach);
  if (but) faces(ray, reach, eye, f);
  // Light in a clear thing is denser, and what is reckoned with everywhere is what of it comes out.
  return f.start < 0 ? out : out / std::pow(glasses_[std::size_t(f.start)].index, 2);
}

/// Where a face is asked what lamps send on there.
struct Stage::Lamplit {
  Vec at;
  double off;  // so far from there rays start
  std::uint32_t body;
  const Eye* eye;
  Vec left;  // of what is found there
  Vec* sum;
  std::uint32_t of;          // of glasses_
  const Spot* from;          // whose way it is, or the eye's
  const Track* track;        // as it has come here
  int lamp;                  // the one that is asked for, or -1
  bool through = true;       // what goes through the face asked goes through the body, and not back out of a sheet
};

Vec Stage::glints(const Lamplit& at, const Vec& g, const Vec& n, const Vec& v, const Facets& f, int sides, Draws& next) const {
  const Frame frame(n);
  const Vec own = frame.in(v), up = frame.in(g);
  // How much goes in a direction of that frame, and as densely it is chosen: by itself, and as one that came out on the wrong side of the
  // triangle and was turned over.
  const auto of = [&](const Vec& w, int its) {
    double out = 0;
    const double over = dot(up, w);
    const bool back = over > 0;
    if (over == 0 || !(its & (back ? 1 : 2))) return out;
    for (const Vec& from : {w, w - up * (2 * over)})
      if (from.z != 0 && (from.z > 0) == back) out += f.value(own, from);
    return out;
  };
  const auto comes = [&](const Vec& way, double reach, const Lamp& lamp) {
    const std::size_t of_lamp = std::size_t(&lamp - world_.lamps.data());
    const Ray ray{at.at + g * (dot(g, way) > 0 ? at.off : -at.off), way};
    const std::vector<char>* const but = at.from && !in_way_[of_lamp].empty() ? &in_way_[of_lamp] : !at.from && !beside_[of_lamp].empty() ? &beside_[of_lamp] : nullptr;
    const Vec left = past(ray, reach, *at.eye, but);
    if (!lamp.casts_shadows || !(largest(left) > 0)) return left;
    ++rays();
    double open = 1;
    walk(ray, reach, [&](const Meeting& m, double& r) {
      const Body& b = world_.bodies[m.body];
      if (!b.casts_shadows || b.display_referred || lamp.holds(m.body) || !lamp.casts.body(m.body)) return;
      open *= 1 - opacity(b, m);
      if (open <= 0) r = 0;
    });
    if (open > 0 && !mists_.empty() && !mists_[of_lamp].empty()) {
      Faces about;
      faces(ray, reach, *at.eye, about);
      if (about.start < 0) {
        Air air(mists_[of_lamp], ray);
        air.to(reach);
        open *= air.through();
      }
    }
    return left * open;
  };
  // By which sides of the face a lamp counts here (the definition's "What a lamp is for", and "The glow of what it stands in"). None where
  // the surface whose way it is, or a clear body that mirrored it, is none of those that it lights. A clear body that isn't lit mirrors
  // nothing of it and shows the eye none, but lets it through to others. To a surface the light of a
  // lamp comes as if what doesn't stand in its way weren't there (lamps_by_themselves), but for what that mirrors; and what the lamp stands in
  // is never there for it. What the camera sees of a lamp
  // that stands in something is that, through glass too.
  const auto its_sides = [&](const Lamp& lamp) -> int {
    const std::size_t of_lamp = std::size_t(&lamp - world_.lamps.data());
    const std::vector<char>& in_way = in_way_[of_lamp];
    if (at.lamp >= 0 && at.lamp != int(of_lamp)) return 0;
    if (lamp.holds(at.body) || (at.from && !at.from->lit_by(lamp)) || std::ranges::any_of(at.track->mirrors, [&](std::uint32_t g) { return !lamp.lights.body(glasses_[g].mover.body) || lamp.holds(glasses_[g].mover.body); })) return 0;
    const int through = at.through ? 2 : 0, back = 3 ^ through;
    int its = sides;
    if (!lamp.lights.body(at.body)) its &= at.from ? through : 0;
    if (at.from && at.lamp < 0 && !in_way.empty()) {  // here only what a body mirrors that isn't in its way: a picture in that alone
      if (!in_way[at.of]) its &= back;
      else if (std::ranges::none_of(at.track->mirrors, [&](std::uint32_t g) { return !in_way[g]; })) return 0;
    }
    if (!at.from && (lamp.housed || !lamp.stands_in.empty()) && !at.track->turned) its &= back;
    return its;
  };
  Vec out;
  Vec to;
  for (const Lamp& lamp : world_.lamps) {
    const int its = its_sides(lamp);
    if (!its) continue;
    const Shining from(lamp, at.at);
    if (!from.some()) continue;
    Vec here;
    const Shining::Way w = from.toward(next());
    if (const double much = of(frame.in(w.to), its); much > 0) here += comes(w.to, w.reach, lamp) * (much * w.light * (w.density > 0 ? share(w.density, much) : 1));
    if (from.wide()) {
      if (to == Vec{}) {  // one direction of the face's own for all the lamps
        to = f.way(own, next);
        if (const double over = dot(up, to); (to.z > 0) != (over > 0)) to = to - up * (2 * over);
        to = unit(to);
      }
      if (const auto met = from.met(frame.out(to)))
        if (const double much = of(to, its); much > 0) here += comes(met->to, met->reach, lamp) * (met->light * share(much, met->density));
    }
    out += here * lamp.color * (from.cone() * lamp.specular);
  }
  return out;
}

Stage::Turned Stage::turned(const Face& face, const Vec& g, const Vec& n, const Vec& v, double least, bool light, bool back, Draws& next, const Lamplit* lamps) const {
  if (face.does == Face::Does::Nothing) return {-v, {1, 1, 1}, false, true};
  constexpr double kMirror = 1e6;  // of such an index nothing goes through
  const Glass& glass = glasses_[face.of];
  const auto index = [&](int of) { return of < 0 ? 1.0 : glasses_[std::size_t(of)].index; };
  const double eta = (glass.sheet ? glass.index : index(face.after)) / index(face.before), nv = dot(n, v);
  const double alpha = std::max(glass.alpha, least), for_lamps = std::max(glass.alpha, kNarrowest);
  // A direction that comes out on the wrong side of the triangle is mirrored at its plane.
  const auto out = [&](Vec to, bool returns, const Vec& left) {
    if (const double over = dot(g, to); returns ? over < 0 : over > 0) to = to - g * (2 * over);
    return Turned{unit(to), left, returns, false};
  };
  // Light goes through a dull face the other way round than one who looks, who shares what the slopes keep by the side that is looked from.
  const auto leaves = [&](const Vec& from, const Vec& to, double ratio) {
    return light ? facets(alpha, ratio).sent(from.z) / facets(alpha, to.z > 0 ? ratio : 1 / ratio).sent(std::fabs(to.z)) : 1;
  };
  if (face.does == Face::Does::Sheets) {  // smooth, or of the index about it, by which no slope turns anything
    const Sheeted sheet = sheeted(nv, eta, glass.through);
    if (lamps) *lamps->sum += lamps->left * sheet.back * glints(*lamps, g, n, v, facets(for_lamps, kMirror), 1, next);
    const double sends = sheet.back.x + sheet.back.y + sheet.back.z, lets = sheet.through.x + sheet.through.y + sheet.through.z, by = back ? 1 : sends / (sends + lets);
    if (!(sends + lets > 0)) return {-v, {}, false, true};
    if (!back && !(next().a < by)) return {-v, sheet.through / (1 - by), false, true};
    if (!(alpha > 0)) return out(n * (2 * nv) - v, true, sheet.back / by);
    const Frame frame(n);
    const Vec own = frame.in(v), to = facets(alpha, kMirror).way(own, next);
    return out(frame.out(to), true, sheet.back * (leaves(own, to, kMirror) / by));
  }
  if (glass.sheet) {
    // Between its two faces, at one place, a way goes to and fro until it comes out of one of them.
    Vec from = v, left{1, 1, 1};
    double up = 1;
    for (int turn = 0;; ++turn) {
      const double ratio = turn ? 1 / eta : eta;
      const Vec outer = n * up;
      const Frame frame(outer);
      if (lamps) {
        Lamplit here = *lamps;
        here.left = here.left * left, here.through = up > 0, *lamps->sum += here.left * glints(here, g * up, outer, from, facets(for_lamps, ratio), turn ? 2 : 1, next);
      }
      const Vec own = frame.in(from), goes = facets(alpha, ratio).way(own, next), to = frame.out(goes);
      left = left * leaves(own, goes, ratio);
      const bool mirrored = goes.z > 0;
      if (turn ? !mirrored : mirrored) return out(to, dot(to, n) > 0, left);
      if (turn) up = -up;
      const double longer = 1 / std::max(std::fabs(goes.z), 1e-12);
      left = left * Vec{std::pow(glass.through.x, longer), std::pow(glass.through.y, longer), std::pow(glass.through.z, longer)};
      if (!(largest(left) > 0)) return {-v, {}, false, false};
      if (const double on = goes_on(turn, largest(left)); on < 1) {
        if (!(next().a < on)) return {-v, {}, false, false};
        left = left / on;
      }
      from = -to;
    }
  }
  const Frame frame(n);
  if (lamps) *lamps->sum += lamps->left * glints(*lamps, g, n, v, facets(for_lamps, eta), 3, next);
  if (!(alpha > 0)) {
    const bool returns = next().a < fresnel(nv, eta);
    return out(returns ? n * (2 * nv) - v : bent_through(v, n, eta), returns, {1, 1, 1});
  }
  const Vec own = frame.in(v), to = facets(alpha, eta).way(own, next);
  return out(frame.out(to), to.z > 0, Vec{1, 1, 1} * leaves(own, to, eta));
}

void Stage::track(const Ray& start, const Face* first, const Eye& from, const Asked& asked, const Point& point, std::uint32_t pair, Track& out) const {
  thread_local std::vector<Met> met;
  constexpr double kFar = std::numeric_limits<double>::infinity();
  Draws next(point, pair);
  Eye eye = from;
  Ray ray = start;
  std::optional<Face> face;
  if (first) face = *first;
  for (int n = 0;; ++n) {
    Vec glint;
    if (face) {
      const Vec v = -ray.along, p = ray.from + ray.along * face->at;
      const auto [g, s] = normals(*face, v);
      const double off = kOff * (1 + largest(p));
      const Lamplit lamps{p, off, face->surface.body, &eye, out.left, &glint, face->of, asked.from, &out, asked.lamp};
      const Turned t = turned(*face, g, s, v, 0, false, asked.back && !n, next, asked.lamps && !world_.lamps.empty() ? &lamps : nullptr);
      out.left = out.left * t.left;
      if (!t.straight) out.turned = out.turned || t.back, out.asked = int(face->of), out.asked_at = p, eye = eye.mirrored(p, ray.along, t.to);
      if (t.back) out.mirrors.push_back(face->of), out.dulled = std::max(out.dulled, as_matte(std::sqrt(glasses_[face->of].alpha)));
      ray = {p + g * (t.back ? off : -off), t.to};
    }
    out.way = ray.along;
    if (!(largest(out.left) > 0)) {
      out.legs.push_back({ray, 0, false, {}, glint});
      return;
    }
    Faces clears;
    faces(ray, kFar, eye, clears, asked.lamp >= 0 && !in_way_[std::size_t(asked.lamp)].empty() ? &in_way_[std::size_t(asked.lamp)] : nullptr);
    const Face* const ahead_ = clears.first();
    double end = ahead_ ? touching(*ahead_, ray) : kFar;
    // From a surface itself its own far side and its triangles beside the formula are none, as elsewhere.
    const Spot* const self = !n && !first ? asked.from : nullptr;
    const double own = self ? far_side(*self, ray.along) : -1;
    ++rays();
    met.clear();
    if (eye.only < 0) {
      walk(ray, end, [&](const Meeting& m, double& reach) {
        const Body& body = world_.bodies[m.body];
        if (((!asked.things || eye.matte) && body.display_referred) || (asked.casting && !casts(body))) return;
        if (self && (own_grain(*self, ray.along, m) || (m.body == self->body && m.at <= own))) return;
        const double o = seen_opacity(body, m, -ray.along, eye);
        if (!(o > 0) || (!asked.things && o < 1 && !body.casts_shadows)) return;
        met.push_back({m.at, body.order(), m.body, false, m, 0, 0, o});
        if (o >= 1) reach = end = std::min(end, m.at + near_to(met.back(), ray, false));
      });
      if (asked.things && !asked.casting) put_cards(ray, end, !asked.seen || out.turned, met);
      else std::sort(met.begin(), met.end(), [](const Met& a, const Met& b) { return a.at < b.at; });
    }
    for (const Met& m : met) {
      double opacity;
      if (!shown(m, ray, -ray.along, eye, out.spot, opacity, out.display) || (eye.matte && out.display) || (opacity < 1 && !(next().a < opacity))) continue;
      out.any = true, out.met = m;
      break;
    }
    const double upto = std::min(out.any ? out.met.at : kFar, ahead_ ? ahead_->at : kFar);
    out.legs.push_back({ray, upto, clears.start < 0 && eye.only < 0, out.left, glint});
    out.left = out.left * within(clears, ray, upto);
    if (out.any || !ahead_) return;
    if (const double on = goes_on(n, largest(out.left)); on < 1) out.left = next().a < on ? out.left / on : Vec{};
    if (!(largest(out.left) > 0)) return;
    face = *ahead_;
  }
}

Vec Stage::lamps_by_themselves(const Spot& s, const Ray& ray, const Eye& eye, const Point& point, std::uint32_t pair) const {
  Vec out;
  for (std::size_t k = 0; k < in_way_.size(); ++k) {
    const Lamp& lamp = world_.lamps[k];
    if (in_way_[k].empty() || std::ranges::none_of(in_way_[k], [](char c) { return c; }) || !s.lit_by(lamp)) continue;
    Track t;
    track(ray, nullptr, eye, {.from = &s, .lamp = int(k)}, point, pair + 64 * std::uint32_t(k + 1), t);
    Vec on{1, 1, 1};
    for (const Track::Leg& leg : t.legs) {
      out += on * leg.glint;
      if (world_.air.empty() || !leg.airy) continue;
      Air here(world_.air, leg.ray);
      here.to(std::min(leg.length, world_.camera.far));
      on = on * Hazed(here, 1 / world_.camera.exposure(), world_.primaries).leaves;
    }
  }
  return out;
}

double Stage::own_glow(const Track& t, const Spot* from) const {
  double out = 1;
  if (t.met.card || !lamps_[t.met.of] || t.asked < 0 || (!from && !t.turned)) return out;  // the camera sees it whole, through glass too
  const std::uint32_t by = glasses_[std::size_t(t.asked)].mover.body;
  for (const Lamp& l : world_.lamps) {
    if (l.kind != Lamp::Kind::Ball || !(l.radius > 0) || !l.holds(t.met.of)) continue;
    const bool none = (from && !from->lit_by(l)) || std::ranges::any_of(t.mirrors, [&](std::uint32_t g) { return !l.lights.body(glasses_[g].mover.body); });
    if (!none && !from && !l.lights.body(by)) continue;  // it wasn't asked for there
    const Vec to = l.middle - t.asked_at, beside = cross(to, t.way);
    if (dot(to, to) <= l.radius * l.radius || (dot(to, t.way) > 0 && dot(beside, beside) <= l.radius * l.radius)) out *= 1 - (none ? 1 : l.cone(t.asked_at));
  }
  return out;
}

Vec Stage::glows(const Track& t, const Vec& thrown) const {
  if (t.met.card || lamps_[t.met.of]) return {1, 1, 1};
  return thrown * (1 - t.dulled) + Vec{1, 1, 1} * (world_.bodies[t.met.of].lights_others * t.dulled);
}

Vec Stage::beyond(const Track& t, bool seen) const {
  if (seen && !t.turned) {
    if (world_.behind.empty()) return lit_in(world_.primaries, world_.background) / world_.camera.exposure();
    Vec light;
    for (const Sky::Pictured& p : world_.behind) light += p.lights(t.way);
    return light;
  }
  const Sky& sky = world_.sky_mirrored ? *world_.sky_mirrored : world_.sky;
  if (world_.all_light) return sky.from(t.way);
  return sky.from(t.way) + (world_.fill_mirrored ? *world_.fill_mirrored : world_.fill.radiance);
}

/// Of even light that meets a clear body by itself, the share that never comes out of it: by ways that end evenly over its faces from
/// without, each side of a sheet's as often, but for those that meet it sooner.
Vec Stage::kept_of(std::uint32_t g, std::uint32_t store) const {
  const Glass& glass = glasses_[g];
  if (glass.sheet ? glass.through == Vec{1, 1, 1} : glass.takes == Vec{}) return {};
  const Body& body = world_.bodies[glass.mover.body];
  std::vector<double> upto;
  double area = 0;
  const auto corners = [&](std::size_t t) {
    const auto& c = body.shape->triangles[t];
    return std::array{body.place.point(body.shape->points[c[0]]), body.place.point(body.shape->points[c[1]]), body.place.point(body.shape->points[c[2]])};
  };
  for (std::size_t t = 0; t < body.shape->triangles.size(); ++t) {
    const auto [a, b, c] = corners(t);
    upto.push_back(area += length(cross(b - a, c - a)));
  }
  if (!(area > 0)) return {};  // pressed to a line, nothing meets it
  const double off = 2 * length(glass.mover.high - glass.mover.low);
  constexpr std::uint32_t kMany = 1 << 12;
  Vec all;
  std::uint32_t met = 0;
  Eye eye{};
  eye.only = int(g);
  for (std::uint32_t k = 0; k < kMany; ++k) {
    const Point point(mix(mix(g) + store), k);
    const Pair which = point.pair(0), place = point.pair(1), way = point.pair(2);
    const std::size_t t = std::min(std::size_t(std::upper_bound(upto.begin(), upto.end(), which.a * area) - upto.begin()), upto.size() - 1);
    const auto [a, b, c] = corners(t);
    const Vec n = cross(b - a, c - a);
    if (!(dot(n, n) > 0)) continue;
    // Its front, where it has one, as the place turns it.
    const double out = glass.sheet ? which.b < 0.5 ? 1 : -1 : glass.side * (body.place.determinant() < 0 ? -1 : 1), root = std::sqrt(place.a);
    const Vec at = a * (1 - root) + b * (root * (1 - place.b)) + c * (root * place.b), to = about(unit(n) * out, std::sqrt(1 - way.a), way.b);
    const Ray ray{at + to * off, -to};
    Faces f;
    faces(ray, std::numeric_limits<double>::infinity(), eye, f);
    if (f.all.empty() || f.all[0].at < off * (1 - 1e-6)) continue;
    Track there;
    track(ray, f.first(), eye, {.things = false, .lamps = false}, point, 3, there);
    all += there.left, ++met;
  }
  if (!met) throw std::runtime_error(body.name + ": a clear body that no light from without meets");
  // Not held to 0 and 1 here: what chance adds to one it takes from another.
  return Vec{1, 1, 1} - all / met;
}

void Stage::throw_light(int threads) {
  constexpr double kFar = std::numeric_limits<double>::infinity();
  // At what the ways are aimed: a ball about each clear body, the oftener the more of the lamp's light may meet it.
  struct Aim {
    Vec middle;
    double radius, share;
  };
  struct From {
    const Lamp* lamp;
    std::vector<Aim> at;
    double much = 0;
    std::uint32_t ways = 0;  // of each store
  };
  std::vector<From> from;
  double all = 0;
  Vec low = still_->low(), high = still_->high();
  const auto grow = [&](const Mover& m) {
    low = {std::min(low.x, m.low.x), std::min(low.y, m.low.y), std::min(low.z, m.low.z)}, high = {std::max(high.x, m.high.x), std::max(high.y, m.high.y), std::max(high.z, m.high.z)};
  };
  for (const Mover& m : movers_) grow(m);
  for (const Glass& g : glasses_) grow(g.mover);
  for (std::size_t k = 0; k < world_.lamps.size(); ++k) {
    const Lamp& l = world_.lamps[k];
    From f{.lamp = &l};
    double shares = 0;
    for (std::size_t g = 0; g < glasses_.size(); ++g) {
      if (!in_way_[k].empty() && !in_way_[k][g]) continue;
      const Mover& m = glasses_[g].mover;
      Aim a{(m.low + m.high) * 0.5, length(m.high - m.low) / 2 * (1 + 1e-9), 0};
      const Vec to = a.middle - l.middle;
      a.share = l.kind == Lamp::Kind::Sun ? l.lux * kPi * a.radius * a.radius : l.lumens * std::min(1.0, a.radius * a.radius / (4 * dot(to, to))) * (l.kind == Lamp::Kind::Ball ? std::max(l.cone(a.middle), 0.1) : 1);
      if (a.share > 0) shares += a.share, f.at.push_back(a);
    }
    for (Aim& a : f.at) a.share /= shares;
    f.much = shares * luminance(l.color, world_.primaries) * l.diffuse;
    if (f.much > 0) all += f.much, from.push_back(std::move(f));
  }
  if (from.empty() || !world_.thrown.many) return;
  for (From& f : from) f.ways = std::uint32_t(std::ceil(double(sparing ? std::min(world_.thrown.many, std::size_t(sparing) * 256) : world_.thrown.many) * f.much / all / kStores));

  const auto throws = [&](const From& f, std::uint32_t store, std::uint32_t j, std::vector<Landed::One>& landed) {
    const Lamp& l = *f.lamp;
    const std::size_t of_lamp = std::size_t(&l - world_.lamps.data());
    const Point point(mix(mix(world_.thrown.seed ^ 0xC1EA) + of_lamp * kStores + store), j);
    const Pair which = point.pair(0), a = point.pair(1), b = point.pair(2);
    std::size_t n = 0;
    double u = which.a;
    while (n + 1 < f.at.size() && u >= f.at[n].share) u -= f.at[n++].share;
    // Where it leaves the lamp and by which way, and its light over how densely such ways are chosen for all the balls together.
    Ray ray;
    double much = 0;
    if (l.kind == Lamp::Kind::Sun) {
      const Shining::Way w = Shining(l, f.at[n].middle).toward(b);
      const Frame across(w.to);
      const double r = std::sqrt(a.a) * f.at[n].radius, turn = 2 * kPi * a.b;
      const Vec at = f.at[n].middle + across.x * (r * std::cos(turn)) + across.y * (r * std::sin(turn));
      double dense = 0;
      for (const Aim& aim : f.at) {
        const Vec off = across.in(at - aim.middle);
        if (off.x * off.x + off.y * off.y <= aim.radius * aim.radius) dense += aim.share / (kPi * aim.radius * aim.radius);
      }
      ray = {at + w.to * (length(high - low) + f.at[n].radius), -w.to}, much = w.light / dense;
    } else {
      Vec at = l.middle, square;
      double per = 0;  // of its light, for each unit of solid angle of a way square to where it leaves
      if (l.kind == Lamp::Kind::Panel) at += l.right * (a.a - 0.5) + l.up * (a.b - 0.5), square = l.way, per = l.lumens / (kPi * (l.two_sided ? 2 : 1));
      else if (l.radius > 0) square = about({0, 0, 1}, 1 - 2 * a.a, a.b), at += square * (l.radius * (1 + 1e-12)), per = l.lumens / kPi;
      else per = l.lumens / (4 * kPi);
      struct Cone {
        Vec to;
        double less;  // one less the cosine of its half angle
      };
      const auto cone = [&](const Aim& aim) -> Cone {
        const Vec to = aim.middle - at;
        const double d = length(to), sine = aim.radius / d;
        if (!(d > aim.radius)) return {{0, 0, 1}, 2};
        return {to / d, sine * sine / (1 + std::sqrt((1 - sine) * (1 + sine)))};
      };
      const Cone own = cone(f.at[n]);
      const Vec way = about(own.to, 1 - own.less * b.a, b.b);
      double dense = 0;
      for (const Aim& aim : f.at)
        if (const Cone c = cone(aim); &aim == &f.at[n] || 1 - dot(c.to, way) <= c.less) dense += aim.share / (2 * kPi * c.less);
      const double leans = square == Vec{} ? 1 : l.two_sided ? std::fabs(dot(square, way)) : dot(square, way);
      ray = {at, way}, much = per * std::max(leans, 0.0) / dense;
    }
    if (!(much > 0)) return;
    Vec flux = l.color * (much / f.ways);
    Eye eye{};
    Draws next(point, 3);
    // A body that fades is there for this light as often as it is for any, and what lands is met by those alone for whom the same are there.
    for (const Glass& g : glasses_)
      if (g.fades >= 0) {
        const bool there = next().a < g.opacity;
        flux = flux / (there ? g.opacity : 1 - g.opacity);
        if (!there) eye.there = std::uint16_t(eye.there & ~(1u << g.fades));
      }
    const std::vector<char>* const but = in_way_[of_lamp].empty() ? nullptr : &in_way_[of_lamp];
    const double began = largest(flux);
    bool thrown = false;
    std::vector<Meeting> met;
    for (int turn = 0;; ++turn) {
      Faces clears;
      faces(ray, kFar, eye, clears, but);
      const Face* const ahead_ = clears.first();
      if (!thrown && !ahead_) return;  // straight from the lamp, which each place asks for itself
      double end = ahead_ ? touching(*ahead_, ray) : kFar;
      met.clear();
      ++rays();
      const auto stands = [&](std::uint32_t b) { return l.casts_shadows && world_.bodies[b].casts_shadows && !l.holds(b) && l.casts.body(b); };
      walk(ray, end, [&](const Meeting& m, double& reach) {
        const Body& body = world_.bodies[m.body];
        if (body.display_referred) return;
        met.push_back(m);
        if (stands(m.body) && opacity(body, m) >= 1) reach = end = std::min(end, m.at * (1 + kSame));
      });
      std::sort(met.begin(), met.end(), [](const Meeting& a, const Meeting& b) { return a.at < b.at; });
      const auto left_at = [&](double at) {
        Vec left = within(clears, ray, std::min(at, ahead_ ? ahead_->at : kFar));
        const std::vector<Density>* mists = mists_.empty() || clears.start >= 0 ? nullptr : thrown ? &lighting_ : &mists_[of_lamp];
        if (mists && !mists->empty()) {
          Air air(*mists, ray);
          air.to(std::min(at, 1e300));
          left = left * air.through();
        }
        return left;
      };
      const auto lands = [&](double at, const Vec& p, std::uint32_t on) {
        const Vec here = flux * left_at(at) / (clears.start < 0 ? 1 : std::pow(glasses_[std::size_t(clears.start)].index, 2)), way = -ray.along;
        const auto f3 = [](const Vec& v) { return std::array<float, 3>{float(v.x), float(v.y), float(v.z)}; };
        landed.push_back({f3(p), f3(way), f3(here), on, std::uint16_t(of_lamp), eye.there});
      };
      bool stops = false;
      double upto = end;
      for (const Meeting& m : met) {
        const Body& body = world_.bodies[m.body];
        const double o = opacity(body, m);
        if (!(o > 0)) continue;
        if (thrown && l.lights.body(m.body)) lands(m.at, m.cutter >= 0 ? m.on : on(body, m).p, m.body);
        if (stands(m.body) && (o >= 1 || next().a < o)) {
          stops = true, upto = m.at;
          break;
        }
      }
      if (thrown && !world_.cards.empty()) {
        std::vector<Met> cards;
        put_cards(ray, std::min(upto, 1e300), false, cards);
        for (const Met& c : cards)
          if (!world_.cards[c.of].display_referred && l.lights.card(c.of)) lands(c.at, ray.from + ray.along * c.at, c.of | kCard);
      }
      if (stops || !ahead_) return;
      flux = flux * left_at(ahead_->at);
      const Vec v = -ray.along, p = ray.from + ray.along * ahead_->at;
      if (!thrown && l.kind == Lamp::Kind::Ball && !turn) flux = flux * l.cone(p);
      const auto [g, s] = normals(*ahead_, v);
      // The first face after the lamp is the last before it for who looks from the other end, and as wide.
      const Turned t = turned(*ahead_, g, s, v, thrown ? 0 : kNarrowest, true, false, next, nullptr);
      if (t.back && !l.lights.body(ahead_->surface.body)) return;  // it mirrors nothing of a lamp that isn't for it
      thrown = thrown || !t.straight, flux = flux * t.left;
      if (const double on = goes_on(turn, largest(flux) / began); on < 1) {
        if (!(next().a < on)) return;
        flux = flux / on;
      }
      if (!(largest(flux) > 0)) return;
      const double off = kOff * (1 + largest(p));
      ray = {p + g * (t.back ? off : -off), t.to};
    }
  };
  landed_.resize(kStores);
  std::atomic<std::uint32_t> next = 0;
  std::vector<std::jthread> pool;
  for (int t = 0; t < std::min(threads, int(kStores)); ++t)
    pool.emplace_back([&] {
      for (std::uint32_t store; (store = next++) < kStores;) {
        std::vector<Landed::One> landed;
        for (const From& f : from)
          for (std::uint32_t j = 0; j < f.ways; ++j) throws(f, store, j, landed);
        landed_[store] = Landed(std::move(landed), 1);
      }
    });
}

Vec Stage::thrown_on(const Spot& s) const {
  if (s.round() || !(largest(s.matte) > 0)) return {};
  const Camera& cam = world_.camera;
  const double radius = world_.thrown.radius * cam.pixel * cam.height * (cam.perspective ? length(s.at - s.eye.at) : 1);
  const std::uint32_t on = s.card != ~0u ? s.card | kCard : s.body;
  std::uint16_t fading = 0;
  for (const Glass& g : glasses_)
    if (g.fades >= 0) fading = std::uint16_t(fading | 1u << g.fades);
  Vec all;
  landed_[s.eye.store].near(s.at, radius, [&](const Landed::One& one, double) {
    if (one.on != on || ((one.there ^ s.eye.there) & fading)) return;
    const Lamp& lamp = world_.lamps[one.lamp];
    const Vec from{one.way[0], one.way[1], one.way[2]}, off = Vec{one.at[0], one.at[1], one.at[2]} - s.at;
    const double falls = dot(from, s.g), faces = dot(from, s.frame.z);
    // On the same side of it, and not round a corner.
    if (!(falls > 0) || !(faces > 0) || !(std::fabs(dot(off, s.g)) <= 0.2 * radius + 3e-7 * (1 + largest(s.at)))) return;
    all += Vec{one.much[0], one.much[1], one.much[2]} * (lamp.diffuse * (faces / falls));
  });
  return s.matte * all * (1 / (kPi * kPi * radius * radius));
}

Vec Stage::shade(const Spot& s, const Point& point, std::uint32_t k, const Search& search, int steps) const {
  Vec out;
  if (s.alone) return out;
  // Pairs that nothing else at the point uses.
  const auto own = [](std::uint32_t pair) { return pair < 1u << 16 ? (pair + 64) << 10 : std::uint32_t(mix(pair)) & ~7u; };
  if (s.through) out += shade(behind(s), point, own(k) | 1u, {}, steps);
  if (s.inside)
    for (std::uint32_t j = 0; j < search.ways; ++j)
      if (const auto y = wandered(s, point.part(j, search.ways), own(k + 1) | 1u)) out += shade(*y, point.part(j, search.ways), own(k + 2) | 1u, {}, steps) / search.ways;
  if (s.through || s.inside) k += 3;
  const std::uint32_t even_pair = k++, mirrored_pair = k++;
  if (!world_.lamps.empty()) {
    const Vec way = s.toward_lamps(point.pair(mirrored_pair, 0, search.ways));
    const double density = s.density_lamps(way);
    for (const Lamp& lamp : world_.lamps) out += lamp_light(s, lamp, point.pair(k++), way, density);
    if (!landed_.empty()) out += thrown_on(s);
  }
  const bool all = world_.all_light, open_air = skylit_ || filled_ || all || !(glasses_.empty() || world_.lamps.empty()), others = steps > 0 || all;
  if (!open_air && !others) return out;

  // The sky and the fill come from every side: one direction for the matte part and one for the mirrored part.
  // Of the fill and of what surfaces send on the even part's answer is found by itself.
  const Vec fill = world_.fill.radiance, fill_mirrored = world_.fill_mirrored ? *world_.fill_mirrored : fill;
  std::optional<Fill::Sent> sent_there;
  if (!all && !world_.fill.places.empty()) sent_there = world_.fill.sent(s.at);
  const Filled from_all = filled(s, mix(bits_of(point.pair(even_pair))));
  out += s.matte * from_all.even * s.shaded;
  const Sky& sky_mirrored = world_.sky_mirrored ? *world_.sky_mirrored : world_.sky;
  const bool odd = s.odd();
  if (others && !glowing_.empty()) {
    const Pair pick = point.pair(k++), place = point.pair(k++);
    Vec l, sent, mirrored, dull;
    if (double by; aim(s, pick, place, l, sent, by, dull, mirrored)) {
      const double even = s.density_dull(l), lobe = s.density_mirrored(l);
      Vec takes = mirrored * (odd ? share(even, lobe) * share(by, even) + share(lobe, even) * share(by, lobe) : share(by, lobe));
      if (all && largest(dull) > 0) takes += s.round() ? s.dull(l) * dull * share(by, even) : s.matte * dull * (even * share(by, even));
      out += takes * sent * s.shaded;
    }
  }
  const Vec one{1, 1, 1};
  const auto arrives = [&](const Vec& l, double density, const Vec& gloss, std::uint32_t pair, std::uint32_t j, std::uint32_t of) {
    if (all) return gathered(s, l, density, gloss, point.part(j, of), own(pair)) * s.shaded;
    const Vec straight = s.frame.out(l), sent = sent_there && (s.round() || world_.fill.rule == Fill::Rule::First) ? Fill::along(*sent_there, straight) : Vec{}, rest = one - gloss;
    // What of the light that is sent on comes to what mirrors, where `left` of the way's is left: to each part by its own width and normal,
    // and to a cloth what a matte part gets.
    const auto sent_to_gloss = [&](const Vec& left) {
      if (!sent_there || s.round() || world_.fill.rule == Fill::Rule::First) return sent * left;
      Vec parts, gets;
      s.each_mirrored(l, [&](double, double alpha, const Vec& part, const Vec* n) {
        parts += part, gets += part * (n ? Fill::along(*sent_there, straight, s.frame.out(*n), alpha) * from_all.opened * left : from_all.even - from_all.stated);
      });
      const auto over = [](double a, double b) { return b > 0 ? a / b : 0; };
      return Vec{over(gets.x, parts.x), over(gets.y, parts.y), over(gets.z, parts.z)};
    };
    // What a matte way brings: of the fill a flat surface's even part has its answer by itself.
    const auto dull = [&](const Around& a, const Vec& to) { return world_.sky.from(to) * a.sky + (s.round() ? (fill + sent) * a.fill : Vec{}); };
    if (uncast_ && largest(rest) > 0) {  // a matte way and a mirrored one may not go the same way
      const Around m = around(s, s.way(l), false, true);
      const Vec even = dull(m, m.to ? *m.to : straight) * s.shaded;
      if (!(largest(gloss) > 0)) return even;
      const Around g = around(s, s.way(l), !world_.lamps.empty());
      return even * rest + (sky_mirrored.from(g.to ? *g.to : straight) * g.sky + fill_mirrored * g.fill + sent_to_gloss(g.fill)) * gloss * s.shaded + g.glint * gloss;
    }
    const Around a = around(s, s.way(l), largest(gloss) > 0 && !world_.lamps.empty());
    const Vec to = a.to ? *a.to : straight, even = dull(a, to);
    if (!world_.sky_mirrored && !filled_) return even * s.shaded + a.glint * gloss;
    return (even + (sky_mirrored.from(to) * a.sky + fill_mirrored * a.fill + sent_to_gloss(a.fill) - even) * gloss) * s.shaded + a.glint * gloss;
  };
  const std::uint32_t mirrored = search.mirrored ? search.mirrored : search.ways;
  const auto arrives_mirrored = [&](const Vec& l, double density, std::uint32_t pair, std::uint32_t j) {
    const std::uint32_t of = pair == mirrored_pair ? mirrored : search.ways;
    if (!others || all) return arrives(l, density, one, pair, j, of);
    Vec met, out = s.frame.out(l);
    const Vec through = neighbours(s, l, density, point.part(j, of), own(pair), steps - 1, met, out);
    return (met + (sky_mirrored.from(out) + fill_mirrored) * through) * s.shaded;
  };
  Vec before, before_mirrored;
  for (std::uint32_t j = 0; j < std::max(search.ways, mirrored); ++j) {
    Vec found, seen;
    if (j < search.ways && ((s.dulls() && open_air) || odd)) {
      double density = 1;
      Pair p = point.pair(even_pair, j, search.ways);
      if (search.bend) p = (*search.bend)(p, density);
      const Vec even = s.toward_dull(p);
      const double by_even = s.density_dull(even);
      const Vec sent = odd ? s.mirrored(even) * (kPi / even.z * share(even.z / kPi, s.density_mirrored(even))) : Vec{};
      const Vec dull = s.round() ? s.dull(even) / by_even : s.matte;
      Vec light;
      const auto part = [](double of, double all_of) { return all_of != 0 ? of / all_of : 0; };
      const Vec both = dull + sent, gloss{part(sent.x, both.x), part(sent.y, both.y), part(sent.z, both.z)};
      if (!others || all) light = both * arrives(even, by_even, gloss, even_pair, j, search.ways);
      else {
        if (open_air) light = dull * arrives(even, by_even, {}, even_pair, j, search.ways);
        if (largest(sent) > 0) light += sent * arrives_mirrored(even, by_even, even_pair, j);
      }
      found += light / density;
      if (search.learnt) search.learnt->take(p, luminance(light) / std::sqrt(density));
    }
    double bent = 1;
    Pair p = point.pair(mirrored_pair, j, mirrored);
    if (search.bend_mirrored) p = (*search.bend_mirrored)(p, bent);
    const Vec way = j < mirrored ? s.toward_mirrored(p) : Vec{};
    if (j < mirrored && s.takes(way)) {
      const double density = s.density_mirrored(way);
      const Vec sent = density > 0 ? s.mirrored(way) * ((odd ? share(density, std::max(way.z, 0.0) / kPi) : 1) / density) : Vec{};
      if (largest(sent) > 0) seen = sent * arrives_mirrored(way, density, mirrored_pair, j) / bent;
      if (search.learnt_mirrored) search.learnt_mirrored->take(p, luminance(seen) * std::sqrt(bent));
    }
    if (mirrored != search.ways) out += found / search.ways + seen / mirrored;
    else found += seen, out += found / search.ways;
    if (search.parted && j == 1) *search.parted += std::pow(luminance(found - before) / 2 * world_.camera.exposure(), 2);
    if (search.parts && j == 1) {
      search.parts->mirrored += std::pow(luminance(seen - before_mirrored) / 2 * world_.camera.exposure(), 2);
      search.parts->even += std::pow(luminance((found - seen) - (before - before_mirrored)) / 2 * world_.camera.exposure(), 2);
    }
    before = found, before_mirrored = seen;
  }
  return out;
}

double Stage::seen_opacity(const Body& body, const Meeting& m, const Vec& v, const Eye& eye) const {
  const double o = opacity(body, m);
  if (wears(body, m) && body.written->painted()) return o > 0 && !eye.in_mirror ? o * std::clamp(painted(m, v, eye).opacity, 0.0, 1.0) : o;
  if (wears(body, m)) return o > 0 ? o * std::clamp(body.written->at(told(body, m, on(body, m), v, eye)).opacity, 0.0, 1.0) : 0;
  const auto hole = [&](const SurfaceImage& i) { return i.kind == SurfaceImage::Kind::Cut && read(*body.shape, i, m)[3] < body.cut; };
  if (body.lines && o == 0 && std::any_of(body.images.begin(), body.images.end(), hole)) return 0;  // no surface, and no lines on it
  return !body.lines || m.cutter >= 0 || o >= body.fade ? o : o + (body.fade - o) * inked(body, m, eye);
}

double Stage::inked(const Body& body, const Meeting& m, const Eye& eye) const {
  const SurfaceLines& lines = *body.lines;
  const Shape& shape = *body.shape;
  const auto& corner = shape.triangles[m.triangle->index];
  const auto &pa = shape.places[corner[0]], &pb = shape.places[corner[1]], &pc = shape.places[corner[2]];
  const auto along = [&](std::size_t k) { return pa[k] * (1 - m.b - m.c) + pb[k] * m.b + pc[k] * m.c; };
  const std::array place{along(0), along(1)};
  const auto moves = shape.formula->moves(place[0], place[1]);
  const Vec to = body.place.point(moves[0]) - eye.at;
  // How the place in the picture, in its heights, changes with u and with v.
  const double depth = world_.camera.perspective ? -dot(to, eye.z) : 1, x = dot(to, eye.x) / depth, y = dot(to, eye.y) / depth;
  std::array<std::array<double, 2>, 2> by{};
  for (std::size_t k = 0; k < 2; ++k) {
    const Vec d = body.place.direction(moves[1 + k]);
    const double nearer = world_.camera.perspective ? dot(d, eye.z) : 0, size = depth * world_.camera.height;
    by[k] = {(dot(d, eye.x) + x * nearer) / size, (dot(d, eye.y) + y * nearer) / size};
  }
  const double area = std::fabs(by[0][0] * by[1][1] - by[0][1] * by[1][0]);
  double clear = 1;
  for (std::size_t k = 0; k < 2; ++k) {
    if (!lines.count[k]) continue;
    const double low = shape.domain[2 * k], own = shape.domain[2 * k + 1] - low, counted = k ? 1 : lines.to - lines.from;
    const double at = (k ? 0 : lines.from) + (place[k] - low) / own * counted;
    const double many = lines.count[k] - 1.0, nearest = many > 0 ? std::clamp(std::round(at * many), 0.0, many) / many : 0;
    // A step across the picture that changes `at` the fastest changes it so much.
    const double fast = std::hypot(by[1 - k][0], by[1 - k][1]) * std::fabs(counted / own);
    if (!(std::fabs(at - nearest) * area <= lines.width / 2 * fast)) continue;
    // Lines that lie close together in the picture fade before they would run into each other.
    double here = 1;
    if (many > 0) {
      const double t = std::clamp((area / (many * fast * std::max(lines.width, lines.pixel)) - 2) / 4, 0.0, 1.0);
      here = t * t * (3 - 2 * t);
    }
    if (here > 0) clear *= 1 - here;
  }
  return (1 - clear) * lines.opacity;
}

Stage::On Stage::on(const Body& body, const Meeting& hit) const {
  if (hit.cutter >= 0) return {.p = hit.on, .g = hit.normal, .n = hit.normal, .own = body.place.inverse().point(hit.on)};
  const Shape& shape = *body.shape;
  const auto& corner = shape.triangles[hit.triangle->index];
  const auto mixed = [&](const auto& of) { return of[corner[0]] * (1 - hit.b - hit.c) + of[corner[1]] * hit.b + of[corner[2]] * hit.c; };
  On o{.own = mixed(shape.points)};
  Vec g = cross(shape.points[corner[1]] - shape.points[corner[0]], shape.points[corner[2]] - shape.points[corner[0]]), n = g;
  if (shape.formula) {
    const auto &a = shape.places[corner[0]], &b = shape.places[corner[1]], &c = shape.places[corner[2]];
    const auto along = [&](std::size_t k) { return a[k] * (1 - hit.b - hit.c) + b[k] * hit.b + c[k] * hit.c; };
    o.place = {along(0), along(1)};
    const Formula::At at = shape.formula->at(o.place[0], o.place[1]);
    if (finite(at.point) && finite(at.normal)) o.own = at.point, g = at.normal, n = at.lit_by(), o.value = at.value;
  } else {
    if (!shape.normals.empty())
      if (const Vec m = mixed(shape.normals); dot(m, m) > 0) n = m;
    if (!shape.values.empty()) o.value = mixed(shape.values);
  }
  o.p = body.place.point(o.own), o.g = unit(body.place.normal(g)), o.n = unit(body.place.normal(n));
  if (shape.formula && dot(o.n, o.g) < 0) o.n = -o.n;  // a body stretched may turn one past the other
  return o;
}

namespace {
/// The way in which u grows at a place of a triangle, in the body's own space, and on whose side of it v does, 1 or -1 seen from the
/// front; 0 where nothing says. A mesh without tangents has each triangle's own, of its first (u, v).
std::pair<Vec, double> way_of_u(const Shape& s, const std::array<std::uint32_t, 3>& corner, double b, double c) {
  if (!s.tangents.empty()) {
    const auto mixed = [&](const auto& of) { return of[corner[0]] * (1 - b - c) + of[corner[1]] * b + of[corner[2]] * c; };
    return {mixed(s.tangents), mixed(s.turns) < 0 ? -1 : 1};
  }
  const auto& uv = s.uvs[0];
  if (uv.empty()) return {};
  const auto &p = uv[corner[0]], &q = uv[corner[1]], &r = uv[corner[2]];
  const double du = q[0] - p[0], dv = q[1] - p[1], eu = r[0] - p[0], ev = r[1] - p[1], turns = du * ev - dv * eu;
  if (!(turns != 0)) return {};
  const Vec along = ((s.points[corner[1]] - s.points[corner[0]]) * ev - (s.points[corner[2]] - s.points[corner[0]]) * dv) * std::copysign(1.0, turns);
  if (!(dot(along, along) > 0)) return {};
  return {unit(along), std::copysign(1.0, turns)};
}
}  // namespace

Told Stage::told(const Body& body, const Meeting& hit, const On& o, const Vec& v, const Eye& eye) const {
  const Shape& shape = *body.shape;
  const Camera& camera = world_.camera;
  const double side = dot(o.g, v) < 0 ? -1 : 1;
  Told t{.at = o.p, .own = o.own, .normal = o.n * side, .flat = o.g * side, .to_eye = v, .front = side > 0, .value = shape.values.empty() ? 0 : o.value, .base = body.color};
  // Where the lines of sight a step to the right and below meet the plane through the place square to g.
  const Vec to = o.p - eye.at;
  const double depth = -dot(to, eye.z);
  t.frame = camera.height * (!camera.perspective ? 1 : eye.in_mirror ? length(to) : depth);
  const double finer = camera.height * camera.pixel / Told::kFiner;
  const auto beside = [&](const Vec& step) {
    Vec from = eye.at, along = -eye.z;
    if (camera.perspective) along = unit(to / depth + step * finer);
    else from = o.p + eye.z * depth + step * finer;
    double sine = dot(along, o.g);
    if (std::fabs(sine) < 1e-4) sine = std::copysign(1e-4, sine);
    return from + along * (dot(o.p - from, o.g) / sine) - o.p;
  };
  t.at_x = beside(eye.x), t.at_y = beside(-eye.y);
  const Place into = body.place.inverse();
  t.own_x = into.direction(t.at_x), t.own_y = into.direction(t.at_y);
  if (hit.cutter >= 0) {  // what is told of a mesh is 0 there, and its colour white
    t.cut = true, t.inside_given = body.cut_stated || body.matter;
    if (t.inside_given) t.base = body.cut_color;
    if (body.skin) t.depth = body.skin->far(body.rest.point(t.own));
    if (body.matter && wears(body, hit)) {
      const Answered inside = body.matter->at(t);
      t.base = inside.base, t.below = inside.light;
    } else t.below = body.inside_light;
    return t;
  }
  const auto& corner = shape.triangles[hit.triangle->index];
  // How far the corners' shares, or a formula's parameters, go with such a step of the place.
  Vec e1, e2;
  if (shape.formula) {
    const auto moves = shape.formula->moves(o.place[0], o.place[1]);
    e1 = moves[1], e2 = moves[2];
  } else e1 = shape.points[corner[1]] - shape.points[corner[0]], e2 = shape.points[corner[2]] - shape.points[corner[0]];
  const double a = dot(e1, e1), b = dot(e1, e2), c = dot(e2, e2), det = a * c - b * b;
  const auto shares = [&](const Vec& d) -> std::array<double, 2> {
    if (!(det > 1e-24 * a * c)) return {};
    const double x = dot(d, e1), y = dot(d, e2);
    return {(c * x - b * y) / det, (a * y - b * x) / det};
  };
  const auto dx = shares(t.own_x), dy = shares(t.own_y);
  const auto turned = [&](const std::array<double, 2>& d) {
    if (!shape.formula) {
      if (shape.normals.empty()) return Vec{};
      const Vec m = shape.normals[corner[0]] * (1 - hit.b - hit.c) + shape.normals[corner[1]] * hit.b + shape.normals[corner[2]] * hit.c;
      const Vec more = (shape.normals[corner[1]] - shape.normals[corner[0]]) * d[0] + (shape.normals[corner[2]] - shape.normals[corner[0]]) * d[1];
      const Vec w = body.place.normal(m), change = body.place.normal(more);  // of w / |w|, to first order
      if (!(dot(w, w) > 0)) return Vec{};
      const Vec one = unit(w);
      return (change - one * dot(one, change)) / length(w) * side;
    }
    const Formula::At there = shape.formula->at(o.place[0] + d[0], o.place[1] + d[1]);
    if (!finite(there.normal)) return Vec{};
    const Vec n = unit(body.place.normal(there.lit_by()));
    return ((dot(n, body.place.normal(there.normal)) < 0 ? -n : n) - o.n) * side;
  };
  t.normal_x = turned(dx), t.normal_y = turned(dy);
  for (std::size_t set = 0; set < 2; ++set) {
    if (shape.formula) {
      if (set) break;
      const auto& d = shape.domain;
      t.uv[0] = {(o.place[0] - d[0]) / (d[1] - d[0]), (o.place[1] - d[2]) / (d[3] - d[2])};
      t.uv_x[0] = {dx[0] / (d[1] - d[0]), dx[1] / (d[3] - d[2])}, t.uv_y[0] = {dy[0] / (d[1] - d[0]), dy[1] / (d[3] - d[2])};
      continue;
    }
    const auto& uvs = shape.uvs[set];
    if (uvs.empty()) continue;
    for (std::size_t k = 0; k < 2; ++k) {
      const double p = uvs[corner[0]][k], q = uvs[corner[1]][k] - p, r = uvs[corner[2]][k] - p;
      t.uv[set][k] = p + q * hit.b + r * hit.c, t.uv_x[set][k] = q * dx[0] + r * dx[1], t.uv_y[set][k] = q * dy[0] + r * dy[1];
    }
  }
  const auto mixed = [&](const auto& of) { return of[corner[0]] * (1 - hit.b - hit.c) + of[corner[1]] * hit.b + of[corner[2]] * hit.c; };
  if (!shape.colors.empty()) t.color = mixed(shape.colors);
  if (!shape.alphas.empty()) t.alpha = mixed(shape.alphas);
  if (!shape.formula)
    if (const auto [along, turn] = way_of_u(shape, corner, hit.b, hit.c); turn != 0) t.tangent = unit(body.place.direction(along)), t.hand = (turn < 0) != (body.place.determinant() < 0) ? -1 : 1;
  return t;
}

Stage::Spot Stage::spot(const Meeting& hit, const Vec& v, const Eye& eye) const {
  const Body& body = world_.bodies[hit.body];
  const Shape& shape = *body.shape;
  Spot s;
  const auto light = [&](const Vec& c) { return body.display_referred ? c : lit_in(world_.primaries, c); };
  if (hit.cutter >= 0 && !wears(body, hit)) {  // what a cutter left: the body's roughness and metalness, a colour and a glow of its own, and no more
    s.g = dot(hit.normal, v) < 0 ? -hit.normal : hit.normal;
    s.eye = eye, s.body = hit.body, s.at = hit.on + s.g * (1e-9 * (1 + largest(hit.on))), s.kept = lobes_[hit.body].get(), s.color = light(body.cut_color);
    const double metalness = std::clamp(body.metalness, 0.0, 1.0);
    s.roughness = std::clamp(body.roughness, 0.0, 1.0), s.white = body.specular;
    if (body.matter) {
      made_of(s, body.matter->at(told(body, hit, on(body, hit), v, eye)), s.g, v);
      return s;
    }
    if (!s.kept) s.own.emplace(std::clamp(body.roughness, 0.0, 1.0), *widths_);
    if (body.display_referred) s.color = held(s.color);
    else {
      const Vec e = light(body.cut_emission);
      s.emission = {std::max(e.x, 0.0), std::max(e.y, 0.0), std::max(e.z, 0.0)};
      made_of(s, s.g, v, metalness), goes_in(s, body, metalness);
    }
    return s;
  }
  const On o = on(body, hit);
  if (hit.cutter >= 0) {
    const double side = dot(o.g, v) < 0 ? -1 : 1;
    s.g = o.g * side, s.eye = eye, s.body = hit.body, s.at = o.p + s.g * (1e-9 * (1 + largest(o.p))), s.kept = lobes_[hit.body].get();
    if (body.written->painted()) {
      s.color = light(body.matter ? told(body, hit, o, v, eye).base : body.cut_color), s.white = 0, s.roughness = 1;
      s.own.emplace(1.0, *widths_);
      made_of(s, s.g, v, 0);
    } else {
      const Told t = told(body, hit, o, v, eye);
      Answered a = body.written->at(t);
      a.light += {std::max(t.below.x, 0.0), std::max(t.below.y, 0.0), std::max(t.below.z, 0.0)};
      s.white = body.specular, made_of(s, a, s.g, v);
    }
    return s;
  }
  const auto& corner = shape.triangles[hit.triangle->index];
  const auto mixed = [&](const auto& of) { return of[corner[0]] * (1 - hit.b - hit.c) + of[corner[1]] * hit.b + of[corner[2]] * hit.c; };
  Vec n = o.n, g = o.g;
  const Vec p = o.p;
  const double value = o.value;
  s.place = o.place;
  if (shape.formula) s.grain = edge(hit);
  // The surface's two ways square to `up`: in which its u grows, and on whose side its v does. False where u has no way there.
  const auto ways = [&](const Vec& up, Vec& along, Vec& beside) {
    double turn = 1;
    if (shape.formula) {
      const auto moves = shape.formula->moves(s.place[0], s.place[1]);
      const double du = shape.domain[1] - shape.domain[0], dv = shape.domain[3] - shape.domain[2];
      along = moves[1] * du, turn = du * dv < 0 ? -1 : 1;
    } else {
      std::tie(along, turn) = way_of_u(shape, corner, hit.b, hit.c);
      if (turn == 0) return false;
    }
    along = body.place.direction(along), along = along - up * dot(up, along);
    if (!(dot(along, along) > 0)) return false;
    along = unit(along);
    beside = cross(up, along) * ((turn < 0) != (body.place.determinant() < 0) ? -1.0 : 1.0);
    return true;
  };
  // Leant along the image's own two ways, as its place turns them, in the surface's u and v there.
  const auto leant = [&](const SurfaceImage& i, const Vec& n) {
    Vec along, up;
    if (!ways(n, along, up)) return n;
    const auto t = read(shape, i, hit);
    const double x = t[0] * i.strength / std::hypot(i.place[0], i.place[1]), y = t[1] * i.strength / std::hypot(i.place[2], i.place[3]);
    return unit(along * (x * i.place[0] + y * i.place[2]) + up * (x * i.place[1] + y * i.place[3]) + n * t[2]);
  };
  Vec coat_normal = n;  // as it is before a Normal image leans it
  for (const SurfaceImage& i : body.images) {
    if (i.kind == SurfaceImage::Kind::Normal) n = leant(i, n);
    if (i.kind == SurfaceImage::Kind::CoatNormal) coat_normal = leant(i, coat_normal);
  }
  Vec along, beside;
  const bool ways_known = (body.anisotropy > 0 || body.strand) && ways(n, along, beside);
  const double side = dot(g, v) < 0 ? -1 : 1;
  g = g * side, n = n * side, coat_normal = coat_normal * side;

  s.eye = eye, s.body = hit.body, s.at = p + g * (1e-9 * (1 + largest(p))), s.g = g, s.kept = lobes_[hit.body].get();
  if (body.written && body.written->painted()) {  // it has no matter, and is matte where light is handed on
    s.color = light(body.color), s.white = 0, s.roughness = 1;
    s.own.emplace(1.0, *widths_);
    made_of(s, n, v, 0);
    return s;
  }
  if (body.written) {
    s.white = body.specular;
    made_of(s, body.written->at(told(body, hit, o, v, eye)), n, v);
    return s;
  }
  s.color = body.palette ? body.palette->color(value, body.color) : shape.colors.empty() ? body.color : body.color * mixed(shape.colors);
  s.emission = body.emission;
  double metalness = body.metalness, drawn = std::clamp(body.anisotropy, 0.0, 1.0);
  s.roughness = std::clamp(body.roughness, 0.0, 1.0), s.white = body.specular;
  Layers over{.coat = body.coat, .coat_roughness = body.coat_roughness, .coat_normal = coat_normal, .sheen = body.sheen, .sheen_roughness = body.sheen_roughness};
  for (const SurfaceImage& i : body.images) {
    using Kind = SurfaceImage::Kind;
    if (i.kind == Kind::Cut || i.kind == Kind::Normal || i.kind == Kind::CoatNormal) continue;
    const auto t = read(shape, i, hit);
    if (i.kind == Kind::Color) s.color = s.color * Vec{t[0], t[1], t[2]};
    else if (i.kind == Kind::Emission) s.emission = s.emission * Vec{t[0], t[1], t[2]};
    else if (i.kind == Kind::Occlusion) s.shaded = 1 - i.strength * (1 - t[0]);
    else if (i.kind == Kind::Specular) s.white *= t[3];
    else if (i.kind == Kind::Sheen) over.sheen = over.sheen * Vec{t[0], t[1], t[2]}, over.sheen_roughness *= t[3];
    else if (i.kind == Kind::Coat) over.coat *= t[0], over.coat_roughness *= t[1];
    else if (i.kind == Kind::Anisotropy) {
      drawn *= t[2];
      if (const double p = 2 * t[0] - 1, q = 2 * t[1] - 1; ways_known && (p != 0 || q != 0)) {
        const double x = p / std::hypot(i.place[0], i.place[1]), y = q / std::hypot(i.place[2], i.place[3]);
        if (const Vec to = along * (x * i.place[0] + y * i.place[2]) + beside * (x * i.place[1] + y * i.place[3]); dot(to, to) > 0) {
          // The third way turns along with it, and stays on its side.
          const double handed = dot(cross(n, along), beside);
          along = unit(to), beside = cross(n, along) * handed;
        }
      }
    }
    else if (i.kind == Kind::MetalRoughness) s.own.emplace(std::clamp(body.roughness * t[1], 0.0, 1.0), *widths_), s.roughness = std::clamp(body.roughness * t[1], 0.0, 1.0), metalness *= t[2];
  }
  if (body.lines)
    if (const double ink = inked(body, hit, eye); ink > 0) {
      const double own = body.fade > 0 ? std::min(opacity(body, hit) / body.fade, 1.0) : 1;  // what of the surface is stated to be there
      s.color = (s.color * ((1 - ink) * own) + body.lines->color * ink) / (own + (1 - own) * ink);
    }
  // The matte part alone takes it as stated: brighter than white, or outside sRGB's primaries (made_of).
  s.color = light(s.color), s.emission = light(s.emission);
  if (body.display_referred) s.color = held(s.color);
  s.emission = {std::max(s.emission.x, 0.0), std::max(s.emission.y, 0.0), std::max(s.emission.z, 0.0)};
  if (body.display_referred) return s;
  if (body.strand) {
    s.front = side, s.frame = Frame(n);
    if (ways_known) s.frame.x = along, s.frame.y = cross(n, along);
    s.v = s.frame.in(v), s.nv = std::max(s.v.z, kLeastFacing);
    s.hair.emplace(Hair::Made{s.color, s.roughness, body.scale_tilt, s.white}, s.v);
    return s;
  }
  const bool brushed = drawn > 0 && ways_known;
  if (brushed) {
    along = along * std::cos(body.anisotropy_turn) + beside * std::sin(body.anisotropy_turn);
    s.own.emplace(Lobe::drawn(s.roughness, drawn, drawn_[hit.body].get()));
  }
  made_of(s, n, v, std::clamp(metalness, 0.0, 1.0), brushed ? &along : nullptr);
  if (over.coat > 0 || largest(over.sheen) > 0) laid_over(s, over, v);
  goes_in(s, body, std::clamp(metalness, 0.0, 1.0));
  return s;
}

Stage::Spot Stage::spot(const Card& card, const Vec& at, const Vec& color, const Vec& v) const {
  Spot s;
  const Vec n = unit(cross(card.place.x, card.place.y));
  s.g = dot(n, v) < 0 ? -n : n, s.at = at + s.g * (1e-9 * (1 + largest(at))), s.kept = paper_.get(), s.color = color, s.roughness = 1;
  made_of(s, s.g, v, 0);
  return s;
}

void Stage::made_of(Spot& s, const Vec& n, const Vec& v, double metalness, const Vec* along) const {
  s.frame = Frame(n);
  if (along) s.frame.x = *along, s.frame.y = cross(n, *along);
  s.v = s.frame.in(v);
  s.nv = std::max(s.v.z, kLeastFacing);
  const double flat = std::sqrt(s.v.x * s.v.x + s.v.y * s.v.y);
  s.from = s.v.z >= kLeastFacing ? s.v : unit(flat > 0 ? Vec{s.v.x / flat, s.v.y / flat, kLeastFacing} : Vec{1, 0, kLeastFacing});
  const Vec one{1, 1, 1};
  const double white = std::max(s.white, 0.0);
  s.f0 = one * (std::min(0.04 * white, 1.0) * (1 - metalness)) + held(s.color) * metalness;
  s.f90 = white >= 1 ? 1 : white * (1 - metalness) + metalness;
  const Lobe::Sent sent = s.lobe().sent(s.v, s.nv);
  s.beneath = one - (s.f0 * (sent.all - sent.edge) + one * (s.f90 * sent.edge));
  const double root = std::sqrt(sent.all);
  const auto bounce = [&](double f0) { return 1 + f0 * (1 / sent.all - 1) * root / (1 - f0 * (1 - root)); };
  s.bounce = {bounce(s.f0.x), bounce(s.f0.y), bounce(s.f0.z)};
  if (world_.surfaces == Surfaces::Matte) metalness = 0, s.beneath = one, s.bounce = {};
  s.sends = s.own_matte = s.color * (1 - metalness), s.matte = s.own_matte * s.beneath;
  if (world_.surfaces == Surfaces::Mirror) s.matte = {}, s.f0 = s.bounce = one, s.f90 = 1;
}

void Stage::made_of(Spot& s, const Answered& a, const Vec& n, const Vec& v) const {
  const auto unit_range = [](double x) { return std::clamp(x, 0.0, 1.0); };
  s.color = held(lit_in(world_.primaries, a.base)), s.emission = lit_in(world_.primaries, a.light), s.shaded = unit_range(a.shaded);
  s.emission = {std::max(s.emission.x, 0.0), std::max(s.emission.y, 0.0), std::max(s.emission.z, 0.0)};
  Vec to = n;
  if (a.normal && dot(*a.normal, *a.normal) > 0) {
    to = unit(*a.normal);
    if (constexpr double least = 0.01; dot(to, v) < least) {  // turned back towards who looks
      const Vec beside = to - v * dot(to, v);
      to = dot(beside, beside) > 0 ? v * least + unit(beside) * std::sqrt(1 - least * least) : v;
    }
  }
  // Slopes that differ within what was averaged widen the lobe.
  const double r = s.roughness = unit_range(a.roughness), alpha = r * r;
  s.own.emplace(a.spread > 0 && a.normal ? std::sqrt(std::sqrt(std::min(alpha * alpha + a.spread, 1.0))) : r, *widths_);
  made_of(s, to, v, unit_range(a.metalness));
  if (a.alone) s.matte = s.f0 = s.bounce = {}, s.alone = true;
}

void Stage::laid_over(Spot& s, const Layers& over, const Vec& v) const {
  if (world_.surfaces != Surfaces::Defined) return;
  const Vec one{1, 1, 1};
  const Lobe::Sent own = s.lobe().sent(s.v, s.nv);
  const double base = largest((s.f0 * (own.all - own.edge) + one * (s.f90 * own.edge)) * s.bounce);
  double left = 1, coated = 0, fibres = 0;  // what is left of the light of all beneath
  if (const Vec dyed = held(lit_in(world_.primaries, over.sheen)); largest(dyed) > 0) {
    s.cloth.emplace(over.sheen_roughness, s.v);
    s.sheen = dyed * s.cloth->sent(), fibres = largest(s.sheen);
    left -= fibres;
  }
  if (const double w = std::clamp(over.coat, 0.0, 1.0); w > 0) {
    Spot::Coat c{.in = Frame(unit(s.frame.in(over.coat_normal))), .roughness = std::clamp(over.coat_roughness, 0.0, 1.0), .kept = coats_[s.body].get()};
    if (!c.kept) c.own.emplace(c.roughness, *widths_);
    c.v = c.in.in(s.frame.in(v)), c.nv = std::max(c.v.z, kLeastFacing);  // from under its normal it is seen from there
    const double flat = std::hypot(c.v.x, c.v.y);
    c.v = c.v.z >= kLeastFacing ? c.v : unit(flat > 0 ? Vec{c.v.x / flat, c.v.y / flat, kLeastFacing} : Vec{1, 0, kLeastFacing});
    const Lobe::Sent sent = c.lobe().sent(c.nv);
    const double root = std::sqrt(sent.all), bounce = 1 + 0.04 * (1 / sent.all - 1) * root / (1 - 0.04 * (1 - root));
    const double all = bounce * (0.04 * (sent.all - sent.edge) + sent.edge);
    c.much = left * w * bounce, coated = left * w * all;
    s.coat = std::move(c), left *= 1 - w * all;
  }
  s.matte = s.matte * left, s.beneath = s.beneath * left, s.bounce = s.bounce * left, s.emission = s.emission * left;
  const double under = base * left;
  s.gloss = under + coated + fibres;
  if (!(s.gloss > 0)) return;
  // None of them so seldom that what it does send, should it be more here than its mean, comes with a large weight.
  const double least = 0.05 * s.gloss;
  s.chosen = {under > 0 ? std::max(under, least) : 0, coated > 0 ? std::max(coated, least) : 0, fibres > 0 ? std::max(fibres, least) : 0};
  const double all = s.chosen[0] + s.chosen[1] + s.chosen[2];
  for (double& c : s.chosen) c /= all;
}

void Stage::goes_in(Spot& s, const Body& body, double metalness) const {
  if (world_.surfaces == Surfaces::Mirror) return;
  if (world_.surfaces == Surfaces::Matte) metalness = 0;
  if (body.through) {
    // No more than all of it, back and through together.
    const auto part = [](double c, double t) { return c + t > 1 ? 1 / (c + t) : 1; };
    const Vec back = held(s.color), t = held(lit_in(world_.primaries, *body.through)), less{part(back.x, t.x), part(back.y, t.y), part(back.z, t.z)};
    s.matte = back * less * s.beneath * (1 - metalness), s.through = t * less * s.beneath * (1 - metalness);
  }
  if (!body.inside || !(body.inside->share > 0)) return;
  const double g = std::clamp(body.inside->forward, -1.0, 1.0), share = std::min(body.inside->share, 1.0), grown = std::cbrt(std::fabs(body.place.determinant()));
  Spot::Inside in{.sent = s.beneath * ((1 - metalness) * share), .on = {}, .rate = {}, .forward = g};
  const auto on = [&](double c) {  // van de Hulst's, from the colour that a thick piece has
    c = std::clamp(c, 0.0, 0.999);
    const double x = 4.09712 + 4.20863 * c - std::sqrt(9.59217 + 41.6808 * c + 17.7126 * c * c);
    return std::clamp((1 - x * x) / (1 - g * x * x), 0.0, 1.0);
  };
  // So near the skin that places there are told apart no more, it is matte.
  const double least = 1e-6 * (1 + largest(s.at));
  if (!(largest(body.inside->free) * grown > least)) return;
  const auto rate = [&](double free) { return 1 / std::max(free * grown, least); };
  in.on = {on(s.color.x), on(s.color.y), on(s.color.z)}, in.rate = {rate(body.inside->free.x), rate(body.inside->free.y), rate(body.inside->free.z)};
  s.matte = s.matte * (1 - share);
  if (largest(in.sent) > 0) s.inside = in;
}

Stage::Spot Stage::spread(const Vec& at, const Vec& v, std::uint32_t mist, const Eye& eye) const {
  Spot s;
  s.at = at, s.v = s.from = v, s.nv = 1, s.eye = eye, s.mist = mist, s.white = 0;
  s.matte = held(world_.air[mist].on), s.puff = std::clamp(world_.air[mist].forward, -0.999, 0.999);
  return s;
}

Stage::Spot Stage::behind(const Spot& s) const {
  Spot out = s;
  out.at = s.at - s.g * (2e-9 * (1 + largest(s.at))), out.g = -s.g, out.frame = Frame(-s.frame.z);
  out.v = out.from = {0, 0, 1}, out.nv = 1;
  out.matte = *s.through, out.f0 = out.bounce = out.emission = {};
  out.coat.reset(), out.cloth.reset(), out.inside.reset(), out.through.reset();
  return out;
}

std::optional<Stage::Spot> Stage::wandered(const Spot& x, const Point& point, std::uint32_t k) const {
  const Pair first = point.pair(k), second = point.pair(k + 1), third = point.pair(k + 2);
  Luck luck{mix(std::uint64_t(third.a * 0x1p53)) ^ mix(std::uint64_t(third.b * 0x1p53) + 1)};
  // In by the cosine about the shading normal, and never under the triangle's outer side.
  const auto goes_in = [](const Vec& n, const Vec& g, double a, double b) {
    const Vec w = about(-n, std::sqrt(1 - a), b);
    const double out = dot(w, g);
    return out > 0 ? unit(w - g * (2 * out)) : w;
  };
  struct Medium {
    std::uint32_t body;
    Vec on, rate;
    double forward;
  };
  std::vector<Medium> in = {{x.body, x.inside->on, x.inside->rate, x.inside->forward}};
  Vec at = x.at - x.g * (2e-9 * (1 + largest(x.at))), way = goes_in(x.frame.z, x.g, first.a, first.b), left = x.inside->sent;
  thread_local std::vector<Met> met;
  for (std::uint64_t turn = 0;; ++turn) {
    // How far it flies, by one of the three channels, each as often as it still counts, and stands for all of them.
    const Medium& now = in.back();
    const Vec much{std::fabs(left.x), std::fabs(left.y), std::fabs(left.z)};  // a colour past the primaries has a part below 0
    const double all = much.x + much.y + much.z;
    if (!(all > 0)) return {};
    const Pair p = turn ? Pair{luck(), luck()} : second;
    const double pick = p.a * all;
    const double t = -std::log(p.b) / (pick < much.x ? now.rate.x : pick < much.x + much.y ? now.rate.y : now.rate.z);
    // What it meets on the line ahead, as far as the end of its own body: where there is none it has left through a hole.
    ++rays();
    met.clear();
    double end = std::numeric_limits<double>::infinity();
    const Ray ray{at, way};
    walk(ray, end, [&](const Meeting& m, double& reach) {
      const Body& b = world_.bodies[m.body];
      if (b.display_referred) return;
      const double o = opacity(b, m);
      if (!(o > 0)) return;
      if (m.body == x.body) {
        if (m.cutter < 0 && !leaves(m, way)) return;
        reach = end = std::min(end, m.at);
      }
      met.push_back({m.at, b.order(), m.body, false, m, 0, 0, o});
    });
    if (!(end < std::numeric_limits<double>::infinity())) return {};
    if (!world_.cards.empty()) put_cards(ray, end, false, met);
    else std::sort(met.begin(), met.end(), [](const Met& a, const Met& b) { return a.at < b.at; });
    const Met* stops = nullptr;
    Spot there;
    enum class What : std::uint8_t { Ends, Enters, Leaves, Turns } what = What::Ends;
    for (const Met& m : met) {
      if (!(m.at < t) && !stops) break;
      if (m.card) {
        double opacity;
        bool display;
        if (!shown(m, ray, -way, x.eye, there, opacity, display) || display || !(luck() < opacity)) continue;
        stops = &m, what = What::Turns;
        break;
      }
      if (m.of == x.body) {
        stops = &m, what = What::Ends;
        break;
      }
      const bool goes_out = m.surface.cutter >= 0 ? dot(m.surface.normal, way) > 0 : leaves(m.surface, way);
      if (world_.bodies[m.of].inside) {
        if (goes_out) {
          if (std::none_of(in.begin() + 1, in.end(), [&](const Medium& i) { return i.body == m.of; })) continue;
          stops = &m, what = What::Leaves;
          break;
        }
        if (!(luck() < m.opacity)) continue;
        there = spot(m.surface, -way, x.eye);
        // What of it is matte turns the way back, as often as it is that; all of one so near its skin that it has no inside.
        stops = &m, what = there.inside && luck() < world_.bodies[m.of].inside->share ? What::Enters : What::Turns;
        break;
      }
      if (!(luck() < m.opacity)) continue;
      there = spot(m.surface, -way, x.eye), stops = &m, what = What::Turns;
      break;
    }
    // What the flight leaves, by channel, over how often one goes so far, or meets something just there.
    const double flown = stops ? stops->at : t;
    const auto part = [&](double rate) { return (stops ? 1 : rate) * std::exp(-rate * flown); };
    const Vec each{part(now.rate.x), part(now.rate.y), part(now.rate.z)};
    const double often = dot(much, each) / all;
    if (!(often > 0)) return {};
    left = left * each / often;
    if (!stops) {
      left = left * now.on, at = at + way * t;
      way = about(way, leant_on(now.forward, luck()), luck());
    } else if (what == What::Ends) {
      Spot y = x;
      Vec place;
      if (const Meeting& m = stops->surface; m.cutter >= 0) y.g = dot(m.normal, way) < 0 ? -m.normal : m.normal, y.frame = Frame(y.g), place = m.on;
      else {
        const On o = on(world_.bodies[x.body], m);
        y.g = o.g, y.frame = Frame(o.n), y.place = o.place, place = o.p;
      }
      y.at = place + y.g * (1e-9 * (1 + largest(place)));
      y.shaded = 1;
      if (const Meeting& m = stops->surface; m.cutter < 0)
        for (const SurfaceImage& i : world_.bodies[x.body].images)
          if (i.kind == SurfaceImage::Kind::Occlusion) y.shaded = 1 - i.strength * (1 - read(*world_.bodies[x.body].shape, i, m)[0]);
      y.v = y.from = {0, 0, 1}, y.nv = 1, y.matte = left;
      y.f0 = y.bounce = y.emission = {};
      y.coat.reset(), y.cloth.reset(), y.inside.reset(), y.through.reset();
      return y;
    } else if (what == What::Leaves) {
      std::erase_if(in, [&](const Medium& i) { return i.body == stops->of && &i != &in[0]; });
      at = at + way * flown, at = at + way * (2e-9 * (1 + largest(at)));
    } else if (what == What::Enters) {
      way = goes_in(there.frame.z, there.g, luck(), luck());
      at = there.at - there.g * (2e-9 * (1 + largest(there.at)));
      in.push_back({stops->of, there.inside->on, there.inside->rate, there.inside->forward});
    } else {
      left = left * there.own_matte, at = there.at;
      way = there.frame.out(there.toward_dull({luck(), luck()}));
      if (dot(way, there.g) <= 0) way = unit(way - there.g * (2 * dot(way, there.g)));
    }
    if (turn >= 8) {
      const double most = largest(left), on = std::min(1.0, most / largest(x.inside->sent) * 4);
      if (!(luck() < on)) return {};
      left = left / on;
    }
  }
}

std::uint64_t Stage::count() {
  static std::atomic<std::uint64_t> made = 0;
  return ++made;
}

Shown Stage::painted(const Meeting& m, const Vec& v, const Eye& eye) const {
  // It is asked for its cover where a ray meets it and for its colour after that.
  struct Kept {
    std::uint64_t of = 0;
    Meeting m;
    Vec v;
    Shown shown;
  };
  thread_local std::array<Kept, 8> kept;
  thread_local std::size_t next = 0;
  const auto same = [](const Vec& a, const Vec& b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
  for (const Kept& k : kept)
    if (k.of == id_ && k.m.body == m.body && k.m.triangle == m.triangle && k.m.cutter == m.cutter && (m.cutter < 0 || same(k.m.on, m.on)) && k.m.at == m.at && k.m.b == m.b && k.m.c == m.c && same(k.v, v)) return k.shown;

  const Body& body = world_.bodies[m.body];
  const On o = on(body, m);
  const double side = dot(o.g, v) < 0 ? -1 : 1;
  const Vec n = o.n * side, g = o.g * side;
  const Told t = told(body, m, o, v, eye);
  if (largest(t.below) > 0) throw std::runtime_error(body.name + ": an inside that shines, below a painted surface");
  // The surface with what it is made of beside its paint, for the highlight; and the side away from the eye.
  Spot front;
  front.eye = eye, front.body = m.body, front.g = g, front.at = o.p + g * (1e-9 * (1 + largest(o.p))), front.place = o.place;
  front.color = lit_in(world_.primaries, t.base), front.white = body.specular, front.roughness = std::clamp(body.roughness, 0.0, 1.0);
  front.own.emplace(front.roughness, *widths_);
  made_of(front, n, v, std::clamp(body.metalness, 0.0, 1.0));
  Spot back = front, glint = front;
  back.g = -g, back.at = o.p - g * (1e-9 * (1 + largest(o.p))), back.frame = Frame(-n), glint.matte = {};

  const auto y = [&](const Vec& c) { return luminance(c, world_.primaries); };
  const auto written = [&](const Vec& c) { return world_.primaries == Primaries::Srgb ? c : from_rec2020(c); };
  struct Known {  // of a lamp, by itself
    std::optional<Shining> from;
    Vec color, middle;
    double falls = 0, facing = -1;
  };
  std::vector<Known> lamps(world_.lamps.size());
  double strongest = 0, brightest = 0;  // the most that one gives a surface square to it, of its matte part and of its glint
  for (std::size_t k = 0; k < lamps.size(); ++k) {
    const Lamp& l = world_.lamps[k];
    if (!l.lights.body(m.body)) continue;
    Known& one = lamps[k];
    one.from.emplace(l, front.at);
    if (!one.from->some()) continue;
    one.color = l.color * l.diffuse, one.middle = one.from->middle(front.at), one.falls = one.from->falls(front.at), one.facing = std::clamp(dot(n, one.middle), -1.0, 1.0);
    strongest = std::max(strongest, y(one.color) * one.falls), brightest = std::max(brightest, y(l.color) * l.specular * one.falls);
  }
  /// Sums over directions; a mean once it is divided by how many.
  struct Sums {
    std::vector<std::array<double, 3>> lamps;  // what arrives on the side that is asked for, that with nothing in the way, and what lands on the surface
    Vec highlight, around, bare;
    double open = 0;  // to even light, and what of it is kept off, by its ways
    Vec lost;
    double ways = 0;
    void add(const Sums& s) {
      for (std::size_t k = 0; k < lamps.size(); ++k)
        for (std::size_t i = 0; i < 3; ++i) lamps[k][i] += s.lamps[k][i];
      highlight += s.highlight, around += s.around, bare += s.bare, open += s.open, lost += s.lost, ways += s.ways;
    }
  };
  std::optional<Fill::Sent> sent;
  if (!world_.fill.places.empty()) sent = world_.fill.sent(front.at);
  const Vec sends = lit_in(world_.primaries, body.color);
  const auto answer = [&](const Sums& s) {
    Arriving a;
    Vec rest, unshaded;
    double together = 0;
    for (std::size_t k = 0; k < lamps.size(); ++k) {
      if (!lamps[k].from || !lamps[k].from->some()) continue;
      const double lands = s.lamps[k][2] / s.ways * lamps[k].from->cone();
      together += y(lamps[k].color) * lands;
      if (std::find(body.told_of.begin(), body.told_of.end(), k) != body.told_of.end()) continue;
      rest += lamps[k].color * (lands / kPi), unshaded += lamps[k].color * (lamps[k].falls / kPi);
    }
    for (std::size_t i = 0; i < Arriving::kLamps; ++i) {
      a.lamps[i].to = -n;
      const std::uint32_t k = i < body.told_of.size() ? body.told_of[i] : ~0u;
      if (k == ~0u || !lamps[k].from || !lamps[k].from->some()) continue;
      a.lamps[i] = {s.lamps[k][1] > 0 ? s.lamps[k][0] / s.lamps[k][1] : 0, lamps[k].facing, written(lamps[k].color * (lamps[k].falls / kPi)), lamps[k].middle};
    }
    a.together = strongest > 0 ? together / strongest : 0, a.shine = brightest > 0 ? y(s.highlight) / s.ways / brightest : 0;
    const auto even = [&](double open, const Vec& toward) { return filled_ && !world_.all_light ? world_.fill.even(sent ? &*sent : nullptr, open, toward, n, sends) : Vec{}; };
    const Vec around = s.around / s.ways + even(s.open / s.ways, n - s.lost * (1.5 / s.ways)), bare = s.bare / s.ways + even(1, n);
    a.open = y(bare) > 0 ? y(around) / y(bare) : 1;
    a.around = written(around), a.rest = written(rest), a.unshaded = written(unshaded), a.highlight = written(s.highlight / s.ways);
    return body.written->shown(t, a);
  };
  // The answer is no sum, so the light is asked for until what is known of it by quarters gives the same: what they differ by is
  // chance, which falls out of a pixel's mean, and only its square is left.
  constexpr std::uint32_t kLeast = 16, kMost = 1024;
  const auto bits = [](double x) { return std::bit_cast<std::uint64_t>(x); };
  std::uint64_t seed = mix(bits(o.p.x) ^ mix(bits(o.p.y) ^ mix(bits(o.p.z) ^ mix(bits(v.x) ^ bits(v.y)))));
  std::array<Sums, 4> quarters;
  for (Sums& q : quarters) q.lamps.resize(lamps.size());
  Shown out;
  for (std::uint32_t ways = kLeast, had = 0; ways <= kMost; had = ways, ways *= 2) {
    for (std::size_t q = 0; q < quarters.size(); ++q) {
      Sums& s = quarters[q];
      const Point point(seed + q, 0);
      const std::uint32_t round = std::uint32_t(std::countr_zero(ways)) * (3 * std::uint32_t(lamps.size()) + 2), many = ways - had;
      for (std::uint32_t j = 0; j < many; ++j) {
        std::uint32_t pair = 1 + round;
        for (std::size_t k = 0; k < lamps.size(); ++k) {
          const Pair a = point.pair(pair++, j, many), b = point.pair(pair++, j, many), c = point.pair(pair++, j, many);
          if (!lamps[k].from || !lamps[k].from->some()) continue;
          const Lamp& lamp = world_.lamps[k];
          const Shining::Way w = lamps[k].from->toward(a);
          const double cos = dot(n, w.to);
          const auto comes = [&](const Spot& from) { return lamp.casts_shadows ? open(from, from.way(from.frame.in(w.to)), w.reach, lamp).x : 1.0; };  // beside no clear thing
          if (cos > 0) {
            const double lands = w.light * cos, got = lands * comes(front);
            s.lamps[k][2] += got;
            if (lamps[k].facing >= 0) s.lamps[k][0] += got, s.lamps[k][1] += lands;
          } else if (cos < 0 && lamps[k].facing < 0) s.lamps[k][0] -= w.light * cos * comes(back), s.lamps[k][1] -= w.light * cos;
          const Vec way = glint.toward_mirrored(b);
          s.highlight += lamp_light(glint, lamp, c, way, glint.density_mirrored(way), false);  // told as if no air were there
        }
        if (skylit_ || filled_) {
          const Vec l = front.toward_dull(point.pair(pair++, j, many)), to = front.frame.out(l);
          const Around a = around(front, front.way(l));
          const Vec sky = world_.sky.from(to);
          s.bare += sky, s.around += sky * a.sky, s.open += a.fill.x, s.lost += to * (1 - a.fill.x);  // likewise
        }
        s.ways += 1;
      }
    }
    Sums all = quarters[0];
    for (std::size_t q = 1; q < quarters.size(); ++q) all.add(quarters[q]);
    out = answer(all);
    double apart = 0;
    for (const Sums& q : quarters) {
      const Shown one = answer(q);
      apart = std::max({apart, largest(one.color - out.color) / (0.05 * (out.light ? strongest / kPi : 1) + largest(out.color)), std::fabs(one.opacity - out.opacity), one.light == out.light ? 0.0 : 1.0});
    }
    if (apart < 0.02) break;
  }
  kept[next++ % kept.size()] = {id_, m, v, out};
  return out;
}

double Stage::before_eye(const Ray& seen, const Eye& eye, std::vector<Met>& met, Faces* clears) const {
  met.clear();
  double end = world_.camera.far - world_.camera.near;
  const Face* turns = nullptr;
  if (clears && !glasses_.empty()) {
    faces(seen, std::numeric_limits<double>::infinity(), eye, *clears);
    if (clears->start >= 0) {  // the eye is in one, and all that it sees comes by ways through it
      met.push_back({.at = -world_.camera.near, .order = 0, .of = 0, .card = false, .surface = {}, .x = 0, .y = 0, .opacity = 1, .face = Met::kWithin});
      return end;
    }
    for (const Face& f : clears->all)
      if (!turns && f.does != Face::Does::Sheets) turns = &f;
    if (turns) end = std::min(end, touching(*turns, seen));
  }
  walk(seen, end, [&](const Meeting& m, double& reach) {
    const Body& body = world_.bodies[m.body];
    if (!body.double_sided && m.cutter < 0) {
      const auto& t = body.shape->triangles[m.triangle->index];
      const auto& p = body.shape->points;
      if (!(dot(body.place.normal(cross(p[t[1]] - p[t[0]], p[t[2]] - p[t[0]])), seen.along) < 0)) return;
    }
    const double o = seen_opacity(body, m, -unit(seen.along), eye);
    if (!(o > 0)) return;
    met.push_back({m.at, body.order(), m.body, false, m, 0, 0, o});
    if (o >= 1) reach = end = std::min(end, m.at + near_to(met.back(), seen, true));
  });
  put_cards(seen, end, false, met, true);
  if (clears)
    for (std::size_t k = 0; k < clears->all.size(); ++k) {
      const Face& f = clears->all[k];
      const double upto = touching(f, seen);
      if (!(f.at < end)) break;
      met.insert(std::find_if(met.begin(), met.end(), [&](const Met& m) { return m.at > upto; }), {.at = f.at, .order = 0, .of = 0, .card = false, .surface = {}, .x = 0, .y = 0, .opacity = 1, .face = int(k)});
      if (&f == turns) break;
    }
  return end;
}

/// Whether a surface, met by a ray from the near clip, lies before a line.
bool Stage::hides(const Met& m, const Ray& seen, const Strip& strip) const {
  if (m.face != Met::kNoFace) return world_.camera.near + m.at < strip.at * (1 - kSame);
  // It touches a group where it touches the first of it, as every other does.
  Met first = m;
  first.at = m.first;
  const double off = strip.at - world_.camera.near - m.first;
  return std::fabs(off) > near_to(first, seen, true) ? off > 0 : m.order > world_.lines[strip.line].order();
}

double Stage::lets(const Ray& seen, const Eye& eye, const Strip& strip) const {
  thread_local std::vector<Met> met;
  ++rays();
  before_eye(seen, eye, met);
  double open = 1;
  for (const Met& m : met) {
    if (!hides(m, seen, strip)) continue;
    double opacity = m.opacity;
    bool display;
    Spot s;
    if (m.card && !shown(m, seen, -unit(seen.along), eye, s, opacity, display)) continue;
    open *= 1 - opacity;
  }
  return open;
}

Stage::Front Stage::front(double x, double y, double aspect) const {
  const Camera& cam = world_.camera;
  const double across = ((2 * x - 1) * aspect / 2 - cam.shift[0]) * cam.height, up = ((1 - 2 * y) / 2 - cam.shift[1]) * cam.height;
  Ray ray = cam.perspective ? Ray{cam.place.at, cam.place.direction({across, up, -1})} : Ray{cam.place.point({across, up, 0}), cam.place.direction({0, 0, -1})};
  ray.from = ray.from + ray.along * cam.near;
  thread_local std::vector<Met> met;
  before_eye(ray, Eye{cam.place.at, cam.place.x, cam.place.y, cam.place.z}, met);
  for (const Met& m : met) {
    if ((m.card ? world_.cards[m.of].sheet->at(m.x, m.y).alpha : m.opacity) < 1) continue;
    const Vec n = m.card ? unit(cross(world_.cards[m.of].place.x, world_.cards[m.of].place.y)) : on(world_.bodies[m.of], m.surface).g;
    return {cam.near + m.at, dot(n, ray.along) > 0 ? -n : n};
  }
  return {};
}

std::optional<std::array<double, 22>> Stage::terms(double x, double y, double aspect) const {
  const Camera& cam = world_.camera;
  const double across = ((2 * x - 1) * aspect / 2 - cam.shift[0]) * cam.height, up = ((1 - 2 * y) / 2 - cam.shift[1]) * cam.height;
  Ray ray = cam.perspective ? Ray{cam.place.at, cam.place.direction({across, up, -1})} : Ray{cam.place.point({across, up, 0}), cam.place.direction({0, 0, -1})};
  ray.from = ray.from + ray.along * cam.near;
  const Eye eye{cam.place.at, cam.place.x, cam.place.y, cam.place.z};
  std::vector<Met> met;
  before_eye(ray, eye, met);
  for (const Met& m : met) {
    Spot s;
    double opacity = 1;
    bool display = false;
    if (!shown(m, ray, -unit(ray.along), eye, s, opacity, display) || opacity < 1) continue;
    if (display || world_.fill.places.empty()) break;  // what is seen has none
    Vec open;
    std::array<Vec, 3> toward{s.frame.z, s.frame.z, s.frame.z};
    constexpr std::uint32_t kWays = 4096;
    for (std::uint32_t j = 0; j < kWays; ++j) {
      const Vec l = s.toward_dull(Point(1, 0).pair(2, j, kWays)), gives = around(s, s.way(l), false, true).fill, to = s.frame.out(l) * (1.5 / kWays);
      open += gives / kWays, toward[0] = toward[0] - to * (1 - gives.x), toward[1] = toward[1] - to * (1 - gives.y), toward[2] = toward[2] - to * (1 - gives.z);
    }
    const Vec n = s.frame.z, t = toward[1];
    const Fill::Sent sent = world_.fill.sent(s.at);
    const Vec all = world_.fill.even(&sent, open, toward, n, s.sends);
    std::array<double, 22> out{open.y, t.x, t.y, t.z, n.x, n.y, n.z};
    for (std::size_t k = 0; k < 3; ++k) {
      const Vec b{sent[k][1], sent[k][2], sent[k][3]};
      out[7 + k] = sent[k][0], out[10 + k] = dot(b, toward[k]), out[13 + k] = dot(b, n), out[16 + k] = sent[k][4], out[19 + k] = all[int(k)];
    }
    return out;
  }
  return {};
}

Stage::Seen Stage::see(double x, double y, double aspect, const Point& point, const Search& search, std::vector<Layer>* layers) const {
  const Camera& cam = world_.camera;
  const double across = ((2 * x - 1) * aspect / 2 - cam.shift[0]) * cam.height, up = ((1 - 2 * y) / 2 - cam.shift[1]) * cam.height;
  // `along` advances by 1 in depth, so that distances on the ray are depths.
  Ray ray = cam.perspective ? Ray{cam.place.at, cam.place.direction({across, up, -1})}
                                  : Ray{cam.place.point({across, up, 0}), cam.place.direction({0, 0, -1})};
  std::uint32_t pair = 2;
  Vec lens;
  if (cam.perspective && cam.aperture > 0) {
    const Pair p = point.pair(pair++);
    const double r = std::sqrt(p.a) * cam.aperture / 2, turn = 2 * kPi * p.b, focus = std::max(cam.focus, cam.near);
    lens = {r * std::cos(turn), r * std::sin(turn), 0};
    const Vec off = cam.place.direction(lens);
    ray = {ray.from + off, ray.along - off / focus};
  }
  ++rays();
  thread_local std::vector<Met> met;
  const Ray seen{ray.from + ray.along * cam.near, ray.along};
  Eye eye{cam.place.at, cam.place.x, cam.place.y, cam.place.z};
  eye.store = search.store % kStores;
  // A clear body that is there for a part of all light is there for as many of the rays, for all that comes of each.
  for (const Glass& g : glasses_)
    if (g.fades >= 0 && !(point.pair(pair++).a < g.opacity)) eye.there = std::uint16_t(eye.there & ~(1u << g.fades));
  Faces clears;
  before_eye(seen, eye, met, &clears);
  // And what the place has of the lines, the farthest first.
  thread_local std::vector<Strip> strips;
  strips.clear();
  if (!lines_.empty()) lines_.at(across / cam.height, up / cam.height, lens.x, lens.y, strips);

  Seen out;
  const Vec v = -unit(ray.along);
  const Vec one{1, 1, 1};
  // A line of sight goes through the air from the eye itself. Every surface is seen through all of it that lies before the
  // surface: the light that a stretch sends reaches the picture by the shares of all the surfaces beyond it.
  std::optional<Air> air;
  if (!world_.air.empty()) air.emplace(world_.air, ray, layers != nullptr);
  struct Share {
    std::size_t stretches;  // before it
    Vec share, whole;  // whole: without the written lights before it
  };
  thread_local std::vector<Share> shares;
  thread_local std::vector<Layer> own;
  thread_local std::vector<Vec> lit;  // of `own`: the light itself
  thread_local std::vector<Vec> wider;  // of `own`: by how much more of the place it was sent than it covers
  shares.clear(), own.clear(), lit.clear(), wider.clear();
  Vec glare;  // of the picture, by written lights
  /// What the air leaves of what stands at `at` and has the share `of` of the picture.
  const auto leaves = [&](double at, const Vec& of) {
    if (!air) return of;
    air->to(at);
    const Vec by = air->glare(), rest = (one - by) * of;
    out.display += by * of, glare += by * of;
    shares.push_back({air->stretches().size(), rest, of});
    return rest * air->through();
  };
  const auto put = [&](double at, const Vec& shown, const Vec& veil, const Vec& light) { own.push_back({at, at, shown, veil, 0}), lit.push_back(light); };
  const auto surface = [&](const Met& m, Spot& s, bool display, const Vec& of) {
    const Vec share = leaves(cam.near + m.at, of);
    if (display) out.display += s.color * share, put(cam.near + m.at, s.color * share, share, {});
    else {
      out.scene += share;
      const Vec light = (s.emission + shade(s, point, pair, search, world_.steps)) * share;
      out.radiance += light, out.light += light * cam.exposure(), put(cam.near + m.at, {}, {}, light * cam.exposure());
      pair += 4 + std::uint32_t(world_.lamps.size());
    }
  };
  const auto beyond_all = [&](const Vec& of) {
    const Vec share = leaves(cam.far, of);
    if (world_.behind.empty()) out.display += world_.background * share;
    else {
      Vec light;
      for (const Sky::Pictured& p : world_.behind) light += p.seen(-v);
      light = light * share;
      out.scene += share, out.radiance += light, out.light += light * cam.exposure(), put(cam.far, {}, {}, light * cam.exposure());
    }
  };
  struct Added {
    double at;
    Vec light;
  };
  thread_local std::vector<Added> added;  // light of lines that cover nothing
  added.clear();
  // What comes from a clear face, which covers `cover` of what is behind it: all of it, or where it is a smooth sheet what that doesn't
  // let through, which then sends what it mirrors.
  const auto clear_face = [&](const Met& m, const Vec& of, Vec& lets) {
    const double unit_ = length(seen.along);
    const Ray along{seen.from, seen.along / unit_};
    Track t;
    if (m.face == Met::kWithin) lets = {}, track(along, nullptr, eye, {.seen = true}, point, pair, t);
    else {
      Face f = clears.all[std::size_t(m.face)];
      f.at *= unit_;
      const bool sheet = f.does == Face::Does::Sheets;
      if (sheet) {
        const Glass& g = glasses_[f.of];
        lets = sheeted(dot(normals(f, -along.along)[1], -along.along), g.index, g.through).through;
      } else lets = {};
      track(along, &f, eye, {.seen = true, .back = sheet}, point, pair, t);
    }
    pair += 5;
    const Vec share = leaves(cam.near + m.at, of * (one - lets));
    Vec light, on = one;
    for (const Track::Leg& leg : t.legs) {
      light += on * leg.glint;
      if (world_.air.empty() || !leg.airy) continue;
      Air here(world_.air, leg.ray);
      here.to(std::min(leg.length, cam.far));
      const Hazed hazed(here, 1 / cam.exposure(), world_.primaries);
      light += on * leg.left * hazed.sends, on = on * hazed.leaves;
    }
    on = on * t.left;
    if (largest(on) > 0) {
      if (!t.any) light += on * beyond(t, true);
      else {
        light += on * (t.display ? lit_in(world_.primaries, t.spot.color) / cam.exposure() : t.spot.emission * glows(t, one) * own_glow(t, nullptr) + shade(t.spot, point, pair, search, 0));
        pair += 4 + std::uint32_t(world_.lamps.size());
      }
    }
    // What a sheet mirrors is stated of all light, and not of the part that it takes away.
    const auto part = [](double a, double b) { return b > 0 ? a / b : 0; };
    light = light * Vec{part(share.x, 1 - lets.x), part(share.y, 1 - lets.y), part(share.z, 1 - lets.z)};
    out.scene += share, out.radiance += light, out.light += light * cam.exposure(), put(cam.near + m.at, {}, {}, light * cam.exposure());
  };
  if (strips.empty()) {
    Vec left = one;
    for (const Met& m : met) {
      if (m.face != Met::kNoFace) {
        Vec lets;
        clear_face(m, left, lets), left = left * lets;
        if (largest(left) <= 0) break;
        continue;
      }
      double opacity;
      bool display;
      Spot s;
      if (!shown(m, seen, v, eye, s, opacity, display)) continue;
      surface(m, s, display, left * opacity);
      left = left * (1 - opacity);
      if (largest(left) <= 0) break;
    }
    if (largest(left) > 0) beyond_all(left);
  } else {
    double left = 1;
    // What the place shows, the nearest first, each with its share of the picture: first without the lines.
    struct Part {
      const Met* met = nullptr;  // or a strip, or what is beyond all
      const Strip* strip = nullptr;
      std::size_t spot = 0;
      double of = 0;
      bool display = false;
      Vec dims{1, 1, 1};  // what the shown lines before it that add leave of it
      Vec takes;          // of such a line: its share, by channel. To add as Screen does is to cover by so much, in white.
      double wider = 0;  // the share of the picture by which its light was sent beyond `of`; or all of it, of light that is added
      double first = 0;  // `of` a surface before any line is laid
    };
    thread_local std::vector<Part> parts;
    thread_local std::vector<Spot> spots;
    parts.clear(), spots.clear();
    for (const Met& m : met) {
      double opacity;
      bool display;
      Spot s;
      if (!shown(m, seen, v, eye, s, opacity, display)) continue;
      parts.push_back({.met = &m, .spot = spots.size(), .of = left * opacity, .display = display, .first = left * opacity}), spots.push_back(std::move(s));
      left *= 1 - opacity;
      if (left <= 0) break;
    }
    if (left > 0) parts.push_back({.of = left, .display = world_.behind.empty()});
    // Then each line is laid between them, the farthest first.
    for (const Strip& strip : strips) {
      const Line& line = world_.lines[strip.line];
      std::size_t place = 0;
      double before = 0, behind = 0, behind_shown = 0;
      double open = 1;  // what the surfaces before it let through, as this place sees them
      while (place < parts.size() && parts[place].met && hides(*parts[place].met, seen, strip)) open -= parts[place].first, before += parts[place++].of;
      // Asked at the line's own place, where that isn't here: there other things may stand before it.
      if (strip.thin < 1) {
        const double to_x = strip.x * cam.height, to_y = strip.y * cam.height;
        Ray there = cam.perspective ? Ray{ray.from, cam.place.direction({to_x, to_y, -1}) - cam.place.direction(lens) / std::max(cam.focus, cam.near)}
                                    : Ray{cam.place.point({to_x, to_y, 0}), ray.along};
        there.from = there.from + there.along * cam.near;
        open = lets(there, eye, strip);
      }
      if (!(open > 1e-15)) continue;
      for (std::size_t k = place; k < parts.size(); ++k) behind += parts[k].of, behind_shown += parts[k].display ? parts[k].of : 0;
      const double much = strip.opacity * strip.thin * open;
      if (line.covers) {
        // It takes its share from what lies behind it, and where that is less than its share the rest from what lies before.
        const double from_behind = std::min(much, behind), kept = behind > 0 ? 1 - from_behind / behind : 0, kept_before = much > behind && before > 0 ? (1 - much) / before : 1;
        // And of light that only adds, which has no share, it leaves what it lets through.
        for (std::size_t k = 0; k < parts.size(); ++k) {
          const double leaves_ = k < place ? std::min(1.0, kept_before) : kept;
          const bool adds = parts[k].strip && !world_.lines[parts[k].strip->line].covers;
          parts[k].of *= leaves_, parts[k].wider *= adds ? 1 - strip.opacity * strip.thin : leaves_;
        }
        const double wider = behind > 0 ? strip.opacity * (1 - strip.thin) * open * (behind_shown / behind) : 0;
        parts.insert(parts.begin() + std::ptrdiff_t(place), {.strip = &strip, .of = much, .display = line.display_referred, .wider = wider});
        // All of them together are the picture: what the others leave is of the lines that add, each by what it had.
        Vec had, left_over = one;
        for (const Part& p : parts) had += p.takes, left_over = left_over - p.dims * p.of;
        if (had != Vec{})
          for (Part& p : parts)
            for (double Vec::* const c : {&Vec::x, &Vec::y, &Vec::z})
              if (had.*c > 0) p.takes.*c *= std::max(0.0, left_over.*c) / had.*c;
      } else if (line.display_referred) {
        // As `Screen` adds: what it gives, and of what is behind it one less that.
        const Vec gives = held(strip.color) * (strip.opacity * strip.thin), past = behind > 0 ? gives * std::min(1.0, open / behind) : Vec{}, over = open > behind && before > 0 ? gives * ((open - behind) / before) : Vec{};
        Vec takes;
        for (std::size_t k = 0; k < parts.size(); ++k) {
          const Vec by = k < place ? over : past;
          takes += (parts[k].dims * parts[k].of + parts[k].takes) * by;
          parts[k].dims = parts[k].dims * (one - by), parts[k].takes = parts[k].takes * (one - by);
        }
        parts.insert(parts.begin() + std::ptrdiff_t(place), {.strip = &strip, .display = true, .takes = takes});
      } else parts.insert(parts.begin() + std::ptrdiff_t(place), {.strip = &strip, .of = 0, .wider = much});
    }
    for (const Part& p : parts) {
      if (p.met) {
        surface(*p.met, spots[p.spot], p.display, p.dims * p.of);
        continue;
      }
      if (!p.strip) {
        if (p.of > 0) beyond_all(p.dims * p.of);
        continue;
      }
      const Strip& strip = *p.strip;
      const Line& line = world_.lines[strip.line];
      if (line.display_referred) {
        const Vec share = leaves(strip.at, line.covers ? p.dims * p.of : p.takes), color = line.covers ? held(strip.color) : one;
        out.display += color * share, put(strip.at, color * share, share, {});
        continue;
      }
      const Vec gives = lit_in(world_.primaries, strip.color);
      if (line.covers) {
        const Vec share = leaves(strip.at, p.dims * p.of), light = gives * share;
        out.scene += share, out.radiance += light, out.light += light * cam.exposure(), put(strip.at, {}, {}, light * cam.exposure());
        // Its light was sent by as much of the place as it would have were it as wide as it is drawn.
        if (p.wider > 0) wider.resize(own.size()), wider.back() = share * (p.wider / p.of), out.air = true;
        continue;
      }
      Vec open = p.dims * p.wider;
      if (air) air->to(strip.at), open = open * (one - air->glare()) * air->through();
      added.push_back({strip.at, gives * open});
    }
  }
  wider.resize(own.size());
  const std::size_t of_surfaces = own.size();
  if (air) {
    out.air = true;
    Vec beyond, whole;  // the shares of all that is seen through a stretch
    std::size_t next = shares.size();
    struct Spreading {
      std::size_t stretch;
      Vec beyond;
      double much;
    };
    thread_local std::vector<Spreading> spreads;
    spreads.clear();
    double all = 0;
    for (std::size_t k = air->stretches().size(); k--;) {
      while (next && shares[next - 1].stretches > k) --next, beyond += shares[next].share, whole += shares[next].whole;
      const Air::Stretch& s = air->stretches()[k];
      const Vec light = s.lit * beyond;
      out.display += s.shown * beyond, out.scene += beyond * s.cover, out.radiance += light, out.light += light * cam.exposure();
      own.push_back({s.from, s.to, s.shown * beyond, beyond * s.veil, 0, true}), lit.push_back(light * cam.exposure());
      if (layers && largest(s.glare) > 0) layers->push_back({s.from, s.to, s.glare * whole, s.glare * whole, 0, true, true});
      if (s.spread > 0) spreads.push_back({k, beyond, s.spread * largest(beyond)}), all += spreads.back().much;
    }
    if (all > 0) {
      // What the mists throw towards the eye: at one place, of a stretch chosen by how much it could send.
      const Pair where = point.pair(pair++);
      double u = where.a * all;
      std::size_t n = 0;
      while (n + 1 < spreads.size() && u >= spreads[n].much) u -= spreads[n++].much;
      const Air::Stretch& s = air->stretches()[spreads[n].stretch];
      const double at = s.from + (s.to - s.from) * std::clamp(u / spreads[n].much, 0.0, 1.0);  // one number for both: as even as the points are
      Air before(world_.air, ray);
      before.to(at);
      const std::vector<double> each = rates(world_.air, ray, at);
      double rate = 0;
      for (const double r : each) rate += r;
      if (rate > 0) {
        double v_of = where.b * rate;
        std::uint32_t mist = 0;
        while (mist + 1 < each.size() && v_of >= each[mist]) v_of -= each[mist++];
        while (!(each[mist] > 0)) --mist;
        const Vec light = shade(spread(ray.from + ray.along * at, v, mist, eye), point, pair, search, world_.steps) * spreads[n].beyond * (before.through() * rate * (s.to - s.from) * all / spreads[n].much);
        out.radiance += light, out.light += light * cam.exposure();
        own.push_back({at, at, {}, {}, 0, true}), lit.push_back(light * cam.exposure());
      }
    }
  }
  for (const Added& a : added) {
    out.air = true, out.radiance += a.light, out.light += a.light * cam.exposure();
    own.push_back({a.at, a.at, {}, {}, 0, true}), lit.push_back(a.light * cam.exposure());
  }
  // A surface's light counts with the ray's whole cover, and that of the air in full, but for what shown things before it take.
  for (std::size_t k = 0; k < of_surfaces; ++k) out.sent += (out.scene + wider[k]) * luminance(lit[k], world_.primaries);
  // What the shown things that lie before each take, in the order of their middles.
  struct Before {
    double middle;
    Vec veil;
  };
  thread_local std::vector<Before> before;
  before.clear();
  if (layered_) {
    for (const Layer& l : own) if (l.veil != Vec{}) before.push_back({l.from + l.to, l.veil});
    std::ranges::sort(before, {}, &Before::middle);
    for (std::size_t k = 1; k < before.size(); ++k) before[k].veil += before[k - 1].veil;
  }
  for (std::size_t k = of_surfaces; k < own.size(); ++k) {
    const double much = luminance(lit[k], world_.primaries);
    if (!(much > 0)) continue;
    Vec veil = glare + own[k].veil * 0.5;
    if (const auto past = std::ranges::lower_bound(before, own[k].from + own[k].to, {}, &Before::middle); past != before.begin()) veil += std::prev(past)->veil;
    out.sent += (one - veil) * much;
  }
  out.much = luminance(out.light, world_.primaries);
  if (layers) {
    for (std::size_t k = 0; k < own.size(); ++k) own[k].light = luminance(lit[k], world_.primaries), layers->push_back(own[k]);
  }
  return out;
}

}  // namespace palladion::reference::scene
