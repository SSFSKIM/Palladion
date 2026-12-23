// A change of shape inside the object (package.fbs OutlineCapture; outline_capture.h): the two ends the build takes and
// pairs, the mixture the node draws of them, and what is refused, each by its code.
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <functional>
#include <numbers>
#include <random>
#include <string>

#include "palladion/curve/morph.h"
#include "palladion/curve/shape_key.h"
#include "palladion/eval/outline_capture.h"
#include "palladion/eval/reads.h"
#include "hand_glyphs.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using C = S::ReadChannel;
using V = S::PathVerb;
using End = Package::End;
using Points = std::vector<double>;

bool same_bits(const Points& a, const Points& b) {
  return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](double x, double y) {
           return std::bit_cast<std::uint64_t>(x) == std::bit_cast<std::uint64_t>(y);
         });
}
bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

E read(Package& s, std::uint32_t node, C channel, std::uint32_t component, P property = P::Translation,
       std::uint32_t drawing = kAnyDrawing, std::uint32_t frame = kWorldFrame) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node, r->channel = channel, r->property = property, r->component = component;
  r->frame = frame, r->drawing = drawing;
  s.pkg->composition->reads.push_back(std::move(r));
  return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
}

/// A number that goes from 0 to 1 over `interval`.
E progress(Package& s, std::uint32_t interval) {
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  const std::uint32_t i = s.add(std::move(k), 0, "Tracker");
  s.tween(i, P::Value, interval, constant({0, 0}), constant({1, 0}));
  return read(s, i, C::Property, 0, P::Value);
}

/// The values of the straight way at `a`, and of the arc by `angle` that ends where it does: two complex numbers whose
/// sum is 1, the second (1 - e^(i a angle)) / (1 - e^(i angle)).
std::vector<E> straight(Package& s, E a) {
  const E zero = s.b.constant(0), rest = 1.0 - a;
  return {rest, zero, zero, rest, a, zero, zero, a};
}
std::complex<double> turn(double a, double angle) { return (1.0 - std::polar(1.0, a * angle)) / (1.0 - std::polar(1.0, angle)); }
std::vector<E> arc(Package& s, E a, double angle) {
  const std::complex<double> all = 1.0 / (1.0 - std::polar(1.0, angle));
  const E zero = s.b.constant(0), x = 1.0 - cos(a * angle), y = -sin(a * angle);
  const E re = x * all.real() - y * all.imag(), im = x * all.imag() + y * all.real();
  const E rest = 1.0 - re, back = -im;
  return {rest, zero, zero, rest, re, zero, zero, re, back, zero, zero, back, im, zero, zero, im};
}

S::PathSourceUnion resource(Package& s, std::vector<std::uint8_t> data) {
  S::PathResourceT r;
  r.data = std::make_unique<S::ResourceRef>(s.ref(std::move(data)));
  S::PathSourceUnion u;
  u.Set(std::move(r));
  return u;
}
std::vector<std::uint8_t> bytes_of(const curve::PathD& p) {
  std::vector<V> verbs;
  for (std::uint8_t v : p.verbs) verbs.push_back(V(v));
  return path_data(verbs, p.points);
}

/// A node that draws `sources` by its Choice, the first until it is set.
std::uint32_t object(Package& s, std::uint32_t parent, std::vector<S::PathSourceUnion> sources, double first = 1) {
  const std::uint32_t i = s.path_switch(parent, std::move(sources));
  s.base(i, P::Choice, constant({first}));
  s.base(i, P::FillOpacity, constant({1}));
  return i;
}
/// Sets a node's Choice in an interval of no length.
void choose(Package& s, std::uint32_t node, std::uint32_t now, double choice) {
  s.tween(node, P::Choice, now, from_current(), constant({choice}));
}

