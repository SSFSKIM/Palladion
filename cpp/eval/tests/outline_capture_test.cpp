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
#include "../src/scene_impl.h"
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
/// the same in both, so the second says where they lie. The node that changes is a path or a letter, and the place it
/// changes in its own or another node's.
struct Change {
  Package s;
  HandEquation glyphs;
  std::uint32_t before, during, node = 0, place = kNone, item = 0;
  std::array<End, 2> ends;
  std::array<std::array<double, 2>, 2> moves{};
  double angle = 0;  // 0: straight

  Change(std::uint64_t seed, bool with) {
    Random r(seed);
    before = s.frames(4), during = s.frames(8);
    const auto now = s.frames(0);
    s.t().root = s.seq({before, now, during, s.frames(2)});
    const auto put = [&](std::uint32_t i, bool moving) {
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
      put(g, true);
      return g;
    };
    glyphs = three_items(s, true, under());
    put(glyphs.node, true);
    const std::uint32_t kind = r.upto(8);
    const bool letter = r.one_in(3);
    item = r.upto(3);  // that it draws until then
    if (letter) {  // one of three items, and then outlines
      node = glyphs.glyphs[r.upto(3)];
      put(node, true);
      s.pkg->composition->nodes[glyphs.node]->kind.AsEquation()->source = "xxxxx";
      for (std::uint32_t k = 3; k < 5; ++k) {
        glyphs.outlines.push_back(bytes_of(r.path()));
        glyphs.placements.push_back({r.real(0.3, 1), r.real(-0.2, 0.2), r.real(-0.2, 0.2), r.real(0.3, 1), r.real(-1, 1), r.real(-1, 1)});
        s.pkg->composition->nodes[node]->kind.AsGlyph()->alternates.emplace_back(k, k + 1, 0, S::GlyphT{}.item);
      }
    }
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
          if (letter && end.node == node) end.choice = item;  // its own, which without a choice would be the outline made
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
          const std::uint32_t shown = 1 + r.upto(2);
          end.node = object(s, under(), std::move(k), with && !end.point ? shown : c);
          end.choice = c;
        }
      }
      if (end.node != glyphs.glyphs[0] && end.node != glyphs.glyphs[1] && end.node != glyphs.glyphs[2]) put(end.node, true);
    };
    const std::uint32_t parent = under();
    for (std::size_t i = 0; i < 2; ++i) {
      End& end = ends[i];
      if (i == 0 && kind < 3) {  // its own shape
      } else if (r.one_in(8)) {
        end.point = true;
        if (r.one_in(2)) drawing(end), end.choice = kNone;
        if (letter && end.node == node) end.node = kNone;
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
    if (r.one_in(2)) place = s.group(under()), put(place, true);
    const E a = progress(s, during);
    const auto own = resource(s, bytes_of(r.path()));
    if (!letter) node = std::uint32_t(s.pkg->composition->nodes.size());
    if (kind < 3) ends[0].node = node, ends[0].choice = letter ? item : 1;
    std::vector<S::PathSourceUnion> k;
    k.push_back(own);
    if (with) k.push_back(s.captured(ends[0], ends[1], during, angle == 0 ? straight(s, a) : arc(s, a, angle), S::MorphRule::Manim, place));
    if (letter) {
      if (with) {
        auto& outlines = s.pkg->composition->nodes[node]->kind.AsGlyph()->outlines;
        outlines.push_back(std::make_unique<S::PathAlternateT>());
        outlines[0]->source = std::move(k[1]);
      }
      s.base(node, P::Choice, constant({double(item)}));
      if (with) choose(s, node, now, 3);
    } else {
      object(s, parent, std::move(k));
      put(node, true);
      if (with) choose(s, node, now, 2);
    }
  }
  std::unique_ptr<Built> built() {
    return build_typeset(s, [&](ir::PackageBuild& b) { glyphs.typeset(b); });
  }
};

