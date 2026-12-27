#include "palladion/reference/point_world.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

#include "palladion/reference/point_picture.h"

namespace palladion::reference {
namespace {

using Map = std::array<double, 6>;

P2 to(const Map& m, P2 p) { return {m[0] * p.x + m[2] * p.y + m[4], m[1] * p.x + m[3] * p.y + m[5]}; }
P2 from(const Map& m, P2 q) {  // Cramer's rule
  const double det = m[0] * m[3] - m[1] * m[2], x = q.x - m[4], y = q.y - m[5];
  return {(x * m[3] - y * m[2]) / det, (y * m[0] - x * m[1]) / det};
}
Map at_moment(const WorldLayer& l, double s) {  // Neville's scheme through s = 0, 1/2 and 1
  Map m;
  for (std::size_t k = 0; k < 6; ++k) {
    const double a = l.seen[0][k], b = l.seen[1][k], c = l.seen[2][k];
    const double ab = a + (b - a) * 2 * s, bc = b + (c - b) * (2 * s - 1);
    m[k] = ab + (bc - ab) * s;
  }
  return m;
}
bool alike(const Map& m) {
  const double u = std::hypot(m[0], m[1]), v = std::hypot(m[2], m[3]);
  return std::fabs(u - v) < 1e-9 * u && std::fabs(m[0] * m[2] + m[1] * m[3]) < 1e-9 * u * u;
}
// The picture itself where a turn, a mirror and one scale lay it.
Picture moved(Picture p, const Map& m) {
  const double size = std::hypot(m[0], m[1]);
  for (Region& r : p.regions) {
    r.half_width *= size;
    for (Contour& c : r.contours) {
      c.start = to(m, c.start);
      for (Segment& s : c.segments)
        for (P2& q : s.p) q = to(m, q);
    }
  }
  for (Draw& d : p.draws) {
    for (Map* its : {&d.paint.to_gradient, &d.to_edge}) {
      const Map g = *its;
      const P2 o = to(g, from(m, {0, 0})), x = to(g, from(m, {1, 0})) - o, y = to(g, from(m, {0, 1})) - o;
      *its = {x.x, x.y, y.x, y.y, o.x, o.y};
    }
  }
  return p;
}

double lit(double v) { return v > 0.04045 ? std::exp(2.4 * std::log((v + 0.055) / 1.055)) : v / 12.92; }

bool plus_in(const Picture& p, std::uint32_t group) {
  if (p.groups[group].is_mask) return false;
  if (p.groups[group].blend == Blend::Plus) return true;
  for (const Draw& d : p.draws) {
    if (d.group != group) continue;
    if (d.paint.source && plus_in(*d.paint.source, 0)) return true;
  }
  for (std::uint32_t g = group + 1; g < p.groups.size(); ++g)
    if (p.groups[g].parent == group && plus_in(p, g)) return true;
  return false;
}
struct Light {
  double c[3] = {0, 0, 0}, a = 0;
};
Light light_of(const Rgba& v, bool plus) {
  Light out{{v.r, v.g, v.b}, v.a};
  for (double& c : out.c) {
    const double under = plus && c > v.a ? v.a : c;  // of its own alpha
    const double own = v.a > 0 ? v.a * lit(under / v.a) : 0;
    c = plus ? own + (lit(c) - lit(under)) : own;
  }
  return out;
}

// ---- drawings on planes ------------------------------------------------------------------------------------------

using Three = std::array<double, 3>;
using Matrix = std::array<double, 9>;  // row by row

// x with m x = v, by Cramer's rule.
Three solved(const Matrix& m, const Three& v) {
  const auto det = [](const Matrix& a) {
    return a[0] * (a[4] * a[8] - a[5] * a[7]) - a[1] * (a[3] * a[8] - a[5] * a[6]) + a[2] * (a[3] * a[7] - a[4] * a[6]);
  };
  Three x;
  for (std::size_t c = 0; c < 3; ++c) {
    Matrix a = m;
    for (std::size_t k = 0; k < 3; ++k) a[3 * k + c] = v[k];
    x[c] = det(a) / det(m);
  }
  return x;
}

// A plane at one moment, asked a ray at a time: from a point `q` of the picture and a place `w` of the lens.
struct Ray {
  const Plane& plane;
  Matrix now;       // the picture to the frame
  Three shown;      // the third number of the picture on the plane, by which that map's third is the distance
  double part = 1;  // of the lens, where the plane comes too near for all of it

