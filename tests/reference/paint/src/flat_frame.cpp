#include "palladion/reference/flat_frame.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "palladion/reference/overlay.h"
#include "palladion/reference/scene_picture.h"

namespace palladion::reference {
namespace {

double decoded(double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }
double encoded(double v) { return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055; }
double slope(double v) { return v <= 0.04045 ? 1 / 12.92 : 2.4 / 1.055 * std::pow((v + 0.055) / 1.055, 1.4); }  // of decoded

}  // namespace

FlatFrame draw_flat(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::int64_t frame,
                    const eval::Shutter& shutter, int width, int height, double tolerance_codes, const std::uint8_t* only,
                    int threads) {
  if (const std::string fault = shutter.fault(); !fault.empty()) throw Refused(fault);
  return draw_flat(package, evaluator, evaluator.step_times(frame, shutter), width, height, tolerance_codes, only, threads);
}

FlatFrame draw_flat(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::span<const std::int64_t> instants,
                    int width, int height, double tolerance_codes, const std::uint8_t* only, int threads) {
  if (instants.empty()) throw Refused("a frame of no instant");
  std::vector<Picture> pictures;
  int traced = 0;
  double farthest = 0;
  std::vector<int> times;
  for (std::int64_t t : instants) {
    Picture p = picture_of(package, evaluator, evaluator.evaluate(t), width, height);
    traced = std::max(traced, int(p.traced.size()));
    farthest = std::max(farthest, p.traced_times);
    const auto same = std::find(pictures.begin(), pictures.end(), p);
    if (same != pictures.end()) {
      ++times[std::size_t(same - pictures.begin())];
    } else {
      pictures.push_back(std::move(p));
      times.push_back(1);
    }
  }
  const std::size_t pixels = std::size_t(width) * std::size_t(height);
  FlatFrame out;
  out.width = width;
  out.height = height;
  out.instants = int(pictures.size());
  out.traced = traced;
  out.traced_departure = farthest * height * 0x1p-16;
  std::vector<double> light(pixels * 3, 0), off(pixels * 3, 0);
  OverlayOptions options;
  options.tolerance_codes = tolerance_codes;
  options.threads = threads;
  for (std::size_t k = 0; k < pictures.size(); ++k) {
    const OverlayImage image = Overlay(std::move(pictures[k]), options).draw(Ground::Background, only);
    if (times.size() == 1) {
      out.rgb.resize(pixels * 3);
      out.error.resize(pixels * 3);
    }
    const double part = double(times[k]) / double(instants.size());
    for (std::size_t p = 0; p < pixels; ++p)
      for (std::size_t q = 0; q < 3; ++q) {
        const double v = image.rgba[p * 4 + q], e = double(image.error[p * 4 + q]);
        if (times.size() == 1) {  // one picture is itself: nothing decodes and encodes it
          out.rgb[p * 3 + q] = float(v);
          out.error[p * 3 + q] = float(e);
        } else {
          light[p * 3 + q] += part * decoded(v);
          off[p * 3 + q] += part * e * slope(v);
        }
      }
  }
  if (times.size() > 1) {
    out.rgb.resize(pixels * 3);
    out.error.resize(pixels * 3);
    for (std::size_t p = 0; p < pixels * 3; ++p) {
      const double v = encoded(light[p]);
      out.rgb[p] = float(v);
      out.error[p] = float(off[p] / slope(v));
    }
  }
  if (only != nullptr)
    for (std::size_t p = 0; p < pixels; ++p)
      if (only[p] == 0) std::fill_n(&out.rgb[p * 3], 3, std::numeric_limits<float>::quiet_NaN());
  return out;
}

}  // namespace palladion::reference
