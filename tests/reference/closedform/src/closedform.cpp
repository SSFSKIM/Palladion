// The closed-form fixture runner (C1 K4.b): registry, the FD10 resolve, prepare, judge, run.
#include "palladion/reference/closedform.h"

#include <OpenColorIO/OpenColorIO.h>
#include <flatbuffers/flatbuffers.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string_view>

#include "palladion/ir/light_colour.h"
#include "palladion/ir/schema.h"
#include "palladion/ir/snapshot.h"

namespace palladion::reference::closedform {

namespace S = palladion::schema;
namespace OCIO = OCIO_NAMESPACE;

// ---- registry ---------------------------------------------------------------------------

namespace {
std::vector<Fixture>& registry() {
  static std::vector<Fixture> r;
  return r;
}
}  // namespace

Registrar::Registrar(Fixture f) {
  for (const Fixture& g : registry())
    if (g.name == f.name) {
      std::fprintf(stderr, "closedform: fixture '%s' registered twice\n", f.name.c_str());
      std::abort();
    }
  registry().push_back(std::move(f));
}

const std::vector<Fixture>& fixtures() {
  static std::once_flag once;
  std::call_once(once, [] {
    std::sort(registry().begin(), registry().end(), [](const Fixture& a, const Fixture& b) { return a.name < b.name; });
  });
  return registry();
}

// ---- colour and the resolve ----------------------------------------------------------------

double srgb_encode(double x) {
  if (x < 0) return -srgb_encode(-x);
  return x <= 0.0031308 ? 12.92 * x : 1.055 * std::pow(x, 1.0 / 2.4) - 0.055;
}

double srgb_decode(double e) {
  if (e < 0) return -srgb_decode(-e);
  return e <= 0.04045 ? e / 12.92 : std::pow((e + 0.055) / 1.055, 2.4);
}

double reinhard_w4(double x) { return std::clamp(x * (1.0 + x / 16.0) / (1.0 + x), 0.0, 1.0); }

double exposure_scale(double ev100) { return 1.0 / (1.2 * std::exp2(ev100)); }

namespace {

constexpr const char* kReinhard = "test:reinhard-w4";

struct OcioView {
  const char* name;
  const char* config;
  const char* display;
  const char* view;
  const char* input;
};

// A config is a built-in's ocio:// URI or a file in this checkout, named from its root.
constexpr OcioView kOcioViews[] = {
    {"ACES 2.1", "ocio://cg-config-v5.0.0_aces-v2.1_ocio-v2.6", "sRGB - Display", "ACES 2.0 - SDR 100 nits (Rec.709)",
     "Linear Rec.709 (sRGB)"},
    // The AgX config Palladion writes (K6; C1 FD10), as the frame pipeline's build reads it.
    {"AgX", "cpp/render/frame/colour/agx.ocio", "sRGB - Display", "AgX", "Linear Rec.709 (sRGB)"},
    {"AgX film", "cpp/render/frame/colour/agx.ocio", "sRGB - Display", "AgX film", "Linear Rec.709 (sRGB)"},
};

constexpr const char* kNeutral = "Khronos PBR Neutral";
constexpr const char* kFilm = "film 2";

using M3 = std::array<std::array<double, 3>, 3>;
Rgb times(const M3& m, const Rgb& v) {
  Rgb r{};
  for (int i = 0; i < 3; ++i) r[i] = m[i][0] * v[0] + m[i][1] * v[1] + m[i][2] * v[2];
  return r;
}
M3 inverse(const M3& m) {
  const auto minor = [&](int r, int c) { const int a = (r + 1) % 3, b = (r + 2) % 3, d = (c + 1) % 3, e = (c + 2) % 3; return m[a][d] * m[b][e] - m[a][e] * m[b][d]; };
  const double det = m[0][0] * minor(0, 0) + m[0][1] * minor(0, 1) + m[0][2] * minor(0, 2);
  M3 r{};
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) r[i][j] = minor(j, i) / det;
  return r;
}

// Khronos's PBR Neutral as its specification states it, in float64: display-linear.
// `peak`: of a display that is brighter than white, in place of the 1 that stands for it there.
Rgb pbr_neutral(Rgb c, double peak = 1) {
  for (double& v : c) v = std::max(v, 0.0);
  const double x = std::min({c[0], c[1], c[2]}), f90 = 0.04, ks = 0.8 - f90, kd = 0.15;
  const double f = x <= 2 * f90 ? x - x * x / (4 * f90) : f90;
  for (double& v : c) v -= f;
  const double p = std::max({c[0], c[1], c[2]});
  if (p <= ks) return c;
  const double pn = peak - (peak - ks) * (peak - ks) / (p + peak - 2 * ks), g = 1 / (kd * (p - pn) + 1);
  for (double& v : c) v = std::clamp(v * pn / p * g + pn * (1 - g), 0.0, peak);
  return c;
}

// The look film, version 2, from its page (docs/doperpowers/specs/2026-12-25-c4-film-look.md), in its order and its names.
// `L`: over Rec. 2020's primaries, exposed. `p3`: the page's D is Display P3.
constexpr M3 kToRec2020{{{0.627403895934699, 0.3292830383778838, 0.043313065687417183}, {0.069097289358232, 0.9195403950754588, 0.011362315566309173}, {0.016391438875150224, 0.08801330787722578, 0.8955952532476239}}};
constexpr M3 kToP3{{{0.822461968714362, 0.177538031285638, 0}, {0.033194198850962, 0.966805801149038, 0}, {0.01708263072112, 0.072397440663963, 0.910519928614917}}};
constexpr M3 kInset{{{0.856627153315983, 0.0951212405381588, 0.0482516061458583}, {0.137318972929847, 0.761241990602591, 0.101439036467562}, {0.11189821299995, 0.0767994186031903, 0.811302368396859}}};
constexpr M3 kSaturation{{{1.141732, -0.128736, -0.012996}, {-0.038268, 1.051264, -0.012996}, {-0.038268, -0.128736, 1.167004}}};
constexpr M3 kOutset{{{0.899796955911611, 0.0871996192028351, 0.013003424885555}, {0.11142098895748, 0.875575586156966, 0.0130034248855548}, {0.11142098895748, 0.0871996192028349, 0.801379391839686}}};

// AgX's curve as the view `AgX` has it, and as `film` does (the page's names): to the power, from the darkest stop, and what
// 0.18 comes to with the slope there.
struct AgxCurve {
  double power, low, y0, s0;
};
constexpr AgxCurve kFilmCurve{1.2, -12.969008, 0.2148482042, 0.8424002094}, kSoftCurve{1, -12.47393, 0.2148481926, 0.7927588232};
double today(const AgxCurve& c, double x) {
  const double t = std::clamp((std::log2(x) - c.low) / 16.499999, 0.0, 1.0);
  double p = -17.86;
  for (double f : {78.01, -126.7, 92.06, -28.72, 4.361, -0.1718, 0.002857}) p = p * t + f;
  return std::pow(std::max(p, 0.0), c.power * 2.2);
}
double curve(const AgxCurve& c, double x, double P) {
  if (P == 1 || x <= 0.18) return today(c, x);
  const double n = c.s0 / (1 - c.y0 / P), z = std::pow(x, n);
  return P * z / (z + std::pow(0.18, n) * (P / c.y0 - 1));
}
double ease(double x) {
  const double u = std::clamp(x, 0.0, 1.0);
  return u * u * (3 - 2 * u);
}
}  // namespace
Rgb film2(const Rgb& L, double P, bool p3) {
  static const M3 from2020 = inverse(kToRec2020), from_p3 = inverse(kToP3), outset = inverse(kOutset);
  const auto largest = [](const Rgb& c) { return std::max({c[0], c[1], c[2]}); };
  const auto each = [](Rgb c, auto f) { for (double& v : c) v = f(v); return c; };
  const auto positive = [&](const Rgb& c) { return each(c, [](double v) { return std::max(v, 0.0); }); };
  const Rgb v = each(times(kInset, positive(L)), [&](double x) { return std::pow(curve(kFilmCurve, std::max(x, 1e-10), P), 1 / 2.2); });
  const Rgb F = each(times(from2020, each(positive(times(outset, times(kSaturation, v))), [](double w) { return std::pow(w, 2.2); })), [&](double x) { return std::clamp(x, 0.0, P); });
  const Rgb l = times(from2020, L), c = positive(l);
  const double m = std::max(largest(c), 1e-10), t = std::max(curve(kFilmCurve, m, P), largest(F)), e = 0.06 * std::max(m - 1, 0.0);
  const Rgb q = each(c, [&](double x) { return x / m; }), r = each(q, [](double x) { return std::sqrt(x); });
  const double a = 0.75 - 0.25 * ease(m - 1), h = a * ease((t - 0.12) / 0.43);
  const double hue = r[1] > r[0] && r[0] > r[2] ? 2 - (r[0] - r[2]) / (r[1] - r[2]) : (r[1] - r[2]) / std::max(r[0] - r[2], 1e-9);
  const double skin = ease((hue - 0.06) / 0.30) * ease((1.3 - hue) / 0.8) * ease(r[2] / 0.2);
  const Rgb d = p3 ? times(from_p3, positive(times(kToP3, l))) : c;
  const double y = std::max(-std::min({l[0], l[1], l[2]}), 0.0) / m;
  Rgb out{};
  for (int i = 0; i < 3; ++i) {
    const double G = t * (q[i] + (1 - q[i]) * e / (1 + e));
    out[i] = F[i] + h * (1 - skin) * (G - F[i]) + (p3 ? a * y / (y + 0.05) * t * (d[i] / m - q[i]) / (1 + e) : 0.0);
  }
  return out;
}
namespace {

// `AgX` with that curve: on a display that is brighter than white.
Rgb soft(const Rgb& L, double P) {
  static const M3 from2020 = inverse(kToRec2020), outset = inverse(kOutset);
  Rgb x = L;
  for (double& v : x) v = std::max(v, 0.0);
  x = times(kInset, x);
  for (double& v : x) v = std::pow(curve(kSoftCurve, std::max(v, 1e-10), P), 1 / 2.2);
  x = times(outset, x);
  for (double& v : x) v = std::pow(std::max(v, 0.0), 2.2);
  x = times(from2020, x);
  for (double& v : x) v = std::clamp(v, 0.0, P);
  return x;
}
constexpr double kPqPeak = 1000. / 203;

std::string config_path(const char* config) {
  if (std::string_view(config).starts_with("ocio://")) return config;
  return (std::filesystem::path(__FILE__).parent_path() / "../../../.." / config).lexically_normal().string();
}

const OcioView* find_ocio(const std::string& name) {
  for (const OcioView& v : kOcioViews)
    if (name == v.name) return &v;
  return nullptr;
}

bool on_pq(const std::string& name) { return name == "film 2 on PQ" || name == "Khronos PBR Neutral on PQ" || name == "AgX on PQ"; }

}  // namespace