TEST(OutlineCapture, ARandomPairMixesInTheSceneAsItsRuleSays) {
  int arcs = 0, moved = 0, letters = 0, elsewhere = 0;
  for (std::uint64_t seed = 1; seed <= 400; ++seed) {
    SCOPED_TRACE("seed " + std::to_string(seed));
    Change with(seed, true), without(seed, false);
    const auto a = with.built(), b = without.built();
    ASSERT_TRUE(a && b);
    ir::Diagnostics d;
    EvaluatorOptions chords;  // an outline takes a curve so
    chords.curves_in_lines = true;
    const auto e = evaluator(*a), f = SceneEvaluator::create(*b->container, d, chords);
    ASSERT_TRUE(e && f) << messages(d);
    const std::int64_t t0 = 4 * with.s.frame, t1 = 12 * with.s.frame;
    const EvaluatedScene at0 = f->evaluate(t0), at1 = f->evaluate_in(t1, InstantState::LeftLimit, d);
    // Where the ends lie in the scene when the change starts, its own as if the node stood where the change is made.
    const EvaluatedScene start = e->evaluate(t0);
    const Mat4 stands = start.nodes[with.node].world, way = with.place == kNone ? stands : start.nodes[with.place].world;
    letters += start.nodes[with.node][P::Choice][0] == 3, elsewhere += with.place != kNone;
    const auto back = [](const Mat4& m, Points p) {
      const double det = m[0] * m[5] - m[1] * m[4];
      for (std::size_t k = 0; k + 1 < p.size(); k += 2) {
        const double x = p[k] - m[12], y = p[k + 1] - m[13];
        p[k] = (m[5] * x - m[4] * y) / det, p[k + 1] = (m[0] * y - m[1] * x) / det;
      }
      return p;
    };
    const auto in_scene = [&](std::uint32_t node, Points p) {
      p = through(at0.nodes[node].world, std::move(p));
      if (node != with.node || with.place == kNone) return p;
      return through(way, back(stands, std::move(p)));
    };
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
          const auto box = subtree_box(end.node, true, at0, content_of(*b->container->package()->composition()),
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
      ends[i] = in_scene(end.node, curve::manim_points(o.path, pieces[i].empty() ? nullptr : &pieces[i]));
      for (std::size_t k = 0; k < ends[i].size(); ++k) ends[i][k] -= less[k % 2];
    }
    // Paired in the coordinates of the node, whose size counts in what Manim takes for the same point, and by how far out it
    // lies in the scene.
    const Points origin = back(way, {0, 0});
    curve::Aligned pair = curve::align(back(way, ends[0]), back(way, ends[1]), curve::MorphRule::Manim, pieces[0], pieces[1],
                                       {}, {}, {origin[0], origin[1]});
    pair.source = through(way, pair.source), pair.target = through(way, pair.target);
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
  EXPECT_GT(letters, 100);
  EXPECT_GT(elsewhere, 150);
}

// ------------------------------------------------------------------ one object, its drawings one after another

constexpr double kStep = 1e-12;

const curve::PathD kSquare{{0, 1, 1, 1, 4}, {-1, -1, 1, -1, 1, 1, -1, 1}};
const curve::PathD kTriangle{{0, 1, 1, 4}, {0, 0, 2, 0, 1, 2}};
/// A ring: a contour, and a hole wound as it is.
const curve::PathD kRing{{0, 1, 1, 1, 4, 0, 1, 1, 1, 4}, {-2, -2, 2, -2, 2, 2, -2, 2, -1, -1, 1, -1, 1, 1, -1, 1}};

/// Spans of a scene: intervals of a number of frames from a frame (of none, an instant).
struct Film {
  Package s;
  std::vector<std::uint32_t> all;
  std::uint32_t span(std::int64_t from, std::int64_t length) {
    const std::uint32_t iv = s.frames(length);
    all.push_back(from == 0 ? iv : s.seq({s.frames(from), iv}));
    return iv;
  }
  void finish(std::int64_t frames) {
    all.push_back(s.frames(frames));
    s.t().root = s.par(all);
  }
  std::unique_ptr<Built> built(std::int64_t frames) {
    finish(frames);
    return build(s);
  }
};
/// What node `n` draws at an instant, in its own coordinates.
Points points_at(const SceneEvaluator& e, std::int64_t t, std::uint32_t n) { return drawn(e, e.evaluate(t).nodes[n]).path.points; }

void warp(Package& s, std::uint32_t node, std::uint32_t interval, E x, E y) {
  S::WarpClipT w;
  w.map = std::make_unique<S::ExprRefT>();
  w.map->outputs = {x.id, y.id};
  S::ClipContentUnion u;
  u.Set(std::move(w));
  s.clip(node, P::Geometry, interval, std::move(u));
}

TEST(OutlineCapture, ItsOwnEndIsItsOwnPointsToTheLastBit) {
  // An object that does not move from its shape at 0, wherever it lies, and whose end is where the other lies at 1; its
  // own shape, chosen again, is the resource itself.
  Film f;
  auto& s = f.s;
  const auto other = s.path(0, bytes_of(kTriangle));
  s.base(other, P::Angle, constant({0.7}));
  const auto during = f.span(2, 8);
  const auto node = std::uint32_t(s.pkg->composition->nodes.size()) + 1;
  std::vector<S::PathSourceUnion> k;
  const curve::PathD own{{0, 3, 3, 4}, {0.1, 0.2, 0.3, 1.7, 2.2, 1.1, 1.9, 0.3, 1.2, -0.7, 0.4, -0.9, 0.1, 0.2}};
  k.push_back(resource(s, bytes_of(own)));
  const E a = progress(s, during);
  k.push_back(s.captured({node, 1}, {other}, during, straight(s, a)));
  ASSERT_EQ(object(s, 0, std::move(k)), node);
  s.base(node, P::Angle, constant({0.3}));
  s.base(node, P::Skew, constant({0.4, 0, 0}));
  choose(s, node, f.span(2, 0), 2);
  choose(s, node, f.span(12, 0), 1);
  const auto b = f.built(14);
  ASSERT_TRUE(b);
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const std::int64_t at = f.s.frame;
  const Points start = points_at(*e, 2 * at, node);
  const curve::Aligned alone = curve::align(curve::manim_points(own), curve::manim_points(kTriangle), curve::MorphRule::Manim);
  EXPECT_TRUE(same_bits(start, alone.source));
  const EvaluatedScene end = e->evaluate(10 * at);
  EXPECT_LT(far_apart(through(end.nodes[node].world, drawn(*e, end.nodes[node]).path.points),
                      through(end.nodes[other].world, alone.target)),
            kStep);
  EXPECT_EQ(e->evaluate(at).nodes[node].geometry.kind, NodeGeometry::Kind::PathResource);
  EXPECT_EQ(e->evaluate(13 * at).nodes[node].geometry.resource, e->evaluate(0).nodes[node].geometry.resource);
}

TEST(OutlineCapture, ItIsMadeInThePlaceNamedAndKeepsItsOwnShapeThere) {
  // A line after the change turns the object at the instant the change starts: the change is made where the object stood
  // before, as `place` stands. Its own end is its own points still, a copy that stands in the same place keeps its points
  // too, and another's lies where it lay in the coordinates of that place. Without `place`, it is made where the turned one is.
  for (const bool named : {false, true}) {
    SCOPED_TRACE(named);
    Film f;
    auto& s = f.s;
    const auto put = [&](std::uint32_t i, double angle) {
      s.base(i, P::Translation, constant({1, 2, 0}));
      s.base(i, P::Angle, constant({angle}));
      s.base(i, P::Scale, constant({1.5, 0.7, 1}));
      return i;
    };
    const auto stood = put(s.group(), 0.4), copy = put(s.path(0, bytes_of(kRing)), 0.4), other = s.path(0, bytes_of(kTriangle));
    s.base(other, P::Skew, constant({0.3, 0, 0}));
    const auto during = f.span(2, 4);
    const E a = progress(s, during);
    std::array<std::uint32_t, 2> nodes{};
    const std::array<std::uint32_t, 2> to = {copy, other};
    for (std::size_t i = 0; i < 2; ++i) {
      const auto node = nodes[i] = std::uint32_t(s.pkg->composition->nodes.size());
      std::vector<S::PathSourceUnion> k;
      k.push_back(resource(s, bytes_of(kSquare)));
      k.push_back(s.captured({node, 1}, {to[i]}, during, straight(s, a), S::MorphRule::Manim, named ? stood : kNone));
      put(object(s, 0, std::move(k)), 0.4);
      s.tween(node, P::Angle, f.span(2, 0), from_current(), constant({2.9}));
      choose(s, node, f.span(2, 0), 2);
    }
    const auto b = f.built(8);
    ASSERT_TRUE(b);
    const auto e = evaluator(*b);
    ASSERT_TRUE(e);
    const auto manim = [](const curve::PathD& p) { return curve::manim_points(p); };
    const curve::Aligned with_copy = curve::align(manim(kSquare), manim(kRing), curve::MorphRule::Manim),
                         with_other = curve::align(manim(kSquare), manim(kTriangle), curve::MorphRule::Manim);
    const std::int64_t at = s.frame;
    EXPECT_TRUE(same_bits(points_at(*e, 2 * at, nodes[0]), with_copy.source));
    EXPECT_TRUE(same_bits(points_at(*e, 2 * at, nodes[1]), with_other.source));
    EXPECT_EQ(same_bits(points_at(*e, 6 * at, nodes[0]), with_copy.target), named);
    const EvaluatedScene end = e->evaluate(6 * at);
    EXPECT_LT(far_apart(through(end.nodes[named ? stood : nodes[1]].world, drawn(*e, end.nodes[nodes[1]]).path.points),
                        through(end.nodes[other].world, with_other.target)),
              kStep);
  }
}

TEST(OutlineCapture, ItDoesNotWaitForWhereItsNodeStandsWhenItsPlaceIsNamed) {
  // The object stands beside the box of the very outline it changes into: its place waits for that outline, and the
  // outline for no place of the object's.
  std::int64_t at = 0;
  const auto build_it = [&at](bool named, ir::Diagnostics& d, std::uint32_t& node) {
    Film f;
    auto& s = f.s;
    const auto stood = s.group(), tri = s.path(0, bytes_of(kTriangle));
    s.base(tri, P::Translation, constant({0.5, 0, 0}));
    const auto during = f.span(0, 4);
    const E a = progress(s, during);
    node = std::uint32_t(s.pkg->composition->nodes.size());
    std::vector<S::PathSourceUnion> k;
    k.push_back(resource(s, bytes_of(kSquare)));
    k.push_back(s.captured({node, 1}, {tri}, during, straight(s, a), S::MorphRule::Manim, named ? stood : kNone));
    object(s, 0, std::move(k), 2);
    s.base(node, P::Translation, expr({read(s, node, C::PointsBox, 3, P::Translation, 2, node).id, s.b.constant(0).id, s.b.constant(0).id}));
    f.finish(6);
    at = s.frame;
    return ir::build_package(s.wire(), d);
  };
  ir::Diagnostics refused, d;
  std::uint32_t node = 0;
  EXPECT_FALSE(build_it(false, refused, node));
  EXPECT_TRUE(has(messages(refused), "CYCLE")) << messages(refused);
  const auto b = build_it(true, d, node);
  ASSERT_TRUE(b) << messages(d);
  const auto container = ir::parse_container(b->file, ir::Verify::Full, d);
  ASSERT_TRUE(container);
  const auto e = SceneEvaluator::create(*container, d);
  ASSERT_TRUE(e) << messages(d);
  EXPECT_NEAR(e->evaluate(0).nodes[node][P::Translation][0], 1, 1e-12);
  EXPECT_NEAR(e->evaluate(5 * at).nodes[node][P::Translation][0], 2.5, 1e-12);
}

TEST(OutlineCapture, ItsOwnEndMayMove) {
  // A letter that fades where it stands while what holds it goes elsewhere: from its own shape to its own shape, which
  // comes less the way its holder adds.
  for (const bool named : {false, true}) {
    SCOPED_TRACE(named);
    Film f;
    auto& s = f.s;
    const auto stood = s.group(), holder = s.group();
    s.base(stood, P::Angle, constant({1.1}));
    s.base(stood, P::Scale, constant({2, 0.5, 1}));
    const auto during = f.span(1, 4);
    const E a = progress(s, during);
    const auto node = std::uint32_t(s.pkg->composition->nodes.size());
    std::vector<S::PathSourceUnion> k;
    k.push_back(resource(s, bytes_of(kTriangle)));
    k.push_back(s.captured({node, 1}, {.node = node, .choice = 1, .move = {s.b.constant(2), s.b.constant(-1)}}, during,
                           straight(s, a), S::MorphRule::Manim, named ? stood : kNone));
    object(s, holder, std::move(k));
    s.base(node, P::Angle, constant({0.8}));
    s.tween(holder, P::Translation, during, constant({0, 0, 0}), constant({2, -1, 0}));
    choose(s, node, f.span(1, 0), 2);
    const auto b = f.built(6);
    ASSERT_TRUE(b);
    const auto e = evaluator(*b);
    ASSERT_TRUE(e);
    const Points triangle = curve::manim_points(kTriangle), own = curve::align(triangle, triangle, curve::MorphRule::Manim).source;
    EXPECT_TRUE(same_bits(points_at(*e, s.frame, node), own));
    // In the coordinates of the place it is made in, moved by what that place makes of (2, -1).
    const EvaluatedScene end = e->evaluate(5 * s.frame);
    const Mat4 w = end.nodes[named ? stood : node].world;
    const std::array<double, 2> by = named ? std::array<double, 2>{2, -1} : std::array<double, 2>{0, 0};
    Points want = through(named ? w : e->evaluate(0).nodes[node].world, own, by);
    EXPECT_LT(far_apart(through(w, drawn(*e, end.nodes[node]).path.points), want), kStep);
  }
}

TEST(OutlineCapture, OneOutlineAtBothEndsStays) {
  Film f;
  auto& s = f.s;
  const auto ring = s.path(0, bytes_of(kRing));
  s.base(ring, P::Angle, constant({0.6}));
  const auto during = f.span(0, 4);
  const E a = progress(s, during);
  const End end{.node = ring, .at_end = true, .move = {s.b.constant(1), a * 3.0}};
  std::vector<S::PathSourceUnion> k;
  k.push_back(s.captured(end, end, during, arc(s, a, 1.0)));
  const auto node = object(s, 0, std::move(k));
  const auto b = f.built(5);
  ASSERT_TRUE(b);
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedScene scene = e->evaluate(0);
  const Points at = through(scene.nodes[ring].world, curve::manim_points(kRing), {1, 0});
  const Points want = curve::align(at, at, curve::MorphRule::Manim).source;
  for (const std::int64_t frame : {0, 1, 3, 4}) EXPECT_LT(far_apart(points_at(*e, frame * s.frame, node), want), kStep) << frame;
}

TEST(OutlineCapture, AChangeMayBeginInsideAnother) {
  // At frame 6, halfway through the change to the triangle, the object turns to the ring: from the outline it draws
  // there, which goes on as that one would where the second runs back, and it moves all the while.
  Film f;
  auto& s = f.s;
  const auto tri = s.path(0, bytes_of(kTriangle)), ring = s.path(0, bytes_of(kRing));
  s.base(ring, P::Translation, constant({1, 0.5, 0}));
  const auto one = f.span(2, 8), two = f.span(6, 8);
  const E a = progress(s, one), b = progress(s, two), c = progress(s, f.span(14, 4));
  const auto node = std::uint32_t(s.pkg->composition->nodes.size());
  std::vector<S::PathSourceUnion> k;
  k.push_back(resource(s, bytes_of(kSquare)));
  k.push_back(s.captured({node, 1}, {tri}, one, straight(s, a)));
  k.push_back(s.captured({node, 2}, {ring}, two, straight(s, b)));
  k.push_back(s.captured({node, 3}, {node, 1}, f.span(14, 4), straight(s, c)));
  ASSERT_EQ(object(s, 0, std::move(k)), node);
  s.tween(node, P::Translation, f.span(0, 20), constant({0, 0, 0}), constant({3, -2, 0}));
  s.tween(node, P::Skew, f.span(0, 20), constant({0, 0, 0}), constant({0.6, 0, 0}));
  for (const auto& [at, choice] : {std::pair{2, 2.0}, std::pair{6, 3.0}, std::pair{14, 4.0}, std::pair{18, 1.0}})
    choose(s, node, f.span(at, 0), choice);
  const auto built = f.built(22);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const std::int64_t at = s.frame;
  const auto manim = [](const curve::PathD& p) { return curve::manim_points(p); };
  // At frame 6 the first is half the square and half the triangle.
  const curve::Aligned first = curve::align(manim(kSquare), manim(kTriangle), curve::MorphRule::Manim);
  Points half(first.source.size());
  const auto mixed = [&](std::int64_t t) {
    const EvaluatedScene scene = e->evaluate(t);
    return through(scene.nodes[node].world, drawn(*e, scene.nodes[node]).path.points);
  };
  const EvaluatedScene start = e->evaluate(2 * at), turn_at = e->evaluate(6 * at);
  const Points square = through(start.nodes[node].world, first.source);
  for (std::size_t i = 0; i < half.size(); ++i) half[i] = 0.5 * square[i] + 0.5 * first.target[i];
  // `half` lies in the scene at frame 2; the object has gone on since.
  const auto carried = [&](const Points& p, const Mat4& from, const Mat4& to) {
    const double det = from[0] * from[5] - from[1] * from[4];
    Points q = p;
    for (std::size_t i = 0; i + 1 < p.size(); i += 2) {
      const double x = p[i] - from[12], y = p[i + 1] - from[13];
      q[i] = (from[5] * x - from[4] * y) / det, q[i + 1] = (from[0] * y - from[1] * x) / det;
    }
    return through(to, q);
  };
  const curve::Aligned second =
      curve::align(curve::aligned_manim_points({first.verbs, carried(half, start.nodes[node].world, turn_at.nodes[node].world)}),
                   through(turn_at.nodes[ring].world, manim(kRing)), curve::MorphRule::Manim);
  EXPECT_LT(far_apart(mixed(6 * at), second.source), kStep);
  Points later(second.source.size());
  for (std::size_t i = 0; i < later.size(); ++i) later[i] = 0.25 * second.source[i] + 0.75 * second.target[i];
  EXPECT_LT(far_apart(mixed(12 * at), carried(later, turn_at.nodes[node].world, e->evaluate(12 * at).nodes[node].world)), kStep);
  // It draws the ring to the end and comes back to its own square, bit for bit.
  const Points before = points_at(*e, 14 * at - 1, node), after = points_at(*e, 14 * at, node);
  EXPECT_LT(far_apart(before, after), 1e-6);
  const Points home = points_at(*e, 18 * at - 1, node), own = points_at(*e, 18 * at, node);
  EXPECT_EQ(own, kSquare.points);
  EXPECT_NEAR(home.front(), own.front(), 1e-6);
  EXPECT_EQ(built->container->package()->baked()->outlines()->size(), 3u);
}

TEST(OutlineCapture, AnEndIsAnotherNodesOutlineAtThatInstant) {
  // A follower goes from what the first object draws halfway through its own change, one instant and no other, and with
  // `at_end` from what it draws in the left limit of its own end.
  for (const bool at_end : {false, true}) {
    SCOPED_TRACE(at_end);
    Film f;
    auto& s = f.s;
    const auto tri = s.path(0, bytes_of(kTriangle));
    const auto one = f.span(0, 8), two = f.span(4, 2);
    const E a = progress(s, one), c = progress(s, two);
    const auto first = std::uint32_t(s.pkg->composition->nodes.size());
    std::vector<S::PathSourceUnion> k;
    k.push_back(resource(s, bytes_of(kSquare)));
    k.push_back(s.captured({first, 1}, {tri}, one, straight(s, a)));
    object(s, 0, std::move(k), 2);
    std::vector<S::PathSourceUnion> q;
    q.push_back(s.captured({.node = first, .at_end = at_end}, {tri}, two, straight(s, c)));
    const auto follower = object(s, 0, std::move(q));
    const auto built = f.built(10);
    ASSERT_TRUE(built);
    const auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const double p = at_end ? 6.0 / 8 : 4.0 / 8;
    const curve::Aligned x = curve::align(curve::manim_points(kSquare), curve::manim_points(kTriangle), curve::MorphRule::Manim);
    Points want(x.source.size());
    for (std::size_t i = 0; i < want.size(); ++i) want[i] = (1 - p) * x.source[i] + p * x.target[i];
    const Points got = points_at(*e, 4 * s.frame, follower);
    EXPECT_LT(far_apart(curve::aligned_manim_points({x.verbs, want}),
                        curve::aligned_manim_points(drawn(*e, e->evaluate(4 * s.frame).nodes[follower]).path)),
              kStep);
    EXPECT_FALSE(got.empty());
  }
}

TEST(OutlineCapture, AStrokesWidthsGoFromTheOnesToTheOthers) {
  // Of an even stroke and one whose width changes along it, whichever is the end; and what reaches furthest is by the widest.
  Film f;
  auto& s = f.s;
  const std::vector<V> line{V::MoveTo, V::LineTo, V::LineTo};
  const auto even = s.path(0, path_data(line, {0, 0, 4, 0, 4, 4}));
  const auto brush = s.path(0, path_data(line, {0, 1, 4, 1, 4, 5}, {0, 3, 0.5f}));
  const auto during = f.span(0, 4);
  const E a = progress(s, during);
  const auto put = [&](std::uint32_t from, std::uint32_t to) {
    std::vector<S::PathSourceUnion> k;
    k.push_back(s.captured({from}, {to}, during, straight(s, a)));
    return object(s, 0, std::move(k));
  };
  const auto nodes = {put(even, brush), put(brush, even), put(brush, brush)};
  for (const auto n : nodes) s.base(n, P::StrokeWidth, constant({0.1})), s.base(n, P::StrokeOpacity, constant({1}));
  const auto built = f.built(6);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const std::vector<double> own{0, 1, 2, 3, 3 - 2.5 / 3, 3 - 5 / 3., 0.5};  // at the ends of the curves and at their thirds
  for (int frame = 0; frame <= 5; ++frame) {
    const double at = std::min(frame / 4., 1.);
    const EvaluatedScene here = e->evaluate(frame * s.frame);
    int which = 0;
    for (const auto n : nodes) {
      const EvaluatedPath* path = here.nodes[n].geometry.path.get();
      ASSERT_TRUE(path && path->widths.size() == own.size()) << frame << " " << which;
      const double much = which == 0 ? at : which == 1 ? 1 - at : 1;
      double widest = 1;
      for (std::size_t i = 0; i < own.size(); ++i) {
        EXPECT_NEAR(path->widths[i], 1 + (own[i] - 1) * much, 1e-6) << frame << " " << which << " " << i;
        widest = std::max(widest, path->widths[i]);
      }
      EXPECT_GE(stroke_reach(here.nodes[n], impl_of(*e).nodes[n].drawn(here.nodes[n])), 0.05 * widest - 1e-6);
      ++which;
    }
  }
}

TEST(OutlineCapture, AnEmptyDrawingIsAPoint) {
  // An end whose Choice picks nothing is the point at its node's origin, one without a node the scene's origin, one of an
  // outline without a point the scene's too; a `point` of a group the middle of what it holds.
  Film f;
  auto& s = f.s;
  const auto during = f.span(0, 4);
  const E a = progress(s, during);
  std::vector<S::PathSourceUnion> none;
  none.push_back(resource(s, bytes_of(kSquare)));
  const auto nothing = object(s, 0, std::move(none), 0);
  s.base(nothing, P::Translation, constant({3, 1, 0}));
  const auto empty = s.path(0, path_data({}, {}));
  s.base(empty, P::Translation, constant({5, 5, 0}));
  const auto group = s.group();
  s.base(s.path(group, bytes_of(kSquare)), P::Translation, constant({4, 0, 0}));
  s.base(s.path(group, bytes_of(kSquare)), P::Translation, constant({6, -3, 0}));
  std::vector<End> ends = {{nothing}, {nothing, 0}, {.point = true}, {empty}, {.node = group, .point = true},
                           {.node = group, .point = true, .move = {s.b.constant(1), s.b.constant(-2)}}};
  const std::vector<std::array<double, 2>> at = {{3, 1}, {3, 1}, {0, 0}, {0, 0}, {5, -1.5}, {4, 0.5}};
  std::vector<std::uint32_t> nodes;
  for (const End& end : ends) {
    const auto node = std::uint32_t(s.pkg->composition->nodes.size());
    std::vector<S::PathSourceUnion> k;
    k.push_back(resource(s, bytes_of(kSquare)));
    k.push_back(s.captured({node, 1}, end, during, straight(s, a)));
    object(s, 0, std::move(k), 2);
    s.base(node, P::Scale, constant({2, 2, 1}));
    nodes.push_back(node);
  }
  const auto built = f.built(6);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene end = e->evaluate(4 * s.frame);
  for (std::size_t i = 0; i < nodes.size(); ++i) {
    const Points p = through(end.nodes[nodes[i]].world, drawn(*e, end.nodes[nodes[i]]).path.points);
    ASSERT_FALSE(p.empty()) << i;
    for (std::size_t j = 0; j < p.size(); ++j) EXPECT_NEAR(p[j], at[i][j % 2], 1e-12) << i;
  }
}

TEST(OutlineCapture, ATrimAndADashOfItsOwnGoOnCuttingIt) {
  // Its own end is taken whole, since its trim cuts what it draws; undashed where its drawing is dashed, and dashed
  // where that drawing states a look without one.
  for (const bool plain : {false, true}) {
    SCOPED_TRACE(plain);
    Film f;
    auto& s = f.s;
    const auto tri = s.path(0, bytes_of(kTriangle));
    const auto during = f.span(0, 4);
    const E a = progress(s, during);
    const auto node = std::uint32_t(s.pkg->composition->nodes.size());
    std::vector<S::PathSourceUnion> k;
    k.push_back(resource(s, bytes_of(kSquare)));
    k.push_back(s.captured({node, 1}, {tri}, during, straight(s, a)));
    object(s, 0, std::move(k), 2);
    auto& path = *s.pkg->composition->nodes[node]->kind.AsPath2D();
    path.dash = std::make_unique<S::DashT>();
    path.dash->count = 3;
    if (plain) path.source.AsPathSwitch()->alternates[1]->look = std::make_unique<S::PathLookT>();
    s.base(node, P::TrimEnd, constant({0.5}));
    // The same drawings by themselves.
    const auto alone = [&](const curve::PathD& p, bool dashed, bool trimmed) {
      const auto n = s.path(0, bytes_of(p));
      if (dashed) {
        auto& q = *s.pkg->composition->nodes[n]->kind.AsPath2D();
        q.dash = std::make_unique<S::DashT>();
        q.dash->count = 3;
      }
      if (trimmed) s.base(n, P::TrimEnd, constant({0.5}));
      return n;
    };
    const auto cut = alone(kSquare, !plain, true), dashed = alone(kSquare, true, false);
    const auto built = f.built(6);
    ASSERT_TRUE(built);
    const auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const EvaluatedScene start = e->evaluate(0);
    if (!plain) {  // at 0 it is the dashed and trimmed square, up to the raise of its lines
      const Outline got = drawn(*e, start.nodes[node]), want = drawn(*e, start.nodes[cut]);
      EXPECT_LT(far_apart(curve::manim_points(got.path), curve::manim_points(want.path)), 1e-9);
    } else {  // the dashes of the square, cut as the pair asks, the first half of them
      const curve::Aligned pair = curve::align(curve::manim_points(drawn(*e, start.nodes[dashed]).path),
                                               curve::manim_points(kTriangle), curve::MorphRule::Manim);
      const Points all = curve::aligned_manim_points({pair.verbs, pair.source});
      const Points some = curve::aligned_manim_points(drawn(*e, start.nodes[node]).path);
      ASSERT_LT(some.size(), all.size());
      ASSERT_GE(some.size(), 16u);
      for (std::size_t i = 0; i < 16; ++i) EXPECT_NEAR(some[i], all[i], 1e-9) << i;
    }
  }
}

// ------------------------------------------------------------------ looks

TEST(PathLook, StandsInThePlaceOfTheNodesOwnWhileItsDrawingIsDrawn) {
  Film f;
  auto& s = f.s;
  std::vector<S::PathSourceUnion> k;
  k.push_back(resource(s, bytes_of(kRing)));
  k.push_back(resource(s, bytes_of(kRing)));
  k.push_back(resource(s, bytes_of(kRing)));
  const auto node = object(s, 0, std::move(k));
  s.base(node, P::StrokeWidth, constant({0.1}));
  auto& path = *s.pkg->composition->nodes[node]->kind.AsPath2D();
  path.fill_rule = S::FillRule::EvenOdd, path.join = S::LineJoin::Bevel, path.cap = S::LineCap::Round;
  auto& look = path.source.AsPathSwitch()->alternates[1]->look;
  look = std::make_unique<S::PathLookT>();
  look->join = S::LineJoin::Miter, look->cap = S::LineCap::Square, look->miter_limit = 7;
  look->dash = std::make_unique<S::DashT>();
  look->dash->count = 4;
  choose(s, node, f.span(1, 0), 2);
  choose(s, node, f.span(2, 0), 3);
  // Each drawing alone, its look its node's own.
  std::vector<std::uint32_t> own;
  for (const int which : {0, 1, 2}) {
    own.push_back(s.path(0, bytes_of(kRing)));
    s.base(own.back(), P::FillOpacity, constant({1}));
    s.base(own.back(), P::StrokeWidth, constant({0.1}));
    auto& p = *s.pkg->composition->nodes[own.back()]->kind.AsPath2D();
    if (which == 1) {
      p.join = S::LineJoin::Miter, p.cap = S::LineCap::Square, p.miter_limit = 7;
      p.dash = std::make_unique<S::DashT>();
      p.dash->count = 4;
    } else {
      p.fill_rule = S::FillRule::EvenOdd, p.join = S::LineJoin::Bevel, p.cap = S::LineCap::Round;
    }
  }
  const auto built = f.built(4);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::int64_t frame = 0; frame < 4; ++frame) {
    SCOPED_TRACE(frame);
    const auto bytes = snapshot_of(*e, frame);
    const auto& draws = *root(bytes).overlay()->steps()->Get(0)->draws();
    // A node's draws, as text without what says whose they are.
    const auto of = [&](std::uint32_t n) {
      std::vector<std::string> out;
      for (const S::Draw2D* d : draws) {
        if (d->entity() != n + 1) continue;
        std::unique_ptr<S::Draw2DT> t(d->UnPack());
        t->entity = 0;
        flatbuffers::FlatBufferBuilder fbb;
        fbb.Finish(S::Draw2D::Pack(fbb, t.get()));
        out.emplace_back(reinterpret_cast<const char*>(fbb.GetBufferPointer()), fbb.GetSize());
      }
      return out;
    };
    EXPECT_EQ(of(node), of(own[std::size_t(std::min<std::int64_t>(frame, 2))]));
    EXPECT_FALSE(of(node).empty());
  }
}

