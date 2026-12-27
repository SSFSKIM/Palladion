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

// What is above white bent to a peak that is white itself (the camera page, "How light above white reaches a screen").
void bend(FlatFrame& f) {
  if (std::none_of(f.rgb.begin(), f.rgb.end(), [](float v) { return v > 1.0F; })) return;
  f.bent = f.rgb;
  for (std::size_t p = 0; p < f.rgb.size(); p += 3) {
    const double most = double(std::max({f.rgb[p], f.rgb[p + 1], f.rgb[p + 2]}));
    if (!(most > 1)) continue;
    const double over = decoded(most) - 1;
    for (std::size_t q = 0; q < 3; ++q) f.bent[p + q] = float(encoded(std::min(1.0, decoded(double(f.rgb[p + q])) + 0.035 * over * std::exp(-over / 40))));
  }
}

// The mean of its instants' pictures as light.
FlatFrame mean_of(std::vector<Picture> each, int width, int height, double tolerance_codes, const std::uint8_t* only, int threads) {
  std::vector<Picture> pictures;
  int traced = 0;
  double farthest = 0;
  std::vector<int> times;
  for (Picture& p : each) {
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
    const double part = double(times[k]) / double(each.size());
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

}  // namespace

FlatFrame draw_flat(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::int64_t frame,
                    const eval::Shutter& shutter, int width, int height, double tolerance_codes, const std::uint8_t* only,
                    int threads) {
  if (const std::string fault = shutter.fault(); !fault.empty()) throw Refused(fault);
  Before b = before_the_camera(package, evaluator, frame, shutter, width, height);
  if (!b.in_world) return mean_of(std::move(b.flat), width, height, tolerance_codes, only, threads);
  OverlayOptions options;
  options.tolerance_codes = tolerance_codes;
  options.threads = threads;
  const std::size_t pixels = std::size_t(width) * std::size_t(height);
  FlatFrame out;
  out.width = width;
  out.height = height;
  out.layers = int(b.world.layers.size());
  out.traced = int(b.flat.front().traced.size());
  out.traced_departure = b.flat.front().traced_times * height * 0x1p-16;
  if (!b.flat.front().draws.empty()) options.tolerance_codes = 0.5 * tolerance_codes;  // two errors add up
  WorldImage behind = draw_layers(b.world, options, only);
  for (std::size_t p = 0; p < behind.meet.size(); ++p)
    if (behind.meet[p] != 0) std::fill_n(&behind.error[p * 3], 3, 255.0F), ++out.meet;
  out.instants = behind.moments;
  // What is flat lies on their light once a pixel; a sum is held at the brighter of white and that light.
  const OverlayImage on_it = Overlay(std::move(b.flat.front()), options).draw(Ground::Nothing, only);
  out.rgb.resize(pixels * 3);
  out.error.resize(pixels * 3);
  for (std::size_t p = 0; p < pixels; ++p) {
    const double left = 1 - on_it.rgba[p * 4 + 3];
    for (std::size_t q = 0; q < 3; ++q) {
      const double e = encoded(behind.light[p * 3 + q]);
      out.rgb[p * 3 + q] = float(std::min(on_it.rgba[p * 4 + q] + left * e, std::max(1.0, e)));
      out.error[p * 3 + q] = float(double(on_it.error[p * 4 + q]) + double(on_it.error[p * 4 + 3]) * e + left * double(behind.error[p * 3 + q]));
    }
    if (only != nullptr && only[p] == 0) std::fill_n(&out.rgb[p * 3], 3, std::numeric_limits<float>::quiet_NaN());
  }
  bend(out);
  return out;
}

FlatFrame draw_flat(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::span<const std::int64_t> instants,
                    int width, int height, double tolerance_codes, const std::uint8_t* only, int threads) {
  if (instants.empty()) throw Refused("a frame of no instant");
  std::vector<Picture> each;
  for (std::int64_t t : instants) each.push_back(picture_of(package, evaluator, evaluator.evaluate(t), width, height));
  return mean_of(std::move(each), width, height, tolerance_codes, only, threads);
}

}  // namespace palladion::reference
