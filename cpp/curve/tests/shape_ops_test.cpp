// Shape operations' results (rust/palladion_vector, C2) through this library: a boolean's outline is a
// path like any other, so it trims, dashes, morphs and strokes with no conversion.
#include <gtest/gtest.h>

#include <cctype>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "geometry.h"
#include "palladion/curve/dash.h"
#include "palladion/curve/morph.h"
#include "palladion/curve/shape_key.h"
#include "palladion/curve/stroke.h"
#include "palladion/curve/trim.h"

using namespace palladion::curve;

namespace {

struct Result {
  std::string name;
  int contours = 0;
  double area = 0;
  PathD path;
};

// Path data as the crate writes it: absolute M, L, Q, C and Z, the letter kept while it repeats.
PathD parse(const std::string& d) {
  PathD p;
  std::string spaced;
  for (char c : d) {
    if (c == ',') c = ' ';
    if (std::isalpha(static_cast<unsigned char>(c)) && c != 'e') spaced += ' ', spaced += c, spaced += ' ';
    else spaced += c;
  }
  std::istringstream in(spaced);
  Verb verb = Verb::Move;
  for (std::string token; in >> token;) {
    std::size_t have = 0;
    switch (token[0]) {
      case 'M': verb = Verb::Move; break;
      case 'L': verb = Verb::Line; break;
      case 'Q': verb = Verb::Quad; break;
      case 'C': verb = Verb::Cubic; break;
      case 'Z': p.verbs.push_back(std::uint8_t(Verb::Close)); continue;
      default: p.points.push_back(std::stod(token)), have = 1;
    }
    p.verbs.push_back(std::uint8_t(verb));
    for (; have < 2 * std::size_t(verb_points(verb)); ++have) {
      double v = 0;
      in >> v;
      p.points.push_back(v);
    }
  }
  return p;
}

std::vector<Result> results() {
  std::ifstream file(PALLADION_SHAPE_RESULTS);
  std::vector<Result> out;
  for (std::string line; std::getline(file, line);) {
    if (line.empty() || line[0] == '#') continue;
    std::istringstream in(line);
    std::string name, contours, area, path;
    std::getline(in, name, '\t'), std::getline(in, contours, '\t'), std::getline(in, area, '\t'), std::getline(in, path);
    out.push_back({name, std::stoi(contours), std::stod(area), parse(path)});
  }
  return out;
}

double filled(const PathD& p) { return curve_test::nonzero_fill(to_path(p), -3, 3, 20000).area; }

TEST(ShapeOps, FillsToTheAreaTheCrateStates) {
  const auto all = results();
  ASSERT_EQ(all.size(), 5u);
  for (const Result& r : all) {
    EXPECT_NEAR(filled(r.path), r.area, 2e-3) << r.name;
    EXPECT_EQ(Spline::of(r.path).subpaths().size(), std::size_t(r.contours)) << r.name;
  }
}

TEST(ShapeOps, TrimsAndDashesByArcLength) {
  for (const Result& r : results()) {
    const double total = ArcLengths(Spline::of(r.path)).total();
    const PathD part = trim(r.path, 0.2, 0.7, TrimMode::ArcLength);
    EXPECT_NEAR(ArcLengths(Spline::of(part)).total(), 0.5 * total, 1e-9 * total) << r.name;
    // On and off alike over a whole number of periods a contour: half of it is painted.
    const Spline spline = Spline::of(r.path);
    if (spline.subpaths().size() == 1) {
      const PathD dashed = dash(r.path, DashPattern{{total / 20, total / 20}, 0});
      EXPECT_NEAR(ArcLengths(Spline::of(dashed)).total(), 0.5 * total, 1e-9 * total) << r.name;
    }
  }
}

TEST(ShapeOps, MorphsBetweenResults) {
  const auto all = results();
  for (std::size_t i = 0; i + 1 < all.size(); ++i) {
    const Aligned a = align(manim_points(all[i].path), manim_points(all[i + 1].path), MorphRule::Topology);
    ASSERT_EQ(a.source.size(), a.target.size());
    EXPECT_NEAR(filled({a.verbs, a.source}), all[i].area, 2e-3) << all[i].name;
    EXPECT_NEAR(filled({a.verbs, a.target}), all[i + 1].area, 2e-3) << all[i + 1].name;
  }
}

TEST(ShapeOps, StrokesWithoutSpikes) {
  // A sliver or an edge of no length would show as a join far outside the stroke's own width; real
  // corners change the area by a few squares of the width.
  StrokeStyle style;
  style.width = 0.02f;
  style.miter_limit = 100;
  for (const Result& r : results()) {
    const double length = ArcLengths(Spline::of(r.path)).total();
    const double area = curve_test::nonzero_fill(stroke(to_path(r.path), style, 1e-4f), -3, 3, 20000).area;
    EXPECT_NEAR(area, 0.02 * length, 0.02 * 0.02 * 20) << r.name;
  }
}

}  // namespace
