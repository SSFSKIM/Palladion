#include "palladion/reference/flat_frame.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "palladion/reference/overlay.h"
#include "palladion/reference/scene_picture.h"
#include "standing.h"

namespace palladion::reference {
namespace {

double decoded(double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }
double encoded(double v) { return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055; }
double slope(double v) { return v <= 0.04045 ? 1 / 12.92 : 2.4 / 1.055 * std::pow((v + 0.055) / 1.055, 1.4); }  // of decoded

// What is above white bent to a peak that is white itself (docs/doperpowers/specs/2026-12-26-c4-finish.md, 6, with P = 1).
void bend(FlatFrame& f) {
  if (std::none_of(f.rgb.begin(), f.rgb.end(), [](float v) { return v > 1.0F; })) return;
  f.bent = f.rgb;
  for (std::size_t p = 0; p < f.rgb.size(); p += 3) {
    const double most = double(std::max({f.rgb[p], f.rgb[p + 1], f.rgb[p + 2]}));
    if (!(most > 1)) continue;
    const double m = decoded(most), over = m - 1, held = 0.5 * std::exp(-over / 3);
    for (std::size_t q = 0; q < 3; ++q) {
      const double u = std::max(0.0, decoded(double(f.rgb[p + q])));
      const double each = std::min(1.0, u + 0.035 * over * std::exp(-over / 40)), kept = 1 - (1 - u / m) * std::exp(-0.35 * over);
      f.bent[p + q] = float(encoded((1 - held) * each + held * kept));
    }
  }
}

// The pictures of a frame's instants, each that is another once, and how often it is there.
struct Instants {
  std::vector<Picture> pictures;
  std::vector<int> times;
  int traced = 0;
  double farthest = 0;
  explicit Instants(std::vector<Picture> each) {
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
  }
};

// The mean of its instants' pictures as light.
FlatFrame mean_of(std::vector<Picture> each, int width, int height, double tolerance_codes, const std::uint8_t* only, int threads) {
  const std::size_t all = each.size();
  auto [pictures, times, traced, farthest] = Instants(std::move(each));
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
    const double part = double(times[k]) / double(all);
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

// A picture for a finish, and at each instant what is fixed to the frame over it.
BeforeFinish before_finish(std::vector<Picture> each, std::vector<Picture> over, int width, int height, const UnderFinish& finish, double tolerance_codes, const std::uint8_t* only, int threads) {
  const double e = finish.exposure;
  const std::size_t pixels = std::size_t(width) * std::size_t(height), all = each.size();
  auto [pictures, times, traced, farthest] = Instants(std::move(each));
  BeforeFinish out;
  out.width = width, out.height = height;
  out.instants = int(pictures.size());
  out.traced = traced, out.traced_departure = farthest * height * 0x1p-16;
  out.light.assign(pixels * 3, 0), out.error.assign(pixels * 3, 0);
  out.given.resize(finish.gives.size());
  OverlayOptions options;
  options.tolerance_codes = tolerance_codes / std::max(1.0, std::pow(e, 1 / 2.4));  // what the exposure makes of a code
  options.threads = threads;
  for (std::size_t k = 0; k < pictures.size(); ++k) {
    const double part = double(times[k]) / double(all);
    const Overlay overlay(std::move(pictures[k]), options);
    std::vector<double> enough(pixels, INFINITY);  // of what is given: a light that makes less than a code's share of any channel
    {
      const OverlayImage image = overlay.draw(Ground::Background, only);
      for (std::size_t p = 0; p < pixels; ++p)
        for (std::size_t q = 0; q < 3; ++q) {
          const double v = image.rgba[p * 4 + q], light = e * decoded(v);
          out.light[p * 3 + q] += part * light;
          out.error[p * 3 + q] += part * e * slope(v) * double(image.error[p * 4 + q]) / 255;
          enough[p] = std::min(enough[p], tolerance_codes / 255 * slope(encoded(light)));
        }
    }
    for (std::size_t g = 0; g < finish.gives.size(); ++g) {
      const std::function<Rgba(const Rgba&)> gives = [&](const Rgba& c) {
        const auto v = finish.gives[g]({e * decoded(c.r), e * decoded(c.g), e * decoded(c.b)});
        return Rgba{v[0], v[1], v[2], v[3]};
      };
      const Given one = overlay.give(gives, finish.cells, enough, only);
      BeforeFinish::Means& to = out.given[g];
      to.mean.resize(one.mean.size()), to.change.resize(one.change.size()), to.off.resize(one.change.size()), to.parts.resize(one.parts.size());
      for (std::size_t n = 0; n < one.mean.size(); ++n) to.mean[n] += part * one.mean[n], to.change[n] += part * one.change[n], to.off[n] += part * std::fabs(one.change[n]);
      for (std::size_t n = 0; n < one.parts.size(); ++n) to.parts[n] += float(part * double(one.parts[n]));
    }
  }
  if (only != nullptr)
    for (std::size_t p = 0; p < pixels; ++p)
      if (only[p] == 0) std::fill_n(&out.light[p * 3], 3, std::numeric_limits<double>::quiet_NaN()), std::fill_n(&out.error[p * 3], 3, 0.0);
  if (std::all_of(over.begin(), over.end(), [](const Picture& p) { return p.draws.empty(); })) return out;
  if (std::all_of(over.begin(), over.end(), [&](const Picture& p) { return p == over.front(); })) over.resize(1);
  options.tolerance_codes = tolerance_codes;
  for (std::size_t k = 0; k < over.size(); ++k) {
    if (k > 0 && over[k] == over[k - 1]) {
      out.fixed.push_back(out.fixed.back());
      continue;
    }
    OverlayImage image = Overlay(over[k], options).draw(Ground::Nothing, only);
    out.fixed.push_back({std::move(image.rgba), std::move(image.error)});
  }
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
  const WorldImage behind = draw_layers(b.world, options, only);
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
  refuse_finish(package, evaluator.evaluate(evaluator.grid().frame_start(evaluator.grid().frame_at(instants.front()))));
  std::vector<Picture> each;
  for (std::int64_t t : instants) each.push_back(picture_of(package, evaluator, evaluator.evaluate(t), width, height));
  return mean_of(std::move(each), width, height, tolerance_codes, only, threads);
}

std::int64_t finish_time(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::int64_t frame, const eval::Shutter& shutter) {
  const std::int64_t start = evaluator.grid().frame_start(frame);
  if (shutter.steps < 2) return start;
  const eval::EvaluatedScene opening = evaluator.evaluate(start);
  if (!standing::Layers(package, evaluator, opening).any_in_world()) return start;
  return start + std::int64_t(__int128(shutter.angle) * (evaluator.grid().frame_start(frame + 1) - start) / 720);
}

BeforeFinish draw_before_finish(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::int64_t frame, const eval::Shutter& shutter, int width, int height,
                                const UnderFinish& finish, double tolerance_codes, const std::uint8_t* only, int threads) {
  if (const std::string fault = shutter.fault(); !fault.empty()) throw Refused(fault);
  Before b = before_the_camera(package, evaluator, frame, shutter, width, height, true, finish.at_rest);
  if (!b.in_world) return before_finish(std::move(b.flat), std::move(b.fixed), width, height, finish, tolerance_codes, only, threads);
  // What lies on the layers by itself is a picture that nothing has to be drawn behind.
  OverlayOptions options;
  options.tolerance_codes = 0.5 * tolerance_codes / std::max(1.0, std::pow(finish.exposure, 1 / 2.4)), options.threads = threads;
  const std::size_t pixels = std::size_t(width) * std::size_t(height);
  const int traced = int(b.flat.front().traced.size());
  const double farthest = b.flat.front().traced_times;
  const WorldImage behind = draw_layers(b.world, options, only);
  const Overlay flat(std::move(b.flat.front()), options);
  const OverlayImage on_it = flat.draw(Ground::Nothing, only);
  // Of nothing, for what is fixed to the frame.
  BeforeFinish out = before_finish({}, std::move(b.fixed), width, height, {}, tolerance_codes, only, threads);
  out.instants = behind.moments, out.layers = int(b.world.layers.size()), out.half_tan = b.half_tan;
  out.traced = traced, out.traced_departure = farthest * height * 0x1p-16;
  for (std::size_t p = 0; p < pixels; ++p) {
    if (only != nullptr && only[p] == 0) continue;
    const double left = 1 - on_it.rgba[p * 4 + 3];
    for (std::size_t q = 0; q < 3; ++q) {
      const double e = encoded(behind.light[p * 3 + q]), v = on_it.rgba[p * 4 + q] + left * e;
      out.light[p * 3 + q] = finish.exposure * decoded(v);
      out.error[p * 3 + q] = finish.exposure * slope(v) * (double(on_it.error[p * 4 + q]) + double(on_it.error[p * 4 + 3]) * e + left * double(behind.error[p * 3 + q])) / 255;
    }
  }
  if (finish.gives.empty()) return out;
  // A light that makes less than a code's share of any channel, as the picture alone has it.
  std::vector<double> enough(pixels, 1);
  for (std::size_t p = 0; p < pixels; ++p)
    if (only == nullptr || only[p] != 0) enough[p] = tolerance_codes / 255 * slope(encoded(std::max(0.0, std::min({out.light[p * 3], out.light[p * 3 + 1], out.light[p * 3 + 2]}))));
  std::vector<Gives> gives;
  for (std::size_t g = 0; g < finish.gives.size(); ++g)
    gives.push_back({[&of = finish.gives[g], e = finish.exposure](const std::array<double, 3>& light) {
                       const auto v = of({e * light[0], e * light[1], e * light[2]});
                       return Rgba{v[0], v[1], v[2], v[3]};
                     },
                     g < finish.from.size() ? finish.from[g] / finish.exposure : 0});
  LayersGiven given = give_layers(b.world, flat.picture(), gives, finish.cells, enough, std::max(1.0, finish.exposure), options, only);
  out.instants = std::max(out.instants, given.moments);
  for (LayersGiven::Means& of : given.of) out.given.push_back({std::move(of.mean), std::move(of.change), std::move(of.off), std::move(of.parts)});
  return out;
}

BeforeFinish draw_before_finish(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::span<const std::int64_t> instants, int width, int height,
                                const UnderFinish& finish, double tolerance_codes, const std::uint8_t* only, int threads) {
  if (instants.empty()) throw Refused("a frame of no instant");
  std::vector<Picture> under, over;
  for (std::int64_t t : instants) {
    Parted p = parted_picture(package, evaluator, evaluator.evaluate(t), width, height, finish.at_rest);
    under.push_back(std::move(p.under)), over.push_back(std::move(p.over));
  }
  return before_finish(std::move(under), std::move(over), width, height, finish, tolerance_codes, only, threads);
}

}  // namespace palladion::reference
