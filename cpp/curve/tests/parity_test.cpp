// V2's curve operations against goldens of the pinned Manim (tests/parity/goldens/v2_*.json,
// made by tests/parity/generators/v2_paths.py): partial paths, dashes and the shape key.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "json_lite.h"
#include "palladion/curve/dash.h"
#include "palladion/curve/shape_key.h"
#include "palladion/curve/trim.h"

using namespace palladion::curve;

namespace {

json_lite::Value golden(const std::string& name) {
  const auto v = json_lite::read_file(std::string(PALLADION_PARITY_GOLDENS) + "/" + name);
  EXPECT_EQ(v["manim"].s, "0.20.1");
  return v;
}

bool near(double a, double b) { return std::fabs(a - b) <= 1e-6 + 1e-5 * std::fabs(b); }

// Manim's points (four per curve) as the SDK emits them: a move per subpath (where a curve does
// not start at the previous end), a cubic per curve, a close where a subpath ends on its start.
PathD from_manim(const std::vector<double>& p) {
  PathD out;
  const std::size_t curves = p.size() / 8;
  std::size_t sub_start = 0;
  auto close_if = [&](std::size_t last_end) {
    if (near(p[last_end], p[sub_start]) && near(p[last_end + 1], p[sub_start + 1]))
      out.verbs.push_back(std::uint8_t(Verb::Close));
  };
  for (std::size_t c = 0; c < curves; ++c) {
    const std::size_t o = 8 * c;
    if (c == 0 || !(near(p[o], p[o - 2]) && near(p[o + 1], p[o - 1]))) {
      if (c > 0) close_if(o - 2);
      sub_start = o;
      out.verbs.push_back(std::uint8_t(Verb::Move));
      out.points.insert(out.points.end(), {p[o], p[o + 1]});
    }
    out.verbs.push_back(std::uint8_t(Verb::Cubic));
    out.points.insert(out.points.end(), p.begin() + std::ptrdiff_t(o + 2), p.begin() + std::ptrdiff_t(o + 8));
  }
  if (curves) close_if(p.size() - 2);
  return out;
}

// A path of moves, cubics and closes back to Manim's points.
std::vector<double> to_manim(const PathD& path) {
  std::vector<double> out;
  double x = 0, y = 0;
  std::size_t k = 0;
  for (std::uint8_t v : path.verbs) {
    switch (Verb(v)) {
      case Verb::Move: x = path.points[k], y = path.points[k + 1], k += 2; break;
      case Verb::Cubic:
        out.insert(out.end(), {x, y});
        out.insert(out.end(), path.points.begin() + std::ptrdiff_t(k), path.points.begin() + std::ptrdiff_t(k + 6));
        x = path.points[k + 4], y = path.points[k + 5], k += 6;
        break;
      case Verb::Close: break;
      default: ADD_FAILURE() << "unexpected verb " << int(v);
    }
  }
  return out;
}

// Without curves shorter than 1e-9 (a sliver Manim's chord estimate leaves at a joint).
std::vector<double> without_slivers(const std::vector<double>& p) {
  std::vector<double> out;
  for (std::size_t o = 0; o + 8 <= p.size(); o += 8) {
    if (!std::all_of(p.begin() + std::ptrdiff_t(o), p.begin() + std::ptrdiff_t(o + 8), [](double v) { return std::isfinite(v); })) {
      out.insert(out.end(), p.begin() + std::ptrdiff_t(o), p.begin() + std::ptrdiff_t(o + 8));  // kept, so it fails
      continue;
    }
    double extent = 0;
    for (int k = 1; k < 4; ++k) extent = std::max({extent, std::fabs(p[o + 2 * k] - p[o]), std::fabs(p[o + 2 * k + 1] - p[o + 1])});
    if (extent >= 1e-9) out.insert(out.end(), p.begin() + std::ptrdiff_t(o), p.begin() + std::ptrdiff_t(o + 8));
  }
  return out;
}

double max_diff(const std::vector<double>& a, const std::vector<double>& b) {
  if (a.size() != b.size()) return INFINITY;
  double m = 0;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (!std::isfinite(a[i]) || !std::isfinite(b[i])) return INFINITY;
    m = std::max(m, std::fabs(a[i] - b[i]));
  }
  return m;
}

}  // namespace