/// What a node draws, in its own coordinates, and how its curves were cut.
struct Outline {
  curve::PathD path;
  std::vector<std::uint32_t> pieces;
};
Outline drawn(const SceneEvaluator& e, const EvaluatedNode& n) {
  if (n.geometry.kind == NodeGeometry::Kind::Path && n.geometry.path)
    return {{n.geometry.path->verbs, n.geometry.path->points},
            n.geometry.path->pieces ? *n.geometry.path->pieces : std::vector<std::uint32_t>{}};
  if (n.geometry.kind != NodeGeometry::Kind::PathResource) return {};
  const auto bytes = e.resource(n.geometry.resource);
  if (!bytes) return {};
  const auto* d = flatbuffers::GetRoot<S::PathData>(bytes->data());
  return {{{d->verbs()->begin(), d->verbs()->end()}, {d->points()->begin(), d->points()->end()}}, {}};
}
Points through(const Mat4& m, Points p, std::array<double, 2> less = {}) {
  for (std::size_t k = 0; k + 1 < p.size(); k += 2) {
    const double x = p[k], y = p[k + 1];
    p[k] = m[0] * x + m[4] * y + m[12] - less[0];
    p[k + 1] = m[1] * x + m[5] * y + m[13] - less[1];
  }
  return p;
}
double far_apart(const Points& a, const Points& b) {
  if (a.size() != b.size()) return INFINITY;
  double most = 0, size = 1;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (!std::isfinite(a[i]) || !std::isfinite(b[i])) return INFINITY;
    most = std::max(most, std::fabs(a[i] - b[i])), size = std::max(size, std::fabs(b[i]));
  }
  return most / size;
}

// ------------------------------------------------------------------ the mixture against its rule

struct Random {
  std::mt19937_64 rng;
  explicit Random(std::uint64_t seed) : rng(seed) {}
  double real(double lo, double hi) { return std::uniform_real_distribution<double>(lo, hi)(rng); }
  std::uint32_t upto(std::uint32_t n) { return std::uint32_t(rng() % n); }
  bool one_in(std::uint32_t n) { return upto(n) == 0; }

  curve::PathD path(bool lines = false) {
    curve::PathD p;
    for (std::uint32_t c = 1 + upto(4); c > 0; --c) {
      const auto point = [&] { p.points.push_back(real(-3, 3)), p.points.push_back(real(-3, 3)); };
      p.verbs.push_back(0), point();
      for (std::uint32_t k = 1 + upto(6); k > 0; --k) {
        const std::uint8_t v = lines ? 1 : std::uint8_t(1 + upto(3));
        p.verbs.push_back(v);
        for (std::uint8_t i = 0; i < v; ++i) point();
      }
      if (upto(2)) p.verbs.push_back(4);
    }
    return p;
  }
};

/// One change of shape among nodes of random kinds and places, in a package with it or without: what the ends draw is
/// the same in both, so the second says where they lie.
struct Change {
  Package s;
  HandEquation glyphs;
  std::uint32_t before, during, node = 0;
  std::array<End, 2> ends;
  std::array<std::array<double, 2>, 2> moves{};
  double angle = 0;  // 0: straight

