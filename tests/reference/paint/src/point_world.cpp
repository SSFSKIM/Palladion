#include "palladion/reference/point_world.h"

#include <cmath>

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
    const Map g = d.paint.to_gradient;
    const P2 o = to(g, from(m, {0, 0})), x = to(g, from(m, {1, 0})) - o, y = to(g, from(m, {0, 1})) - o;
    d.paint.to_gradient = {x.x, x.y, y.x, y.y, o.x, o.y};
  }
  return p;
}

double lit(double v) { return v > 0.04045 ? std::exp(2.4 * std::log((v + 0.055) / 1.055)) : v / 12.92; }

bool plus_in(const Picture& p, std::uint32_t group) {
  if (p.groups[group].is_mask) return false;
  if (p.groups[group].blend == Blend::Plus) return true;
  for (const Draw& d : p.draws)
    if (d.group == group && d.paint.source && plus_in(*d.paint.source, 0)) return true;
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

}  // namespace

std::array<double, 3> light_by_points(const World& w, int i, int j, int moments, int side, const std::function<double()>& random,
                                      int draws) {
  std::array<double, 3> mean{0, 0, 0};
  const int points = side * side;
  std::vector<bool> plus;
  for (const WorldLayer& l : w.layers) plus.push_back(plus_in(*l.picture, 0));
  for (int m = 0; m < moments; ++m) {
    const double s = (m + random()) / moments;
    double light[3] = {lit(w.background[0]), lit(w.background[1]), lit(w.background[2])};
    for (std::size_t k = 0; k < w.layers.size(); ++k) {  // from the back
      const WorldLayer& l = w.layers[k];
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
            if (d.paint.kind == Paint::Kind::Image) throw Refused("an image in a sharp layer that is stretched, by points");
        }
        Rgba v;
        for (int b = 0; b < side; ++b)
          for (int a = 0; a < side; ++a) {
            const P2 q{i + (a + random()) / side, j + (b + random()) / side};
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
            const P2 q{i + random() + r * std::cos(turn), j + random() + r * std::sin(turn)};
            add(light_of(at_point(*l.picture, from(map, q), false, &random, false, draws), plus[k]), soft / points);
          }
      const double a = sum.a * l.opacity;
      for (int q = 0; q < 3; ++q) {
        const double c = sum.c[q] * l.opacity * l.brightness;
        if (l.blend == Blend::Normal) light[q] = c + light[q] * (1 - a);
        if (l.blend == Blend::Plus) light[q] += c;
        if (l.blend == Blend::Multiply) light[q] *= 1 - a + c;
      }
    }
    for (std::size_t q = 0; q < 3; ++q) mean[q] += light[q] / moments;
  }
  return mean;
}

}  // namespace palladion::reference