bool known_view_transform(const std::string& name) { return name == kReinhard || name == kNeutral || name == kFilm || find_ocio(name) != nullptr || on_pq(name); }

ToneMap tone_map(const std::string& name, float exposure_ev100) {
  const double scale = exposure_scale(double(exposure_ev100));
  if (name == kReinhard)
    return [scale](const Rgb& L) { return Rgb{reinhard_w4(L[0] * scale), reinhard_w4(L[1] * scale), reinhard_w4(L[2] * scale)}; };
  if (name == kNeutral)
    return [scale](const Rgb& L) { return pbr_neutral({L[0] * scale, L[1] * scale, L[2] * scale}); };
  if (name == kFilm)
    return [scale](const Rgb& L) { return film2(ir::to_light(Rgb{L[0] * scale, L[1] * scale, L[2] * scale}), 1, false); };
  // The looks on PQ, up to its display's peak.
  if (on_pq(name))
    return [scale, look = name[0]](const Rgb& L) {
      const Rgb x{L[0] * scale, L[1] * scale, L[2] * scale}, light = ir::to_light(x);
      return look == 'f' ? film2(light, kPqPeak, true) : look == 'K' ? pbr_neutral(x, kPqPeak) : soft(light, kPqPeak);
    };
  const OcioView* v = find_ocio(name);
  if (!v) throw std::runtime_error("view transform '" + name + "' has no tone map in the closed-form runner");
  // As pld-ocio-check evaluates it: float32 in and out, lossless optimisation, with the
  // environment's override of the optimisation cleared.
  unsetenv(OCIO::OCIO_OPTIMIZATION_FLAGS_ENVVAR);
  OCIO::ConstConfigRcPtr config = OCIO::Config::CreateFromFile(config_path(v->config).c_str());
  auto t = OCIO::DisplayViewTransform::Create();
  t->setSrc(v->input);
  t->setDisplay(v->display);
  t->setView(v->view);
  auto cpu = config->getProcessor(t)->getOptimizedCPUProcessor(OCIO::BIT_DEPTH_F32, OCIO::BIT_DEPTH_F32,
                                                                OCIO::OPTIMIZATION_LOSSLESS);
  auto cache = std::make_shared<std::map<Rgb, Rgb>>();
  return [cpu, scale, cache](const Rgb& L) {
    auto it = cache->find(L);
    if (it != cache->end()) return it->second;
    float px[3] = {float(L[0] * scale), float(L[1] * scale), float(L[2] * scale)};
    cpu->applyRGB(px);
    Rgb out{srgb_decode(px[0]), srgb_decode(px[1]), srgb_decode(px[2])};
    cache->emplace(L, out);
    return out;
  };
}

