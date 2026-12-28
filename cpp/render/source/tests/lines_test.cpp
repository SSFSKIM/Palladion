// Lines in space (package.fbs Lines) as a film draws them, against the same lines on the processor, where each pixel has many
// places and each place sees the shutter at many instants: there a line is the round tube that it is, one narrower than a pixel
// a pixel wide and as much fainter, and what is nearer comes first.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <numbers>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "palladion/daemon/jobs/build.h"
#include "palladion/gpu/fills.h"
#include "palladion/gpu/testkit.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/view3d/solids.h"
#include "palladion/scene/frame_program.h"
#include "table_build.h"

namespace palladion::render::source::test {
namespace {

using namespace std::chrono_literals;
namespace S = schema;
using P = S::PropertyId;
using U = std::uint32_t;
using D2 = std::array<double, 2>;
using D3 = std::array<double, 3>;
using D4 = std::array<double, 4>;
using eval::test::constant;
using Kind = S::ColumnKind;
constexpr double kPi = std::numbers::pi;

D3 operator+(D3 a, D3 b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
D3 operator-(D3 a, D3 b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
D3 operator*(double s, D3 a) { return {s * a[0], s * a[1], s * a[2]}; }
double dot(D3 a, D3 b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
D3 cross(D3 a, D3 b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
D3 mix(D3 a, D3 b, double t) { return a + t * (b - a); }
double srgb(double l) { return l <= .0031308 ? 12.92 * l : 1.055 * std::pow(l, 1 / 2.4) - .055; }
double linear(double e) { return e <= .04045 ? e / 12.92 : std::pow((e + .055) / 1.055, 2.4); }

// ---- a scene: a camera that looks along -z from kEye, and what it sees
constexpr double kEye = 9, kFov = .9, kNear = .1;
struct Shape {
  U width = 160, height = 90;
};
/// A place in the world by the pixel that shows it and how far away it is.
D3 seen_at(const Shape& s, double x, double y, double z) {
  const double f = s.height / 2. / std::tan(kFov / 2);
  return {(x - s.width / 2.) / f * z, -(y - s.height / 2.) / f * z, kEye - z};
}
/// One Lines: its rows in the world at the opening of the shutter and at its close.
struct Strand {
  std::vector<D3> from, to = {};  // `to` empty: at rest
  double px = 1;                  // its width; of `thick`, in the world's own units
  D3 colour{1, 1, 1};             // linear: shown, or the light that it sends
  double opacity = 1;
  bool light = false, dots = false, closed = false, covers = true, thick = false;
  S::LineCap cap = S::LineCap::Round;
  D2 part{0, 1};
  double grows = 0;      // how much further it reaches as the shutter closes
  bool changes = false;  // its places are a formula: from the ones to the others by a tracker
  double most_smear = 0, blur = 1;
  std::vector<double> ids = {}, widths = {}, along = {};
  std::vector<D3> colours = {};  // of each row, linear, times `colour`
  std::vector<double> alphas = {}, lights = {}, shown = {};  // of each row: beside its colour, times its light, and 0 where it is not there
  bool encoded = false;          // `colours` are written as encoded ones, which mix as such
  D3 off{};                      // its rows are counted from there, where its node stands
  D2 during{0, 1};               // from when to when of the shutter its rows are there
  std::vector<D2> away = {};     // of each row: from when to when of the shutter it is not there
};
/// Where a Copies puts what it copies: turned about z, as large, and there.
struct Copy {
  D3 at;
  double turn = 0, size = 1;
};
/// A flat parallelogram.
struct Panel {
  D3 at, u, v;
  D3 colour;
  double alpha = 1;
  D3 goes{};  // over the shutter
  bool lit = false;  // it shows light of its own, as much as `colour` says, and no other
  bool card = false;  // a drawing that lies in the scene and faces the eye: `u` goes along x and `v` along y
  bool paper = false;  // of a card: it stands in the light of the scene's lamp
};
struct Shot {
  std::vector<Strand> strands;
  std::vector<Panel> panels = {};
  D3 ground{.02, .03, .05};
  Shape shape = {};
  U steps = 1;
  D3 camera{};                    // where it goes over the shutter
  std::vector<Copy> copies = {};  // of the first strand
  D2 copied{0, 1};                // from when to when of the shutter they are there
  double mist = 0;                // how much of it a metre; it is light, and covers
  D3 mist_colour{.5, .6, .8};
  double bloom = 0;  // the share of the light that the lens scatters
  bool veil = false;  // the left half of the picture is grey for the first half of the shutter
  D2 lamp{0, 0};     // how strong a lamp is as the shutter opens and as it closes, which nothing here shows
  D2 lens{0, 0};     // by how many pixels the lens moves the picture, to the right and down
};

struct Drawing : eval::test::Rows {
  explicit Drawing(const Shot& s) {
    t().root = frames(4);
    pkg->composition->frame_size = std::make_unique<S::Vec2>(8.0 * s.shape.width / s.shape.height, 8.0);
    if (s.bloom > 0) base(picture_finish({}), P::Bloom, constant({s.bloom}));
    pkg->composition->background = std::make_unique<S::Vec3>(srgb(s.ground[0]), srgb(s.ground[1]), srgb(s.ground[2]));
    const U cam = camera();
    if (s.camera == D3{}) base(cam, P::Translation, constant({0, 0, kEye}));
    else tween(cam, P::Translation, frames(1), constant({0, 0, kEye}), constant({s.camera[0], s.camera[1], kEye + s.camera[2]}));
    base(cam, P::VerticalFov, constant({kFov}));
    if (s.lens != D2{}) base(cam, P::LensShift, constant({8 * s.lens[0] / s.shape.height, -8 * s.lens[1] / s.shape.height}));
    for (const Panel& p : s.panels) {
      if (p.card) {
        const U on = group(0, S::Embedding::PlanarInWorld), n = path(on, eval::test::unit_square());
        const D3 middle = p.at + .5 * (p.u + p.v);
        if (p.paper) pkg->composition->nodes[on]->domain = pkg->composition->nodes[n]->domain = S::RadiometricDomain::SceneReferred;
        base(n, P::FillColor, constant({srgb(p.colour[0]), srgb(p.colour[1]), srgb(p.colour[2])})), base(n, P::StrokeOpacity, constant({0}));
        base(n, P::Scale, constant({p.u[0] / 2, p.v[1] / 2, 1})), base(n, P::FillOpacity, constant({p.alpha}));
        if (p.goes == D3{}) base(on, P::Translation, constant({middle[0], middle[1], middle[2]}));
        else tween(on, P::Translation, frames(1), constant({middle[0], middle[1], middle[2]}), constant({middle[0] + p.goes[0], middle[1] + p.goes[1], middle[2] + p.goes[2]}));
        continue;
      }
      const U n = mesh(0);
      const D3 b = p.at + p.u, c = b + p.v, d = p.at + p.v;
      resources.back() = eval::test::mesh_data({p.at[0], p.at[1], p.at[2], b[0], b[1], b[2], c[0], c[1], c[2], d[0], d[1], d[2]}, {0, 1, 2, 0, 2, 3});
      if (!p.lit) pkg->composition->nodes[n]->domain = S::RadiometricDomain::DisplayReferred;
      base(n, P::BaseColor, p.lit ? constant({0, 0, 0}) : constant({p.colour[0], p.colour[1], p.colour[2]}));
      if (p.lit) base(n, P::Emission, constant({p.colour[0], p.colour[1], p.colour[2]}));
      if (p.alpha < 1) base(n, P::Opacity, constant({p.alpha}));
      if (p.goes != D3{}) tween_linear(n, p.goes);
    }
    if (s.veil) {
      const U n = path(0, eval::test::unit_square());
      const double half = 2. * s.shape.width / s.shape.height;
      base(n, P::FillColor, constant({.4, .4, .4})), base(n, P::StrokeOpacity, constant({0}));
      base(n, P::Translation, constant({-half, 0, 0})), base(n, P::Scale, constant({half, 4, 1}));
      expr_clip(n, P::FillOpacity, frames(1), {select(lt(shutter(), b.constant(.5)), b.constant(1.), b.constant(0.)).id});
    }
    if (s.lamp != D2{0, 0}) {
      const U n = light();
      if (s.lamp[0] == s.lamp[1]) base(n, P::Illuminance, constant({s.lamp[0]}));
      else tween(n, P::Illuminance, frames(1), constant({s.lamp[0]}), constant({s.lamp[1]}));
    }
    if (s.mist > 0) {
      const U n = density(S::DensityKind::Haze, true);
      base(n, P::Strength, constant({s.mist}));
      base(n, P::LightColor, constant({s.mist_colour[0], s.mist_colour[1], s.mist_colour[2]}));
    }
    for (const Strand& l : s.strands) strand(s, l, &l == s.strands.data() && !s.copies.empty() ? copied(s) : 0);
  }
  U copied(const Shot& s) {
    const U rows = U(s.copies.size()), t = table(rows);
    std::vector<float> at, turn, size;
    for (const Copy& c : s.copies) {
      for (const double x : c.at) at.push_back(float(x));
      for (const double x : {0., 0., std::sin(c.turn / 2), std::cos(c.turn / 2)}) turn.push_back(float(x));
      size.push_back(float(c.size));
    }
    constants(t, "at", Kind::Place, 3, at), constants(t, "turn", Kind::Turn, 4, turn), constants(t, "size", Kind::Number, 1, size);
    S::CopiesT c;
    c.table = t, c.place = 0, c.turn = 1, c.size = 2;
    if (s.copied != D2{0, 1}) c.shown = 3, there_from(t, s.copied);
    S::NodeKindUnion k;
    k.Set(std::move(c));
    return add(std::move(k), 0, "Copies");
  }
  void tween_linear(U n, D3 goes) { tween(n, P::Translation, frames(1), constant({0, 0, 0}), constant({goes[0], goes[1], goes[2]})); }
  /// One more column: 1 from when to when of the first frame, else 0.
  void there_from(U t, D2 during) {
    const eval::E share = shutter(), one = b.constant(1.0), none = b.constant(0.0);
    formula(t, "is", {select(lt(share, b.constant(during[0])), none, select(lt(share, b.constant(during[1])), one, none))}, Kind::Number);
  }
  /// How much of the first frame is over.
  eval::E shutter() {
    S::NodeKindUnion k;
    k.Set(S::TrackerT{});
    const U way = add(std::move(k), 0, "Tracker");
    tween(way, P::Value, frames(1), constant({0, 0}), constant({1, 0}));
    auto r = std::make_unique<S::ReadT>();
    r->node = way, r->channel = S::ReadChannel::Property, r->property = P::Value, r->component = 0;
    pkg->composition->reads.push_back(std::move(r));
    return b.read(U(pkg->composition->reads.size() - 1));
  }
  void strand(const Shot& s, const Strand& l, U parent) {
    const U rows = U(l.from.size()), t = table(rows);
    of(t).sample_step = frame;
    U place = 0;
    if (l.changes) {
      for (const auto* v : {&l.from, &l.to}) {
        std::vector<float> flat;
        for (const D3& x : *v)
          for (const double c : x) flat.push_back(float(c));
        constants(t, v == &l.from ? "one" : "other", Kind::Place, 3, flat);
      }
      const eval::E share = shutter();
      std::vector<eval::E> at;
      for (U i = 0; i < 3; ++i) {
        const auto one = b.column(reads(t, 0, i)), other = b.column(reads(t, 1, i));
        at.push_back(one + (other - one) * share);
      }
      formula(t, "at", at, Kind::Place), place = 2;
    } else {
      column(t, "at", Kind::Place, 3, S::ColumnSource::Sampled);
      for (const auto* v : {&l.from, l.to.empty() ? &l.from : &l.to}) {
        std::vector<double> flat;
        for (const D3& x : *v)
          for (std::size_t i = 0; i < 3; ++i) flat.push_back(x[i] - l.off[i]);
        samples(t, {flat});
      }
    }
    const auto singles = [](const std::vector<double>& v) { return std::vector<float>(v.begin(), v.end()); };
    const auto next = [&] { return U(of(t).columns.size()); };
    const U line = lines(t, place, parent);
    S::LinesT& k = of_lines(line);
    if (!l.ids.empty()) k.line = next(), constants(t, "id", Kind::Whole, 1, singles(l.ids));
    if (!l.widths.empty()) k.width = next(), constants(t, "w", Kind::Number, 1, singles(l.widths));
    if (!l.along.empty()) k.along = next(), constants(t, "s", Kind::Number, 1, singles(l.along));
    if (!l.colours.empty()) {
      std::vector<float> flat;
      for (std::size_t r = 0; r < rows; ++r) {
        for (const double x : l.colours[r]) flat.push_back(float(l.encoded ? srgb(x) : x));
        if (!l.alphas.empty()) flat.push_back(float(l.alphas[r]));
      }
      k.color = next(), constants(t, "c", l.encoded ? Kind::Color : Kind::Light, l.alphas.empty() ? 3 : 4, flat);
    }
    if (!l.lights.empty()) k.light = next(), constants(t, "l", Kind::Number, 1, singles(l.lights));
    if (!l.shown.empty()) k.shown = next(), constants(t, "is", Kind::Number, 1, singles(l.shown));
    if (l.during != D2{0, 1}) k.shown = next(), there_from(t, l.during);
    if (!l.away.empty()) {
      for (const U side : {0u, 1u}) {
        std::vector<float> v;
        for (const D2& a : l.away) v.push_back(float(a[side]));
        constants(t, side ? "back" : "gone", Kind::Number, 1, v);
      }
      const eval::E share = shutter(), one = b.constant(1.0), none = b.constant(0.0);
      const U gone = next() - 2;
      k.shown = next(), formula(t, "is", {select(lt(share, b.column(reads(t, gone, 0))), one, select(lt(share, b.column(reads(t, gone + 1, 0))), none, one))}, Kind::Number);
    }
    if (l.off != D3{}) base(line, P::Translation, constant({l.off[0], l.off[1], l.off[2]}));
    k.dots = l.dots, k.closed = l.closed, k.covers = l.covers, k.cap = l.cap, k.most_smear = l.most_smear;
    k.width_in = l.thick ? S::LineWidth::Space : S::LineWidth::Frame;
    base(line, P::StrokeWidth, constant({l.thick ? l.px : l.px * 8 / s.shape.height}));
    if (l.light) base(line, P::Emission, constant({l.colour[0], l.colour[1], l.colour[2]}));
    else {
      pkg->composition->nodes[line]->domain = S::RadiometricDomain::DisplayReferred;
      base(line, P::StrokeColor, constant({srgb(l.colour[0]), srgb(l.colour[1]), srgb(l.colour[2])}));
    }
    if (l.opacity < 1) base(line, P::Opacity, constant({l.opacity}));
    if (l.part[0] > 0) base(line, P::TrimStart, constant({l.part[0]}));
    if (l.grows > 0) tween(line, P::TrimEnd, frames(1), constant({l.part[1]}), constant({l.part[1] + l.grows}));
    else if (l.part[1] < 1) base(line, P::TrimEnd, constant({l.part[1]}));
    if (l.blur < 1) base(line, P::MotionBlur, constant({l.blur}));
  }
};

// ---- the same on the processor
/// Light as it is developed: the film look (docs/doperpowers/specs/2026-12-25-c4-film-look.md), by its formula, of light over
/// sRGB's primaries.
D3 film(D3 light) {
  static const double in[9] = {0.544814746, 0.373787398, 0.0813978551, 0.140416948, 0.754137555, 0.105445497, 0.0888104196, 0.178871756, 0.732317824};
  static const double out[9] = {1.2917107, -0.25925184, -0.032458848, -0.20503712, 1.237496, -0.032458848, -0.20503712, -0.25925184, 1.464289};
  static const double back[9] = {1.660491, -0.587641139, -0.0728498633, -0.124550475, 1.1328999, -0.0083494226, -0.0181507634, -0.100578898, 1.11872966};
  const auto by = [](const double* m, D3 v) { return D3{dot({m[0], m[1], m[2]}, v), dot({m[3], m[4], m[5]}, v), dot({m[6], m[7], m[8]}, v)}; };
  const auto curve = [](double v) {
    const double x = std::clamp((std::log2(std::max(v, 1e-10)) + 12.969008) / 16.499999, 0., 1.);
    double p = 0;
    for (const double k : {-17.86, 78.01, -126.7, 92.06, -28.72, 4.361, -0.1718, 0.002857}) p = p * x + k;
    return std::pow(std::max(p, 0.), 1.2);
  };
  const auto ease = [](double x) { return x = std::clamp(x, 0., 1.), x * x * (3 - 2 * x); };
  D3 c, a, own, look;
  for (int i = 0; i < 3; ++i) c[i] = std::max(light[i], 0.);
  a = by(in, c);
  for (double& v : a) v = curve(v);
  a = by(out, a);
  for (double& v : a) v = std::pow(std::max(v, 0.), 2.2);
  a = by(back, a);
  for (double& v : a) v = std::clamp(v, 0., 1.);
  // A strong colour stays one: its own at the brightness that the film gives it, but for skin.
  const double m = std::max({c[0], c[1], c[2], 1e-10}), t = std::max({std::pow(curve(m), 2.2), a[0], a[1], a[2]}), far = std::max(m - 1, 0.);
  const double share = (.75 - .25 * ease(far)) * ease((t - .12) / .43), pale = 1 / (1 + .06 * far);
  for (int i = 0; i < 3; ++i) own[i] = std::sqrt(c[i] / m);
  const double above = own[1] - own[2], over = own[0] - own[2], hue = own[1] > own[0] && over > 0 ? 2 - over / above : above / std::max(over, 1e-9);
  const double skin = ease((hue - .06) / .3) * ease((1.3 - hue) / .8) * ease(own[2] * 5);
  for (int i = 0; i < 3; ++i) look[i] = a[i] + share * (1 - skin) * (t * (1 + (c[i] / m - 1) * pale) - a[i]);
  return look;
}
struct Point {
  D3 at;     // px, px, and how far away
  double w;  // px
  D3 world;
};
/// A straight piece between two rows, or a dot, in its line.
struct Piece {
  U strand, a, b, line;
  double la = 0, lb = 0;  // how far along its line, of 1, for the part that is there
  bool round = false;     // the line has no ends
};
std::vector<Piece> pieces_of(const Shot& s) {
  std::vector<Piece> out;
  U line = 0;
  for (U k = 0; k < s.strands.size(); ++k) {
    const Strand& l = s.strands[k];
    const U n = U(l.from.size());
    for (U first = 0; first < n;) {
      U last = first;
      const auto one = [&](U i) { return i < n && (l.ids.empty() || l.ids[i] == l.ids[first]); };
      const auto there = [&](U i) { return l.shown.empty() || l.shown[i] != 0; };
      if (!there(first)) {
        ++first;
        continue;
      }
      while (!l.dots && one(last + 1) && there(last + 1)) ++last;
      const bool round = l.closed && !one(last + 1) && (first == 0 || !one(first - 1));  // all of its rows are there
      const double all = std::max(last - first + (round ? 1 : 0), 1u);
      const auto along = [&](U i) { return l.along.empty() ? (i - first) / all : l.along[i]; };
      for (U i = first; i < last; ++i) out.push_back({k, i, i + 1, line, along(i), along(i + 1), round});
      if (first == last) out.push_back({k, first, first, line, 0, 1});
      else if (round) out.push_back({k, last, first, line, along(last), 1, true});
      first = last + 1, ++line;
    }
  }
  return out;
}
/// Without copies: the copied strand once for each of them.
Shot spread(const Shot& s) {
  if (s.copies.empty()) return s;
  Shot out = s;
  out.copies.clear(), out.strands.clear();
  for (const Copy& c : s.copies) {
    Strand l = s.strands[0];
    for (auto* v : {&l.from, &l.to})
      for (D3& p : *v) p = c.at + c.size * D3{std::cos(c.turn) * p[0] - std::sin(c.turn) * p[1], std::sin(c.turn) * p[0] + std::cos(c.turn) * p[1], p[2]};
    if (l.thick) l.px *= c.size;
    if (s.copied != D2{0, 1}) l.during = s.copied;
    out.strands.push_back(l);
  }
  out.strands.insert(out.strands.end(), s.strands.begin() + 1, s.strands.end());
  return out;
}
/// How near two straight pieces come to each other in space.
double apart(D3 a0, D3 a1, D3 b0, D3 b1) {
  const D3 u = a1 - a0, v = b1 - b0;
  const auto from = [](D3 p, D3 a, D3 d) {
    const D3 off = p - a - std::clamp(dot(p - a, d) / std::max(dot(d, d), 1e-300), 0., 1.) * d;
    return std::sqrt(dot(off, off));
  };
  const double ends = std::min({from(a0, b0, v), from(a1, b0, v), from(b0, a0, u), from(b1, a0, u)});
  const D3 n = cross(u, v), w = b0 - a0;
  const double nn = dot(n, n);
  if (nn < 1e-12 * dot(u, u) * dot(v, v) || nn == 0) return ends;
  const double s = dot(cross(w, v), n) / nn, t = dot(cross(w, u), n) / nn;
  return s < 0 || s > 1 || t < 0 || t > 1 ? ends : std::fabs(dot(w, n)) / std::sqrt(nn);
}
/// Display-linear, as each pixel's places see it: all of them a pixel's area, not its four samples.
std::vector<D3> exact(const Shot& shot, double exposure, U instants) {
  const Shot s = spread(shot);
  const U W = s.shape.width, H = s.shape.height;
  const double f = H / 2. / std::tan(kFov / 2);
  const auto pieces = pieces_of(s);
  struct Now {
    std::vector<std::vector<Point>> rows;
    std::vector<D3> shift;
    std::set<std::pair<U, U>> touch;  // pieces of two lines that do, the earlier in the scene first
  };
  std::vector<Now> now(instants);
  for (U k = 0; k < instants; ++k) {
    const double t = s.steps == 1 ? 0 : (k + .5) / instants;
    for (const Strand& l : s.strands) {
      auto& rows = now[k].rows.emplace_back();
      const auto seen = [&](U i, double when) {  // when: of the shutter
        const D3 p = (l.to.empty() ? l.from[i] : mix(l.from[i], l.to[i], when)) - when * s.camera;
        const double z = kEye - p[2], q = std::max(z, 1e-3), w = l.px * (l.widths.empty() ? 1 : l.widths[i]);
        return Point{{W / 2. + f * p[0] / q, H / 2. - f * p[1] / q, z}, l.thick ? w * f / q : w, p};
      };
      for (U i = 0; i < l.from.size(); ++i) {
        double blur = l.blur;
        if (l.most_smear > 0) {
          const Point a = seen(i, .5 - blur / 2), b = seen(i, .5 + blur / 2), c = seen(l.dots ? i : i ? i - 1 : i, .5), e = seen(l.dots ? i : std::min<U>(i + 1, U(l.from.size()) - 1), .5);
          const D2 way{b.at[0] - a.at[0], b.at[1] - a.at[1]}, u{e.at[0] - c.at[0], e.at[1] - c.at[1]};
          const double n = std::hypot(u[0], u[1]), across = n > 1e-3 ? std::fabs(way[1] * u[0] - way[0] * u[1]) / n : std::hypot(way[0], way[1]);
          blur *= std::min(1., l.most_smear * std::max(seen(i, .5).w, 1.) / std::max(across, 1e-9));
        }
        rows.push_back(seen(i, s.steps == 1 ? 0 : .5 + blur * (t - .5)));
      }
    }
    for (const Panel& p : s.panels) now[k].shift.push_back(t * (p.goes - s.camera));
    for (U i = 0; i < pieces.size(); ++i)
      for (U j = i + 1; j < pieces.size(); ++j) {
        const auto at = [&](U piece, bool on) -> const Point& { return now[k].rows[pieces[piece].strand][on ? pieces[piece].b : pieces[piece].a]; };
        if (pieces[i].line == pieces[j].line) continue;
        const Point &a = at(i, false), &b = at(i, true), &c = at(j, false), &d = at(j, true);
        bool off = false;  // farther from each other along an axis than any that touch
        for (int x = 0; x < 3; ++x)
          off |= std::max(a.world[x], b.world[x]) + .01 < std::min(c.world[x], d.world[x]) || std::max(c.world[x], d.world[x]) + .01 < std::min(a.world[x], b.world[x]);
        if (!off && apart(a.world, b.world, c.world, d.world) < 1e-4 * std::fabs(a.at[2])) now[k].touch.insert({i, j});
      }
  }
  const auto cut = [&](const Point& a, const Point& b) {  // where the piece comes before the camera
    const double t = (kNear - a.at[2]) / (b.at[2] - a.at[2]);
    const D3 p = mix(a.world, b.world, t);
    return Point{{W / 2. + f * p[0] / kNear, H / 2. - f * p[1] / kNear, kNear}, a.w + t * (b.w - a.w), p};
  };
  // How opaque a line is that covers is a share of the picture (root I4), as is, of one that is shown, how much thinner than a pixel
  // it is: so that many of the places see it whole and the others not at all. Before what is shown alone that makes no difference.
  const bool light = s.mist > 0 || std::ranges::any_of(s.strands, &Strand::light) || std::ranges::any_of(s.panels, &Panel::lit);
  const bool sifts = light && std::ranges::any_of(s.strands, [](const Strand& l) { return l.covers && (l.opacity < 1 || !l.light || !l.alphas.empty()); });
  const U many = sifts ? 400 : 100;
  std::vector<D3> places(many);
  for (U k = 0; k < many; ++k) places[k] = {std::fmod(.5 + k * .8191725133961645, 1.), std::fmod(.5 + k * .6710436067037893, 1.), std::fmod(.5 + k * .5497004779019703, 1.)};
  std::vector<D3> out(std::size_t(W) * H);
  std::atomic<U> next = 0;
  std::vector<std::jthread> hands;
  const auto band = [&](U y) {
    struct Hit {
      double z;
      U line;  // of panels: kPanel and over
      const Strand* of;
      D3 c;
      double a;
      U from = 0, to = 0;  // of a line: the pieces of it that this place sees at one go
      U piece = 0;         // the nearest of them
    };
    constexpr U kPanel = 1u << 30;
    std::vector<Hit> hits, all;
    std::vector<std::vector<U>> mine(instants);
    for (U k = 0; k < instants; ++k)
      for (U j = 0; j < pieces.size(); ++j) {
        const auto &a = now[k].rows[pieces[j].strand][pieces[j].a], &b = now[k].rows[pieces[j].strand][pieces[j].b];
        const double r = std::max({a.w, b.w, 1.}) * .75;
        if (a.at[2] < kNear && b.at[2] < kNear) continue;
        if (std::min(a.at[2], b.at[2]) < kNear || (std::min(a.at[1], b.at[1]) - r < y + 1 && std::max(a.at[1], b.at[1]) + r > y)) mine[k].push_back(j);
      }
    for (U x = 0; x < W; ++x) {
      D3 sum{};
      for (const D3& place : places) {
        const double X = x + place[0], Y = y + place[1];
        const D3 ray{(X - W / 2.) / f, -(Y - H / 2.) / f, -1};
        // What each surface that lets something through sends to the eye, and what the last one does, is developed by itself, with
        // all that lies before it, as the view develops them.
        struct Path {
          double share = 0, cover = 0;  // how much of the place ends at it; how much of that light covers
          D3 shown{}, light{}, open{1, 1, 1};
        };
        std::array<Path, 4> paths{};
        for (U k = 0; k < instants; ++k) {
          hits.clear();
          for (const U j : mine[k]) {
            const Piece& p = pieces[j];
            const Strand& l = s.strands[p.strand];
            const auto away = [&](const D2& row) { return (k + .5) / instants > row[0] && (k + .5) / instants < row[1]; };
            if (s.steps > 1 && ((k + .5) / instants < l.during[0] || (k + .5) / instants > l.during[1])) continue;
            const bool broken = std::ranges::any_of(l.away, away);  // then a ring is none
            if (broken && (away(l.away[p.a]) || away(l.away[p.b]) || p.b < p.a)) continue;
            Point a = now[k].rows[p.strand][p.a], b = now[k].rows[p.strand][p.b];
            double pa = 0, pb = 1;  // the part between the two rows that lies before the camera
            if (a.at[2] < kNear) pa = (kNear - a.at[2]) / (b.at[2] - a.at[2]), a = cut(a, b);
            else if (b.at[2] < kNear) pb = 1 - (kNear - b.at[2]) / (a.at[2] - b.at[2]), b = cut(b, a);
            // Evenly in space is not evenly in the picture.
            const auto drawn = [&](double v) {
              const double t = std::clamp((v - pa) / (pb - pa), 0., 1.);
              return t * b.at[2] / (a.at[2] + (b.at[2] - a.at[2]) * t);
            };
            const D2 d{b.at[0] - a.at[0], b.at[1] - a.at[1]}, e{X - a.at[0], Y - a.at[1]};
            const double q = d[0] * d[0] + d[1] * d[1], raw = q > 1e-12 ? (e[0] * d[0] + e[1] * d[1]) / q : 0;
            // Which part of the piece is there.
            const double upto = l.part[1] + l.grows * (s.steps == 1 ? 0 : (k + .5) / instants);
            const double lo = p.a == p.b ? 0 : std::clamp((l.part[0] - p.la) / (p.lb - p.la), 0., 1.), hi = p.a == p.b ? 1 : std::clamp((upto - p.la) / (p.lb - p.la), 0., 1.);
            const double from = p.a == p.b ? 0 : drawn(lo), to = p.a == p.b ? 1 : drawn(hi);
            if (to <= from) continue;
            const bool ring = p.round && !broken && l.part[0] <= 0 && upto >= 1;  // whole, it has no ends
            const double u = std::clamp(raw, from, to), w = a.w + (b.w - a.w) * u, wide = std::max(w, 1.);
            const bool begins = !ring && lo > 0 || (p.a == p.b) || (!ring && lo == 0 && l.part[0] <= p.la && (j == 0 || pieces[j - 1].line != p.line));
            const bool ends = !ring && hi < 1 || (p.a == p.b) || (!ring && (j + 1 == pieces.size() || pieces[j + 1].line != p.line));
            double ex = e[0] - u * d[0], ey = e[1] - u * d[1];
            if (l.cap != S::LineCap::Round && p.a != p.b && raw != u && (raw < from ? begins : ends)) {
              const double len = std::sqrt(q), past = std::fabs(raw - u) * len;
              if (past > (l.cap == S::LineCap::Butt ? 0 : wide / 2)) continue;
              ex -= (raw - u) * d[0], ey -= (raw - u) * d[1];
            }
            if (ex * ex + ey * ey > wide * wide / 4) continue;
            const double z = 1 / ((1 - u) / a.at[2] + u / b.at[2]);
            const double v = pa + (pb - pa) * u * a.at[2] / (b.at[2] + (a.at[2] - b.at[2]) * u);
            const auto between = [&](const std::vector<double>& of) { return of.empty() ? 1 : of[p.a] + (of[p.b] - of[p.a]) * v; };
            const double alpha = between(l.alphas), sends = between(l.lights);
            D3 c{1, 1, 1};
            if (!l.colours.empty())
              for (int i = 0; i < 3; ++i) {
                const double ca = l.colours[p.a][i], cb = l.colours[p.b][i];
                if (l.encoded) c[i] = linear(srgb(ca) + (srgb(cb) - srgb(ca)) * v);
                else if (l.alphas.empty()) c[i] = ca + (cb - ca) * v;
                else c[i] = alpha > 0 ? (ca * l.alphas[p.a] * (1 - v) + cb * l.alphas[p.b] * v) / alpha : ca;
              }
            for (int i = 0; i < 3; ++i) c[i] *= l.colour[i] * (l.light ? exposure * sends : 1);
            // Where a line crosses itself, or goes back the way it came, it is there twice, and where it bends it isn't.
            const auto back = [&](U first, U second) {
              const auto way = [&](const Piece& x) {
                const auto &n = now[k].rows[x.strand][x.a].at, &m = now[k].rows[x.strand][x.b].at;
                const double far = std::max(std::hypot(m[0] - n[0], m[1] - n[1]), 1e-9);
                return D2{(m[0] - n[0]) / far, (m[1] - n[1]) / far};
              };
              const D2 n = way(pieces[first]), m = way(pieces[second]);
              return std::hypot(n[0], n[1]) > .5 && std::hypot(m[0], m[1]) > .5 && std::hypot(n[0] + m[0], n[1] + m[1]) < .02;
            };
            const auto it = std::ranges::find_if(hits, [&](const Hit& h) { return h.line == p.line && ((h.to + 1 == j && !back(h.to, j)) || (ring && p.b == pieces[h.from].a)); });
            const bool dot_ = p.a == p.b;
            const double thin = (w / wide) * (dot_ ? w / wide : 1);
            const double opacity = l.opacity * alpha;
            double a_ = opacity * thin;
            if (sifts && l.covers) {
              if (std::fmod(place[2] + p.line * .6180339887498949, 1.) >= (l.light ? opacity : a_)) continue;
              a_ = l.light ? thin : 1;
            }
            Hit h{z - .5 * w * z / f, p.line, &l, c, a_, j, j, j};
            if (it == hits.end()) {
              hits.push_back(h);
              continue;
            }
            if (j == it->to + 1) it->to = j;
            h.from = it->from, h.to = it->to;
            if (h.z < it->z) *it = h;
          }
          for (U i = 0; i < s.panels.size(); ++i) {
            const Panel& p = s.panels[i];
            const D3 at = p.at + now[k].shift[i] - D3{0, 0, kEye}, n = cross(p.u, p.v);
            const double z = dot(at, n) / dot(ray, n);
            if (!(z > kNear)) continue;
            const D3 in = z * ray - at;
            const double u = dot(cross(in, p.v), n) / dot(n, n), v = dot(cross(p.u, in), n) / dot(n, n);
            if (u >= 0 && u <= 1 && v >= 0 && v <= 1) hits.push_back({z, kPanel + i, nullptr, p.colour, p.alpha});
          }
          std::ranges::sort(hits, {}, &Hit::z);
          // Of two lines that touch the later in the scene lies over the earlier.
          for (bool again = !now[k].touch.empty(); again;) {
            again = false;
            for (std::size_t n = 0; n + 1 < hits.size(); ++n) {
              Hit &over = hits[n], &under = hits[n + 1];
              if (!over.of || !under.of || over.line >= under.line) continue;
              bool meet = false;
              for (const U a : {over.from, over.piece, over.to})
                for (const U b : {under.from, under.piece, under.to}) meet |= now[k].touch.contains({a, b});
              if (meet) std::swap(over, under), again = true;
            }
          }
          double left = 1, clear = 1. / instants, cover = 0;
          D3 shown{}, light{}, open{1, 1, 1};
          std::size_t n = 0;
          const auto ends = [&](double a, D3 behind, bool lit = false) {
            Path& p = paths.at(n++);
            const double w = clear * a;
            p.share += w, p.cover += w * (cover + (lit ? left : 0));
            p.light = p.light + w * (light + (lit ? left * exposure : 0) * behind), p.shown = p.shown + w * (shown + (lit ? 0 : left) * behind);
            for (int i = 0; i < 3; ++i) p.open[i] -= w * (1 - open[i]);
            clear *= 1 - a;
          };
          double before = 0;
          const auto mist = [&](double z) {  // up to there
            const double part = left * (1 - std::exp(-s.mist * (z - before) * std::sqrt(dot(ray, ray))));
            const D3 own = part * exposure * s.mist_colour;
            light = light + own, cover += part, left -= part, before = z;
          };
          for (const Hit& h : hits) {
            if (clear <= 0) break;
            if (s.mist > 0) mist(h.z);
            if (!h.of) {
              ends(h.a, h.c, s.panels[h.line - kPanel].lit);
              continue;
            }
            const bool adds = !h.of->covers;
            if (h.of->light) {
              light = light + (left * h.a) * h.c, cover += adds ? 0 : left * h.a;
            }
            else if (adds)
              for (int i = 0; i < 3; ++i) open[i] *= 1 - std::min(1., left * h.a * h.c[i]);
            else shown = shown + (left * h.a) * h.c;
            if (!adds) left *= 1 - h.a;
          }
          if (clear > 0) ends(1, s.ground);
        }
        for (const Path& p : paths) {
          if (p.share <= 0) continue;
          // Light over what is shown, by how bright that is (root I4).
          const double cover = p.cover / p.share;
          const D3 light = (1 / p.share) * p.light;
          const D3 black = film(light), white = cover > 1e-9 ? film((1 / cover) * light) : D3{};
          for (int i = 0; i < 3; ++i) {
            const double shown = p.shown[i] / p.share, k = std::clamp(shown / std::max(1 - cover, 1e-9), 0., 1.), open = 1 - (1 - p.open[i]) / p.share;
            sum[i] += p.share * (1 - (1 - (shown + (1 - k) * black[i] + k * cover * white[i])) * open) / many;
          }
        }
      }
      out[std::size_t(y) * W + x] = sum;
    }
  };
  for (U i = 0; i < std::clamp(std::thread::hardware_concurrency(), 1u, 16u); ++i)
    hands.emplace_back([&] {
      for (U y; (y = next++) < H;) band(y);
    });
  return hands.clear(), out;
}

// ---- the two beside each other
struct Off {
  double most = 0, mean = 0;  // codes of 255: the most that a channel is off, and the mean over the pixels where lines are
  double light = 0;           // of all the light that the lines add or take, how much is missing or too much
  std::size_t pixels = 0, bad = 0;  // where lines are; and those off by more than 8 codes
};

// ---- what engine.solids gives its readers (view3d/solids.h), written down as a frame is drawn
struct Solids {
  struct Tile {
    float least, most, farthest;
    U veiled;
    float lean, jump;
  };
  struct Asked {
    U word;
    float nearest, octaves;
  };
  struct Pixel {
    std::uint16_t near[8];
    std::uint8_t lean[8][2];
  };
  struct Veil { std::uint16_t of[4][2]; };
  std::vector<Tile> tiles;
  std::vector<Asked> asked;
  std::vector<Pixel> solid;  // of the tiles that are asked for, one after another
  std::vector<Veil> veil;
};
constexpr const char* kSolidsRead = "solids.read";
/// `base` with engine.solids registered once more, as kSolidsRead, which leaves what it was given and gives in `to`.
std::shared_ptr<const graph::RegistrySnapshot> watched(const graph::RegistrySnapshot& base, const std::shared_ptr<Solids>& to, Shape shape) {
  using namespace graph;
  namespace v3 = view3d;
  Registry r(base);
  std::string why;
  Implementation i = *r.implementation(v3::kSolids, v3::kSolids);
  i.id = i.group = kSolidsRead;
  const auto [across, down] = v3::solid_tiles(shape.width, shape.height);
  const std::uint64_t tiles = sizeof(Solids::Tile) * across * down;
  const auto passes = std::make_shared<U>(0), judged = std::make_shared<U>(0);
  auto& x = i.exec;
  x.plan = [=, plan = x.plan](std::span<const NodeShape> nodes, const PlanContext& pc) {
    Fragment f = plan(nodes, pc);
    *passes = U(f.passes.size()), *judged = U(f.judged.size());
    const auto out = [](U k) { return SlotRef::output(graph::Port::Main, k); };
    JudgedPoint read{"solids.read", {}};
    for (const SlotRef& from : {SlotRef::input(2, 0, v3::SolidTilesOf), out(v3::SolidsAsked), out(v3::SolidsSolid), out(v3::SolidsVeil)}) {
      const U slot = U(f.slots.size());
      f.slots.push_back({"read" + std::to_string(slot), gpu::SlotKind::Bytes, gpu::Memory::Readback});
      f.passes.push_back({"solids.read", gpu::PassKind::Copy, 0, Axis::None, {{from, gpu::Access::Read, gpu::kStageCopy}, {SlotRef::own(slot), gpu::Access::Write, gpu::kStageCopy}}, {}, {}});
      read.readbacks.push_back(slot);
    }
    f.judged.push_back(read);
    return f;
  };
  x.sizes = [=, own = x.sizes, outputs = x.outputs](const SizeContext& c) {
    Sizes s = own(c);
    if (!s.error.empty()) return s;
    s.slots.push_back(tiles);
    for (const std::uint64_t bytes : outputs(c)[0]) s.slots.push_back(bytes);
    return s;
  };
  x.record = [=, own = x.record](RecordContext& c) {
    if (c.template_index < *passes) return own(c);
    const U k = c.template_index - *passes;
    c.list.copy(c.pass, 0, 0, k ? c.sizes.output_bytes[0][k - 1] : tiles);
  };
  x.judge = [=, own = x.judge](U point, std::span<const std::span<const std::byte>> read) {
    if (point < *judged) return own(point, read);
    const auto keep = [&](U k, auto& v) { v.resize(read[k].size() / sizeof v[0]), std::memcpy(v.data(), read[k].data(), v.size() * sizeof v[0]); };
    keep(0, to->tiles), keep(1, to->asked), keep(2, to->solid), keep(3, to->veil);
    return Judgement{};
  };
  EXPECT_TRUE(r.add_implementation(std::move(i), &why)) << why;
  auto made = r.freeze(&why);
  EXPECT_TRUE(made) << why;
  return made;
}

class LinesOnTheGpu : public ::testing::Test {
 protected:
  static void SetUpTestSuite() {
    gpu::DeviceOptions options = gpu::testkit::options();
    options.rays = true;  // for shadows
    device = gpu::testkit::open(options).release();
  }
  static void TearDownTestSuite() { delete std::exchange(device, nullptr); }
  void SetUp() override {
    if (!device && std::getenv("PLD_LINES_EXACT")) return;  // the exact pictures ask for none
    if (!device) GTEST_SKIP() << "no device";
    if (device->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "drawn on Vulkan alone so far";
  }

  /// The first frame, in RGB of 8 bits. `views`: a shutter looked up in few views of the solid things, as a film's is; else each step drawn. `on`: another device.
  static void draw(const Shot& s, std::vector<std::uint8_t>& out, double* exposure = nullptr, bool views = false, const std::shared_ptr<Solids>& solids = nullptr,
                   gpu::Device* on = nullptr) {
    gpu::Device* const device = on ? on : LinesOnTheGpu::device;
    out.assign(std::size_t(3) * s.shape.width * s.shape.height, 0);
    Drawing drawing(s);
    ir::Diagnostics d;
    std::shared_ptr<const scene::OpenedScene> scene;
    if (auto package = daemon::jobs::build_package(drawing.wire(), d)) scene = scene::OpenedScene::open(std::move(package->file), d);
    ASSERT_TRUE(scene) << eval::test::messages(d);
    if (exposure) {
      scene::Worker w(scene);
      const auto desc = w.describe(0, {s.steps, 360}, d);
      ASSERT_TRUE(desc) << eval::test::messages(d);
      *exposure = 1 / (1.2 * std::exp2(double(desc->view->exposure_ev100)));
    }
    if (!device) return;
    const auto workers = std::make_shared<SceneWorkers>(scene);
    Parts parts;
    parts.rays = device->facts().rays.enabled, parts.two_views = views, parts.lit = parts.lit || views;
    if (std::ranges::any_of(s.panels, &Panel::card)) parts.overlay = "coverage2d";  // who reads cards as pictures
    auto registry = make_registry(device->deviceClass(), parts);
    if (workers->brought.rows) registry = add_rows(*registry, workers->brought.rows);
    if (workers->brought.finish) registry = add_finish(*registry);
    if (solids) registry = watched(*registry, solids, s.shape);
    const auto preset = make_preset("preview", *registry, *device, [&](S::PresetT& p) {
      for (auto& line : p.class_preferences)
        if (solids && line->node == view3d::kSolids) line->implementations = {kSolidsRead};
      p.settings->output_width = s.shape.width, p.settings->output_height = s.shape.height;
      p.settings->shutter_steps = s.steps, p.settings->shutter_angle = 360;
    });
    const std::uint64_t errors = device->errorCount();
    loop::Engine engine(*device, {});
    const std::vector<std::int64_t> frames{0};
    loop::EngineJob job;
    job.registry = registry, job.preset = preset;
    job.pipelines = begin_pipelines(*registry, *preset, *device);
    job.renderEpoch = render_epoch({}, *registry, *device);
    const auto source = std::make_shared<PackageSource>(workers, frames, registry, preset, engine.residents(), graph::TodayRoots{{graph::OutputKind::Rgba8}, false, false, views});
    job.spec.id = 1;
    job.spec.streams.push_back({source->positions(), 0});
    job.source = source;
    media::LoopRawSinkOptions raw;
    raw.format = {s.shape.width, s.shape.height, {30, 1}};
    raw.deliver = [&](U, std::span<const std::uint8_t> bytes) { return out.assign(bytes.begin(), bytes.end()), true; };
    std::string why;
    job.sinks.push_back(media::createLoopRawSink(raw, &why));
    ASSERT_TRUE(job.sinks.back()) << why;
    engine.add(std::move(job));
    ASSERT_TRUE(engine.wait(1, 1200s) && engine.settle(900s)) << "the job did not end";
    for (const gpu::Incident& i : device->errors(errors).incidents) ADD_FAILURE() << i.codeName << ": " << i.text;
    ASSERT_EQ(engine.failure(1), loop::Failure::None) << engine.failureText(1);
    ASSERT_EQ(out.size() % (std::size_t(s.shape.width) * s.shape.height), 0u);
  }

  /// Draws it, one that moves both ways (the worst of the two is returned; PLD_LINES_ONLY=steps or views for one of them), and with
  /// PLD_LINES_PICTURES=<directory> leaves the pictures there.
  static Off against(const Shot& s, const std::string& name, U instants = 64) {
    Off worst;
    const char* only = std::getenv("PLD_LINES_ONLY");
    std::vector<std::uint8_t> got[2];
    double exposure = 1;
    const auto wanted = [&](bool views) { return s.steps == 1 ? !views : !only || !*only || std::string_view(only) == (views ? "views" : "steps"); };
    for (const bool views : {false, true})
      if (wanted(views)) draw(s, got[views], &exposure, views);
    if (::testing::Test::HasFatalFailure()) return worst;
    Shot bare = s;
    bare.strands.clear(), bare.copies.clear();
    const auto want = kept(name, [&] { return exact(s, exposure, s.steps == 1 ? 1 : instants); }, s.shape), without = kept(name + ".without", [&] { return exact(bare, exposure, s.steps == 1 ? 1 : 8); }, s.shape);
    for (const bool views : {false, true}) {
      if (!wanted(views)) continue;
      std::vector<std::uint8_t> plain;
      draw(bare, plain, nullptr, views);
      if (::testing::Test::HasFatalFailure()) return worst;
      const Off o = compared(s, name + (views ? ".views" : ""), got[views], plain, want, without);
      worst.most = std::max(worst.most, o.most), worst.mean = std::max(worst.mean, o.mean);
      if (std::fabs(o.light) >= std::fabs(worst.light)) worst.light = o.light;
      if (o.bad >= worst.bad) worst.bad = o.bad, worst.pixels = o.pixels;
    }
    return worst;
  }
  /// With PLD_LINES_EXACT=<directory> an exact picture is worked out once, and read from there after that: of a scene that has not changed.
  static std::vector<D3> kept(const std::string& name, const std::function<std::vector<D3>()>& make, const Shape& shape) {
    const char* dir = std::getenv("PLD_LINES_EXACT");
    if (!dir) return make();
    const std::string path = std::string(dir) + "/" + name + ".exact";
    std::vector<D3> v(std::size_t(shape.width) * shape.height);
    if (std::FILE* f = std::fopen(path.c_str(), "rb")) {
      const bool all = std::fread(v.data(), sizeof v[0], v.size(), f) == v.size();
      std::fclose(f);
      if (all) return v;
    }
    v = make();
    if (std::FILE* f = std::fopen(path.c_str(), "wb")) std::fwrite(v.data(), sizeof v[0], v.size(), f), std::fclose(f);
    return v;
  }
  static Off compared(const Shot& s, const std::string& name, const std::vector<std::uint8_t>& got, const std::vector<std::uint8_t>& plain, const std::vector<D3>& want, const std::vector<D3>& without) {
    Off o;
    const U channels = U(got.size() / (std::size_t(s.shape.width) * s.shape.height));
    std::vector<std::uint8_t> a, b;
    double sum = 0, light = 0, off = 0;
    for (std::size_t i = 0; i < want.size(); ++i) {
      double most = 0, touched = 0, edge = 0;  // edge: how much the rest of the scene is off by itself, whose edges have four samples a pixel
      for (int c = 0; c < 3; ++c) {
        const double w = 255 * srgb(std::clamp(want[i][c], 0., 1.)), g = got[i * channels + c];
        most = std::max(most, std::fabs(w - g)), touched = std::max(touched, std::fabs(w - 255 * srgb(std::clamp(without[i][c], 0., 1.))));
        edge = std::max(edge, std::fabs(255 * srgb(std::clamp(without[i][c], 0., 1.)) - plain[i * channels + c]));
        if (touched > 1) light += std::fabs(want[i][c] - without[i][c]);
        off += linear(g / 255) - want[i][c] - (linear(plain[i * channels + c] / 255.) - without[i][c]);
        a.push_back(std::uint8_t(g)), b.push_back(std::uint8_t(std::lround(w)));
      }
      if ((touched > 1 || most > 4) && edge < 3) sum += most, ++o.pixels, o.most = std::max(o.most, most), o.bad += most > 8;
    }
    o.mean = sum / double(std::max<std::size_t>(o.pixels, 1)), o.light = off / std::max(light, 1e-9);
    if (std::getenv("PLD_LINES_MANY"))
      for (const Strand& l : s.strands)
        std::printf("  %s%s%s%s cap %u, %.1f px, colour %.2f %.2f %.2f, opacity %.2f, part %.2f to %.2f, blur %.2f, most %.1f, at %.0f %.0f %.1f, %zu rows%s%s%s\n", l.light ? "light" : "shown", l.covers ? "" : " adds", l.dots ? " dots" : "",
                    l.closed ? " closed" : "", U(l.cap), l.px, l.colour[0], l.colour[1], l.colour[2], l.opacity, l.part[0], l.part[1], l.blur, l.most_smear, l.from[0][0], l.from[0][1], l.from[0][2], l.from.size(),
                    l.to.empty() ? "" : ", moves", l.widths.empty() ? "" : ", widths", l.colours.empty() ? "" : ", colours");
    std::printf("%-28s most %5.1f  mean %5.2f  light %+.3f  bad %zu of %zu\n", name.c_str(), o.most, o.mean, o.light, o.bad, o.pixels);
    if (const char* dir = std::getenv("PLD_LINES_PICTURES"))
      for (const auto& [what, bytes] : {std::pair{"got", &a}, {"want", &b}}) {
        std::FILE* f = std::fopen((std::string(dir) + "/" + name + "." + what + ".ppm").c_str(), "wb");
        if (!f) continue;
        std::fprintf(f, "P6\n%u %u\n255\n", s.shape.width, s.shape.height);
        std::fwrite(bytes->data(), 1, bytes->size(), f), std::fclose(f);
      }
    return o;
  }

  static inline gpu::Device* device = nullptr;
};

std::vector<D3> moved(std::vector<D3> v, const std::function<D3(D3)>& f) {
  for (D3& x : v) x = f(x);
  return v;
}
/// Straight threads out of one place in all directions, `z` away and leaning.
Strand fan(const Shape& s, double x, double y, double r, U many, double px, double z = 9) {
  Strand l;
  l.px = px;
  for (U k = 0; k < many; ++k)
    for (const double at : {.2, 1.}) {
      const double a = 2 * kPi * (k + .13) / many;
      l.from.push_back(seen_at(s, x + at * r * std::cos(a), y + at * r * std::sin(a), z + 2 * at * std::cos(3 * a)));
      l.ids.push_back(k);
    }
  return l;
}
Strand curl(const Shape& s, double x, double y, double r, U rows, double px, double turns = 2.5, double z = 9) {
  Strand l;
  l.px = px;
  for (U k = 0; k < rows; ++k) {
    const double t = double(k) / (rows - 1), a = 2 * kPi * turns * t;
    l.from.push_back(seen_at(s, x + r * (.15 + .85 * t) * std::cos(a), y + r * (.15 + .85 * t) * std::sin(a), z + std::sin(a)));
  }
  return l;
}

TEST_F(LinesOnTheGpu, AtRest) {
  Shot s;
  double x = 22;
  for (const double px : {.35, .8, 1.5, 3.}) s.strands.push_back(fan(s.shape, x, 24, 20, 14, px)), s.strands.push_back(curl(s.shape, x, 67, 20, 90, px)), x += 38;
  const Off o = against(s, "rest");
  EXPECT_LT(o.mean, 3);
  EXPECT_LT(o.most, 40);
  EXPECT_NEAR(o.light, 0, .02);
}

TEST_F(LinesOnTheGpu, EndsAndDots) {
  Shot s;
  double y = 12;
  for (const auto cap : {S::LineCap::Butt, S::LineCap::Round, S::LineCap::Square}) {
    double x = 8;
    for (const double px : {1., 2.5, 6.}) {
      Strand l{.from = {seen_at(s.shape, x, y, 9), seen_at(s.shape, x + 18.3, y + 5.2, 9)}, .px = px};
      l.cap = cap, l.colour = {.9, .6, .2};
      s.strands.push_back(l), x += 28;
    }
    y += 26;
  }
  double x = 100;
  for (const double px : {.4, 1., 2., 5.}) {
    Strand l{.px = px};
    l.dots = true;
    for (U k = 0; k < 7; ++k) l.from.push_back(seen_at(s.shape, x + .37 * k, 9 + 11.3 * k, 7 + .5 * k));
    s.strands.push_back(l), x += 14;
  }
  const Off o = against(s, "ends");
  EXPECT_LT(o.mean, 4);
  EXPECT_NEAR(o.light, 0, .03);
}

TEST_F(LinesOnTheGpu, InMotion) {
  Shot s;
  s.steps = 8;
  const auto go = [&](Strand l, double dx, double dy) {
    const double f = s.shape.height / 2. / std::tan(kFov / 2);
    l.to = moved(l.from, [&](D3 p) { const double z = kEye - p[2]; return p + D3{dx * z / f, -dy * z / f, 0}; });
    return l;
  };
  s.strands.push_back(go(fan(s.shape, 26, 24, 18, 14, 1.2), 9, 4));
  s.strands.push_back(go(fan(s.shape, 100, 24, 18, 14, 2.5), -22, 0));
  s.strands.push_back(go(curl(s.shape, 34, 66, 18, 90, 1.), 0, 7));
  Strand spin = curl(s.shape, 110, 66, 18, 90, 1.5);  // it turns about its middle
  const D3 at = seen_at(s.shape, 110, 66, 9);
  spin.to = moved(spin.from, [&](D3 p) { const double a = .5, x = p[0] - at[0], y = p[1] - at[1]; return D3{at[0] + x * std::cos(a) - y * std::sin(a), at[1] + x * std::sin(a) + y * std::cos(a), p[2]}; });
  s.strands.push_back(spin);
  const Off o = against(s, "motion");
  EXPECT_LT(o.mean, 4);
  EXPECT_NEAR(o.light, 0, .03);
}

/// What stands before and behind them: two solids, and glass before some.
std::vector<Panel> stage(const Shape& s, bool moves) {
  const auto panel = [&](double x0, double y0, double z0, double x1, double y1, double z1, D3 c, double alpha) {
    // From one corner to the next along x at one depth, and then up at another.
    const D3 a = seen_at(s, x0, y1, z0), b = seen_at(s, x1, y1, z0), d = seen_at(s, x0, y0, z1);
    return Panel{a, b - a, d - a, c, alpha};
  };
  std::vector<Panel> out{panel(12.3, 14.2, 8, 60.4, 70.7, 9.5, {.35, .12, .08}, 1), panel(84.6, 30.1, 9.6, 150.2, 82.3, 8.2, {.1, .3, .12}, 1),
                         panel(40.2, 8.4, 7, 120.3, 40.6, 7.2, {.2, .3, .7}, .45)};
  if (moves) out[0].goes = {.4, 0, 0}, out[1].goes = {0, .3, .2};
  return out;
}
Shot crossing(bool light, U steps) {
  Shot s;
  s.steps = steps;
  for (U k = 0; k < 9; ++k) {
    Strand l{.px = .6 + .3 * (k % 4)};
    const double y = 6 + 9.7 * k;
    for (U i = 0; i < 24; ++i) l.from.push_back(seen_at(s.shape, 2 + 6.8 * i, y + 5 * std::sin(.5 * i + k), 8.6 + 1.6 * std::sin(.41 * i + 1.3 * k)));
    if (steps > 1) l.to = moved(l.from, [&](D3 p) { return p + D3{.25 * std::sin(k), .5, 0}; });
    l.light = light;
    l.colour = light ? D3{4. + k, 3, 1.5} : D3{.95, .8, .3 + .05 * k};
    s.strands.push_back(l);
  }
  s.panels = stage(s.shape, steps > 1);
  return s;
}
TEST_F(LinesOnTheGpu, BehindSolidsAndGlass) {
  const Off o = against(crossing(false, 1), "stage");
  EXPECT_LT(o.mean, 5);
}
TEST_F(LinesOnTheGpu, BehindSolidsAndGlassInMotion) {
  const Off o = against(crossing(false, 8), "stage-motion");
  EXPECT_LT(o.mean, 6);
}
/// Something goes by before them, faster than it is wide, and glass with it; they rest, or go as well.
Shot passed_by(bool light, bool moves) {
  Shot s;
  s.steps = 8, s.ground = {.05, .06, .09};
  for (U k = 0; k < 9; ++k) {
    Strand l{.px = .7 + .5 * (k % 3)};
    for (U i = 0; i < 12; ++i) l.from.push_back(seen_at(s.shape, 3 + 14 * i, 6 + 9.7 * k + 2 * std::sin(1.1 * i + k), 9));
    if (moves) l.to = moved(l.from, [&](D3 p) { return p + D3{.1, .3 * std::cos(k), 0}; });
    l.light = light, l.colour = light ? D3{3, 2 + .3 * k, 1.2} : D3{.9, .85, .3 + .06 * k};
    s.strands.push_back(l);
  }
  const auto panel = [&](double x0, double y0, double x1, double y1, double z, D3 c, double alpha, D3 goes) {
    const D3 a = seen_at(s.shape, x0, y1, z), b = seen_at(s.shape, x1, y1, z), d = seen_at(s.shape, x0, y0, z);
    s.panels.push_back({a, b - a, d - a, c, alpha, goes});
  };
  const double px = 9 / (s.shape.height / 2. / std::tan(kFov / 2));  // of the world, about, there
  panel(18, 9, 24, 80, 7, {.7, .15, .1}, 1, {22 * px, 0, 0});        // narrow and fast, before them
  panel(70, 12, 98, 78, 7, {.12, .3, .5}, 1, {-9 * px, 5 * px, 0});  // broad, before them
  panel(108, 5, 134, 85, 12, {.75, .7, .6}, 1, {14 * px, 0, 0});     // behind them
  panel(52, 20, 66, 70, 8, {.2, .5, .3}, .5, {10 * px, 0, 0});       // glass before them
  return s;
}
TEST_F(LinesOnTheGpu, BehindWhatGoesBy) {
  for (const bool light : {false, true})
    for (const bool moves : {false, true})
      EXPECT_LT(against(passed_by(light, moves), std::string(light ? "light-" : "") + (moves ? "both-pass" : "passed-by")).mean, 6);
}
/// What solid stands before them is a product of its own, whoever reads it: of a tile no more than is so of every place in it all through the shutter, and of
/// a pixel how near the thing is that stands there then.
TEST_F(LinesOnTheGpu, WhatSolidStandsAtAPixel) {
  Shot s = passed_by(false, true);
  s.panels[2].v = s.panels[2].v + D3{0, 0, 2};  // one leans
  const auto got = std::make_shared<Solids>();
  std::vector<std::uint8_t> picture;
  draw(s, picture, nullptr, true, got);
  if (HasFatalFailure()) return;
  const U W = s.shape.width, H = s.shape.height;
  const auto [across, down] = view3d::solid_tiles(W, H);
  ASSERT_EQ(got->tiles.size(), across * down);
  const double f = H / 2. / std::tan(kFov / 2);
  // One over the distance that a panel's plane has there.
  const auto deep = [&](int k, double X, double Y, double t) {
    if (k < 0) return 0.;
    const Panel& p = s.panels[k];
    const D3 n = cross(p.u, p.v);
    return dot(n, D3{(X - W / 2.) / f, -(Y - H / 2.) / f, -1}) / dot(n, p.at + t * p.goes - D3{0, 0, kEye});
  };
  // One over the distance of the nearest one there, solid or glass; and which it is.
  const auto stands = [&](double X, double Y, double t, bool glass) {
    std::pair<double, int> is{0, -1};
    const D3 ray{(X - W / 2.) / f, -(Y - H / 2.) / f, -1};
    for (std::size_t k = 0; k < s.panels.size(); ++k) {
      const Panel& p = s.panels[k];
      if ((p.alpha < 1) != glass) continue;
      const D3 from = p.at + t * p.goes - D3{0, 0, kEye}, n = cross(p.u, p.v);
      const double z = dot(n, from) / dot(n, ray);
      const D3 at = z * ray - from;
      const double u = dot(cross(at, p.v), n) / dot(n, n), v = dot(cross(p.u, at), n) / dot(n, n);
      if (z > kNear && u >= 0 && u <= 1 && v >= 0 && v <= 1 && 1 / z > is.first) is = {1 / z, int(k)};
    }
    return is;
  };
  const auto clear = [&](double X, double Y, double t, bool glass) {  // of all edges, by as much as is known of them (solids.h)
    const int own = stands(X, Y, t, glass).second;
    const double r = glass ? 2 : 1;
    for (int k = 0; k < 16; ++k)
      if (stands(X + r * std::cos(k * kPi / 8), Y + r * std::sin(k * kPi / 8), t, glass).second != own) return false;
    return true;
  };
  constexpr D2 places[4] = {{.375, .125}, {.875, .375}, {.125, .625}, {.625, .875}};
  std::size_t outside = 0, wrong = 0, checked = 0, veils = 0, veiled = 0, asked = 0;
  double wider = 0;
  std::vector<D2> truth(across * down, D2{1e9, 0});
  for (U y = 0; y < H; ++y)
    for (U x = 0; x < W; ++x) {
      const U tile = y / 16 * across + x / 16;
      const auto& t = got->tiles[tile];
      const std::size_t own = ((got->asked[tile].word >> 2) - 1) * std::size_t(256) + y % 16 * 16 + x % 16;
      ASSERT_TRUE((got->asked[tile].word & 3) == 0 || own < got->solid.size());
      if (x % 16 == 0 && y % 16 == 0) asked += got->asked[tile].word != 0;
      for (U m = 0; m < 8; ++m) {
        const U half = m & 1, place = (m >> 1 & 1) == 0 ? 3 * half : 1 + half;
        const double X = x + places[place][0], Y = y + places[place][1], when = (m + .5) / 8, want = deep(stands(X, Y, when, false).second, x + .5, y + .5, when);
        truth[tile] = {std::min(truth[tile][0], want), std::max(truth[tile][1], want)};
        outside += want < t.least - 1e-6 || want > t.most + 1e-6;
        if (!(got->asked[tile].word & 1) || !clear(X, Y, when, false)) continue;
        const U code = got->solid[own].near[m];
        const double is = code ? got->asked[tile].nearest * std::exp2(-double(got->asked[tile].octaves) * (65535. - code) / 65534) : 0;
        ++checked;
        if (std::fabs(is - want) > .01 * want + 1e-5 && (++wrong <= 5 || std::getenv("PLD_LINES_MANY"))) std::printf("  at %u,%u in eighth %u: %.4f for %.4f\n", x, y, m, is, want);
      }
      const auto half = [](std::uint16_t h) { return h == 0 ? 0. : std::ldexp(1 + (h & 1023) / 1024., (h >> 10) - 15); };  // none is negative
      if (got->asked[tile].word & 2)
        for (U q = 0; q < 4; ++q) {
          const double X = x + .5, Y = y + .5, when = (q + .5) / 4;  // whether glass lies before the solid thing is asked of both, so of both's edges
          if (!clear(X, Y, when, true) || !clear(X, Y, when, false)) continue;
          const auto glass = stands(X, Y, when, true), solid = stands(X, Y, when, false);
          const auto* v = got->veil[own].of[q];
          const bool want = glass.second >= 0 && glass.first > solid.first, is = half(v[0]) > solid.first && half(v[1]) < .99;  // behind the solid thing nobody asks
          ++veiled;
          if (want != is || (want && (std::fabs(half(v[0]) - glass.first) > .01 * glass.first || std::fabs(half(v[1]) - (1 - s.panels[glass.second].alpha)) > .02)))
            if (++veils <= 5 || std::getenv("PLD_LINES_MANY")) std::printf("  glass at %u,%u in quarter %u: %.4f lets %.2f through, for %.4f\n", x, y, q, half(v[0]), half(v[1]), want ? glass.first : 0.);
        }
    }
  for (U k = 0; k < across * down; ++k) wider += got->tiles[k].most - got->tiles[k].least - (truth[k][1] - truth[k][0]);
  std::printf("[solids] %zu of %u tiles asked for; %zu places outside of what their tile says, which says %.4f more than is so in the mean; %zu of %zu pixels' distances wrong, %zu of %zu of glass\n",
              asked, across * down, outside, wider / (across * down), wrong, checked, veils, veiled);
  EXPECT_GT(asked, 10u);
  EXPECT_LT(asked, across * down);
  EXPECT_EQ(outside, 0u);
  EXPECT_LE(wrong, checked / 200);  // the look into a view may end three quarters of a pixel beside what it seeks (shutter.slang), as what the picture itself shows does
  EXPECT_LE(veils, veiled / 500);
  EXPECT_GT(veiled, 1000u);
}
/// Drawn on a floor that leans away, they lie on it whole, and are not under it at some of a pixel's places.
TEST_F(LinesOnTheGpu, OnAFloor) {
  for (const bool goes : {false, true}) {
    Shot s;
    s.steps = 8, s.ground = {.3, .4, .6};
    if (goes) s.camera = {.5, .1, -.6};
    constexpr double top = 12, bottom = 86, near = 6, far = 14;
    const auto on = [&](double x, double y) { return seen_at(s.shape, x, y, 1 / (1 / near + (1 / far - 1 / near) * (bottom - y) / (bottom - top))); };
    const D3 a = on(4, bottom), b = on(156, bottom), d = on(4, top);
    s.panels.push_back({a, b - a, d - a, {.12, .1, .09}});
    if (!goes) s.panels[0].goes = {.5, 0, 0};  // under them, along itself
    for (U k = 0; k < 14; ++k) {
      Strand l{.px = .6 + .6 * (k % 4), .colour = {.95, .8, .3 + .04 * k}};
      for (U i = 0; i < 16; ++i) l.from.push_back(k < 7 ? on(12 + 9 * i, 18 + 9.5 * k + 2 * std::sin(.9 * i + k)) : on(24 + 18 * (k - 7) + 3 * std::sin(.8 * i + k), 16 + 4.4 * i));
      s.strands.push_back(l);
    }
    const Off o = against(s, goes ? "floor-passed" : "floor");
    EXPECT_LT(o.mean, 5);
    EXPECT_NEAR(o.light, 0, .05);
  }
}
TEST_F(LinesOnTheGpu, OfLight) {
  EXPECT_LT(against(crossing(true, 1), "light").mean, 6);
  Shot bright = crossing(true, 1);
  bright.ground = {.8, .85, .9}, bright.panels.clear();
  EXPECT_LT(against(bright, "light-bright").mean, 6);
  Shot adds = crossing(true, 1);
  for (Strand& l : adds.strands) l.covers = false;
  EXPECT_LT(against(adds, "light-adds").mean, 6);
}

TEST_F(LinesOnTheGpu, BeforeWhatIsLit) {
  for (const U steps : {1u, 8u}) {
    Shot s = crossing(true, steps);
    for (Panel& p : s.panels) p.lit = p.alpha == 1, p.colour = p.lit ? 6 * p.colour : p.colour;
    for (U k = 0; k < s.strands.size(); ++k) {
      Strand& l = s.strands[k];
      if (k % 3 == 1) l.light = false, l.colour = {.02, .02, .02};
      if (k % 3 == 2) l.covers = false;
      if (k > 5) l.opacity = .5;
    }
    EXPECT_LT(against(s, steps == 1 ? "lit" : "lit-motion").mean, 6);
  }
}

/// Drawings on cards: a closed one among them, and half open ones before most and behind most of them.
Shot among_cards(bool light, U steps) {
  Shot s = crossing(light, steps);
  s.panels.clear();
  const auto put = [&](double x0, double y0, double x1, double y1, double z, D3 c, double alpha, D3 goes) {
    const D3 a = seen_at(s.shape, x0, y1, z), b = seen_at(s.shape, x1, y1, z), d = seen_at(s.shape, x0, y0, z);
    s.panels.push_back({.at = a, .u = b - a, .v = d - a, .colour = c, .alpha = alpha, .goes = steps > 1 ? goes : D3{}, .card = true});
  };
  put(12.3, 10.2, 62.4, 52.7, 8.6, {.35, .12, .08}, 1, {.5, 0, 0});
  put(48.2, 34.4, 112.3, 80.6, 7.6, {.1, .35, .5}, .55, {0, .35, 0});
  put(96.6, 8.1, 151.2, 48.3, 9.4, {.3, .5, .2}, .7, {-.3, .2, 0});
  if (light) {  // a scene that is lit: a solid behind them all, and one among them, which send light of their own
    const auto lamp = [&](double x0, double y0, double x1, double y1, double z, D3 c) {
      const D3 a = seen_at(s.shape, x0, y1, z), b = seen_at(s.shape, x1, y1, z), d = seen_at(s.shape, x0, y0, z);
      s.panels.push_back({.at = a, .u = b - a, .v = d - a, .colour = c, .goes = steps > 1 ? D3{.2, .1, 0} : D3{}, .lit = true});
    };
    lamp(30.4, 44.3, 140.6, 84.2, 10.8, {1.2, .9, .5}), lamp(118.3, 30.6, 148.1, 72.2, 8.5, {.4, .9, 1.4});
    for (U k = 0; k < s.strands.size(); ++k)
      if (k % 3 == 1) s.strands[k].light = false, s.strands[k].colour = {.9, .85, .7};
  }
  return s;
}
TEST_F(LinesOnTheGpu, AmongCards) {
  for (const bool light : {false, true})
    for (const U steps : {1u, 8u}) {
      const Off o = against(among_cards(light, steps), std::string(light ? "light-" : "") + (steps > 1 ? "cards-motion" : "cards"));
      EXPECT_LT(o.mean, 6);
      EXPECT_NEAR(o.light, 0, .05);
    }
}
/// A card that stands in the scene's light lies before lines as it does before the ground: of the ground's colour they are not seen through it,
/// neither in what it shows nor in how the look takes its light.
TEST_F(LinesOnTheGpu, BehindACardInTheLight) {
  if (!device) GTEST_SKIP() << "no device";
  for (const U steps : {1u, 8u}) {
    Shot s = among_cards(false, steps), bare;
    s.ground = {.13, .13, .13}, s.lamp = {4, 4};
    for (Panel& p : s.panels) p.paper = true;
    for (Strand& l : s.strands) {  // twice as far away, behind every card
      l.colour = s.ground;
      for (auto* at : {&l.from, &l.to})
        for (D3& p : *at) p = {2 * p[0], 2 * p[1], 2 * p[2] - kEye};
    }
    bare = s, bare.strands.clear();
    Shot empty = bare;
    empty.panels.clear();
    std::vector<std::uint8_t> with, without, none;
    ASSERT_NO_FATAL_FAILURE(draw(s, with, nullptr, steps > 1));
    ASSERT_NO_FATAL_FAILURE(draw(bare, without, nullptr, steps > 1));
    ASSERT_NO_FATAL_FAILURE(draw(empty, none, nullptr, steps > 1));
    ASSERT_TRUE(with.size() == without.size() && none.size() == with.size());
    double sum = 0, most = 0, cards = 0;
    for (std::size_t i = 0; i < with.size(); ++i) {
      const double off = std::fabs(double(with[i]) - without[i]);
      sum += off, most = std::max(most, off), cards += std::abs(int(without[i]) - int(none[i])) > 20;
    }
    std::printf("lit cards before lines of the ground's colour, %u steps: %.0f codes at most, %.3f in the mean; the cards are %.2f of the picture\n", steps, most, sum / double(with.size()), cards / double(with.size()));
    EXPECT_GT(cards / double(with.size()), .2);
    EXPECT_LE(sum / double(with.size()), .2);
    EXPECT_LE(most, 10);  // at the edge of a card that goes by: a line's light is one for each quarter of the shutter
  }
}
/// A card in the light is read as a picture in a frame with lines too, sharp or blurred: it has the shadow that falls on it.
TEST_F(LinesOnTheGpu, OverACardWithAShadow) {
  if (!device) GTEST_SKIP() << "no device";
  if (!device->facts().rays.enabled) GTEST_SKIP() << "no rays";
  for (const U steps : {1u, 8u}) {
    Shot s;
    s.steps = steps, s.lamp = {4, 4};
    const auto put = [&](double x0, double y0, double x1, double y1, double z, bool paper) {
      const D3 a = seen_at(s.shape, x0, y1, z), b = seen_at(s.shape, x1, y1, z), d = seen_at(s.shape, x0, y0, z);
      s.panels.push_back({.at = a, .u = b - a, .v = d - a, .colour = paper ? D3{.6, .6, .6} : D3{.02, .02, .02}, .goes = steps > 1 && !paper ? D3{0, .05, 0} : D3{}, .lit = !paper, .card = paper, .paper = paper});
    };
    put(20, 10, 140, 80, 9, true);
    put(110, 20, 128, 70, 7, false);  // it shades the card from 104 on, left of itself
    Shot lined = s;
    lined.strands = {curl(s.shape, 45, 45, 18, 40, 2, 2.5, 8)};
    std::vector<std::uint8_t> with, without;
    ASSERT_NO_FATAL_FAILURE(draw(lined, with, nullptr, steps > 1));
    ASSERT_NO_FATAL_FAILURE(draw(s, without, nullptr, steps > 1));
    ASSERT_EQ(with.size(), without.size());
    const U channels = U(with.size() / (std::size_t(s.shape.width) * s.shape.height));
    const auto mean = [&](const std::vector<std::uint8_t>& of, U x0, U x1) {
      double sum = 0;
      for (U y = 30; y < 60; ++y)
        for (U x = x0; x < x1; ++x) sum += of[(y * s.shape.width + x) * channels + 1];
      return sum / (30. * (x1 - x0));
    };
    std::printf("a card in the light, %u steps: %.1f in the light and %.1f in the shadow without lines, %.1f and %.1f with\n", steps, mean(without, 76, 90), mean(without, 105, 108), mean(with, 76, 90), mean(with, 105, 108));
    EXPECT_GT(mean(without, 76, 90), mean(without, 105, 108) + 30);
    EXPECT_NEAR(mean(with, 76, 90), mean(without, 76, 90), .5);
    EXPECT_NEAR(mean(with, 105, 108), mean(without, 105, 108), .5);
    EXPECT_GT(std::fabs(mean(with, 30, 60) - mean(without, 30, 60)), 5);  // there are lines
  }
}
/// What a card in the light lets through of a line that is light goes through the look as it does where the pixel has a list: a pane that
/// nobody sees makes no difference.
TEST_F(LinesOnTheGpu, ThroughABlackCardInTheLight) {
  if (!device) GTEST_SKIP() << "no device";
  Shot s;
  s.lamp = {4, 4};
  const auto put = [&](double x0, double y0, double x1, double y1, double z, double alpha, bool paper) {
    const D3 a = seen_at(s.shape, x0, y1, z), b = seen_at(s.shape, x1, y1, z), d = seen_at(s.shape, x0, y0, z);
    s.panels.push_back({.at = a, .u = b - a, .v = d - a, .colour = {0, 0, 0}, .alpha = alpha, .card = paper, .paper = paper});
  };
  put(20, 10, 140, 80, 8, .5, true);
  s.strands = {{.from = {seen_at(s.shape, 5, 45, 9), seen_at(s.shape, 155, 45, 9)}, .px = 16, .colour = {4, 3, 2}, .light = true}};
  Shot listed = s;
  std::swap(s, listed), put(-5, -5, 165, 95, 6, .02, false), std::swap(s, listed);
  std::vector<std::uint8_t> one, other;
  ASSERT_NO_FATAL_FAILURE(draw(s, one));
  ASSERT_NO_FATAL_FAILURE(draw(listed, other));
  ASSERT_EQ(one.size(), other.size());
  const std::size_t at = (45 * s.shape.width + 80) * (one.size() / (std::size_t(s.shape.width) * s.shape.height));
  std::printf("a line through a black card in the light: %d %d %d, with a list %d %d %d\n", one[at], one[at + 1], one[at + 2], other[at], other[at + 1], other[at + 2]);
  for (std::size_t c = 0; c < 3; ++c) EXPECT_NEAR(one[at + c], other[at + c], 5);
  EXPECT_GT(one[at], 60);
}
/// A bright card that dark lines hide sends no glow round the lens.
TEST_F(LinesOnTheGpu, HideTheGlowOfACard) {
  if (!device) GTEST_SKIP() << "no device";
  for (const bool paper : {false, true}) {
    Shot s;
    s.steps = 8, s.bloom = .5, s.lamp = {400, 400}, s.ground = {.02, .02, .02};
    const D3 a = seen_at(s.shape, 60, 55, 9), b = seen_at(s.shape, 100, 55, 9), d = seen_at(s.shape, 60, 35, 9);
    for (U k = 0; k < 5; ++k) {
      Strand l{.px = 12, .colour = {.02, .02, .02}};
      l.from = {seen_at(s.shape, 40, 25 + 10. * k, 7), seen_at(s.shape, 120, 25 + 10. * k, 7)}, l.to = moved(l.from, [](D3 p) { return p + D3{.05, 0, 0}; });
      s.strands.push_back(l);
    }
    std::vector<std::uint8_t> bare, hidden, open;
    ASSERT_NO_FATAL_FAILURE(draw(s, bare, nullptr, true));
    s.panels = {{.at = a, .u = b - a, .v = d - a, .colour = {.99, .99, .99}, .card = true, .paper = paper}};
    ASSERT_NO_FATAL_FAILURE(draw(s, hidden, nullptr, true));
    s.strands.resize(1);
    ASSERT_NO_FATAL_FAILURE(draw(s, open, nullptr, true));
    const auto apart = [&](const std::vector<std::uint8_t>& of) {
      double sum = 0;
      for (std::size_t i = 0; i < of.size(); ++i) sum += std::fabs(double(of[i]) - bare[i]);
      return sum / double(of.size());
    };
    std::printf("%s card behind dark lines: %.2f of 255 from none, and %.2f where one line is left\n", paper ? "a lit" : "an ink", apart(hidden), apart(open));
    EXPECT_GT(apart(open), 5);
    EXPECT_LT(apart(hidden), .3);
  }
}
/// The light of lines goes round the lens as it comes through the cards before them: two views and eight say the same.
TEST_F(LinesOnTheGpu, AmongCardsWithAGlow) {
  Shot s = among_cards(true, 8);
  s.bloom = .3;
  std::vector<std::uint8_t> two, eight;
  ASSERT_NO_FATAL_FAILURE(draw(s, two, nullptr, true));
  ASSERT_NO_FATAL_FAILURE(draw(s, eight));
  double sum = 0, light = 0, off = 0;
  ASSERT_EQ(two.size(), eight.size());
  for (std::size_t i = 0; i < two.size(); ++i) sum += std::fabs(double(two[i]) - eight[i]), light += linear(eight[i] / 255.), off += linear(two[i] / 255.) - linear(eight[i] / 255.);
  std::printf("light-cards-motion with a glow: two views and eight differ by %.2f of 255, and by %+.3f of the light\n", sum / double(two.size()), off / light);
  EXPECT_LT(sum / double(two.size()), 3);
  EXPECT_NEAR(off / light, 0, .03);
}

TEST_F(LinesOnTheGpu, PartsOfThemAndTheirRows) {
  Shot s;
  Strand part = curl(s.shape, 24, 24, 19, 80, 1.5);
  part.part = {.2, .77};
  s.strands.push_back(part);
  Strand ring = curl(s.shape, 72, 24, 19, 24, 2);
  for (U k = 0; k < 24; ++k) ring.from[k] = seen_at(s.shape, 72 + 18 * std::cos(2 * kPi * k / 24), 24 + 18 * std::sin(2 * kPi * k / 24), 9);
  ring.closed = true;
  s.strands.push_back(ring);
  Strand taper = curl(s.shape, 124, 24, 19, 80, 1);
  for (U k = 0; k < 80; ++k) taper.widths.push_back(4. * k / 79), taper.colours.push_back({k / 79., 1 - k / 79., .5});
  s.strands.push_back(taper);
  Strand two = fan(s.shape, 24, 68, 19, 9, 1.4);  // each of them half there
  two.part = {.25, .75};
  s.strands.push_back(two);
  Strand thick = curl(s.shape, 76, 68, 19, 80, .06);
  thick.thick = true;
  s.strands.push_back(thick);
  Strand faint = curl(s.shape, 126, 68, 19, 80, 2);
  faint.opacity = .4;
  s.strands.push_back(faint);
  EXPECT_LT(against(s, "parts").mean, 4);
}

/// Closed ones that are there in part, or become whole within the shutter: both of their ends show.
TEST_F(LinesOnTheGpu, OfRingsThatAreNotWhole) {
  for (const U steps : {1u, 8u}) {
    Shot s;
    s.steps = steps;
    for (U k = 0; k < 6; ++k) {
      Strand l{.px = k < 3 ? 7. : 2.5, .colour = {.95, .85, .2}, .opacity = .5};
      for (U i = 0; i < 10; ++i) {
        const double a = 2 * kPi * i / 10 + .3, r = i % 2 ? 20 : 11;
        l.from.push_back(seen_at(s.shape, 27 + 53 * (k % 3) + r * std::cos(a), 24 + 43 * (k / 3) + r * std::sin(a), 9));
      }
      l.closed = true;
      l.part = {k % 3 == 1 ? .04 : 0, k % 3 == 1 ? 1 : .96};
      if (k % 3 == 2) steps > 1 ? l.grows = .06 : l.part[1] = 1;
      l.cap = k == 1 ? S::LineCap::Butt : S::LineCap::Round;
      s.strands.push_back(l);
    }
    EXPECT_LT(against(s, steps == 1 ? "rings" : "rings-motion").mean, 4);
  }
}

/// Rings seen almost from the edge, where they turn back within their own width, and a helix from the side.
TEST_F(LinesOnTheGpu, WhereTheyTurnBack) {
  for (const U steps : {1u, 8u}) {
    Shot s;
    s.steps = steps;
    U row = 0;
    for (const double px : {.8, 1.6, 3., 6.}) {
      U column = 0;
      for (const double flat : {.15, .8, 2.5}) {
        Strand l{.px = px, .colour = {.9, .5 + .2 * column, .2}};
        l.closed = true;
        const double x = 25 + 42 * column++, y = 11 + 22 * row;
        for (U k = 0; k < 90; ++k) {
          const double a = 2 * kPi * (k + .3) / 90;
          l.from.push_back(seen_at(s.shape, x + 15 * std::cos(a), y + 4 * std::cos(a) + flat * std::sin(a), 9 + std::sin(a)));
        }
        if (steps > 1) l.to = moved(l.from, [](D3 p) { return p + D3{.15, .4, 0}; });
        s.strands.push_back(l);
      }
      Strand coil{.px = px};
      for (U k = 0; k < 120; ++k) coil.from.push_back(seen_at(s.shape, 142 + 9 * std::cos(.35 * k), 4 + 22 * row + 14. * k / 119, 9 + std::sin(.35 * k)));
      if (steps > 1) coil.to = moved(coil.from, [](D3 p) { return p + D3{.15, .4, 0}; });
      s.strands.push_back(coil), ++row;
    }
    const Off o = against(s, steps == 1 ? "back" : "back-motion");
    EXPECT_LT(o.mean, 6);
  }
}

TEST_F(LinesOnTheGpu, WhatIsNearerLiesOverWhatIsFarther) {
  Shot s;
  Strand knot{.px = 5};
  knot.closed = true;
  for (U k = 0; k < 120; ++k) {
    const double a = 2 * kPi * k / 120;
    knot.from.push_back(seen_at(s.shape, 42 + 12 * (std::sin(a) + 2 * std::sin(2 * a)), 44 + 12 * (std::cos(a) - 2 * std::cos(2 * a)), 9 + 1.2 * std::sin(3 * a)));
    knot.colours.push_back({.5 + .5 * std::sin(a), .5 + .5 * std::cos(a), .3});
  }
  s.strands.push_back(knot);
  for (U ring = 0; ring < 2; ++ring) {  // two that hang in one another
    Strand l{.px = 6, .colour = ring ? D3{.1, .4, .9} : D3{.9, .3, .1}};
    l.closed = true;
    for (U k = 0; k < 90; ++k) {
      const double a = 2 * kPi * k / 90;
      l.from.push_back(seen_at(s.shape, 106 + 26 * ring + 22 * std::cos(a), 44 + 22 * std::sin(a), 9 + (ring ? 1 : -1) * std::sin(a)));
    }
    s.strands.push_back(l);
  }
  const Off o = against(s, "over");
  EXPECT_LT(o.mean, 4);
  EXPECT_LT(o.bad, o.pixels / 20);
}

TEST_F(LinesOnTheGpu, PastTheCameraAndTheEdges) {
  Shot s;
  const auto line = [&](D3 a, D3 b, U rows, double px) {
    Strand l{.px = px};
    for (U k = 0; k < rows; ++k) l.from.push_back(mix(a, b, double(k) / (rows - 1)));
    s.strands.push_back(l);
  };
  line({-1, -.6, 0}, {1.5, .8, 14}, 2, 1.5);    // one piece from before the camera to behind it
  line({1, -.8, 2}, {-1.3, 1, 13}, 40, 1);      // and one of many
  line({-60, 2.2, 0}, {60, 1.2, 0}, 2, 2);      // from far left to far right
  line({-.4, -.9, 30}, {.3, -1, 12}, 5, 3);     // behind the camera
  Strand near{.px = .01, .thick = true};        // a thread close by is wide
  near.from = {{-.2, -.3, 8.6}, {.15, .05, 7}, {.3, .5, 2}};
  s.strands.push_back(near);
  EXPECT_LT(against(s, "edges").mean, 4);
}

/// The same from the other end, whose first row the camera never sees; and one that comes from behind it far to the side, whose
/// picture is longer than any length that is counted.
/// Axes, their ticks and a grid on one slanted plane, and a curve on it: `pieces` for each straight line. In many of them there
/// is one before it too, first in the scene, and one behind it, the last.
std::vector<Strand> plane(U pieces) {
  const D3 at{0, -.4, 0}, right{.93, .13, -.34}, on{.16, .42, -.89};
  const auto line = [&](Strand& l, D2 a, D2 b, U many) {
    const double id = l.ids.empty() ? 0 : l.ids.back() + 1;
    for (U k = 0; k <= many; ++k) {
      const double t = double(k) / many;
      l.from.push_back(at + (a[0] + t * (b[0] - a[0])) * right + (a[1] + t * (b[1] - a[1])) * on), l.ids.push_back(id);
    }
  };
  Strand grid{.px = 1}, axes{.px = 2.5}, ticks{.px = 2.5}, curve{.px = 3};
  for (int k = -4; k <= 4; ++k)
    if (k) line(grid, {double(k), -4}, {double(k), 4}, pieces), line(grid, {-4, double(k)}, {4, double(k)}, pieces);
  line(axes, {-4.4, 0}, {4.4, 0}, pieces), line(axes, {0, -4.4}, {0, 4.4}, pieces);
  for (int k = -4; k <= 4; ++k)
    if (k) line(ticks, {double(k), -.2}, {double(k), .2}, 1), line(ticks, {-.2, double(k)}, {.2, double(k)}, 1);
  for (U k = 0; k <= 40; ++k) curve.from.push_back(at + 2.6 * std::cos(2 * kPi * k / 40) * right + 1.7 * std::sin(2 * kPi * k / 40) * on);
  grid.colour = {.15, .17, .2}, curve.colour = {.8, .08, .04}, ticks.cap = axes.cap = S::LineCap::Butt;
  if (pieces == 1) return {grid, axes, ticks, curve};
  Strand over{.px = 2}, under{.px = 2};
  const D3 up = cross(right, on);
  line(over, {-3.8, -2.2}, {3.8, 2.6}, pieces), line(under, {-3.8, 2.3}, {3.8, -1.4}, pieces);
  for (D3& p : over.from) p = p + .5 * up;
  for (D3& p : under.from) p = p - .5 * up;
  over.colour = {.05, .5, .1}, under.colour = {.1, .2, .9};
  return {over, grid, axes, ticks, curve, under};
}

/// Axes that lie on lines of the grid itself, whose pieces end elsewhere than theirs.
TEST_F(LinesOnTheGpu, AnAxisLiesOverTheLineOfAGridThatItLiesOn) {
  const D3 at{0, 0, 0}, right{.985, -.117, .05}, on{.12, .72, -.684};
  const auto line = [&](Strand& l, D2 a, D2 b, U many) {
    const double id = l.ids.empty() ? 0 : l.ids.back() + 1;
    for (U k = 0; k <= many; ++k) {
      const double t = double(k) / many;
      l.from.push_back(at + (a[0] + t * (b[0] - a[0])) * right + (a[1] + t * (b[1] - a[1])) * on), l.ids.push_back(id);
    }
  };
  Strand grid{.px = 1.5}, axes{.px = 3};
  for (int k = -9; k <= 9; ++k) line(grid, {.36 * k, -3.24}, {.36 * k, 3.24}, 6), line(grid, {-3.24, .36 * k}, {3.24, .36 * k}, 6);
  line(axes, {-3.24, 0}, {3.24, 0}, 8), line(axes, {0, -3.24}, {0, 3.24}, 8);
  grid.colour = {.8, .08, .04}, axes.colour = {.05, .5, .9}, grid.cap = axes.cap = S::LineCap::Butt;
  Shot s;
  s.strands = {grid, axes};
  const Off o = against(s, "axes-on-grid");
  EXPECT_LT(o.mean, 4);
  EXPECT_LT(o.bad, o.pixels / 20);
  s.steps = 8, s.camera = {.6, .2, 0};
  const Off m = against(s, "axes-on-grid-motion");
  EXPECT_LT(m.mean, 4);
  EXPECT_LT(m.bad, m.pixels / 20);
}
TEST_F(LinesOnTheGpu, OfTwoThatTouchTheLaterLiesOver) {
  for (const U pieces : {16u, 1u}) {
    Shot s;
    s.strands = plane(pieces);
    const Off o = against(s, pieces > 1 ? "plane" : "plane-long");
    EXPECT_LT(o.mean, 4);
    EXPECT_LT(o.bad, o.pixels / 10);
    s.steps = 8, s.camera = {.6, .2, 0};
    const Off m = against(s, pieces > 1 ? "plane-motion" : "plane-long-motion");
    EXPECT_LT(m.mean, 4);
    EXPECT_LT(m.bad, m.pixels / 8);
  }
}

TEST_F(LinesOnTheGpu, FromBehindTheCamera) {
  Shot s;
  const auto line = [&](D3 a, D3 b, U rows, double px, D3 colour) -> Strand& {
    Strand l{.px = px, .colour = colour};
    for (U k = 0; k < rows; ++k) l.from.push_back(mix(a, b, double(k) / (rows - 1)));
    return s.strands.emplace_back(l);
  };
  line({1.5, .8, 14}, {-1, -.6, 0}, 2, 1.5, {.9, .9, .9});
  line({-1.3, 1, 13}, {1, -.8, 2}, 40, 1, {.9, .5, .2});
  line({110, -1.5, 9.6}, {-3, -2, -1}, 2, 2, {.3, .8, .4});
  line({-3, 2.5, -1}, {110, 1.8, 9.6}, 2, 2, {.3, .5, .9});
  Strand& part = line({-1.2, .2, 11}, {-2.5, 2.2, -6}, 2, 3, {.9, .3, .6});  // cut where it is and where it isn't seen
  part.part = {.1, .6}, part.colours = {{1, 0, 0}, {.1, 1, .4}};
  Strand& ring = line({}, {1, 0, 0}, 40, 2, {.7, .7, .2});  // about the camera
  ring.closed = true;
  for (U k = 0; k < 40; ++k) ring.from[k] = {4 * std::cos(2 * kPi * k / 40), -1.2 + .3 * std::cos(2 * kPi * k / 40), kEye + 4 * std::sin(2 * kPi * k / 40)};
  EXPECT_LT(against(s, "from-behind").mean, 4);
}

/// Two rows are enough for a straight line, however far it goes away: solids hide it where it is behind them, and what it has at
/// its two ends, and which part of it is there, goes evenly in space.
TEST_F(LinesOnTheGpu, FarAwayFromOneRowToTheNext) {
  Shot s;
  const auto post = [&](double x, double z) { s.panels.push_back({{x, -2.5, z}, {.5, 0, 0}, {0, 5, 0}, {.25, .1 + .05 * std::fmod(std::fabs(z), 5), .3}}); };
  for (U k = 0; k < 7; ++k) post(-3.4 + 1.05 * k, 5.5 - 2.3 * k);
  for (U k = 0; k < 6; ++k) {
    Strand l{.px = 2, .colour = {.95, .85, .6}};
    l.from = {{-3.2, -1.9 + .75 * k, 6}, {3.6, -1.9 + .75 * k, -10}};
    if (k % 3 == 1) l.colours = {{1, .1, .1}, {.1, .2, 1}};
    if (k % 3 == 2) l.part = {.15, .55};
    s.strands.push_back(l);
  }
  EXPECT_LT(against(s, "far-away").mean, 5);
}

TEST_F(LinesOnTheGpu, FarFromWhereTheirRowsAreCounted) {
  for (const bool copies : {false, true}) {
    Shot s;
    Strand l = copies ? Strand{.px = .05, .thick = true} : curl(s.shape, 60, 45, 34, 90, 1.5);
    for (U k = 0; copies && k < 30; ++k) l.from.push_back({std::cos(.4 * k) * (.2 + .02 * k), std::sin(.4 * k) * (.2 + .02 * k), .03 * k});
    l.off = {5000.25, -700.5, 90};
    s.strands.push_back(l);
    if (copies)
      for (U k = 0; k < 4; ++k) s.copies.push_back({{-2.7 + 1.8 * k, .4 * std::sin(1.1 * k), 0}, .7 * k, 1});
    EXPECT_LT(against(s, copies ? "far-from-0-copies" : "far-from-0").mean, 4);
  }
}

/// What a row has beside its place: light by a number and a colour in either form, and one that fades with its light.
TEST_F(LinesOnTheGpu, BetweenTwoRowsEachColumnGoesAsItsKindDoes) {
  Shot s;
  for (U k = 0; k < 8; ++k) {
    Strand l{.px = 3, .colour = {5, 4, 3}, .light = true};
    const double y = 7 + 10.7 * k;
    l.from = {seen_at(s.shape, 10, y, 9), seen_at(s.shape, 150, y + 4, 9)};
    if (k < 6) l.colours = {{1, .1, .02}, {.05, .2, 1}};
    if (k % 2 == 0) l.lights = {0, 1.5};
    l.encoded = k == 0 || k == 1 || k == 4;
    if (k > 3 && k < 6) l.alphas = {1, 0};
    if (k == 4) l.colours = {{1, .1, .02}, {0, 0, 0}};
    if (k == 5) l.colours = {{1, .4, .02}, {0, 0, 0}};
    l.covers = k != 3 && k != 5;
    s.strands.push_back(l);
  }
  EXPECT_LT(against(s, "columns").mean, 5);
}

/// Back the way it came, twice at one place, and rings that a row is missing of or that are there in part.
TEST_F(LinesOnTheGpu, OddRows) {
  Shot s;
  const auto at = [&](double x, double y) { return seen_at(s.shape, x, y, 9); };
  const auto ring = [&](double x, double y, double px) {
    Strand l{.px = px, .colour = {.4, .8, .9}};
    l.closed = true;
    for (U k = 0; k < 12; ++k) l.from.push_back(at(x + 14 * std::cos(2 * kPi * k / 12), y + 14 * std::sin(2 * kPi * k / 12)));
    return l;
  };
  for (const auto& [y, px] : {std::pair{8., 2.}, {18., 5.}}) {
    Strand l{.px = px, .colour = {.9, .7, .3}};
    l.from = {at(60, y), at(90, y), at(10, y + 1), at(50, y + 1)};
    s.strands.push_back(l);
  }
  Strand twice{.px = 8, .colour = {.9, .4, .3}};
  twice.opacity = .5, twice.from = {at(100, 8), at(120, 22), at(120, 22), at(120, 22), at(150, 10)};
  s.strands.push_back(twice);
  Strand missing = ring(22, 45, 2), first = ring(60, 45, 2), some = ring(98, 45, 7), late = ring(136, 45, 7);
  missing.shown.assign(12, 1), missing.shown[5] = 0;
  first.shown.assign(12, 1), first.shown[0] = 0;
  some.part = {0, .6}, some.opacity = .6, late.part = {.4, 1}, late.opacity = .6;
  s.strands.insert(s.strands.end(), {missing, first, some, late});
  EXPECT_LT(against(s, "odd-rows").mean, 6);
}

TEST_F(LinesOnTheGpu, OfCopies) {
  Shot s;
  Strand l{.colour = {.9, .9, .5}};
  for (U k = 0; k < 30; ++k) l.from.push_back({std::cos(.4 * k) * (.2 + .02 * k), std::sin(.4 * k) * (.2 + .02 * k), .03 * k});
  l.px = 1.2;
  s.strands.push_back(l);
  s.strands[0].thick = true, s.strands[0].px = .05;

  for (U k = 0; k < 9; ++k) s.copies.push_back({{-3.2 + .8 * k, 1.4 * std::sin(1.1 * k), -.4 * k}, .7 * k, .5 + .12 * k});
  EXPECT_LT(against(s, "copies").mean, 4);
}

TEST_F(LinesOnTheGpu, ForAShareOfTheShutter) {
  Shot s;
  s.steps = 8;
  for (U k = 0; k < 3; ++k) {
    Strand l = curl(s.shape, 26 + 50 * k, 45, 20, 70, 1.2);
    l.to = moved(l.from, [](D3 p) { return p + D3{.9, .5, 0}; });
    if (k == 1) l.blur = .4;
    if (k == 2) l.most_smear = 3;
    s.strands.push_back(l);
  }
  const Off o = against(s, "shares");
  EXPECT_LT(o.mean, 4);
}

/// Some whose rows are there for a part of the shutter alone, as a spark is that begins in it; they go or rest.
TEST_F(LinesOnTheGpu, ThatComeAndGoWithinTheShutter) {
  Shot s;
  s.steps = 8;
  const auto put = [&](Strand l, D3 goes, D2 during) {
    if (goes != D3{}) l.to = moved(l.from, [&](D3 p) { return p + goes; });
    l.during = during, s.strands.push_back(l);
  };
  put(fan(s.shape, 24, 24, 18, 9, 1.5), {.9, .3, 0}, {.5, 1});
  put(curl(s.shape, 74, 24, 18, 70, 1.2), {.5, .4, 0}, {0, .375});
  put(curl(s.shape, 128, 24, 18, 70, 2), {}, {.5, 1});
  Strand dots{.px = 3, .dots = true};
  for (U k = 0; k < 24; ++k) dots.from.push_back(seen_at(s.shape, 10 + 6 * k, 66 + 14 * std::sin(1.7 * k), 9));
  put(dots, {.8, .2, 0}, {.25, .75});
  for (D3& p : dots.from) p = p + D3{0, -.6, 0};
  dots.light = true, dots.colour = {9, 5, 2};
  put(dots, {0, .9, 0}, {.625, 1});
  EXPECT_LT(against(s, "come-and-go").mean, 6);
  // Copies, which are nowhere and of no size while they aren't there.
  for (const D2 during : {D2{.5, 1}, D2{0, .375}}) {
    Shot of;
    of.steps = 8, of.copied = during;
    Strand ring{.px = .07, .closed = true, .thick = true};
    for (U k = 0; k < 40; ++k) ring.from.push_back({.5 * std::cos(2 * kPi * k / 40), .5 * std::sin(2 * kPi * k / 40), 0});
    ring.to = moved(ring.from, [](D3 p) { return p + D3{.3, .1, 0}; });
    of.strands.push_back(ring);
    for (U k = 0; k < 6; ++k) of.copies.push_back({{-5. + 2 * k, 1.5 - k % 2 * 3., 0}, .3 * k, 1 + .2 * k});
    EXPECT_LT(against(of, during[0] > 0 ? "copies-come" : "copies-go").mean, 6);
  }
}

/// Rows that go within the shutter and come back in it: nothing of the line is in the pictures between, though the middle is one of them. All of
/// them, and one or some, of a line and of a ring, which is whole before that and after it.
TEST_F(LinesOnTheGpu, ThatAreAwayInTheMiddleOfTheShutter) {
  Shot s;
  s.steps = 8;
  const auto put = [&](Strand l, D3 goes, auto when) {
    if (goes != D3{}) l.to = moved(l.from, [&](D3 p) { return p + goes; });
    for (std::size_t r = 0; r < l.from.size(); ++r) l.away.push_back(when(r));
    s.strands.push_back(l);
  };
  const D2 never{2, 2}, gone{.25, .75};
  put(fan(s.shape, 24, 24, 18, 9, 1.5), {.9, .3, 0}, [&](std::size_t) { return gone; });
  put(curl(s.shape, 74, 24, 18, 70, 1.2), {.5, .4, 0}, [&](std::size_t r) { return r / 14 % 2 ? gone : never; });
  put(curl(s.shape, 128, 24, 18, 70, 2), {}, [&](std::size_t r) { return r > 30 && r < 44 ? D2{.125, .875} : never; });
  Strand ring{.px = 2, .closed = true};
  for (U k = 0; k < 24; ++k) ring.from.push_back(seen_at(s.shape, 30 + 14 * std::cos(2 * kPi * k / 24), 68 + 14 * std::sin(2 * kPi * k / 24), 9));
  put(ring, {.8, .2, 0}, [&](std::size_t r) { return r == 5 ? gone : never; });
  for (D3& p : ring.from) p = p + D3{4.2, 0, 0};
  put(ring, {}, [&](std::size_t r) { return r == 0 ? D2{.375, .625} : never; });
  Strand dots{.px = 3, .dots = true};
  for (U k = 0; k < 10; ++k) dots.from.push_back(seen_at(s.shape, 104 + 5 * k, 66 + 14 * std::sin(1.7 * k), 9));
  put(dots, {.3, .8, 0}, [&](std::size_t r) { return r % 2 ? gone : D2{.5, .625}; });
  const Off o = against(s, "away");
  EXPECT_LT(o.mean, 6);
}

/// In eight steps too, where a row that goes far across itself is held to a few of its widths, and so is seen about the middle alone, and the one beside it is not
/// there for the first of them: what the one shows as the shutter opens has no other end.
TEST_F(LinesOnTheGpu, WhoseRowsAreHeldAndNotAllThere) {
  Shot s, alone;
  s.steps = alone.steps = 8;
  Strand l{.px = 2};
  l.from = {seen_at(s.shape, 40, 20, 9), seen_at(s.shape, 80, 20, 9), seen_at(s.shape, 120, 20, 9)}, l.to = l.from;
  l.to[0] = seen_at(s.shape, 40, 70, 9), l.most_smear = 1;
  l.away = {{2, 2}, {-1, .25}, {2, 2}};
  s.strands = {l}, l.away = {{2, 2}, {-1, 2}, {2, 2}}, alone.strands = {l};
  std::vector<std::uint8_t> with, without;
  ASSERT_NO_FATAL_FAILURE(draw(s, with));
  ASSERT_NO_FATAL_FAILURE(draw(alone, without));
  // Nothing lies outside of what the three rows go over.
  const std::size_t wide = with.size() / (std::size_t(s.shape.width) * s.shape.height);
  int strays = 0;
  for (U y = 0; y < s.shape.height; ++y)
    for (U x = 0; x < s.shape.width; ++x)
      if (x < 34 || x > 126 || y < 14 || y > 76) strays = std::max(strays, std::abs(int(with[(std::size_t(y) * s.shape.width + x) * wide]) - int(without[(std::size_t(y) * s.shape.width + x) * wide])));
  EXPECT_LE(strays, 1);
}

/// The camera goes along them and past them: what lay before it as the shutter opened is behind it as it closes. And lines that turn
/// round within the shutter, by way of a point.
TEST_F(LinesOnTheGpu, ThatTheCameraPassesAndThatTurnRound) {
  Shot s;
  s.steps = 8, s.camera = {0, 0, -.35};
  const auto line = [&](D3 a, D3 b, U rows, double px, D3 colour) {
    Strand l{.px = px, .colour = colour};
    for (U k = 0; k < rows; ++k) l.from.push_back(mix(a, b, double(k) / (rows - 1)));
    s.strands.push_back(l);
  };
  line({-.5, -.3, 8.9}, {.5, .3, -4}, 2, 1.5, {.9, .9, .9});
  line({.7, -.3, 9.5}, {-.6, .5, 0}, 40, 1.5, {.9, .5, .2});
  line({-.8, .35, 8.4}, {-.1, .3, 3}, 9, 2, {.3, .8, .4});
  line({.35, .5, 14}, {.8, .1, 2}, 12, 2, {.4, .5, .95});
  EXPECT_LT(against(s, "passes").mean, 6);
  Shot turns;
  turns.steps = 8;
  for (const U rows : {2u, 7u})
    for (const double flat : {0., .6}) {
      Strand l{.px = rows == 2 ? 2. : 1.2};
      const D2 c{rows == 2 ? 40. : 118., flat == 0 ? 24. : 66.};
      for (U k = 0; k < rows; ++k) {
        const double x = 26. * (2. * k / (rows - 1) - 1);
        l.from.push_back(seen_at(turns.shape, c[0] + x, c[1] + flat * x, 9)), l.to.push_back(seen_at(turns.shape, c[0] - x, c[1] - flat * x, 9));
      }
      turns.strands.push_back(l);
    }
  EXPECT_LT(against(turns, "turn-round").mean, 6);
}

/// A long one that turns a little about its middle, which stands still while its ends go fast; the corner of a wide one; one whose drawn part ends before a
/// sharp corner; and one that shines the more the less of it is there.
TEST_F(LinesOnTheGpu, OfOddShapesInMotion) {
  Shot s;
  s.steps = 8;
  const auto line = [&](std::vector<D2> at, D3 goes, double px, D3 colour) -> Strand& {
    Strand l{.px = px, .colour = colour};
    for (const D2& p : at) l.from.push_back(seen_at(s.shape, p[0], p[1], 9));
    l.to = moved(l.from, [&](D3 p) { return p + goes; });
    return s.strands.emplace_back(l);
  };
  Strand& turns = line({{8, 30}, {152, 12}}, {}, 2, {.9, .9, .9});
  turns.to = {seen_at(s.shape, 8, 12, 9), seen_at(s.shape, 152, 30, 9)};
  line({{14, 80}, {44, 80}, {44, 48}}, {.1, .2, 0}, 8, {.9, .5, .2});
  line({{66, 52}, {104, 52}, {84, 82}}, {.1, .1, 0}, 6, {.3, .8, .4}).part = {0, .3};
  Strand& fades = line({{112, 50}, {152, 50}}, {0, -.5, 0}, 4, {4, 4, 4});
  fades.light = true, fades.colours = {{1, 1, 1}, {1, 1, 1}}, fades.alphas = {1, 0}, fades.lights = {0, 1.5};
  EXPECT_LT(against(s, "odd-motion").mean, 6);
}

/// They come from behind the camera while they are not there, and are then there again before it.
TEST_F(LinesOnTheGpu, ThatAreAwayWhileTheyComeBeforeTheCamera) {
  Shot s;
  s.steps = 8;
  for (const double x : {-1.5, -.4, .9}) {
    Strand l{.px = 3, .colour = {.9, .7, .3}};
    l.from = {{x, -.4, kEye + 1}, {x + .6, .4, kEye + 1.2}}, l.to = {{x, -1.5, kEye - 7}, {x + 1.2, 1.6, kEye - 8}};
    l.away.assign(2, x < 0 ? D2{.125, .5} : D2{.125, .625});
    s.strands.push_back(l);
  }
  EXPECT_LT(against(s, "come-late").mean, 6);
}

/// Black ones behind a red pane, before a blue ground: what they hide is blue, and the pane stays as red as it was. One pane stands still and one goes.
TEST_F(LinesOnTheGpu, BehindATintedPane) {
  Shot s;
  s.steps = 8, s.ground = {.05, .1, .7};
  for (U k = 0; k < 5; ++k) {
    Strand l{.px = 7, .colour = {0, 0, 0}};
    const double y = 12 + 16 * k;
    l.from = {seen_at(s.shape, 4, y, 9), seen_at(s.shape, 156, y + 4, 9)};
    if (k > 2) l.to = moved(l.from, [&](D3 p) { return p + D3{0, .3, 0}; });
    s.strands.push_back(l);
  }
  for (const bool goes : {false, true}) {
    const double x = goes ? 90 : 14;
    const D3 a = seen_at(s.shape, x, 84, 7), b = seen_at(s.shape, x + 52, 84, 7), d = seen_at(s.shape, x, 6, 7);
    s.panels.push_back({a, b - a, d - a, {.8, .04, .02}, .5, goes ? D3{.4, 0, 0} : D3{}});
  }
  EXPECT_LT(against(s, "tinted").mean, 5);
}

/// A line of light behind lit glass looks the same where one that is shown as it is goes by behind it.
TEST_F(LinesOnTheGpu, OfLightBehindLitGlassBeforeOneThatIsShown) {
  const auto shot = [](bool another) {
    Shot s;
    s.steps = 8;
    const auto stands = [&](double x0, double y0, double x1, double y1, double z, D3 c, double alpha) {
      const D3 a = seen_at(s.shape, x0, y1, z), b = seen_at(s.shape, x1, y1, z), d = seen_at(s.shape, x0, y0, z);
      s.panels.push_back({.at = a, .u = b - a, .v = d - a, .colour = c, .alpha = alpha, .lit = true});
    };
    stands(-20, -20, 180, 110, 12, {.5, .55, .6}, 1), stands(20, 5, 130, 85, 7, {.35, .45, .55}, .3);
    s.strands.push_back({.from = {seen_at(s.shape, 4, 43, 9), seen_at(s.shape, 156, 47, 9)}, .px = 8, .colour = {.6, .25, .08}, .light = true});
    for (const double x : another ? std::vector{150., 60., 95.} : std::vector{150.}) {
      Strand l{.from = {seen_at(s.shape, x, 5, 10), seen_at(s.shape, x - 8, 85, 10)}, .px = 3, .colour = {1, .65, .07}};
      l.to = moved(l.from, [](D3 p) { return p + D3{.4, 0, 0}; });
      s.strands.push_back(l);
    }
    return s;
  };
  std::vector<std::uint8_t> alone, over;
  ASSERT_NO_FATAL_FAILURE(draw(shot(false), alone, nullptr, true));
  ASSERT_NO_FATAL_FAILURE(draw(shot(true), over, nullptr, true));
  const Shape size;
  int most = 0;
  for (U x = 30; x < 120; ++x)
    for (int y = int(43 + x / 38.) - 1; y <= int(43 + x / 38.) + 1; ++y)
      for (U c = 0; c < 3; ++c) {
        const std::size_t i = (std::size_t(y) * size.width + x) * (alone.size() / (std::size_t(size.width) * size.height)) + c;
        most = std::max(most, std::abs(int(alone[i]) - int(over[i])));
      }
  std::printf("behind-lit-glass             most %d\n", most);
  EXPECT_LE(most, 2);
}

/// The mist before a drawn line behind glass shows through the pane only as much as the line does.
TEST_F(LinesOnTheGpu, InMistBehindLitGlass) {
  Shot s;
  s.steps = 8, s.mist = .10;
  const auto panel = [&](double z, D3 colour, double alpha) {
    const D3 a = seen_at(s.shape, 10, 85, z);
    s.panels.push_back({.at = a, .u = seen_at(s.shape, 135, 85, z) - a, .v = seen_at(s.shape, 10, 5, z) - a, .colour = colour, .alpha = alpha, .lit = true});
  };
  panel(12, {.4, .4, .4}, 1), panel(6, {.20, .28, .32}, .5);
  for (double y : {30., 60.})
    s.strands.push_back({.from = {seen_at(s.shape, 5, y, 9), seen_at(s.shape, 155, y, 9)}, .px = 8, .colour = y == 30 ? D3{} : D3{1, 1, 1}});
  // Something else moves, so the shutter stays open on the lines at rest.
  Strand l{.from = {seen_at(s.shape, 145, 20, 10), seen_at(s.shape, 145, 70, 10)}};
  l.to = moved(l.from, [](D3 p) { return p + D3{.3, 0, 0}; });
  s.strands.push_back(l);
  for (bool lit : {true, false}) {
    s.panels.back().lit = lit;
    s.mist = lit ? .10 : .18;
    std::vector<std::uint8_t> steps, views;
    ASSERT_NO_FATAL_FAILURE(draw(s, steps));
    ASSERT_NO_FATAL_FAILURE(draw(s, views, nullptr, true));
    int most = 0;
    for (U x = 20; x < 125; ++x)
      for (U y : {29u, 30u, 59u, 60u})
        for (U c = 0; c < 3; ++c) {
          const std::size_t i = (std::size_t(y) * s.shape.width + x) * (steps.size() / (std::size_t(s.shape.width) * s.shape.height)) + c;
          most = std::max(most, std::abs(int(steps[i]) - int(views[i])));
        }
    std::printf("mist behind %s glass        most %d\n", lit ? "lit" : "shown", most);
    EXPECT_LE(most, 3);
  }
}

/// Under what lies over the picture for a part of the shutter, a line shows for what it does in the rest of it.
TEST_F(LinesOnTheGpu, UnderWhatIsThereForAPartOfTheShutter) {
  Shot s;
  s.steps = 8, s.veil = true;
  Shot bare = s;
  Strand l{.px = 3, .colour = {.9, .9, .9}};
  l.from = {seen_at(s.shape, -5, 20, 9), seen_at(s.shape, 165, 20, 9)}, l.to = {seen_at(s.shape, -5, 70, 9), seen_at(s.shape, 165, 70, 9)};
  s.strands.push_back(l);
  std::vector<std::uint8_t> steps, views, without;
  ASSERT_NO_FATAL_FAILURE(draw(s, steps));
  ASSERT_NO_FATAL_FAILURE(draw(s, views, nullptr, true));
  ASSERT_NO_FATAL_FAILURE(draw(bare, without));
  const auto code = [&](const std::vector<std::uint8_t>& of, U x, U y) { return int(of[(std::size_t(y) * s.shape.width + x) * (of.size() / (std::size_t(s.shape.width) * s.shape.height))]); };
  int off = 0, leaks = 0, least = 255;
  for (U y = 26; y < 64; ++y)
    for (const U x : {30u, 50u, 110u, 130u}) {
      off = std::max(off, std::abs(code(steps, x, y) - code(views, x, y)));
      if (x < 80 && y < 41) leaks = std::max(leaks, std::abs(code(views, x, y) - code(without, x, y)));
      else if (y < 41 || y > 49) least = std::min(least, code(views, x, y) - code(without, x, y));
    }
  std::printf("under a veil                 off %d, leaks %d, shows by %d at least\n", off, leaks, least);
  EXPECT_LE(off, 4);
  EXPECT_LE(leaks, 1);
  EXPECT_GE(least, 5);
}

/// While a lamp grows dim over them, in one view whose light is the mean of the shutter's.
TEST_F(LinesOnTheGpu, UnderALampThatDims) {
  Shot s = crossing(false, 8);
  for (U k = 0; k < s.strands.size(); ++k) {
    s.strands[k].to.clear();
    if (k % 2) s.strands[k].light = true, s.strands[k].colour = {4, 3, 1.5};
  }
  for (Panel& p : s.panels) p.goes = {};
  std::vector<std::uint8_t> still, dims;
  s.lamp = {2, 2};
  ASSERT_NO_FATAL_FAILURE(draw(s, still, nullptr, true));
  s.lamp = {3, 1};
  ASSERT_NO_FATAL_FAILURE(draw(s, dims, nullptr, true));
  int most = 0;
  for (std::size_t i = 0; i < still.size() && i < dims.size(); ++i) most = std::max(most, std::abs(int(still[i]) - int(dims[i])));
  EXPECT_EQ(still.size(), dims.size());
  EXPECT_LE(most, 1);
}

/// A curve that turns into another while it is drawn on, and a line between two things that go.
TEST_F(LinesOnTheGpu, WhoseRowsAreWorkedOut) {
  Shot s;
  s.steps = 8;
  Strand curve = curl(s.shape, 48, 45, 34, 90, 1.5);
  for (U k = 0; k < 90; ++k) {
    const double a = 2 * kPi * k / 89;
    curve.to.push_back(mix(curve.from[k], seen_at(s.shape, 48 + 30 * std::cos(a), 45 + 30 * std::sin(a), 9), .25));
  }
  curve.changes = true, curve.part = {0, .55}, curve.grows = .06;
  s.strands.push_back(curve);
  Strand between{.px = 2, .colour = {.9, .4, .2}};
  between.from = {seen_at(s.shape, 100, 20, 9), seen_at(s.shape, 140, 75, 7)};
  between.to = {seen_at(s.shape, 103, 32, 9), seen_at(s.shape, 128, 78, 8)};
  between.changes = true;
  s.strands.push_back(between);
  EXPECT_LT(against(s, "worked-out").mean, 4);
}

TEST_F(LinesOnTheGpu, WhileTheCameraGoes) {
  Shot s = crossing(false, 8);
  for (Strand& l : s.strands) l.to.clear();
  for (Panel& p : s.panels) p.goes = {};
  s.camera = {.7, .3, -.4};
  EXPECT_LT(against(s, "camera").mean, 6);
}

/// A lens that moves the picture moves the lines with it, and what hides them.
TEST_F(LinesOnTheGpu, ThroughAShiftedLens) {
  constexpr int right = 16, down = 8;
  for (const U steps : {1u, 8u}) {
    Shot s = crossing(steps > 1, steps);
    std::vector<std::uint8_t> straight, shifted;
    ASSERT_NO_FATAL_FAILURE(draw(s, straight, nullptr, steps > 1));
    s.lens = {right, down};
    ASSERT_NO_FATAL_FAILURE(draw(s, shifted, nullptr, steps > 1));
    ASSERT_EQ(straight.size(), shifted.size());
    const std::size_t each = straight.size() / (std::size_t(s.shape.width) * s.shape.height);
    int off = 0;
    double all = 0;
    std::size_t n = 0;
    for (U y = 0; y + down < s.shape.height; ++y)
      for (U x = 0; x + right < s.shape.width; ++x)
        for (std::size_t c = 0; c < 3; ++c, ++n) {
          const int by = std::abs(int(shifted[((y + down) * std::size_t(s.shape.width) + x + right) * each + c]) - int(straight[(y * std::size_t(s.shape.width) + x) * each + c]));
          off = std::max(off, by), all += by;
        }
    std::printf("through a shifted lens, %u steps   most %d  mean %.3f\n", steps, off, all / double(n));
    EXPECT_LT(all / double(n), .2) << steps;
  }
}

TEST_F(LinesOnTheGpu, OfLightInMotion) {
  Shot s;
  s.steps = 8;
  for (U k = 0; k < 3; ++k) {
    Strand l = curl(s.shape, 26 + 50 * k, 45, 20, 70, 1.5);
    const D3 go = k == 0 ? D3{1.6, .5, 0} : k == 1 ? D3{.3, .1, 0} : D3{};
    l.to = moved(l.from, [&](D3 p) { return p + go; });
    l.light = true, l.colour = {6, 2.5, .8};
    s.strands.push_back(l);
  }
  EXPECT_LT(against(s, "sparks").mean, 6);
  // Many that pass a place one after another.
  Shot crowd;
  crowd.steps = 8;
  std::mt19937 rng(5);
  std::uniform_real_distribution<double> u(0, 1);
  Strand l{.px = 1, .colour = {1.5, .9, .5}, .light = true};
  for (U k = 0; k < 160; ++k)
    for (U i = 0; i < 2; ++i) {
      const double x = 170 * u(rng) - 10, y = 100 * u(rng) - 5;
      if (i == 0) l.from.push_back(seen_at(crowd.shape, x, y, 9));
      else l.from.push_back(l.from.back() + D3{.4 * u(rng), 1.5, 0});
      l.ids.push_back(k);
    }
  l.to = moved(l.from, [](D3 p) { return p + D3{1.2, 0, 0}; });
  crowd.strands.push_back(l);
  EXPECT_LT(against(crowd, "crowd").mean, 12);
}

/// What glows about lines where no view has them. Those that rest glow as in a picture of one instant, while something else goes by; and those
/// that go glow with as much light as in eight views.
TEST_F(LinesOnTheGpu, WithAGlow) {
  enum Kinds { Both, Light, Shown };
  const auto shot = [](bool panel, double way, double bloom, Kinds kinds = Both) {
    Shot s;
    s.bloom = bloom, s.steps = panel || way != 0 ? 8 : 1;
    const auto put = [&](std::vector<D3> rows, D3 go, double px, D3 colour, bool light) {
      if (kinds != Both && light != (kinds == Light)) return;
      Strand l{.from = rows, .px = px, .colour = colour, .light = light};
      if (way != 0) l.from = moved(rows, [&](D3 p) { return p - .5 * way * go; }), l.to = moved(rows, [&](D3 p) { return p + .5 * way * go; });
      s.strands.push_back(l);
    };
    put({seen_at(s.shape, 30, 20, 9), seen_at(s.shape, 60, 35, 9)}, {1.6, 0, 0}, 1.5, {60, 25, 8}, true);
    put({seen_at(s.shape, 20, 60, 9), seen_at(s.shape, 60, 52, 9)}, {0, .2, 0}, 1, {10, 20, 60}, true);
    put({seen_at(s.shape, 100, 10, 9), seen_at(s.shape, 140, 80, 9)}, {.5, 0, 0}, 1.5, {20, 60, 20}, true);  // a part of it behind the panel
    put({seen_at(s.shape, 90, 20, 5), seen_at(s.shape, 150, 30, 5)}, {0, -.2, 0}, 2, {.9, .9, .9}, false);
    const auto stands = [&](double x0, double y0, double x1, double y1, D3 goes) {
      const D3 a = seen_at(s.shape, x0, y1, 7), b = seen_at(s.shape, x1, y1, 7), c = seen_at(s.shape, x0, y0, 7);
      s.panels.push_back({a, b - a, c - a, {.1, .1, .12}, 1, goes});
    };
    stands(112, 50, 150, 85, {});
    if (panel) stands(4, 80, 14, 88, {.3, 0, 0});
    return s;
  };
  const Shape size;
  const auto light_of = [&](const std::vector<std::uint8_t>& of, std::size_t i, int c) { return linear(of[i * (of.size() / (std::size_t(size.width) * size.height)) + std::size_t(c)] / 255.); };
  std::vector<std::uint8_t> want, got, goes, bare;
  ASSERT_NO_FATAL_FAILURE(draw(shot(false, 0, .3), want));
  ASSERT_NO_FATAL_FAILURE(draw(shot(true, 0, .3), got, nullptr, true));
  ASSERT_NO_FATAL_FAILURE(draw(shot(true, 1, .3), goes, nullptr, true));
  ASSERT_NO_FATAL_FAILURE(draw(shot(true, 1, 0), bare, nullptr, true));
  std::vector<std::uint8_t> steps, plain;  // of those that go, as eight views have them
  ASSERT_NO_FATAL_FAILURE(draw(shot(true, 1, .3), steps));
  ASSERT_NO_FATAL_FAILURE(draw(shot(true, 1, 0), plain));
  double most = 0, sum = 0, glow[2]{};
  std::size_t pixels = 0;
  for (std::size_t i = 0; i < std::size_t(size.width) * size.height; ++i) {
    const std::size_t x = i % size.width, y = i / size.width;
    double at = 0;
    for (int c = 0; c < 3; ++c) {
      at = std::max(at, 255 * std::fabs(srgb(light_of(want, i, c)) - srgb(light_of(got, i, c))));
      // Far from both, where the look bends neither.
      if (y > 40 && x > 66 && x < 96) glow[0] += light_of(steps, i, c) - light_of(plain, i, c), glow[1] += light_of(goes, i, c) - light_of(bare, i, c);
    }
    if (x < 26 && y > 72) continue;  // what goes by
    most = std::max(most, at), sum += at, ++pixels;
  }
  // Of one kind alone: the pictures of the other are none.
  for (const Kinds one : {Light, Shown}) {
    std::vector<std::uint8_t> rest, by;
    ASSERT_NO_FATAL_FAILURE(draw(shot(false, 0, .3, one), rest));
    ASSERT_NO_FATAL_FAILURE(draw(shot(true, 0, .3, one), by, nullptr, true));
    double far = 0;
    for (std::size_t i = 0; i < std::size_t(size.width) * size.height; ++i)
      if (i % size.width >= 26 || i / size.width <= 72)
        for (int c = 0; c < 3; ++c) far += 255 * std::fabs(srgb(light_of(rest, i, c)) - srgb(light_of(by, i, c)));
    EXPECT_LT(far / (3. * size.width * size.height), 1) << one;
  }
  if (const char* dir = std::getenv("PLD_LINES_PICTURES"))
    for (const auto& [what, of] : {std::pair{"rests.got", &got}, {"rests.want", &want}, {"goes.got", &goes}, {"goes.want", &steps}})
      if (std::FILE* f = std::fopen((std::string(dir) + "/glow-" + what + ".ppm").c_str(), "wb")) {
        std::fprintf(f, "P6\n%u %u\n255\n", size.width, size.height);
        for (std::size_t i = 0; i < 3 * std::size_t(size.width) * size.height; ++i) std::fputc(int((*of)[i / 3 * (of->size() / (std::size_t(size.width) * size.height)) + i % 3]), f);
        std::fclose(f);
      }
  std::printf("glow.views                   most %5.1f  mean %5.2f; of those that go, far away, %.3f of the light of eight views\n", most, sum / double(pixels), glow[1] / glow[0]);
  EXPECT_GT(glow[0], 1);
  // 0.898 on an L40S. What glows of a line that goes begins from its light as it is smeared over a pixel's way and time, of which less lies over the
  // level from which light glows than of the line's own; for the 53rd: from the light that a place sees while the line passes, for as long.
  EXPECT_NEAR(glow[1] / glow[0], 1, .12);
  EXPECT_LT(sum / double(pixels), 1);
  EXPECT_LT(most, 12);
}

Shot in_mist(U steps) {
  Shot s = crossing(true, steps);
  s.panels.resize(2);
  s.panels.push_back({seen_at(s.shape, -20, 110, 12), seen_at(s.shape, 180, 110, 12) - seen_at(s.shape, -20, 110, 12), seen_at(s.shape, -20, -20, 12) - seen_at(s.shape, -20, 110, 12), {.05, .05, .08}});
  s.mist = .09;
  for (U k = 0; k < s.strands.size(); k += 2) s.strands[k].light = false, s.strands[k].colour = {.9, .7, .2};
  return s;
}
TEST_F(LinesOnTheGpu, InMist) { EXPECT_LT(against(in_mist(1), "mist").mean, 6); }

TEST_F(LinesOnTheGpu, InMovingMist) {
  const Shot s = in_mist(8);
  auto solids = std::make_shared<Solids>();
  std::vector<std::uint8_t> picture;
  ASSERT_NO_FATAL_FAILURE(draw(s, picture, nullptr, true, solids));
  EXPECT_FALSE(solids->tiles.empty());  // two views, not a retreat to a whole picture at every step
  EXPECT_LT(against(s, "mist-motion").mean, 6);
}

/// Nothing of a frame is what lay in memory that nobody wrote: among cards and with a glow, blurred both ways, and in mist.
TEST_F(LinesOnTheGpu, ShowNothingThatNobodyWrote) {
  const gpu::Fills fills;
  PLD_GPU_OPEN(filled, fills.on(gpu::testkit::options()));
  Shot glows = among_cards(true, 8);
  glows.bloom = .3;
  const Shot mist = in_mist(1), moving = in_mist(8);
  for (const auto& [name, shot, views] : {std::tuple<const char*, const Shot*, bool>{"two views", &glows, true}, {"eight steps", &glows, false}, {"in mist", &mist, false}, {"moving in mist", &moving, true}}) {
    const gpu::FillsJudged j = fills.judge([&] {
      std::vector<std::uint8_t> out;
      draw(*shot, out, nullptr, views, nullptr, filled.get());
      if (HasFatalFailure()) throw std::runtime_error("it was not drawn");
      return std::string(out.begin(), out.end());
    });
    EXPECT_EQ(j.text(), "") << name;
    std::printf("%s, %zu slots filled three ways\n", name, j.slots);
  }
  EXPECT_TRUE(gpu::testkit::noErrors(*filled));
}

/// Scenes that nobody chose.
Shot any(U seed) {
  std::mt19937 rng(seed);
  std::uniform_real_distribution<double> u(0, 1);
  const auto in = [&](double a, double b) { return a + (b - a) * u(rng); };
  const auto chance = [&](double p) { return u(rng) < p; };
  Shot s;
  s.steps = chance(.5) ? 8 : 1;
  s.ground = chance(.3) ? D3{in(.3, .9), in(.3, .9), in(.3, .9)} : D3{in(0, .1), in(0, .1), in(0, .1)};
  const U many = 2 + U(in(0, 6));
  for (U k = 0; k < many; ++k) {
    Strand l;
    l.light = chance(.4), l.dots = chance(.2), l.closed = !l.dots && chance(.2), l.covers = !chance(.25);
    l.cap = S::LineCap(U(in(0, 2.99)));
    l.px = std::exp(in(std::log(.3), std::log(6)));
    l.colour = l.light ? D3{in(0, 8), in(0, 8), in(0, 8)} : D3{in(0, 1), in(0, 1), in(0, 1)};
    if (chance(.3)) l.opacity = in(.2, 1);
    const U rows = l.dots ? 40 : 3 + U(in(0, 60));
    const D3 mid{in(10, 150), in(10, 80), in(6, 13)}, a{in(5, 70), in(5, 40), in(0, 3)}, w{in(-6, 6), in(-6, 6), in(-6, 6)}, ph{in(0, 6), in(0, 6), in(0, 6)};
    for (U i = 0; i < rows; ++i) {
      const double t = double(i) / rows;
      l.from.push_back(seen_at(s.shape, mid[0] + a[0] * std::sin(w[0] * t + ph[0]), mid[1] + a[1] * std::sin(w[1] * t + ph[1]), mid[2] + a[2] * std::sin(w[2] * t + ph[2])));
    }
    if (s.steps > 1 && chance(.8)) {
      const D3 go{in(-1, 1), in(-1, 1), in(-1, 1)};
      const double turn = in(-.3, .3);
      l.to = moved(l.from, [&](D3 p) { return D3{std::cos(turn) * p[0] - std::sin(turn) * p[1], std::sin(turn) * p[0] + std::cos(turn) * p[1], p[2]} + go; });
      if (chance(.3)) l.blur = in(0, 1);
      if (chance(.3)) l.most_smear = in(1, 5);
    }
    if (!l.dots && chance(.3)) l.part = {in(0, .4), in(.5, 1)};
    if (chance(.3))
      for (U i = 0; i < rows; ++i) l.widths.push_back(in(.5, 1.5));
    if (chance(.3))
      for (U i = 0; i < rows; ++i) l.colours.push_back({in(0, 1), in(0, 1), in(0, 1)});
    s.strands.push_back(l);
  }
  s.panels = stage(s.shape, s.steps > 1 && chance(.5));
  if (chance(.5)) s.panels.pop_back();
  if (s.steps > 1 && chance(.3)) s.camera = {in(-.5, .5), in(-.5, .5), in(-.5, .5)};
  for (Panel& p : s.panels)
    if (p.alpha == 1 && chance(.4)) p.lit = true, p.colour = in(.5, 12) * p.colour;
  if (chance(.15)) s.mist = in(.02, .12);
  return s;
}
TEST_F(LinesOnTheGpu, OfAnyKind) {
  U from = 1, to = 12;  // PLD_LINES_MANY=<first>-<last> for others
  if (const char* many = std::getenv("PLD_LINES_MANY")) std::sscanf(many, "%u-%u", &from, &to);
  for (U seed = from; seed <= to; ++seed) EXPECT_LT(against(any(seed), "any-" + std::to_string(seed)).mean, 8) << seed;
}

}  // namespace
}  // namespace palladion::render::source::test