  Change(std::uint64_t seed, bool with) {
    Random r(seed);
    before = s.frames(4), during = s.frames(8);
    const auto now = s.frames(0);
    s.t().root = s.seq({before, now, during, s.frames(2)});
    const auto place = [&](std::uint32_t i, bool moving) {
      const auto at = [&] { return constant({r.real(-3, 3), r.real(-3, 3), 0}); };
      const auto of = [&](double lo, double hi) { return r.real(lo, hi) * (r.one_in(4) ? -1 : 1); };
      s.base(i, P::Translation, at());
      s.base(i, P::Angle, constant({r.real(-3, 3)}));
      s.base(i, P::Skew, constant({r.real(-0.7, 0.7), 0, 0}));
      const auto scale = constant({of(0.4, 2), of(0.4, 2), 1});
      s.base(i, P::Scale, scale);
      if (!moving) return;
      if (r.one_in(2)) s.tween(i, P::Translation, before, from_current(), at());
      if (r.one_in(2)) s.tween(i, P::Angle, during, from_current(), constant({r.real(-3, 3)}));
    };
    const auto under = [&]() -> std::uint32_t {
      if (r.one_in(3)) return 0;
      const auto g = s.group();
      place(g, true);
      return g;
    };
    // An end's node; the choice that draws it where the end states one.
    const auto drawing = [&](End& end) {
      switch (r.upto(6)) {
        case 0:
          end.node = s.path(under(), bytes_of(r.path()));
          break;
        case 1: {  // an outline cut to bend, moved by a mark
          const curve::PathD p = r.path();
          std::size_t curves = 0;
          std::vector<std::uint32_t> pieces;
          std::vector<V> verbs;
          for (std::uint8_t v : p.verbs) verbs.push_back(V(v));
          for (std::size_t k = 0; k <= p.verbs.size(); ++k) {
            if (k < p.verbs.size() && p.verbs[k] >= 1 && p.verbs[k] <= 3) {
              ++curves;
              continue;
            }
            while (curves > 0) pieces.push_back(1 + r.upto(std::uint32_t(curves))), curves -= pieces.back();
          }
          const std::uint32_t rows = std::uint32_t(p.points.size() / 2);
          Points m(2 * rows);
          for (std::uint32_t i = 0; i < rows; ++i) m[i] = p.points[2 * i], m[rows + i] = p.points[2 * i + 1];
          const E zero = s.b.constant(0), one = s.b.constant(1), a = progress(s, before) * r.real(0.5, 2);
          end.node = s.linear_path(under(), path_verbs(verbs, pieces), {{linear_data(rows, m), {one, a, zero, one}}});
          break;
        }
        case 2: {
          const E t = s.b.param(0);
          end.node = s.curve(under(), cos(t) * r.real(0.5, 2), sin(t * 2.0) + t * 0.3, 0, r.real(1, 6));
          break;
        }
        case 3:
          end.node = glyphs.glyphs[r.upto(3)];
          break;
        case 4: {  // cut and dashed
          S::PathSourceUnion own = resource(s, bytes_of(r.path()));
          S::Path2DT p;
          p.source = std::move(own);
          p.dash = std::make_unique<S::DashT>();
          p.dash->pattern = {r.real(0.2, 0.5), r.real(0.2, 0.5)};
          S::NodeKindUnion k;
          k.Set(std::move(p));
          end.node = s.add(std::move(k), under(), "Dashed");
          s.base(end.node, P::TrimEnd, constant({r.real(0.4, 0.9)}));
          break;
        }
        default: {  // one of two drawings, stated
          std::vector<S::PathSourceUnion> k;
          k.push_back(resource(s, bytes_of(r.path())));
          k.push_back(resource(s, bytes_of(r.path())));
          const std::uint32_t c = 1 + r.upto(2);
          end.node = object(s, under(), std::move(k), with ? 1 + r.upto(2) : c);
          if (!with) r.upto(2);
          end.choice = c;
        }
      }
      if (end.node != glyphs.glyphs[0] && end.node != glyphs.glyphs[1] && end.node != glyphs.glyphs[2]) place(end.node, true);
    };
    glyphs = three_items(s, true, under());
    place(glyphs.node, true);
    const std::uint32_t kind = r.upto(8);
    const std::uint32_t parent = under();
    for (std::size_t i = 0; i < 2; ++i) {
      if (i == 0 && kind < 3) continue;  // its own shape
      End& end = ends[i];
      if (r.one_in(8)) {
        end.point = true;
        if (r.one_in(2)) drawing(end), end.choice = kNone;
      } else {
        drawing(end);
        end.at_end = r.one_in(3);
      }
      if (r.one_in(3)) {
        moves[i] = {r.real(-2, 2), r.real(-2, 2)};
        end.move = {s.b.constant(moves[i][0]), s.b.constant(moves[i][1])};
      }
    }
    if (r.one_in(2)) angle = r.real(0.3, 3) * (r.one_in(2) ? 1 : -1);
    std::vector<S::PathSourceUnion> k;
    k.push_back(resource(s, bytes_of(r.path())));
    const E a = progress(s, during);
    node = std::uint32_t(s.pkg->composition->nodes.size());
    if (kind < 3) ends[0].node = node, ends[0].choice = 1;
    if (with) k.push_back(s.captured(ends[0], ends[1], during, angle == 0 ? straight(s, a) : arc(s, a, angle)));
    object(s, parent, std::move(k));
    place(node, true);
    if (with) choose(s, node, now, 2);
  }
  std::unique_ptr<Built> built() {
    return build_typeset(s, [&](ir::PackageBuild& b) { glyphs.typeset(b); });
  }
};