namespace {
// Overlay states compare with an empty b_s read as zero at every sample.
bool same_state(const Overlay& x, const Overlay& y) {
  if (x.o_hat != y.o_hat || x.a != y.a) return false;
  const size_t n = std::max(x.b.size(), y.b.size());
  for (size_t i = 0; i < n; ++i)
    if ((i < x.b.size() ? x.b[i] : 0.0) != (i < y.b.size() ? y.b[i] : 0.0)) return false;
  return true;
}
}  // namespace

void Exposure::add(const Sample& s, double share) {
  const double w = 1.0 - s.a, y = 0.2126 * s.L[0] + 0.7152 * s.L[1] + 0.0722 * s.L[2];
  W += share * w;
  C += share * w * w * y;
  for (int c = 0; c < 3; ++c) O[c] += share * s.o[c], S[c] += share * w * s.L[c];
}

Rgb place_picture(const Exposure& e, const ToneMap& tm) {
  const auto view = [&](double cover) {
    Rgb L{};
    for (int c = 0; c < 3; ++c) L[c] = cover > 0 ? e.S[c] / cover : 0.0;
    return cover > 0 ? tm(L) : Rgb{};
  };
  const double y = 0.2126 * e.S[0] + 0.7152 * e.S[1] + 0.0722 * e.S[2];
  const double o = y > 0 ? std::clamp(e.C / y, 0.0, 1.0) : e.W;
  const Rgb alone = view(o), covering = view(e.W);
  Rgb r;
  for (int c = 0; c < 3; ++c) {
    const double k = e.W < 1 ? std::clamp(e.O[c] / (1 - e.W), 0.0, 1.0) : 1.0;
    r[c] = e.O[c] + (1 - k) * o * alone[c] + k * e.W * covering[c];
  }
  return r;
}