// ------------------------------------------------------------------ a glyph's outlines

TEST(GlyphOutlines, ALetterBecomesAnotherShapeAndComesBack) {
  Film f;
  auto& s = f.s;
  HandEquation h = three_items(s, true, s.group());
  s.base(h.node, P::Translation, constant({0.5, 1, 0}));
  s.base(h.node, P::Scale, constant({1.5, 0.8, 1}));
  const auto tri = s.path(0, bytes_of(kTriangle));
  const auto during = f.span(2, 4);
  const E a = progress(s, during);
  const std::uint32_t letter = h.glyphs[1];
  s.tween(letter, P::Translation, f.span(0, 8), constant({0, 0, 0}), constant({1, 1, 0}));
  auto& glyph = *s.pkg->composition->nodes[letter]->kind.AsGlyph();
  glyph.outlines.push_back(std::make_unique<S::PathAlternateT>());
  glyph.outlines[0]->source = s.captured({letter, 0}, {tri}, during, straight(s, a));
  choose(s, letter, f.span(2, 0), 1);
  choose(s, letter, f.span(8, 0), 0);
  f.finish(10);
  const auto built = build_typeset(s, [&](ir::PackageBuild& b) { h.typeset(b); });
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const std::int64_t at = s.frame;
  // At its start the outline lies where the letter does (its item's placement is in its points), at its end on the
  // triangle, carried by the way the letter has gone since.
  const auto scene_points = [&](std::int64_t t, std::uint32_t n) {
    const EvaluatedScene scene = e->evaluate(t);
    const Outline o = drawn(*e, scene.nodes[n]);
    return through(scene.nodes[n].world, n == letter && !o.path.verbs.empty() && scene.nodes[n][P::Choice][0] == 1
                                             ? curve::aligned_manim_points(o.path)
                                             : curve::manim_points(o.path));
  };
  const Points before = scene_points(2 * at - 1, letter), start = scene_points(2 * at, letter);
  // The letter's line and cubic, cut as the triangle's three asks.
  EXPECT_NEAR(before[0], start[0], 1e-6);
  EXPECT_NEAR(before[1], start[1], 1e-6);
  EXPECT_NEAR(before[before.size() - 2], start[start.size() - 2], 1e-6);
  EXPECT_NEAR(before.back(), start.back(), 1e-6);
  const EvaluatedScene s2 = e->evaluate(2 * at), s6 = e->evaluate(6 * at);
  const Points end = scene_points(6 * at, letter), want = scene_points(2 * at, tri);
  for (std::size_t i = 0; i + 1 < end.size(); i += 2) {
    EXPECT_NEAR(end[i], want[i] + s6.nodes[letter].world[12] - s2.nodes[letter].world[12], 1e-12);
    EXPECT_NEAR(end[i + 1], want[i + 1] + s6.nodes[letter].world[13] - s2.nodes[letter].world[13], 1e-12);
  }
  EXPECT_EQ(e->evaluate(9 * at).nodes[letter].geometry.kind, NodeGeometry::Kind::PathResource);
  // A glyph of its paint's: the letter's colours, and no draw of any other letter changed.
  const auto still = snapshot_of(*e, 1), later = snapshot_of(*e, 4);
  EXPECT_EQ(root(still).overlay()->steps()->Get(0)->draws()->size(), root(later).overlay()->steps()->Get(0)->draws()->size());
}