  Ray(const Plane& p, const std::array<Matrix, 3>& seen, double s) : plane(p) {
    const auto between = [&](double a, double b, double c) {
      const double ab = a + (b - a) * 2 * s, bc = b + (c - b) * (2 * s - 1);
      return ab + (bc - ab) * s;
    };
    std::array<Matrix, 3> whole{};
    for (std::size_t n = 0; n < 3; ++n)
      for (std::size_t k = 0; k < 9; ++k)
        for (std::size_t c = 0; c < 3; ++c) whole[n][k] += seen[n][k - k % 3 + c] * p.drawing[n][3 * c + k % 3];
    for (std::size_t k = 0; k < 9; ++k) now[k] = between(whole[0][k], whole[1][k], whole[2][k]);
    for (std::size_t k = 0; k < 3; ++k) shown[k] = between(p.drawing[0][6 + k], p.drawing[1][6 + k], p.drawing[2][6 + k]);
    const double o = radius({0, 0}), steep = std::hypot(radius({1, 0}) - o, radius({0, 1}) - o);
    if (steep > 0.9) part = 0.9 / steep;
  }
  double nearness(P2 p) const {
    const Three x = solved(now, {p.x, p.y, 1});
    return shown[0] * x[0] + shown[1] * x[1] + shown[2] * x[2];
  }
  double radius(P2 p) const { return part * 0.5 * plane.lens * (1 / plane.focus - nearness(p)); }
  // Where it comes from: p + w r(p) = q, halving the stretch that r lies in.
  P2 source(P2 q, P2 w) const {
    const double here = radius(q), way = radius(q - w) - here;  // `solved` is linear in what it solves for, so the radius is
    const auto held = [&](double t) { return std::fmax(-0.5 * plane.most, std::fmin(0.5 * plane.most, here + t * way)); };
    double lo = -(std::fabs(here) + 1) * 11, hi = -lo;
    for (int k = 0; k < 90; ++k) {
      const double t = 0.5 * (lo + hi);
      (held(t) > t ? lo : hi) = t;
    }
    return q - lo * w;
  }
  // The drawing's light there.
  Light light(const Picture& picture, P2 p, bool plus, const std::function<double()>& random, int draws) const {
    const double z = 1 / nearness(p);
    if (!(z > 0) || z <= plane.fades[0]) return {};
    const Three x = solved(now, {p.x, p.y, 1});  // the picture's (x, y, 1), over what is its map's third number there
    if (!(x[2] > 0)) return {};
    Light out = light_of(at_point(picture, {x[0] / x[2], x[1] / x[2]}, false, &random, false, draws), plus);
    const double left = z >= plane.fades[1] ? 1 : (z - plane.fades[0]) / (plane.fades[1] - plane.fades[0]);
    for (double& c : out.c) c *= left;
    out.a *= left;
    return out;
  }
};

// What a layer, or all that lies in one plane, makes of what is behind it, b: c + t b.
struct Turned {
  double c[3] = {0, 0, 0}, t[3] = {1, 1, 1};
  void lay(const Light& l, Blend blend) {  // over it
    for (int q = 0; q < 3; ++q) {
      const double by = blend == Blend::Normal ? 1 - l.a : blend == Blend::Plus ? 1 : 1 - l.a + l.c[q];
      c[q] *= by, t[q] *= by;
      if (blend != Blend::Multiply) c[q] += l.c[q];
    }
  }
};

// The page's words on what stands on a ground, one figure after another: `there` says of each layer, and of each plane after
// them, whether it is there (1), is gone (0), or is opaque (2).
struct Laying {
  const World& w;
  const std::vector<Turned>& shown;
  const std::vector<std::size_t>& plane;  // of each layer on one
  const std::vector<std::size_t>& order;  // from the back
  Three behind;