Rgb resolve(const std::vector<Step>& steps, const ToneMap& tm) {
  if (steps.empty()) throw std::invalid_argument("resolve: no steps");
  const double n = double(steps.size());
  Rgb out{};
  size_t g = 0;
  while (g < steps.size()) {
    size_t end = g + 1;
    while (end < steps.size() && same_state(steps[end].overlay, steps[g].overlay)) ++end;  // one run
    const Overlay& ov = steps[g].overlay;
    const double steps_in_run = double(end - g);
    const size_t places = steps[g].samples.size();
    if (!places) throw std::invalid_argument("resolve: a step without samples");
    if (!ov.b.empty() && ov.b.size() != places) throw std::invalid_argument("resolve: b_s count differs from samples");
    double den = 0;
    for (size_t i = 0; i < places; ++i) den += 1.0 - (ov.b.empty() ? 0.0 : ov.b[i]);
    // The backdrop: each place's own means over the run, its picture, and the mean of the places that the overlay lets through.
    Rgb B{};
    for (size_t i = 0; i < places; ++i) {
      Exposure e;
      for (size_t k = g; k < end; ++k) {
        if (steps[k].samples.size() != places) throw std::invalid_argument("resolve: steps with different numbers of samples");
        e.add(steps[k].samples[i], 1 / steps_in_run);
      }
      const Rgb r = place_picture(e, tm);
      const double q = den > 0 ? (1.0 - (ov.b.empty() ? 0.0 : ov.b[i])) / den : 1.0 / double(places);
      for (int c = 0; c < 3; ++c) B[c] += q * r[c];
    }
    for (int c = 0; c < 3; ++c) {
      double v;
      if (ov.a == 0)
        v = B[c];
      else if (ov.a == 1)
        v = srgb_decode(ov.o_hat[c]);
      else
        v = srgb_decode(ov.o_hat[c] + (1.0 - ov.a) * srgb_encode(B[c]));
      out[c] += steps_in_run / n * v;
    }
    g = end;
  }
  return out;
}