// ------------------------------------------------------------------ warps

TEST(WarpOfADrawing, StandsWhileChoiceKeepsTheValueItHadAtItsStart) {
  // Two squares of one object. A warp on the first over frames 1 to 3, held; the second drawn from 4 to 6, unwarped but
  // for the warp that begins on it at 5; the first again from 6, with its own warp still held and not the other's.
  Film f;
  auto& s = f.s;
  std::vector<S::PathSourceUnion> k;
  k.push_back(resource(s, bytes_of(kSquare)));
  k.push_back(resource(s, bytes_of(kSquare)));
  const auto node = object(s, 0, std::move(k));
  const E p = s.b.param(0), x = s.b.param(1), y = s.b.param(2);
  warp(s, node, f.span(1, 2), x + p, y);
  warp(s, node, f.span(5, 1), x, y + p * 2.0);
  choose(s, node, f.span(4, 0), 2);
  choose(s, node, f.span(6, 0), 1);
  const auto box = s.path(0, unit_square());
  s.base(box, P::Translation, expr({read(s, node, C::PointsBox, 3).id, read(s, node, C::PointsBox, 4).id, s.b.constant(0).id}));
  const auto built = f.built(9);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const std::vector<std::pair<double, std::array<double, 2>>> want = {
      {0, {1, 1}}, {2, {1.5, 1}}, {3, {2, 1}}, {4, {1, 1}}, {5, {1, 1}}, {5.5, {1, 2}}, {6, {2, 1}}, {8, {2, 1}}};
  for (const auto& [frame, corner] : want) {
    const EvaluatedScene scene = e->evaluate(std::int64_t(frame * double(s.frame)));
    EXPECT_NEAR(scene.nodes[node].bounds.max[0], corner[0], 1e-12) << frame;
    EXPECT_NEAR(scene.nodes[node].bounds.max[1], corner[1], 1e-12) << frame;
    EXPECT_NEAR(scene.nodes[box][P::Translation][0], corner[0], 1e-12) << frame;
    EXPECT_NEAR(scene.nodes[box][P::Translation][1], corner[1], 1e-12) << frame;
  }
}