TEST(OutlineCapture, ARandomPairMixesInTheSceneAsItsRuleSays) {
  int arcs = 0, moved = 0;
  for (std::uint64_t seed = 1; seed <= 400; ++seed) {
    SCOPED_TRACE("seed " + std::to_string(seed));
    Change with(seed, true), without(seed, false);
    const auto a = with.built(), b = without.built();
    ASSERT_TRUE(a && b);
    const auto e = evaluator(*a), f = evaluator(*b);
    ASSERT_TRUE(e && f);
    const std::int64_t t0 = 4 * with.s.frame, t1 = 12 * with.s.frame;
    ir::Diagnostics d;
    const EvaluatedScene at0 = f->evaluate(t0), at1 = f->evaluate_in(t1, InstantState::LeftLimit, d);
    // Where the ends lie in the scene when the change starts.
    std::array<Points, 2> ends;
    std::array<std::vector<std::uint32_t>, 2> pieces;
    for (std::size_t i = 0; i < 2; ++i) {
      const End& end = with.ends[i];
      const std::array<double, 2> less = with.moves[i];
      Outline o;
      if (!end.point) o = drawn(*f, (end.at_end ? at1 : at0).nodes[end.node]);
      if (o.path.points.empty()) {
        std::array<double, 2> p{};
        if (end.point && end.node != kNone) {
          const auto box = subtree_box(end.node, true, at0, children_of(*b->container->package()->composition()),
                                       [&](std::uint32_t m) -> std::optional<LocalPath> {
                                         const Outline x = drawn(*f, at0.nodes[m]);
                                         if (x.path.points.empty()) return std::nullopt;
                                         static thread_local std::vector<Outline> keep;
                                         if (keep.size() > 64) keep.clear();
                                         keep.push_back(x);
                                         return LocalPath{keep.back().path.verbs, keep.back().path.points};
                                       });
          p = {(box[0] + box[3]) / 2, (box[1] + box[4]) / 2};
        }
        for (int k = 0; k < 4; ++k) ends[i].push_back(p[0] - less[0]), ends[i].push_back(p[1] - less[1]);
        continue;
      }
      pieces[i] = o.pieces;
      ends[i] = through(at0.nodes[end.node].world, curve::manim_points(o.path, pieces[i].empty() ? nullptr : &pieces[i]), less);
    }
    const curve::Aligned pair = curve::align(ends[0], ends[1], curve::MorphRule::Manim, pieces[0], pieces[1]);
    const Mat4 way = e->evaluate(t0).nodes[with.node].world;
    arcs += with.angle != 0, moved += !with.ends[0].move.empty() || !with.ends[1].move.empty();
    Random r(seed * 7919);
    for (int k = 0; k < 4; ++k) {
      const std::int64_t t = k == 0 ? t0 : t0 + std::int64_t(r.real(0, 1) * double(t1 - t0));
      const EvaluatedScene scene = e->evaluate(t);
      const double at = double(t - t0) / double(t1 - t0);
      const std::complex<double> c1 = with.angle == 0 ? at : turn(at, with.angle), c0 = 1.0 - c1;
      Points want(pair.source.size());
      for (std::size_t i = 0; i + 1 < want.size(); i += 2) {
        const std::complex<double> q = c0 * std::complex(pair.source[i], pair.source[i + 1]) +
                                       c1 * std::complex(pair.target[i], pair.target[i + 1]);
        want[i] = q.real(), want[i + 1] = q.imag();
      }
      const Outline o = drawn(*e, scene.nodes[with.node]);
      EXPECT_EQ(o.path.verbs, pair.verbs);
      EXPECT_EQ(o.pieces, pair.pieces);
      EXPECT_LT(far_apart(through(way, o.path.points), want), 1e-12) << "at " << at;
    }
  }
  EXPECT_GT(arcs, 100);
  EXPECT_GT(moved, 100);
}

}  // namespace
}  // namespace palladion::eval::test