// ---- prepare and judge ---------------------------------------------------------------------

namespace {

template <class T>
const T* root(const Bytes& b) {
  flatbuffers::Verifier v(b.data(), b.size());
  if (b.empty() || !v.VerifyBuffer<T>(nullptr)) return nullptr;
  return flatbuffers::GetRoot<T>(b.data());
}

double code_of(double linear) { return 255.0 * srgb_encode(std::clamp(linear, 0.0, 1.0)); }

// The expectation's 8-bit code, rounded as an encoder rounds: the tolerance counts whole codes
// from it, as pld-compare's profiles do (127.5 is code 128).
int rounded_code(double linear) { return int(std::floor(code_of(linear) + 0.5)); }

}  // namespace

Result prepare(const Fixture& f, const Built& b) {
  Result r;
  r.name = f.name;
  r.width = b.expect.width;
  r.height = b.expect.height;
  r.tolerance_codes = b.expect.tolerance_codes;
  const S::Preset* preset = root<S::Preset>(b.preset);
  if (!preset || !preset->settings()) {
    r.error = "the preset is not a valid Preset with settings";
    return r;
  }
  const S::PresetSettings& st = *preset->settings();
  const std::string view = st.view_transform() ? st.view_transform()->str() : "";
  const std::string output = st.output_transform() ? st.output_transform()->str() : "";
  if (!known_view_transform(view)) {
    r.error = "view transform '" + view + "' has no tone map in the closed-form runner";
    return r;
  }
  if (output != "sRGB") {
    r.error = "output transform '" + output + "': the runner compares sRGB-encoded 8-bit frames only";
    return r;
  }
  if (st.shutter_steps() == 0) {
    r.error = "the preset has zero shutter steps";
    return r;
  }
  if (st.output_width() != b.expect.width || st.output_height() != b.expect.height) {
    r.error = "the expectation's size differs from the preset's output size";
    return r;
  }
  const size_t px = size_t(b.expect.width) * b.expect.height;
  if (px == 0 || b.expect.linear.size() != px || (!b.expect.entity.empty() && b.expect.entity.size() != px) ||
      (!b.expect.exact.empty() && b.expect.exact.size() != px)) {
    r.error = "the expectation's arrays do not match its size";
    return r;
  }
  if (!std::isfinite(b.expect.tolerance_codes) || b.expect.tolerance_codes < 0) {
    r.error = "the expectation's tolerance is not a finite non-negative number of codes";
    return r;
  }
  for (const Rgb& v : b.expect.linear)
    if (!std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2])) {
      r.error = "the expectation holds a value that is not finite";
      return r;
    }
  for (const auto& d : ir::validate_snapshot(std::span<const std::uint8_t>(b.snapshot), st.shutter_steps()).items())
    r.snapshot_diagnostics.push_back(d.message);
  if (!r.snapshot_diagnostics.empty()) {
    r.error = "the snapshot fails validate_snapshot";
    return r;
  }
  for (const auto& [h, bytes] : b.resources)
    if (ir::blake3(bytes) != h) {
      r.error = "resource " + h.hex() + "'s bytes do not match its hash";
      return r;
    }
  const S::FrameSnapshot* snap = flatbuffers::GetRoot<S::FrameSnapshot>(b.snapshot.data());
  if (const auto* draws = snap->tier1()->draws())
    for (const S::Tier1Draw* d : *draws)
      if (const S::MeshGeometry* m = d->geometry_as_MeshGeometry()) {
        ir::Hash h;
        std::memcpy(h.bytes.data(), m->mesh()->bytes()->data(), 32);
        auto it = b.resources.find(h);
        if (it == b.resources.end() || !root<S::MeshData>(it->second)) {
          r.error = "mesh " + h.hex() + " is not among the resources as a MeshData";
          return r;
        }
      }
  return r;
}