  std::size_t ground(std::size_t k) const { return w.layers.size() + plane[*w.layers[k].ground]; }
  Three operator()(std::vector<int> there, std::vector<bool> asked) const {
    for (std::size_t n = order.size(); n-- > 0;) {
      const std::size_t k = order[n];
      if (k >= w.layers.size() || !w.layers[k].ground || asked[k] || there[ground(k)] == 0) continue;
      asked[k] = true;
      const double a = 1 - shown[k].t[0];
      std::vector<int> with = there, without = there;
      with[k] = 2;
      without[k] = 0;
      with[ground(k)] = 0;
      const double some = std::fmax(a, 1e-9);
      const Three x = (*this)(with, asked), y = (*this)(without, asked);
      return {some * x[0] + (1 - some) * y[0], some * x[1] + (1 - some) * y[1], some * x[2] + (1 - some) * y[2]};
    }
    Three v = behind;
    for (std::size_t k : order) {
      if (there[k] == 0) continue;
      for (std::size_t q = 0; q < 3; ++q) v[q] = there[k] == 2 ? shown[k].c[q] / std::fmax(1 - shown[k].t[0], 1e-9) : shown[k].c[q] + shown[k].t[q] * v[q];
    }
    return v;
  }
};

// The light at moment `s` of pixel (i, j), or of that `place` in it alone: every point of the pixel is then there.
Three light_at(const World& w, double s, int i, int j, const P2* place, int side, const std::function<double()>& random, int draws) {
  const int points = side * side;
  const auto within = [&](double x, double y) { return place != nullptr ? *place : P2{i + x, j + y}; };
  std::vector<bool> plus;
  for (const WorldLayer& l : w.layers) plus.push_back(plus_in(*l.picture, 0));
  double light[3] = {lit(w.background[0]), lit(w.background[1]), lit(w.background[2])};
  std::vector<Turned> own(w.layers.size());  // by each, with its opacity and brightness, and after them by each plane
  std::vector<std::optional<Ray>> rays(w.layers.size());
  bool planes = false;
  // Which lie in one plane: those who are as near at three points of the frame at each of the three instants.
  std::vector<std::size_t> plane(w.layers.size(), 0), first;  // and the first that lies on nothing, by when it is painted
  std::vector<std::vector<std::size_t>> on;
  for (std::size_t k = 0; k < w.layers.size(); ++k) {
    const WorldLayer& l = w.layers[k];
    if (!l.plane) continue;
    planes = true;
    std::size_t root = k;
    while (l.leans() && w.layers[root].ground) root = *w.layers[root].ground;
    rays[k].emplace(*l.plane, w.layers[root].plane->seen, s);
    if (!l.leans()) continue;
    const auto near = [&](std::size_t r) {
      std::vector<double> all;
      for (const double instant : {0.0, 0.5, 1.0}) {
        const Ray ray(*w.layers[r].plane, w.layers[r].plane->seen, instant);
        for (const P2 p : {P2{0, 0}, P2{double(w.width), 0}, P2{0, double(w.height)}}) all.push_back(ray.nearness(p));
      }
      return all;
    };
    std::size_t n = 0;
    for (; n < on.size(); ++n) {
      const std::vector<double> a = near(root), b = near(first[n]);
      double off = 0, size = 0;
      for (std::size_t q = 0; q < a.size(); ++q) off = std::fmax(off, std::fabs(a[q] - b[q])), size = std::fmax(size, std::fabs(a[q]));
      if (off <= 1e-6 * size) break;
    }
    if (n == on.size()) on.emplace_back(), first.push_back(root);
    plane[k] = n;
    on[n].push_back(k);
    if (!l.ground && l.painted < w.layers[first[n]].painted) first[n] = k;
  }
  // Rays through all of the pixel and the lens, the same for all: each in a small square of the one, and in one of the other.
  struct OneRay {
    P2 q, w;
  };
  std::vector<OneRay> cast;
  if (planes) {
    std::vector<int> turn(static_cast<std::size_t>(points));
    for (int n = 0; n < points; ++n) turn[std::size_t(n)] = n;
    for (int n = points; n-- > 1;) std::swap(turn[std::size_t(n)], turn[std::size_t(std::min(n, int(random() * (n + 1))))]);
    for (int n = 0; n < points; ++n) {
      const double r = std::sqrt((n % side + random()) / side), at = 2 * M_PI * (n / side + random()) / side;
      const int m = turn[std::size_t(n)];
      cast.push_back({within((m % side + random()) / side, (m / side + random()) / side), {r * std::cos(at), r * std::sin(at)}});
    }
  }
  std::vector<std::vector<Turned>> met(on.size());  // by plane: what each ray meets
  for (std::size_t n = 0; n < on.size(); ++n) {
    // By when they are painted: what has something beneath it that is painted later comes after that, and among those who do by
    // the latest of what is between.
    std::vector<std::pair<std::vector<std::size_t>, std::size_t>> by;
    for (const std::size_t k : on[n]) {
      std::vector<std::size_t> up{w.layers[k].painted};  // from the ground up to it
      for (std::size_t q = k; w.layers[q].ground;) q = *w.layers[q].ground, up.insert(up.begin(), w.layers[q].painted);
      std::vector<std::size_t> waits;
      for (auto from = up.begin(); from != up.end();) {
        const auto latest = std::max_element(from, up.end());
        waits.push_back(*latest);
        from = latest + 1;
      }
      by.push_back({waits, k});
    }
    std::sort(by.begin(), by.end());
    // They are laid on one another where the ray meets them.
    for (const OneRay& ray : cast) {
      const P2 p = rays[first[n]]->source(ray.q, ray.w);
      Turned here;
      for (const auto& [waits, k] : by) {
        Light v = rays[k]->light(*w.layers[k].picture, p, plus[k], random, draws);
        for (double& c : v.c) c *= w.layers[k].opacity * w.layers[k].brightness;
        v.a *= w.layers[k].opacity;
        here.lay(v, w.layers[k].blend);
      }
      met[n].push_back(here);
    }
  }
  for (std::size_t k = 0; k < w.layers.size(); ++k) {  // from the back
    const WorldLayer& l = w.layers[k];
    if (l.leans()) continue;
    if (l.plane) {
      Light sum;
      for (int b = 0; b < side; ++b)
        for (int a = 0; a < side; ++a) {
          const double r = std::sqrt((a + random()) / side), turn = 2 * M_PI * (b + random()) / side;
          const P2 p = rays[k]->source(within(random(), random()), {r * std::cos(turn), r * std::sin(turn)});
          const Light v = rays[k]->light(*l.picture, p, plus[k], random, draws);
          for (int q = 0; q < 3; ++q) sum.c[q] += v.c[q] / points;
          sum.a += v.a / points;
        }
      for (double& c : sum.c) c *= l.opacity * l.brightness;
      sum.a *= l.opacity;
      own[k].lay(sum, l.blend);
      continue;
    }
    const Map map = at_moment(l, s);
    const double soft = l.blur <= 0.7 ? 0 : l.blur >= 1.4 ? 1 : (l.blur - 0.7) / 0.7;
    Light sum;
    const auto add = [&](const Light& v, double part) {
      for (int q = 0; q < 3; ++q) sum.c[q] += part * v.c[q];
      sum.a += part * v.a;
    };
    if (soft < 1) {
      const bool straight = alike(map);
      Picture there;
      if (straight) {
        there = moved(*l.picture, map);
      } else {
        for (const Draw& d : l.picture->draws)
          if (((d.paint.image && !d.paint.pointwise) || (d.paint.base && d.paint.base->image)) && d.paint.kind != Paint::Kind::Linear && d.paint.kind != Paint::Kind::Radial)  // whose grain is read at points
            throw Refused("an image in a sharp layer that is stretched, by points");
      }
      Rgba v;
      for (int b = 0; b < side; ++b)
        for (int a = 0; a < side; ++a) {
          const P2 q = within((a + random()) / side, (b + random()) / side);
          const Rgba c = straight ? at_point(there, q, false, &random, true, draws) : at_point(*l.picture, from(map, q), false, &random, true, draws);
          v = {v.r + c.r / points, v.g + c.g / points, v.b + c.b / points, v.a + c.a / points};
        }
      add(light_of(v, plus[k]), 1 - soft);
    }
    if (soft > 0)
      for (int b = 0; b < side; ++b)
        for (int a = 0; a < side; ++a) {
          // A point of the pixel, and one of the disc about it, whose radius has the square root's distribution.
          const double r = 0.5 * l.blur * std::sqrt((a + random()) / side), turn = 2 * M_PI * (b + random()) / side;
          const P2 q = within(random(), random()) + P2{r * std::cos(turn), r * std::sin(turn)};
          add(light_of(at_point(*l.picture, from(map, q), false, &random, false, draws), plus[k]), soft / points);
        }
    const double a = sum.a * l.opacity;
    for (int q = 0; q < 3; ++q) sum.c[q] *= l.opacity * l.brightness;
    sum.a = a;
    own[k].lay(sum, l.blend);
    for (int q = 0; q < 3; ++q) {
      const double c = sum.c[q];
      if (l.blend == Blend::Normal) light[q] = c + light[q] * (1 - a);
      if (l.blend == Blend::Plus) light[q] += c;
      if (l.blend == Blend::Multiply) light[q] *= 1 - a + c;
    }
  }
  if (planes) {
    // Ray by ray: what it meets of each plane, laid in the order in which it meets it.
    for (double& v : light) v = 0;
    std::vector<double> z(w.layers.size() + on.size());
    for (std::size_t k = 0; k < w.layers.size(); ++k) {
      const WorldLayer& l = w.layers[k];
      const double ab = l.z[0] + (l.z[1] - l.z[0]) * 2 * s, bc = l.z[1] + (l.z[2] - l.z[1]) * (2 * s - 1);
      z[k] = 1 / (ab + (bc - ab) * s);
    }
    const auto painted = [&](std::size_t k) { return w.layers[k < w.layers.size() ? k : first[k - w.layers.size()]].painted; };
    // An upright layer that a plane passes here, but for the one it stands on, is asked by the ray too: where some rays meet
    // that plane before it and others behind it, and there is something drawn on the plane.
    std::vector<bool> passed(w.layers.size(), false);
    for (std::size_t n = 0; n < on.size(); ++n) {
      const auto nothing = [](const Turned& v) { return v.c[0] == 0 && v.c[1] == 0 && v.c[2] == 0 && v.t[0] == 1 && v.t[1] == 1 && v.t[2] == 1; };
      if (std::all_of(met[n].begin(), met[n].end(), nothing)) continue;
      const Ray& ray = *rays[first[n]];
      const double o = ray.nearness({0, 0});
      const P2 slope{ray.nearness({1, 0}) - o, ray.nearness({0, 1}) - o};
      const double steep = std::hypot(slope.x, slope.y);
      double least = INFINITY, most = -INFINITY;
      for (int c = 0; c < 8 && steep > 0; ++c) {  // it is the nearest and the farthest at a corner, through the lens's rim up or down the slope
        const double v = ray.nearness(ray.source(within(c % 2, c / 2 % 2), ((c < 4 ? 1 : -1) / steep) * slope));
        least = std::fmin(least, v), most = std::fmax(most, v);
      }
      for (std::size_t k = 0; k < w.layers.size(); ++k) {
        const WorldLayer& l = w.layers[k];
        if (l.leans() || (l.ground && plane[*l.ground] == n)) continue;
        const double same = 1e-6 * std::fmax(z[k], std::fmax(std::fabs(least), std::fabs(most)));
        if (least < z[k] - same && most > z[k] + same) passed[k] = true;
      }
    }
    std::vector<std::size_t> order;
    for (std::size_t n = 0; n < cast.size(); ++n) {
      std::vector<Turned> here = own;
      order.clear();
      for (std::size_t k = 0; k < w.layers.size(); ++k) {
        const WorldLayer& l = w.layers[k];
        if (l.leans()) continue;
        order.push_back(k);
        if (!passed[k]) continue;
        Light v;
        if (l.plane) {
          v = rays[k]->light(*l.picture, rays[k]->source(cast[n].q, cast[n].w), plus[k], random, draws);
        } else {
          // Its disc is even, and lies as those of the planes do: what is before the focus is turned over.
          const double r = (1 / w.layers[first[0]].plane->focus < z[k] ? -0.5 : 0.5) * l.blur;
          v = light_of(at_point(*l.picture, from(at_moment(l, s), cast[n].q - r * cast[n].w), false, &random, false, draws), plus[k]);
        }
        for (double& c : v.c) c *= l.opacity * l.brightness;
        v.a *= l.opacity;
        here[k] = {};
        here[k].lay(v, l.blend);
      }
      // The planes, the farthest first, each directly behind the first that is nearer.
      std::vector<std::size_t> grounds;
      for (std::size_t k = 0; k < on.size(); ++k) {
        const Ray& ray = *rays[first[k]];
        here.push_back(met[k][n]);
        z[w.layers.size() + k] = ray.nearness(ray.source(cast[n].q, cast[n].w));
        grounds.push_back(w.layers.size() + k);
      }
      const auto behind = [&](std::size_t a, std::size_t b) {  // at one distance, what is painted first
        return std::fabs(z[a] - z[b]) <= 1e-6 * std::fmax(std::fabs(z[a]), std::fabs(z[b])) ? painted(a) < painted(b) : z[a] < z[b];
      };
      std::stable_sort(grounds.begin(), grounds.end(), behind);
      for (std::size_t g : grounds) {
        std::size_t at = 0;
        while (at < order.size() && (order[at] >= w.layers.size() || !behind(g, order[at]))) ++at;
        order.insert(order.begin() + std::ptrdiff_t(at), g);
      }
      const Laying laying{w, here, plane, order, {lit(w.background[0]), lit(w.background[1]), lit(w.background[2])}};
      const Three v = laying(std::vector<int>(here.size(), 1), std::vector<bool>(here.size(), false));
      for (std::size_t c = 0; c < 3; ++c) light[c] += v[c] / double(cast.size());
    }
  }
  return {light[0], light[1], light[2]};
}

}  // namespace

std::array<double, 3> light_by_points(const World& w, int i, int j, int moments, int side, const std::function<double()>& random,
                                      int draws) {
  std::array<double, 3> mean{0, 0, 0};
  for (int m = 0; m < moments; ++m) {
    const Three v = light_at(w, (m + random()) / moments, i, j, nullptr, side, random, draws);
    for (std::size_t q = 0; q < 3; ++q) mean[q] += v[q] / moments;
  }
  return mean;
}

std::array<double, 4> given_by_points(const World& w, const Picture& over, const Gives& gives, P2 corner, double size, int places, int side,
                                      const std::function<double()>& random) {
  std::array<double, 4> mean{0, 0, 0, 0};
  for (int n = 0; n < places * places; ++n) {
    const P2 q = corner + size * P2{(n % places + random()) / places, (n / places + random()) / places};
    const double s = random();
    // What so few rays leave to chance is off to one side by as much less as there are more of them: twice what both halves say, less their mean.
    std::array<Three, 2> half;
    const Rgba c = over.draws.empty() ? Rgba{} : at_point(over, q, false);
    const auto given = [&](Three v) {
      for (std::size_t k = 0; k < 3; ++k) {
        const double o = k == 0 ? c.r : k == 1 ? c.g : c.b;
        const double code = v[k] > 0.0031308 ? 1.055 * std::exp(std::log(v[k]) / 2.4) - 0.055 : 12.92 * v[k];
        if (c.a > 0 || o > 0) v[k] = lit(o + (1 - c.a) * code);
      }
      return gives.of(v);
    };
    for (Three& h : half) h = light_at(w, s, int(std::floor(q.x)), int(std::floor(q.y)), &q, side, random, 1);
    const Rgba both = given({0.5 * (half[0][0] + half[1][0]), 0.5 * (half[0][1] + half[1][1]), 0.5 * (half[0][2] + half[1][2])}), a = given(half[0]), b = given(half[1]);
    const double v[4] = {2 * both.r - 0.5 * (a.r + b.r), 2 * both.g - 0.5 * (a.g + b.g), 2 * both.b - 0.5 * (a.b + b.b), 2 * both.a - 0.5 * (a.a + b.a)};
    for (std::size_t k = 0; k < 4; ++k) mean[k] += v[k] / (places * places);
  }
  return mean;
}

}  // namespace palladion::reference
