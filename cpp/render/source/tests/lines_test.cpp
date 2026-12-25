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
#include <functional>
#include <numbers>
#include <random>
#include <string>
#include <thread>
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
constexpr double kEye = 9, kFov = .9;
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
  double most_smear = 0, blur = 1;
  std::vector<double> ids = {}, widths = {}, along = {};
  std::vector<D3> colours = {};  // of each row, linear, times `colour`
};
/// A flat parallelogram.
struct Panel {
  D3 at, u, v;
  D3 colour;
  double alpha = 1;
  D3 goes{};  // over the shutter
};
struct Shot {
  std::vector<Strand> strands;
  std::vector<Panel> panels = {};
  D3 ground{.02, .03, .05};
  Shape shape = {};
  U steps = 1;
};

struct Drawing : eval::test::Rows {
  explicit Drawing(const Shot& s) {
    t().root = frames(4);
    pkg->composition->frame_size = std::make_unique<S::Vec2>(8.0 * s.shape.width / s.shape.height, 8.0);
    pkg->composition->background = std::make_unique<S::Vec3>(srgb(s.ground[0]), srgb(s.ground[1]), srgb(s.ground[2]));
    const U cam = camera();
    base(cam, P::Translation, constant({0, 0, kEye}));
    base(cam, P::VerticalFov, constant({kFov}));
    for (const Panel& p : s.panels) {
      const U n = mesh(0);
      const D3 b = p.at + p.u, c = b + p.v, d = p.at + p.v;
      resources.back() = eval::test::mesh_data({p.at[0], p.at[1], p.at[2], b[0], b[1], b[2], c[0], c[1], c[2], d[0], d[1], d[2]}, {0, 1, 2, 0, 2, 3});
      pkg->composition->nodes[n]->domain = S::RadiometricDomain::DisplayReferred;
      base(n, P::BaseColor, constant({p.colour[0], p.colour[1], p.colour[2]}));
      if (p.alpha < 1) base(n, P::Opacity, constant({p.alpha}));
      if (p.goes != D3{}) tween_linear(n, p.goes);
    }
    for (const Strand& l : s.strands) strand(s, l);
  }
  void tween_linear(U n, D3 goes) { tween(n, P::Translation, frames(1), constant({0, 0, 0}), constant({goes[0], goes[1], goes[2]})); }
  void strand(const Shot& s, const Strand& l) {
    const U rows = U(l.from.size()), t = table(rows);
    of(t).sample_step = frame;
    column(t, "at", Kind::Place, 3, S::ColumnSource::Sampled);
    for (const auto* v : {&l.from, l.to.empty() ? &l.from : &l.to}) {
      std::vector<double> flat;
      for (const D3& x : *v) flat.insert(flat.end(), x.begin(), x.end());
      samples(t, {flat});
    }
    const auto singles = [](const std::vector<double>& v) { return std::vector<float>(v.begin(), v.end()); };
    const auto next = [&] { return U(of(t).columns.size()); };
    const U line = lines(t, 0);
    S::LinesT& k = of_lines(line);
    if (!l.ids.empty()) k.line = next(), constants(t, "id", Kind::Whole, 1, singles(l.ids));
    if (!l.widths.empty()) k.width = next(), constants(t, "w", Kind::Number, 1, singles(l.widths));
    if (!l.along.empty()) k.along = next(), constants(t, "s", Kind::Number, 1, singles(l.along));
    if (!l.colours.empty()) {
      std::vector<float> flat;
      for (const D3& c : l.colours)
        for (const double x : c) flat.push_back(float(x));
      k.color = next(), constants(t, "c", Kind::Light, 3, flat);
    }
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
    if (l.part[1] < 1) base(line, P::TrimEnd, constant({l.part[1]}));
    if (l.blur < 1) base(line, P::MotionBlur, constant({l.blur}));
  }
};