TEST(WarpOfADrawing, AnOutlineTakesADrawingWithItsWarps) {
  // The object's own shape, warped and held, is where it goes from; and what it draws then may be warped in turn.
  Film f;
  auto& s = f.s;
  const auto tri = s.path(0, bytes_of(kTriangle));
  const auto during = f.span(4, 4);
  const E a = progress(s, during);
  const auto node = std::uint32_t(s.pkg->composition->nodes.size());
  std::vector<S::PathSourceUnion> k;
  k.push_back(resource(s, bytes_of(kSquare)));
  k.push_back(s.captured({node, 1}, {tri}, during, straight(s, a)));
  object(s, 0, std::move(k));
  const E p = s.b.param(0), x = s.b.param(1), y = s.b.param(2);
  warp(s, node, f.span(1, 2), x + p, y);
  warp(s, node, f.span(9, 1), x, y - p);
  choose(s, node, f.span(4, 0), 2);
  const auto built = f.built(12);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const auto corner = [&](std::int64_t frame) { return e->evaluate(frame * s.frame).nodes[node].bounds; };
  EXPECT_NEAR(corner(4).max[0], 2, 1e-12);
  EXPECT_NEAR(corner(4).min[0], 0, 1e-12);
  EXPECT_NEAR(corner(8).max[1], 2, 1e-12);
  EXPECT_NEAR(corner(11).max[1], 1, 1e-12);
}