Result judge(Result r, const Expectation& e, const Rendered& out) {
  if (!r.error.empty()) return r;
  if (out.width != e.width || out.height != e.height || out.rgba8.size() != size_t(e.width) * e.height * 4) {
    r.error = "the rendered frame is " + std::to_string(out.width) + "x" + std::to_string(out.height) + " with " +
              std::to_string(out.rgba8.size()) + " bytes, not " + std::to_string(e.width) + "x" + std::to_string(e.height) + " RGBA8";
    return r;
  }
  std::map<std::array<double, 3>, std::uint64_t> values;
  auto keep_worst = [&](const WorstPixel& w) {
    if (r.worst.size() == 16 && std::abs(w.got - w.expected) <= std::abs(r.worst.back().got - r.worst.back().expected)) return;
    if (r.worst.size() == 16) r.worst.pop_back();
    auto at = std::upper_bound(r.worst.begin(), r.worst.end(), w, [](const WorstPixel& a, const WorstPixel& b) {
      return std::abs(a.got - a.expected) > std::abs(b.got - b.expected);
    });
    r.worst.insert(at, w);
  };
  for (std::uint32_t y = 0; y < e.height; ++y)
    for (std::uint32_t x = 0; x < e.width; ++x) {
      const size_t i = size_t(y) * e.width + x;
      std::array<double, 3> code{};
      bool beyond = false;
      for (int c = 0; c < 3; ++c) {
        code[c] = code_of(e.linear[i][c]);
        const int want = rounded_code(e.linear[i][c]);
        const int got = out.rgba8[i * 4 + size_t(c)];
        const double d = std::abs(got - want);
        r.max_code_diff = std::max(r.max_code_diff, d);
        if (d > (!e.exact.empty() && e.exact[i] ? 0 : e.tolerance_codes)) beyond = true;
        if (d > 0) keep_worst({x, y, c, code[c], want, got});
      }
      if (beyond) ++r.pixels_beyond_tolerance;
      auto it = values.find(code);
      if (it != values.end())
        ++it->second;
      else if (values.size() < 16)
        values.emplace(code, 1);
    }
  for (const auto& [code, count] : values) r.expected_values.push_back({Rgb{code[0], code[1], code[2]}, count});
  if (!e.entity.empty()) {
    if (!out.entity || out.entity->size() != e.entity.size()) {
      r.entity_missing = true;
    } else {
      for (size_t i = 0; i < e.entity.size(); ++i)
        if (e.entity[i] != kAnyEntity) {
          ++r.entity_checked;
          if ((*out.entity)[i] != e.entity[i]) ++r.entity_mismatches;
        }
    }
  }
  r.pass = r.pixels_beyond_tolerance == 0 && r.entity_mismatches == 0 && !r.entity_missing;
  return r;
}

std::vector<Result> run(const RenderFn& render, const std::vector<std::string>& filter) {
  std::vector<Result> out;
  for (const std::string& n : filter) {
    bool found = false;
    for (const Fixture& f : fixtures()) found = found || f.name == n;
    if (!found) {
      Result r;
      r.name = n;
      r.error = "no fixture of this name is linked into this binary";
      out.push_back(std::move(r));
    }
  }
  for (const Fixture& f : fixtures()) {
    if (!filter.empty() && std::find(filter.begin(), filter.end(), f.name) == filter.end()) continue;
    Built b;
    try {
      b = f.build();
    } catch (const std::exception& ex) {
      Result r;
      r.name = f.name;
      r.error = std::string("build failed: ") + ex.what();
      out.push_back(std::move(r));
      continue;
    }
    Result r = prepare(f, b);
    if (!r.error.empty()) {
      out.push_back(std::move(r));
      continue;
    }
    try {
      Rendered frame = render(RenderInput{f.name, b.snapshot, b.preset, b.resources});
      out.push_back(judge(std::move(r), b.expect, frame));
    } catch (const std::exception& ex) {
      r.error = std::string("render failed: ") + ex.what();
      out.push_back(std::move(r));
    }
  }
  return out;
}

}  // namespace palladion::reference::closedform