// ---- the same on the processor
/// Light as it is developed: the film look (shaders/view3d/developed.slang), by its formula.
D3 film(D3 c) {
  static const double in[9] = {0.544814746, 0.373787398, 0.0813978551, 0.140416948, 0.754137555, 0.105445497, 0.0888104196, 0.178871756, 0.732317824};
  static const double out[9] = {1.29171069, -0.259251839, -0.0324588477, -0.205037121, 1.23749597, -0.0324588477, -0.205037121, -0.259251839, 1.46428896};
  static const double back[9] = {1.660491, -0.587641139, -0.0728498633, -0.124550475, 1.1328999, -0.0083494226, -0.0181507634, -0.100578898, 1.11872966};
  const auto by = [](const double* m, D3 v) { return D3{dot({m[0], m[1], m[2]}, v), dot({m[3], m[4], m[5]}, v), dot({m[6], m[7], m[8]}, v)}; };
  D3 a = by(in, {std::max(c[0], 0.), std::max(c[1], 0.), std::max(c[2], 0.)});
  for (double& v : a) {
    const double x = std::clamp((std::log2(std::max(v, 1e-10)) + 12.969008) / 16.499999, 0., 1.);
    double p = 0;
    for (const double k : {-17.86, 78.01, -126.7, 92.06, -28.72, 4.361, -0.1718, 0.002857}) p = p * x + k;
    v = std::pow(std::max(p, 0.), 1.2);
  }
  a = by(out, a);
  for (double& v : a) v = std::pow(std::max(v, 0.), 2.2);
  a = by(back, a);
  for (double& v : a) v = std::clamp(v, 0., 1.);
  return a;
}
struct Point {
  D3 at;     // px, px, and how far away
  double w;  // px
};
/// A straight piece between two rows, or a dot, in its line.
struct Piece {
  U strand, a, b, line;
  double la = 0, lb = 0;  // how far along its line, of 1, for the part that is there
};
std::vector<Piece> pieces_of(const Shot& s) {
  std::vector<Piece> out;
  U line = 0;
  for (U k = 0; k < s.strands.size(); ++k) {
    const Strand& l = s.strands[k];
    const U n = U(l.from.size());
    for (U first = 0; first < n;) {
      U last = first;
      while (last + 1 < n && !l.dots && (l.ids.empty() || l.ids[last + 1] == l.ids[first])) ++last;
      const double all = std::max(last - first + (l.closed ? 1 : 0), 1u);
      const auto along = [&](U i) { return l.along.empty() ? (i - first) / all : l.along[i]; };
      for (U i = first; i < last; ++i) out.push_back({k, i, i + 1, line, along(i), along(i + 1)});
      if (first == last) out.push_back({k, first, first, line, 0, 1});
      else if (l.closed) out.push_back({k, last, first, line, along(last), 1});
      first = last + 1, ++line;
    }
  }
  return out;
}
constexpr U kPlaces = 100;
/// Display-linear, as each pixel's places see it: all of them a pixel's area, not its four samples.
std::vector<D3> exact(const Shot& s, double exposure, U instants) {
  const U W = s.shape.width, H = s.shape.height;
  const double f = H / 2. / std::tan(kFov / 2);
  const auto pieces = pieces_of(s);
  struct Now {
    std::vector<std::vector<Point>> rows;
    std::vector<D3> shift;
  };
  std::vector<Now> now(instants);
  for (U k = 0; k < instants; ++k) {
    const double t = s.steps == 1 ? 0 : (k + .5) / instants;
    for (const Strand& l : s.strands) {
      auto& rows = now[k].rows.emplace_back();
      for (U i = 0; i < l.from.size(); ++i) {
        const D3 p = l.to.empty() ? l.from[i] : mix(l.from[i], l.to[i], .5 + l.blur * (t - .5));
        const double z = kEye - p[2], q = std::max(z, 1e-3), w = l.px * (l.widths.empty() ? 1 : l.widths[i]);
        rows.push_back({{W / 2. + f * p[0] / q, H / 2. - f * p[1] / q, z}, l.thick ? w * f / q : w});
      }
    }
    for (const Panel& p : s.panels) now[k].shift.push_back(t * p.goes);
  }
  std::vector<D2> places(kPlaces);
  for (U k = 0; k < kPlaces; ++k) places[k] = {std::fmod(.5 + k * .7548776662466927, 1.), std::fmod(.5 + k * .5698402909980532, 1.)};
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
    };
    constexpr U kPanel = 1u << 30;
    std::vector<Hit> hits, all;
    std::vector<std::vector<U>> mine(instants);
    for (U k = 0; k < instants; ++k)
      for (U j = 0; j < pieces.size(); ++j) {
        const auto &a = now[k].rows[pieces[j].strand][pieces[j].a], &b = now[k].rows[pieces[j].strand][pieces[j].b];
        const double r = std::max({a.w, b.w, 1.}) * .75;
        if (a.at[2] < .1 && b.at[2] < .1) continue;
        if (std::min(a.at[2], b.at[2]) < .1 || (std::min(a.at[1], b.at[1]) - r < y + 1 && std::max(a.at[1], b.at[1]) + r > y)) mine[k].push_back(j);
      }
    for (U x = 0; x < W; ++x) {
      D3 sum{};
      for (const D2& place : places) {
        const double X = x + place[0], Y = y + place[1];
        const D3 ray{(X - W / 2.) / f, -(Y - H / 2.) / f, -1};
        D3 shown{}, light{}, open{1, 1, 1};
        double cover = 0;  // of light
        for (U k = 0; k < instants; ++k) {
          hits.clear();
          for (const U j : mine[k]) {
            const Piece& p = pieces[j];
            const Strand& l = s.strands[p.strand];
            const Point &a = now[k].rows[p.strand][p.a], &b = now[k].rows[p.strand][p.b];
            const D2 d{b.at[0] - a.at[0], b.at[1] - a.at[1]}, e{X - a.at[0], Y - a.at[1]};
            const double q = d[0] * d[0] + d[1] * d[1], raw = q > 1e-12 ? (e[0] * d[0] + e[1] * d[1]) / q : 0;
            // Which part of the piece is there.
            const double lo = p.a == p.b ? 0 : std::clamp((l.part[0] - p.la) / (p.lb - p.la), 0., 1.), hi = p.a == p.b ? 1 : std::clamp((l.part[1] - p.la) / (p.lb - p.la), 0., 1.);
            if (hi <= lo) continue;
            const double u = std::clamp(raw, lo, hi), w = a.w + (b.w - a.w) * u, wide = std::max(w, 1.);
            const bool begins = !l.closed && lo > 0 || (p.a == p.b) || (!l.closed && lo == 0 && l.part[0] <= p.la && (p.a == 0 || (j > 0 && pieces[j - 1].line != p.line)));
            const bool ends = !l.closed && hi < 1 || (p.a == p.b) || (!l.closed && (j + 1 == pieces.size() || pieces[j + 1].line != p.line));
            double ex = e[0] - u * d[0], ey = e[1] - u * d[1];
            if (l.cap != S::LineCap::Round && p.a != p.b && raw != u && (raw < lo ? begins : ends)) {
              const double len = std::sqrt(q), past = std::fabs(raw - u) * len;
              if (past > (l.cap == S::LineCap::Butt ? 0 : wide / 2)) continue;
              ex -= (raw - u) * d[0], ey -= (raw - u) * d[1];
            }
            if (ex * ex + ey * ey > wide * wide / 4) continue;
            const double z = 1 / ((1 - u) / a.at[2] + u / b.at[2]);
            const D3 ca = l.colours.empty() ? D3{1, 1, 1} : l.colours[p.a], cb = l.colours.empty() ? D3{1, 1, 1} : l.colours[p.b];
            D3 c = mix(ca, cb, u);
            for (int i = 0; i < 3; ++i) c[i] *= l.colour[i] * (l.light ? exposure : 1);
            const auto it = std::ranges::find(hits, p.line, &Hit::line);
            const bool dot_ = p.a == p.b;
            const Hit h{z - .5 * w * z / f, p.line, &l, c, l.opacity * (w / wide) * (dot_ ? w / wide : 1)};
            if (it == hits.end()) hits.push_back(h);
            else if (z < it->z) *it = h;
          }
          for (U i = 0; i < s.panels.size(); ++i) {
            const Panel& p = s.panels[i];
            const D3 at = p.at + now[k].shift[i] - D3{0, 0, kEye}, n = cross(p.u, p.v);
            const double z = dot(at, n) / dot(ray, n);
            if (!(z > .1)) continue;
            const D3 in = z * ray - at;
            const double u = dot(cross(in, p.v), n) / dot(n, n), v = dot(cross(p.u, in), n) / dot(n, n);
            if (u >= 0 && u <= 1 && v >= 0 && v <= 1) hits.push_back({z, kPanel + i, nullptr, p.colour, p.alpha});
          }
          std::ranges::sort(hits, {}, &Hit::z);
          double left = 1;
          for (const Hit& h : hits) {
            const bool adds = h.of && !h.of->covers;
            if (h.of && h.of->light) light = light + (left * h.a / instants) * h.c, cover += adds ? 0 : left * h.a / instants;
            else if (adds)
              for (int i = 0; i < 3; ++i) open[i] *= 1 - std::min(1., left * h.a * h.c[i] / instants);
            else shown = shown + (left * h.a / instants) * h.c;
            if (!adds) left *= 1 - h.a;
          }
          shown = shown + (left / instants) * s.ground;
        }
        // Light over what is shown, by how bright that is (root I4).
        const D3 black = film(light), white = cover > 1e-9 ? film((1 / cover) * light) : D3{};
        for (int i = 0; i < 3; ++i) {
          const double k = std::clamp(shown[i] / std::max(1 - cover, 1e-9), 0., 1.);
          sum[i] += (1 - (1 - (shown[i] + (1 - k) * black[i] + k * cover * white[i])) * open[i]) / kPlaces;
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

class LinesOnTheGpu : public ::testing::Test {
 protected:
  static void SetUpTestSuite() { device = gpu::testkit::open().release(); }
  static void TearDownTestSuite() { delete std::exchange(device, nullptr); }
  void SetUp() override {
    if (!device) GTEST_SKIP() << "no device";
    if (device->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "drawn on Vulkan alone so far";
  }

  /// The first frame, in RGB of 8 bits.
  static void draw(const Shot& s, std::vector<std::uint8_t>& out, double* exposure = nullptr) {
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
    const auto workers = std::make_shared<SceneWorkers>(scene);
    Parts parts;
    parts.rays = device->facts().rays.enabled;
    auto registry = make_registry(device->deviceClass(), parts);
    registry = add_rows(*registry, workers->brought.rows);
    const auto preset = make_preset("preview", *registry, *device, [&](S::PresetT& p) {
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
    const auto source = std::make_shared<PackageSource>(workers, frames, registry, preset, engine.residents());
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
    ASSERT_TRUE(engine.wait(1, 1200s) && engine.settle(60s)) << "the job did not end";
    for (const gpu::Incident& i : device->errors(errors).incidents) ADD_FAILURE() << i.codeName << ": " << i.text;
    ASSERT_EQ(engine.failure(1), loop::Failure::None) << engine.failureText(1);
    ASSERT_EQ(out.size() % (std::size_t(s.shape.width) * s.shape.height), 0u);
  }

  /// Draws it, and with PLD_LINES_PICTURES=<directory> leaves both pictures there.
  static Off against(const Shot& s, const std::string& name, U instants = 64) {
    Off o;
    std::vector<std::uint8_t> got;
    double exposure = 1;
    draw(s, got, &exposure);
    if (::testing::Test::HasFatalFailure()) return o;
    const U channels = U(got.size() / (std::size_t(s.shape.width) * s.shape.height));
    const auto want = exact(s, exposure, s.steps == 1 ? 1 : instants);
    Shot bare = s;
    bare.strands.clear();
    const auto without = exact(bare, exposure, s.steps == 1 ? 1 : 8);
    std::vector<std::uint8_t> a, b;
    double sum = 0, light = 0, off = 0;
    for (std::size_t i = 0; i < want.size(); ++i) {
      double most = 0, touched = 0;
      for (int c = 0; c < 3; ++c) {
        const double w = 255 * srgb(std::clamp(want[i][c], 0., 1.)), g = got[i * channels + c];
        most = std::max(most, std::fabs(w - g)), touched = std::max(touched, std::fabs(w - 255 * srgb(std::clamp(without[i][c], 0., 1.))));
        if (touched > 1) light += std::fabs(want[i][c] - without[i][c]);
        off += linear(g / 255) - want[i][c];
        a.push_back(std::uint8_t(g)), b.push_back(std::uint8_t(std::lround(w)));
      }
      if (touched > 1 || most > 4) sum += most, ++o.pixels, o.most = std::max(o.most, most), o.bad += most > 8;
    }
    o.mean = sum / double(std::max<std::size_t>(o.pixels, 1)), o.light = off / std::max(light, 1e-9);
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
  EXPECT_LT(o.most, 24);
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
TEST_F(LinesOnTheGpu, OfLight) {
  EXPECT_LT(against(crossing(true, 1), "light").mean, 6);
  Shot bright = crossing(true, 1);
  bright.ground = {.8, .85, .9}, bright.panels.clear();
  EXPECT_LT(against(bright, "light-bright").mean, 6);
  Shot adds = crossing(true, 1);
  for (Strand& l : adds.strands) l.covers = false;
  EXPECT_LT(against(adds, "light-adds").mean, 6);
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

}  // namespace
}  // namespace palladion::render::source::test
