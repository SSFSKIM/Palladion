#include "palladion/reference/ocio_check.h"

#include <OpenColorIO/OpenColorIO.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <sstream>
#include <stdexcept>

namespace OCIO = OCIO_NAMESPACE;

namespace palladion::reference::ocio {
namespace {

float srgb_decode(int code) {
  double v = code / 255.0;
  return float(v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4));
}

void hsv(double h, double s, double v, float out[3]) {  // h in degrees; linear components
  double c = v * s, hp = std::fmod(h, 360.0) / 60.0, x = c * (1 - std::fabs(std::fmod(hp, 2.0) - 1)), m = v - c;
  double r = 0, g = 0, b = 0;
  switch (int(hp)) {
    case 0: r = c; g = x; break;
    case 1: r = x; g = c; break;
    case 2: g = c; b = x; break;
    case 3: g = x; b = c; break;
    case 4: r = x; b = c; break;
    default: r = c; b = x; break;
  }
  out[0] = float(r + m);
  out[1] = float(g + m);
  out[2] = float(b + m);
}

OCIO::ConstConfigRcPtr load_config(const std::string& path) {
  // The optimisation level is this harness's, not the environment's.
  unsetenv(OCIO::OCIO_OPTIMIZATION_FLAGS_ENVVAR);
  return OCIO::Config::CreateFromFile(path.c_str());
}

OCIO::ConstProcessorRcPtr processor(const View& v) {
  auto cfg = load_config(v.config);
  if (!cfg->getColorSpace(v.input_space.c_str())) throw std::runtime_error("no colour space '" + v.input_space + "' in " + v.config);
  auto t = OCIO::DisplayViewTransform::Create();
  t->setSrc(v.input_space.c_str());
  t->setDisplay(v.display.c_str());
  t->setView(v.view.c_str());
  return cfg->getProcessor(t);
}

}  // namespace

std::vector<Patch> patches() {
  std::vector<Patch> p;
  auto add = [&](double r, double g, double b, const char* group) { p.push_back({{float(r), float(g), float(b)}, group}); };
  // Neutral ramp: black, then 0.18 * 2^(e/8) for e/8 from -14 to +10 stops.
  add(0, 0, 0, "grey-ramp");
  for (int e = -14 * 8; e <= 10 * 8; ++e) {
    double v = 0.18 * std::exp2(e / 8.0);
    add(v, v, v, "grey-ramp");
  }
  // Ramps along the primaries and secondaries, quarter-stop steps from -10 to +8 stops.
  const int dirs[6][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 1, 1}, {1, 0, 1}, {1, 1, 0}};
  for (const auto& d : dirs)
    for (int e = -10 * 4; e <= 8 * 4; ++e) {
      double v = 0.18 * std::exp2(e / 4.0);
      add(d[0] * v, d[1] * v, d[2] * v, "channel-ramp");
    }
  // Hue sweep: 72 hues, saturation 1 and 0.5, five exposures around mid grey.
  for (int stop : {-4, -2, 0, 2, 4})
    for (double s : {1.0, 0.5})
      for (int h = 0; h < 360; h += 5) {
        float c[3];
        hsv(h, s, 1.0, c);
        double k = 0.18 * std::exp2(stop);
        add(c[0] * k, c[1] * k, c[2] * k, "hue-sweep");
      }
  // ColorChecker Classic (X-Rite's published sRGB values, decoded to linear), at -2, 0, +2 stops.
  static const int cc[24][3] = {{115, 82, 68},   {194, 150, 130}, {98, 122, 157},  {87, 108, 67},   {133, 128, 177}, {103, 189, 170},
                                {214, 126, 44},  {80, 91, 166},   {193, 90, 99},   {94, 60, 108},   {157, 188, 64},  {224, 163, 46},
                                {56, 61, 150},   {70, 148, 73},   {175, 54, 60},   {231, 199, 31},  {187, 86, 149},  {8, 133, 161},
                                {243, 243, 242}, {200, 200, 200}, {160, 160, 160}, {122, 122, 121}, {85, 85, 85},    {52, 52, 52}};
  for (int stop : {-2, 0, 2})
    for (const auto& c : cc) {
      double k = std::exp2(stop);
      add(srgb_decode(c[0]) * k, srgb_decode(c[1]) * k, srgb_decode(c[2]) * k, "colorchecker");
    }
  // Edges: below zero, outside the gamut, far above white, near zero.
  add(-0.01, -0.01, -0.01, "edge");
  add(-0.05, 0.5, 0.5, "edge");
  add(1.5, -0.1, 0.2, "edge");
  add(0.3, 0.2, -0.05, "edge");
  add(1e-6, 1e-6, 1e-6, "edge");
  add(100, 100, 100, "edge");
  add(1000, 1000, 1000, "edge");
  add(10000, 10000, 10000, "edge");
  add(1000, 0, 0, "edge");
  add(0, 1000, 0, "edge");
  add(0, 0, 1000, "edge");
  add(16, 4, 1, "edge");
  while (p.size() % kPatchWidth) add(0, 0, 0, "pad");
  return p;
}