// ------------------------------------------------------------------ reads

TEST(ReadDrawing, IsTheBoxOfThatDrawingWhateverIsDrawn) {
  Film f;
  auto& s = f.s;
  const auto tri = s.path(0, bytes_of(kTriangle));
  const auto during = f.span(2, 4);
  const E a = progress(s, during);
  const auto node = std::uint32_t(s.pkg->composition->nodes.size());
  std::vector<S::PathSourceUnion> k;
  k.push_back(resource(s, bytes_of(kSquare)));
  k.push_back(s.captured({node, 1}, {tri}, during, straight(s, a)));
  object(s, 0, std::move(k));
  s.base(node, P::Translation, constant({1, 1, 0}));
  s.base(node, P::TrimEnd, constant({0.25}));
  s.base(s.path(node, bytes_of(kSquare)), P::Translation, constant({9, 9, 0}));  // a child, which is not in it
  const E p = s.b.param(0), x = s.b.param(1), y = s.b.param(2);
  warp(s, node, f.span(0, 1), x + p, y);
  choose(s, node, f.span(2, 0), 2);
  std::array<std::uint32_t, 2> marks{};
  for (const std::uint32_t drawing : {1u, 2u}) {
    marks[drawing - 1] = s.path(0, unit_square());
    s.base(marks[drawing - 1], P::Translation,
           expr({read(s, node, C::PointsBox, 3, P::Translation, drawing).id,
                 read(s, node, C::AnchorBox, 4, P::Translation, drawing).id, s.b.constant(0).id}));
  }
  const auto built = f.built(8);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (const std::int64_t frame : {0, 1, 3, 4, 6, 7}) {
    SCOPED_TRACE(frame);
    const EvaluatedScene scene = e->evaluate(frame * s.frame);
    // The whole square, its warp with it, untrimmed: before the change and after it.
    EXPECT_NEAR(scene.nodes[marks[0]][P::Translation][0], frame == 0 ? 2 : 3, 1e-12);
    EXPECT_NEAR(scene.nodes[marks[0]][P::Translation][1], 2, 1e-12);
    // The change's outline: at its start the warped square, at its end the triangle.
    const double at = std::clamp((double(frame) - 2) / 4, 0.0, 1.0);
    EXPECT_NEAR(scene.nodes[marks[1]][P::Translation][1], frame < 2 ? 2 : (1 - at) * 2 + at * 2, 1e-9);
    if (frame >= 6) EXPECT_NEAR(scene.nodes[marks[1]][P::Translation][0], 2, 1e-12);
  }
}

TEST(ReadDrawing, IsRefusedOnOtherChannelsAndForADrawingThereIsNot) {
  const auto why = [](C channel, std::uint32_t drawing) {
    Film f;
    auto& s = f.s;
    std::vector<S::PathSourceUnion> k;
    k.push_back(resource(s, bytes_of(kSquare)));
    const auto node = object(s, 0, std::move(k));
    s.base(s.path(0, unit_square()), P::Opacity, expr({read(s, node, channel, 0, P::Translation, drawing).id}));
    f.finish(2);
    ir::Diagnostics d;
    const bool built = bool(ir::build_package(s.wire(), d));
    EXPECT_EQ(built, d.items().empty());
    return messages(d);
  };
  EXPECT_EQ(why(C::PointsBox, 1), "");
  EXPECT_TRUE(has(why(C::World, 1), "PACKAGE_INVALID")) << why(C::World, 1);
  EXPECT_TRUE(has(why(C::Property, 1), "PACKAGE_INVALID")) << why(C::Property, 1);
  EXPECT_TRUE(has(why(C::AnchorBox, 2), "PACKAGE_INVALID")) << why(C::AnchorBox, 2);
}

// ------------------------------------------------------------------ refusals

/// The messages of a build that refuses a scene of a square, a triangle and one change over 4 frames.
std::string refused(const std::function<void(Film&, std::uint32_t during, std::uint32_t square, std::uint32_t triangle)>& with) {
  Film f;
  const auto during = f.span(1, 4);
  const auto square = f.s.path(0, bytes_of(kSquare)), triangle = f.s.path(0, bytes_of(kTriangle));
  with(f, during, square, triangle);
  f.finish(6);
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(f.s.wire(), d));
  return messages(d);
}
/// An object of one captured outline.
std::uint32_t change(Film& f, const End& from, const End& to, std::uint32_t during, std::uint32_t parent = 0) {
  std::vector<S::PathSourceUnion> k;
  k.push_back(f.s.captured(from, to, during, straight(f.s, progress(f.s, during))));
  return object(f.s, parent, std::move(k));
}

