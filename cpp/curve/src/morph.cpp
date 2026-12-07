// align() under MorphRule::Manim ports VMobject.align_points of Manim Community 0.20.1 with its
// helpers (get_subpaths, the null subpath and the dropping of useless end points in its
// get_nth_subpath, insert_n_curves_to_point_list, and manim.utils.bezier's bezier_remap and
// subdivide_bezier with its subdivision matrix); morph_points() its interpolate; and
// path_of_manim_points() the subpath rule of Camera.set_cairo_context_path (MIT licence,
// MANIM_LICENSE beside this file).
#include "palladion/curve/morph.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace palladion::curve {

namespace {

using Points = std::vector<double>;  // x, y interleaved

// numpy.isclose(a, b) with Manim's tolerance_for_point_equality: relative to b.
bool close(double a, double b) { return std::fabs(a - b) <= 1e-6 + 1e-5 * std::fabs(b); }
// VMobject.consider_points_equals(a, b) on points whose z is zero.
bool points_equal(const double* a, const double* b) { return close(a[0], b[0]) && close(a[1], b[1]); }

struct Range {
  std::size_t begin = 0, end = 0;  // in points
  std::size_t size() const { return end - begin; }
};

// VMobject.get_subpaths: a new subpath begins at each curve that does not start where the last
// one ended.
std::vector<Range> subpaths_of(std::span<const double> p) {
  std::vector<Range> out;
  const std::size_t n = p.size() / 2;
  std::size_t begin = 0;
  for (std::size_t k = 4; k < n; k += 4) {
    if (!points_equal(&p[2 * (k - 1)], &p[2 * k])) {
      out.push_back({begin, k});
      begin = k;
    }
  }
  if (n > begin) out.push_back({begin, n});
  return out;
}

// A subpath without the curves at its end that add nothing (Manim issue 1959): while more than
// one curve is left and the last four points all equal the point before them, they go.
Range without_useless_end(std::span<const double> p, Range r) {
  while (r.size() > 4) {
    const double* before = &p[2 * (r.end - 5)];
    bool useless = true;
    for (std::size_t k = r.end - 4; k < r.end; ++k) useless = useless && points_equal(&p[2 * k], before);
    if (!useless) break;
    r.end -= 4;
  }
  return r;
}

// manim.utils.bezier.subdivide_bezier for a cubic: `divisions` curves of the same shape, cut at
// i / divisions, by the subdivision matrix (integers over divisions cubed) times the points.
void subdivide(const double* c, std::size_t divisions, Points& out) {
  if (divisions == 1) {
    out.insert(out.end(), c, c + 8);
    return;
  }
  const double n = double(divisions), cube = n * n * n;
  for (std::size_t k = 0; k < divisions; ++k) {
    const double i = double(k), i2 = i * i, i3 = i2 * i, ip1 = i + 1, ip12 = ip1 * ip1, ip13 = ip12 * ip1;
    const double nmi = n - i, nmi2 = nmi * nmi, nmi3 = nmi2 * nmi;
    const double nmim1 = nmi - 1, nmim12 = nmim1 * nmim1, nmim13 = nmim12 * nmim1;
    const double m[16] = {nmi3,           3 * nmi2 * i,                           3 * nmi * i2,                           i3,
                          nmi2 * nmim1,   2 * nmi * nmim1 * i + nmi2 * ip1,       nmim1 * i2 + 2 * nmi * i * ip1,         i2 * ip1,
                          nmi * nmim12,   nmim12 * i + 2 * nmi * nmim1 * ip1,     2 * nmim1 * i * ip1 + nmi * ip12,       i * ip12,
                          nmim13,         3 * nmim12 * ip1,                       3 * nmim1 * ip12,                       ip13};
    for (int r = 0; r < 4; ++r)
      for (int d = 0; d < 2; ++d) {
        double acc = (m[4 * r] / cube) * c[d];
        for (int j = 1; j < 4; ++j) acc = acc + (m[4 * r + j] / cube) * c[2 * j + d];
        out.push_back(acc);
      }
  }
}

// VMobject.insert_n_curves_to_point_list through bezier_remap: the curves of `p` subdivided into
// `total` curves, curve k into as many parts as there are i < total with i * count / total == k.
void remap(std::span<const double> p, std::size_t total, Points& out) {
  const std::size_t count = p.size() / 8;
  std::size_t i = 0;
  for (std::size_t k = 0; k < count; ++k) {
    std::size_t parts = 0;
    while (i < total && i * count / total == k) ++i, ++parts;
    // A part count of zero cannot arise: total >= count gives every curve at least one i.
    subdivide(&p[8 * k], parts, out);
  }
}

Aligned align_manim(std::span<const double> source, std::span<const double> target) {
  Aligned out;
  // "This shortcut can be a bit over eager", as Manim's own comment has it: equal point counts
  // are taken as aligned, whatever the subpaths.
  if (source.size() == target.size()) {
    out.source.assign(source.begin(), source.end());
    out.target.assign(target.begin(), target.end());
    return out;
  }
  // A shape with no points becomes one null curve at its centre, which for no points is the origin.
  const double null_curve[8] = {0, 0, 0, 0, 0, 0, 0, 0};
  const std::span<const double> shape[2] = {source.empty() ? std::span<const double>(null_curve) : source,
                                            target.empty() ? std::span<const double>(null_curve) : target};
  const std::vector<Range> subpaths[2] = {subpaths_of(shape[0]), subpaths_of(shape[1])};
  const std::size_t n = std::max(subpaths[0].size(), subpaths[1].size());
  Points* result[2] = {&out.source, &out.target};
  for (std::size_t k = 0; k < n; ++k) {
    Points sub[2];
    for (int s = 0; s < 2; ++s) {
      const auto& p = shape[s];
      if (k >= subpaths[s].size()) {
        // A null subpath at the very end: the last point of the last subpath, four times.
        const double* last = &p[2 * (subpaths[s].back().end - 1)];
        for (int j = 0; j < 4; ++j) sub[s].insert(sub[s].end(), last, last + 2);
      } else {
        const Range r = without_useless_end(p, subpaths[s][k]);
        sub[s].assign(p.begin() + std::ptrdiff_t(2 * r.begin), p.begin() + std::ptrdiff_t(2 * r.end));
      }
    }
    const std::size_t curves = std::max(sub[0].size(), sub[1].size()) / 8;
    for (int s = 0; s < 2; ++s) remap(sub[s], curves, *result[s]);
  }
  return out;
}

void require_layout(std::span<const double> p, const char* what) {
  if (p.size() % 8) throw std::invalid_argument(std::string("morph: the ") + what + "'s points are not four per curve");
}

}  // namespace