ImageF32 patch_image() {
  auto p = patches();
  ImageF32 img{kPatchWidth, int(p.size()) / kPatchWidth, 4, std::vector<float>(p.size() * 4)};
  for (size_t i = 0; i < p.size(); ++i) {
    for (int c = 0; c < 3; ++c) img.v[i * 4 + size_t(c)] = p[i].rgb[c];
    img.v[i * 4 + 3] = 1.f;
  }
  return img;
}

Expected expected_codes(const View& v) {
  auto proc = processor(v)->getOptimizedCPUProcessor(OCIO::BIT_DEPTH_F32, OCIO::BIT_DEPTH_F32, OCIO::OPTIMIZATION_LOSSLESS);
  ImageF32 in = patch_image();
  std::vector<float> rgb(in.pixels() * 3);
  for (size_t i = 0; i < in.pixels(); ++i)
    for (int c = 0; c < 3; ++c) rgb[i * 3 + size_t(c)] = in.v[i * 4 + size_t(c)];
  OCIO::PackedImageDesc desc(rgb.data(), in.width, in.height, 3);
  proc->apply(desc);
  Expected e{ImageU8{in.width, in.height, 3, std::vector<uint8_t>(rgb.size())}, {}};
  for (size_t i = 0; i < in.pixels(); ++i) {
    bool finite = std::isfinite(rgb[i * 3]) && std::isfinite(rgb[i * 3 + 1]) && std::isfinite(rgb[i * 3 + 2]);
    if (!finite) e.non_finite.push_back(int(i));
    for (int c = 0; c < 3; ++c) e.codes.v[i * 3 + size_t(c)] = finite ? to_code(rgb[i * 3 + size_t(c)]) : 0;
  }
  return e;
}

Comparison compare(const Expected& e, const ImageU8& cand) {
  const ImageU8& x = e.codes;
  if (cand.width != x.width || cand.height != x.height || cand.channels < 3)
    throw std::runtime_error("the candidate must be the patch image's size (" + std::to_string(x.width) + "x" +
                             std::to_string(x.height) + "), RGB or RGBA");
  Comparison r;
  size_t skip = 0;
  for (size_t i = 0; i < x.pixels(); ++i) {
    if (skip < e.non_finite.size() && size_t(e.non_finite[skip]) == i) {
      ++skip;
      continue;
    }
    if (cand.channels == 4 && cand.v[i * 4 + 3] != 255) throw std::runtime_error("the candidate is not opaque");
    int m = 0;
    for (int c = 0; c < 3; ++c) m = std::max(m, std::abs(int(x.v[i * 3 + size_t(c)]) - int(cand.v[i * size_t(cand.channels) + size_t(c)])));
    ++r.patches_compared;
    r.patches_beyond_1 += m > 1;
    if (m > r.max_abs_code) {
      r.max_abs_code = m;
      r.worst_patch = int(i);
    }
  }
  return r;
}

Provenance provenance(const View& v) {
  auto cfg = load_config(v.config);
  return {OCIO::GetVersion(), cfg->getCacheID(), processor(v)->getCacheID()};
}

std::string describe(const std::string& config) {
  auto cfg = load_config(config);
  std::ostringstream o;
  o << "config: " << config << " (" << cfg->getName() << ")\n";
  for (int d = 0; d < cfg->getNumDisplays(); ++d) {
    const char* disp = cfg->getDisplay(d);
    o << "display: " << disp << "\n";
    for (int k = 0; k < cfg->getNumViews(disp); ++k) o << "  view: " << cfg->getView(disp, k) << "\n";
  }
  for (int c = 0; c < cfg->getNumColorSpaces(); ++c) o << "colorspace: " << cfg->getColorSpaceNameByIndex(c) << "\n";
  return o.str();
}

}  // namespace palladion::reference::ocio