TEST(OutlineCapture, WhatCannotBeAnEndIsRefusedByName) {
  using R = std::uint32_t;
  EXPECT_TRUE(has(refused([](Film& f, R d, R a, R) { change(f, {a}, {99}, d); }), "'s target, node 99, does not exist"));
  EXPECT_TRUE(has(refused([](Film& f, R d, R a, R) { change(f, {a}, {}, d); }), "does not exist"));
  EXPECT_TRUE(has(refused([](Film& f, R, R a, R b) { change(f, {a}, {b}, 77); }), "'s interval 77 does not exist"));
  EXPECT_TRUE(has(refused([](Film& f, R d, R a, R b) { change(f, {a, 1}, {b}, d); }), "has no drawing that its choice picks with 1"));
  EXPECT_TRUE(has(refused([](Film& f, R d, R a, R) { change(f, {a}, {f.s.group()}, d); }), "is a Group, which has no control points"));
  EXPECT_TRUE(has(refused([](Film& f, R d, R a, R b) { change(f, {a}, {.node = b, .choice = 1, .point = true}, d); }),
                  "is a point, which no choice draws"));
  EXPECT_TRUE(has(refused([](Film& f, R d, R a, R b) { change(f, {a}, {.node = b, .move = {f.s.b.constant(1)}}, d); }),
                  "moves by other than two values"));
  EXPECT_TRUE(has(refused([](Film& f, R d, R a, R) {
                    const E t = f.s.b.param(0);
                    change(f, {a}, {f.s.curve(0, t, no_finite_point(t), 0, 1)}, d);
                  }),
                  "is a curve with no point at that instant"));
  EXPECT_TRUE(has(refused([](Film& f, R d, R a, R b) { f.s.base(change(f, {a}, {b}, d), P::Scale, constant({0, 1, 1})); }),
                  "is flattened at the start of the change"));
  EXPECT_TRUE(has(refused([](Film& f, R d, R a, R b) {  // a captured outline as a node's own source
                    f.s.path2d(0, f.s.captured({a}, {b}, d, straight(f.s, f.s.b.constant(0))), "Bare");
                  }),
                  "a captured outline is one of a PathSwitch's alternates or of a Glyph's outlines"));
  // The place it is made in.
  const auto made_in = [](const std::function<R(Film&)>& place) {
    return refused([&](Film& f, R d, R a, R b) {
      const R at = place(f);
      std::vector<S::PathSourceUnion> k;
      k.push_back(f.s.captured({a}, {b}, d, straight(f.s, progress(f.s, d)), S::MorphRule::Manim, at));
      object(f.s, 0, std::move(k));
    });
  };
  EXPECT_TRUE(has(made_in([](Film&) { return R(99); }), "'s place, node 99, does not exist"));
  EXPECT_TRUE(has(made_in([](Film& f) { return f.s.group(0, S::Embedding::PlanarInWorld); }),
                  "which is not in the coordinates that node is in"));
  const std::string flat = made_in([](Film& f) {
    const R at = f.s.group();
    f.s.pkg->composition->nodes[at]->key = "flat";
    f.s.base(at, P::Scale, constant({1, 0, 1}));
    return at;
  });
  EXPECT_TRUE(has(flat, "Group[flat]") && has(flat, "is flattened at the start of the change")) << flat;
  // An outline that is an end of itself, and two that are each other's.
  const std::string self = refused([](Film& f, R d, R, R b) {
    const auto node = R(f.s.pkg->composition->nodes.size()) + 1;
    change(f, {node, 1}, {b}, d);
  });
  EXPECT_TRUE(has(self, "EXPR_READ_CYCLE") || has(self, "CAPTURE_CYCLE") || has(self, "comes back to itself")) << self;
}

TEST(GlyphOutlines, HaveNoPaintAndNoDrawingAtRestOfTheirOwn) {
  for (const bool painted : {false, true}) {
    const std::string said = refused([&](Film& f, std::uint32_t during, std::uint32_t, std::uint32_t triangle) {
      auto& s = f.s;
      const std::uint32_t letter = three_items(s, true, s.group()).glyphs[1];
      auto next = std::make_unique<S::PathAlternateT>();
      next->source = s.captured({letter, 0}, {triangle}, during, straight(s, progress(s, during)));
      if (painted) next->fill_paint = std::make_unique<S::PaintUseT>();
      else next->rest = 0;
      s.pkg->composition->nodes[letter]->kind.AsGlyph()->outlines.push_back(std::move(next));
    });
    EXPECT_TRUE(has(said, "its outline 1 has a paint or a drawing at rest of its own")) << said;
  }
}

TEST(OutlineCapture, AnEndOnAnotherCardIsTakenOntoItsPlane) {
  // Two cards in one plane of the world: the triangle's points lie where they lay in the world. On a card out of the
  // plane, and between a card and the screen, it is refused.
  enum class Where { OnePlane, Apart, OnTheScreen };
  for (const Where where : {Where::OnePlane, Where::Apart, Where::OnTheScreen}) {
    SCOPED_TRACE(int(where));
    Film f;
    auto& s = f.s;
    s.camera();
    const auto card = [&](double x, double z) {
      const auto g = s.group(0, S::Embedding::PlanarInWorld);
      s.base(g, P::Translation, constant({x, 0, z}));
      return g;
    };
    const auto one = card(-1, 0), two = card(2, where == Where::Apart ? 0.5 : 0);
    s.base(two, P::Scale, constant({2, 2, 1}));
    s.base(two, P::Angle, constant({0.5}));
    const auto tri = s.path(where == Where::OnTheScreen ? 0 : two, bytes_of(kTriangle));
    const auto during = f.span(1, 4);
    std::vector<S::PathSourceUnion> k;
    const E a = progress(s, during);
    const auto node = std::uint32_t(s.pkg->composition->nodes.size());
    k.push_back(resource(s, bytes_of(kSquare)));
    k.push_back(s.captured({node, 1}, {tri}, during, straight(s, a)));
    object(s, one, std::move(k), 2);
    f.finish(6);
    ir::Diagnostics d;
    const auto file = ir::build_package(s.wire(), d);
    if (where != Where::OnePlane) {
      EXPECT_FALSE(file);
      EXPECT_TRUE(has(messages(d), "MORPH_ENDPOINT")) << messages(d);
      EXPECT_TRUE(has(messages(d), where == Where::Apart ? "do not lie in one plane" : "on the screen")) << messages(d);
      continue;
    }
    ASSERT_TRUE(file) << messages(d);
    const auto c = ir::parse_container(file->file, ir::Verify::Full, d);
    const auto e = SceneEvaluator::create(*c, d);
    ASSERT_TRUE(e) << messages(d);
    const EvaluatedScene end = e->evaluate(5 * s.frame);
    const Points got = through(end.nodes[node].world, curve::aligned_manim_points(drawn(*e, end.nodes[node]).path));
    const Points want = through(end.nodes[tri].world, curve::manim_points(kTriangle));
    ASSERT_FALSE(got.empty());
    EXPECT_NEAR(got[0], want[0], 1e-9);
    EXPECT_NEAR(got[1], want[1], 1e-9);
  }
}

// ------------------------------------------------------------------ layers (package.fbs Node.world)

/// A change over frames 2 to 6 of what stands before a camera that travels 5 meanwhile, 20 ahead of the frame's plane.
struct Depth {
  Film f;
  Package& s = f.s;
  std::uint32_t camera, view, during;
  Depth() {
    camera = s.camera();
    s.base(camera, P::VerticalFov, constant({2 * std::atan(4.0 / 20)}));
    view = s.group();
    s.pkg->composition->view_group = view;
    during = f.span(2, 4);
    s.tween(camera, P::Translation, f.span(0, 10), constant({0, 0, 20}), constant({0, 0, 15}));
  }
  /// A group at a distance, from frame `from` on.
  std::uint32_t at_distance(double distance, std::int64_t from = 0, S::Stands stands = S::Stands::World) {
    const auto g = s.group(view);
    auto entry = std::make_unique<S::WorldLayerT>();
    entry->stands = stands;
    const std::uint32_t now = f.span(from, 0);
    entry->laid_out_at = std::make_unique<S::TimeAnchor>(S::TimeAnchorKind::IntervalStart, now);
    s.pkg->composition->nodes[g]->world.push_back(std::move(entry));
    s.base(g, P::WorldChoice, constant({from ? 0.0 : 1.0}));
    if (from) s.tween(g, P::WorldChoice, now, from_current(), constant({1}));
    s.base(g, P::Distance, constant({distance}));
    return g;
  }
  std::uint32_t shape(std::uint32_t parent, const curve::PathD& path) { return s.path(parent, bytes_of(path)); }
  std::uint32_t change(std::uint32_t parent, const End& from, const End& to, std::uint32_t place = kNone) {
    std::vector<S::PathSourceUnion> k;
    k.push_back(s.captured(from, to, during, straight(s, progress(s, during)), S::MorphRule::Manim, place));
    return object(s, parent, std::move(k));
  }
  std::string refused() {
    f.finish(10);
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.wire(), d));
    return messages(d);
  }
};