Aligned align(std::span<const double> source, std::span<const double> target, MorphRule rule) {
  require_layout(source, "source");
  require_layout(target, "target");
  switch (rule) {
    case MorphRule::Manim: return align_manim(source, target);
    default: throw std::invalid_argument("morph: an unknown rule");
  }
}

std::vector<double> morph_points(const Aligned& aligned, double t) {
  if (aligned.source.size() != aligned.target.size())
    throw std::invalid_argument("morph: the aligned arrays differ in length");
  std::vector<double> out(aligned.source.size());
  const double s = 1 - t;
  for (std::size_t i = 0; i < out.size(); ++i) out[i] = s * aligned.source[i] + t * aligned.target[i];
  return out;
}

PathD path_of_manim_points(std::span<const double> p) {
  require_layout(p, "path");
  PathD out;
  const std::size_t n = p.size() / 2;
  std::size_t begin = 0;
  auto subpath = [&](std::size_t from, std::size_t to) {
    out.verbs.push_back(std::uint8_t(Verb::Move));
    out.points.insert(out.points.end(), {p[2 * from], p[2 * from + 1]});
    for (std::size_t k = from; k < to; k += 4) {
      out.verbs.push_back(std::uint8_t(Verb::Cubic));
      out.points.insert(out.points.end(), p.begin() + std::ptrdiff_t(2 * k + 2), p.begin() + std::ptrdiff_t(2 * k + 8));
    }
    if (points_equal(&p[2 * from], &p[2 * (to - 1)])) out.verbs.push_back(std::uint8_t(Verb::Close));
  };
  for (std::size_t k = 4; k < n; k += 4) {
    if (!points_equal(&p[2 * (k - 1)], &p[2 * k])) {
      subpath(begin, k);
      begin = k;
    }
  }
  if (n > begin) subpath(begin, n);
  return out;
}

}  // namespace palladion::curve
