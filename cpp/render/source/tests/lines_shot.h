// A scene of lines in space, as an author's is built, and its first frame off a device: for lines_test.cpp and lines_glow_test.cpp.
#pragma once
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <functional>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

#include "palladion/daemon/jobs/build.h"
#include "palladion/gpu/testkit.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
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
inline std::vector<D3> moved(std::vector<D3> v, const std::function<D3(D3)>& f) {
  for (D3& x : v) x = f(x);
  return v;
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
  S::LineGlow glow = S::LineGlow::None;  // light round it,
  double spreads = 0, bright = 1;        // how far, as `px` is counted, and how bright
  D3 glow_colour{1, 1, 1};               // linear, where it is Stated
};
/// Where a Copies puts what it copies: turned about z, as large, and there.
struct Copy {
  D3 at;
  double turn = 0, size = 1;
};
/// A ball, shown in one colour.
struct Ball {
  D3 at;
  double r = 1;
  D3 colour;
  D3 goes{};  // over the shutter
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
  std::vector<Ball> balls = {};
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
    for (const Ball& of : s.balls) {
      const U n = mesh(0);
      constexpr U around = 96, up = 48;
      std::vector<double> at;
      std::vector<U> faces;
      for (U j = 0; j <= up; ++j)
        for (U i = 0; i < around; ++i) {
          const double a = 2 * kPi * i / around, e = kPi * j / up - kPi / 2;
          for (const double x : {of.at[0] + of.r * std::cos(e) * std::cos(a), of.at[1] + of.r * std::cos(e) * std::sin(a), of.at[2] + of.r * std::sin(e)}) at.push_back(x);
          if (j < up)
            for (const U k : {j * around + i, j * around + (i + 1) % around, (j + 1) * around + (i + 1) % around, j * around + i, (j + 1) * around + (i + 1) % around, (j + 1) * around + i}) faces.push_back(k);
        }
      resources.back() = eval::test::mesh_data(at, faces);
      pkg->composition->nodes[n]->domain = S::RadiometricDomain::DisplayReferred;
      base(n, P::BaseColor, constant({of.colour[0], of.colour[1], of.colour[2]}));
      if (of.goes != D3{}) tween_linear(n, of.goes);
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
    if (l.glow != S::LineGlow::None) {
      k.glow = l.glow;
      base(line, P::GlowSize, constant({l.thick ? l.spreads : l.spreads * 8 / s.shape.height})), base(line, P::GlowStrength, constant({l.bright}));
      const D3 c = l.light ? l.glow_colour : D3{srgb(l.glow_colour[0]), srgb(l.glow_colour[1]), srgb(l.glow_colour[2])};
      if (l.glow == S::LineGlow::Stated) base(line, P::GlowColor, constant({c[0], c[1], c[2]}));
    }
  }
};

/// Light as it is developed: the film look (docs/doperpowers/specs/2026-12-25-c4-film-look.md), by its formula, of light over
/// sRGB's primaries.
inline D3 film(D3 light) {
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

/// How a shot is drawn. `views`: a shutter looked up in few views of the solid things, as a film's is; else each step drawn.
struct Ways {
  bool views = false;
  double* exposure = nullptr;  // to: what a light of 1 is developed as
  std::function<std::shared_ptr<const graph::RegistrySnapshot>(const graph::RegistrySnapshot&)> registry = {};
  std::function<void(S::PresetT&)> preset = {};
};
/// Its first frame, in RGB of 8 bits; without a device none.
inline void drawn(const Shot& s, gpu::Device* device, std::vector<std::uint8_t>& out, const Ways& with) {
  out.assign(std::size_t(3) * s.shape.width * s.shape.height, 0);
  Drawing drawing(s);
  ir::Diagnostics d;
  std::shared_ptr<const scene::OpenedScene> scene;
  if (auto package = daemon::jobs::build_package(drawing.wire(), d)) scene = scene::OpenedScene::open(std::move(package->file), d);
  ASSERT_TRUE(scene) << eval::test::messages(d);
  if (with.exposure) {
    scene::Worker w(scene);
    const auto desc = w.describe(0, {s.steps, 360}, d);
    ASSERT_TRUE(desc) << eval::test::messages(d);
    *with.exposure = 1 / (1.2 * std::exp2(double(desc->view->exposure_ev100)));
  }
  if (!device) return;
  const auto workers = std::make_shared<SceneWorkers>(scene);
  Parts parts;
  parts.rays = device->facts().rays.enabled, parts.two_views = with.views, parts.lit = parts.lit || with.views;
  if (std::ranges::any_of(s.panels, &Panel::card)) parts.overlay = "coverage2d";  // who reads cards as pictures
  auto registry = make_registry(device->deviceClass(), parts);
  if (workers->brought.rows) registry = add_rows(*registry, workers->brought.rows);
  if (workers->brought.finish) registry = add_finish(*registry);
  if (with.registry) registry = with.registry(*registry);
  const auto preset = make_preset("preview", *registry, *device, [&](S::PresetT& p) {
    if (with.preset) with.preset(p);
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
  const auto source = std::make_shared<PackageSource>(workers, frames, registry, preset, engine.residents(), graph::TodayRoots{{graph::OutputKind::Rgba8}, false, false, with.views});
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

}  // namespace
}  // namespace palladion::render::source::test
