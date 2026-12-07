#include <cmath>
#include <stdexcept>
#include <string>

#include "palladion/curve/path.h"

namespace palladion::curve {

double max_scale(const Affine& m) {
  // Largest singular value of [a c; b d]: s^2 = (T + sqrt(T^2 - 4 det^2)) / 2.
  double a = m.a, b = m.b, c = m.c, d = m.d;
  double t = a * a + b * b + c * c + d * d, det = a * d - b * c;
  double disc = t * t - 4 * det * det;
  return std::sqrt((t + std::sqrt(disc > 0 ? disc : 0)) / 2);
}

int verb_points(Verb v) {
  switch (v) {
    case Verb::Move:
    case Verb::Line: return 1;
    case Verb::Quad: return 2;
    case Verb::Cubic: return 3;
    case Verb::Close: return 0;
  }
  throw std::invalid_argument("unknown path verb");
}

Path Path::from(std::span<const Verb> verbs, std::span<const Point> points) {
  Path p;
  size_t k = 0;
  for (size_t i = 0; i < verbs.size(); ++i) {
    Verb v = verbs[i];
    if (uint8_t(v) > uint8_t(Verb::Close)) throw std::invalid_argument("path verb " + std::to_string(i) + " is unknown");
    if (v != Verb::Move && !p.begun_)
      throw std::invalid_argument("path verb " + std::to_string(i) + " precedes the first move");
    size_t n = size_t(verb_points(v));
    if (k + n > points.size()) throw std::invalid_argument("path has fewer points than its verbs need");
    for (size_t j = 0; j < n; ++j)
      if (!std::isfinite(points[k + j].x) || !std::isfinite(points[k + j].y))
        throw std::invalid_argument("path point " + std::to_string(k + j) + " is not finite");
    p.verbs_.push_back(v);
    p.points_.insert(p.points_.end(), points.begin() + k, points.begin() + k + n);
    k += n;
    p.begun_ = true;
  }
  if (k != points.size()) throw std::invalid_argument("path has more points than its verbs use");
  return p;
}

void Path::need_subpath() const {
  if (!begun_) throw std::logic_error("path: a segment needs a move first");
}

Path& Path::move_to(Point p) {
  verbs_.push_back(Verb::Move);
  points_.push_back(p);
  begun_ = true;
  return *this;
}
Path& Path::line_to(Point p) {
  need_subpath();
  verbs_.push_back(Verb::Line);
  points_.push_back(p);
  return *this;
}
Path& Path::quad_to(Point c, Point p) {
  need_subpath();
  verbs_.push_back(Verb::Quad);
  points_.insert(points_.end(), {c, p});
  return *this;
}
Path& Path::cubic_to(Point c1, Point c2, Point p) {
  need_subpath();
  verbs_.push_back(Verb::Cubic);
  points_.insert(points_.end(), {c1, c2, p});
  return *this;
}
Path& Path::close() {
  need_subpath();
  verbs_.push_back(Verb::Close);
  return *this;
}

}  // namespace palladion::curve