TEST(Parity, PartialPathsByProportionOfCurves) {
  const auto g = golden("v2_partial.json");
  for (const auto& c : g["cases"].a) {
    const auto points = c["points"].numbers();
    const PathD path = from_manim(points);
    SCOPED_TRACE(c["shape"].s + " [" + std::to_string(c["a"].n) + ", " + std::to_string(c["b"].n) + "]");
    // Create's parity stands on this: one curve per Manim curve.
    ASSERT_EQ(Spline::of(path).size(), std::size_t(c["num_curves"].n));
    const PathD out = trim(path, c["a"].n, c["b"].n, TrimMode::Proportion);
    EXPECT_LE(max_diff(to_manim(out), c["partial"].numbers()), 1e-12);
  }
}

TEST(Parity, ManimDashes) {
  const auto g = golden("v2_dash.json");
  double worst_curved = 0;
  for (const auto& c : g["cases"].a) {
    const PathD path = from_manim(c["points"].numbers());
    const Spline spline = Spline::of(path);
    const ArcLengths lengths(spline);
    ManimDash d;
    d.count = std::uint32_t(c["num_dashes"].n);
    d.ratio = c["ratio"].n;
    d.offset = c["offset"].n;
    d.equal_lengths = c["equal_lengths"].b;
    SCOPED_TRACE(c["shape"].s + " n=" + std::to_string(d.count) + " r=" + std::to_string(d.ratio) +
                 " offset=" + std::to_string(d.offset) + (d.equal_lengths ? " equal" : " proportion"));
    EXPECT_EQ(is_closed(spline), c["closed"].b);
    const auto dashes = manim_dashes(spline, &lengths, d);
    const auto& want = c["dashes"].a;
    ASSERT_EQ(dashes.size(), want.size());
    for (std::size_t i = 0; i < dashes.size(); ++i) {
      PathD one;
      draw_dashes(spline, std::span(&dashes[i], 1), nullptr, one);
      // Manim estimates arc length from ten chords per curve, exact on straight curves only.
      if (d.equal_lengths && !c["straight"].b) {
        const double diff = max_diff(without_slivers(to_manim(one)), without_slivers(want[i].numbers()));
        worst_curved = std::max(worst_curved, diff);
        EXPECT_LE(diff, 1e-3) << "dash " << i;
      } else {
        EXPECT_LE(max_diff(to_manim(one), want[i].numbers()), 1e-12) << "dash " << i;
      }
    }
  }
  RecordProperty("worst_curved_deviation", std::to_string(worst_curved));
  std::printf("largest deviation from Manim's chord estimate on curved paths: %.3g units\n", worst_curved);
}

TEST(Parity, ShapeKeyCanonicalForm) {
  const auto g = golden("v2_shape_key.json");
  std::map<std::string, std::string> keys;
  for (const auto& c : g["cases"].a) {
    if (c.has("svg")) {
      const auto& s = c["svg"];
      PathD path;
      for (double v : s["verbs"].numbers()) path.verbs.push_back(std::uint8_t(v));
      path.points = s["path"].numbers();
      EXPECT_LE(max_diff(manim_points(path), s["manim_points"].numbers()), 1e-12);
      continue;
    }
    const std::string key = to_hex(shape_key(c["points"].numbers()));
    EXPECT_EQ(key, c["key"].s) << c["shape"].s;
    keys[c["shape"].s] = key;
  }
  // The key groups shapes as Manim's does.
  for (const auto& c : g["cases"].a) {
    if (c.has("svg") || !c.has("same_manim_key")) continue;
    for (const auto& [other, key] : keys) {
      if (other == "horizontal_line" || other == "overflowing_scale") continue;
      const auto& same = c["same_manim_key"].a;
      const bool manim_same = std::any_of(same.begin(), same.end(), [&](const auto& v) { return v.s == other; });
      EXPECT_EQ(keys[c["shape"].s] == key, manim_same) << c["shape"].s << " vs " << other;
    }
  }
}