TEST(OutlinesAndLayers, AnOutlineIsSeenAsItsNodeIsAndSoIsWhatItGoesFromAndTo) {
  // The ends in the node's own layer, in others that stand as it does, and a flat target, which lends its shape.
  for (const int way : {0, 1, 2, 3}) {
    SCOPED_TRACE(way);
    Depth w;
    const auto near = w.at_distance(10), alike = way == 1 ? w.at_distance(10) : near;
    w.s.base(near, P::Translation, constant({1, 0, 0}));
    if (way == 1) w.s.base(alike, P::Translation, constant({1, 0, 0}));
    const auto from = w.shape(alike, kSquare), to = w.shape(way == 2 ? w.view : way == 3 ? w.at_distance(10, 8) : alike, kTriangle);
    const auto node = w.change(near, {from}, {to});
    const auto built = w.f.built(10);
    ASSERT_TRUE(built);
    const auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const EvaluatedScene start = e->evaluate(2 * w.s.frame);
    const curve::Aligned want = curve::align(through(start.nodes[from].world, curve::manim_points(kSquare)),
                                             through(start.nodes[to].world, curve::manim_points(kTriangle)), curve::MorphRule::Manim);
    for (const auto& [frame, points] : {std::pair{2, &want.source}, std::pair{6, &want.target}}) {
      const EvaluatedScene scene = e->evaluate(frame * w.s.frame);
      EXPECT_LT(far_apart(through(scene.nodes[node].world, drawn(*e, scene.nodes[node]).path.points), *points), kStep) << frame;
    }
  }
}

TEST(OutlinesAndLayers, WhatIsSeenElsewhereIsNoEndOfIt) {
  using R = std::uint32_t;
  const std::string start = "does at the start of the change", end = "does at the end of the change";
  const auto said = [](const std::function<void(Depth&)>& with) {
    Depth w;
    with(w);
    return w.refused();
  };
  const auto expect = [](const std::string& got, const std::string& which, const std::string& when) {
    EXPECT_TRUE(has(got, "'s " + which) && has(got, "stands before the camera in another way") && has(got, when)) << got;
  };
  expect(said([](Depth& w) { const R x = w.at_distance(10); w.change(x, {w.shape(w.at_distance(30), kSquare)}, {w.shape(x, kTriangle)}); }), "source", start);
  expect(said([](Depth& w) { const R x = w.at_distance(10); w.change(x, {w.shape(w.view, kSquare)}, {w.shape(x, kTriangle)}); }), "source", start);
  expect(said([](Depth& w) { const R x = w.at_distance(10); w.change(w.view, {w.shape(x, kSquare)}, {w.shape(w.view, kTriangle)}); }), "source", start);
  expect(said([](Depth& w) { const R x = w.at_distance(10); w.change(x, {w.shape(x, kSquare)}, {w.shape(w.at_distance(30), kTriangle)}); }), "target", start);
  expect(said([](Depth& w) { const R x = w.at_distance(10); w.change(w.view, {w.shape(w.view, kSquare)}, {w.shape(x, kTriangle)}); }), "target", start);
  // At a distance from halfway through the change on: seen as the object is at its start, and not at its end.
  expect(said([](Depth& w) { const R x = w.at_distance(30, 4); w.change(w.view, {w.shape(w.view, kSquare)}, {w.shape(x, kTriangle)}); }), "target", end);
  expect(said([](Depth& w) {
           const R x = w.at_distance(10);
           w.change(x, {w.shape(x, kSquare)}, {w.shape(x, kTriangle)}, w.s.group(w.view));
         }),
         "place", start);
}

TEST(OutlinesAndLayers, WhatIsNeverShownHasItsPlaceInTheLayoutAlone) {
  // Copies off stage, which something else reads the shape of: as an end, as the place, and as what draws the outline.
  for (const int off : {0, 1, 2, 3}) {
    SCOPED_TRACE(off);
    Depth w;
    const auto near = w.at_distance(10), away = w.s.group(w.view), hidden = w.s.group(away);
    w.s.base(away, P::Visible, constant({0}));
    w.s.base(hidden, P::Translation, constant({1, 2, 0}));
    const auto from = w.shape(off == 1 ? hidden : near, kSquare), to = w.shape(near, kTriangle);
    const auto node = w.change(off == 0 ? hidden : near, {from}, {to}, off == 2 ? hidden : kNone);
    if (off == 3) {  // what a clip may show is held to it
      w.s.tween(away, P::Visible, w.f.span(8, 0), constant({0}), constant({1}));
      w.change(near, {w.shape(hidden, kSquare)}, {to});
      EXPECT_TRUE(has(w.refused(), "MORPH_ENDPOINT"));
      continue;
    }
    const auto built = w.f.built(10);
    ASSERT_TRUE(built);
    const auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const EvaluatedScene start = e->evaluate(2 * w.s.frame);
    const curve::Aligned want = curve::align(through(start.nodes[from].world, curve::manim_points(kSquare)),
                                             through(start.nodes[to].world, curve::manim_points(kTriangle)), curve::MorphRule::Manim);
    EXPECT_LT(far_apart(through(start.nodes[off == 2 ? hidden : node].world, drawn(*e, start.nodes[node]).path.points), want.source), kStep);
  }
}

TEST(OutlinesAndLayers, ALayersPlaceMayFollowAnOutlineThatIsNotTakenByIt) {
  // A layer whose distance is what the object draws, and 10 more: one the outline has nothing of, and the one it goes from,
  // whose place it is held against.
  for (const bool taken : {false, true}) {
    SCOPED_TRACE(taken);
    Depth w;
    const auto near = w.at_distance(10), other = w.at_distance(10);
    const auto from = w.shape(taken ? other : near, kSquare), to = w.shape(w.view, kTriangle);
    const auto node = w.change(near, {from}, {to});
    const auto side = [&](std::uint32_t k) { return read(w.s, node, C::AnchorBox, k, P::Translation, kAnyDrawing, w.view); };
    std::erase_if(w.s.pkg->composition->nodes[other]->properties, [](const auto& p) { return p->id == P::Distance; });
    w.s.base(other, P::Distance, expr({(side(3) - side(0) + 10.0).id}));
    if (taken) {
      const std::string said = w.refused();
      EXPECT_TRUE(has(said, "EXPR_READ_CYCLE") && has(said, "A captured outline is made from what its ends draw")) << said;
      continue;
    }
    w.shape(other, kRing);
    const auto built = w.f.built(10);
    ASSERT_TRUE(built);
    const auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const auto distance = [&](std::int64_t frame) { return e->evaluate(frame * w.s.frame).nodes[other][P::Distance][0]; };
    const auto width = [](const curve::PathD& p) {
      double lo = INFINITY, hi = -INFINITY;
      for (std::size_t k = 0; k < p.points.size(); k += 2) lo = std::min(lo, p.points[k]), hi = std::max(hi, p.points[k]);
      return hi - lo;
    };
    EXPECT_NEAR(distance(0), 10 + width(kSquare), 1e-9);
    EXPECT_NEAR(distance(6), 10 + width(kTriangle), 1e-9);
  }
}

TEST(OutlineCapture, TheWireCarriesNoBakesAndFinishAsksForEach) {
  Film f;
  const auto during = f.span(1, 4);
  const auto square = f.s.path(0, bytes_of(kSquare)), triangle = f.s.path(0, bytes_of(kTriangle));
  change(f, {square}, {triangle}, during);
  f.finish(6);
  ir::Diagnostics d;
  const std::vector<std::uint8_t> wire = f.s.wire();
  auto pb = ir::PackageBuild::from_wire(wire, d);
  ASSERT_TRUE(pb && ir::validate_stage(*pb, d) && ir::solve_stage(*pb, d) && ir::resolve_stage(*pb, d) &&
              ir::entity_stage(*pb, d))
      << messages(d);
  EXPECT_FALSE(pb->finish(d));
  EXPECT_TRUE(has(messages(d), "has a captured outline with no bake")) << messages(d);
  f.s.pkg->baked = std::make_unique<S::BakedT>();
  f.s.pkg->baked->outlines.push_back(std::make_unique<S::OutlineBakeT>());
  f.s.pkg->baked->outlines[0]->verbs = std::make_unique<S::ResourceRef>(0);
  f.s.pkg->baked->outlines[0]->data = std::make_unique<S::ResourceRef>(0);
  ir::Diagnostics e;
  EXPECT_FALSE(ir::PackageBuild::from_wire(f.s.wire(), e));
  EXPECT_TRUE(has(messages(e), "the wire carries baked results")) << messages(e);
}

}  // namespace
}  // namespace palladion::eval::test
