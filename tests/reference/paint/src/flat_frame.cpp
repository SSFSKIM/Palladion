#include "palladion/reference/flat_frame.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <limits>
#include <mutex>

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

// Of a picture with views, how much each of the two may be off.
constexpr double kOfViews = 0.4;
bool has_views(const Picture& p) {
  return std::any_of(p.draws.begin(), p.draws.end(), [](const Draw& d) { return d.paint.kind == Paint::Kind::View; });
}

// Which pixels lie wholly in a view, and for each pixel that asks the one whose colour it has: itself, or the nearest that does.
class Inside {
 public:
  Inside(const View& view, int width, int height) : width_(width), height_(height), in_(std::size_t(width) * std::size_t(height)) {
    const auto& m = view.laid;
    const double det = m[0] * m[3] - m[1] * m[2], w = 0.5 * view.size[0] * (1 + 1e-9), h = 0.5 * view.size[1] * (1 + 1e-9);
    const auto within = [&](double x, double y) {
      const double dx = x - m[4], dy = y - m[5];
      return std::fabs(m[3] * dx - m[2] * dy) <= w * std::fabs(det) && std::fabs(m[0] * dy - m[1] * dx) <= h * std::fabs(det);
    };
    std::vector<char> corners(std::size_t(width + 1) * 2);
    for (int j = 0; j <= height; ++j) {
      std::copy(corners.begin() + width + 1, corners.end(), corners.begin());
      for (int i = 0; i <= width; ++i) corners[std::size_t(width + 1 + i)] = within(i, j);
      for (int i = 0; j > 0 && i < width; ++i)
        in_[at(i, j - 1)] = corners[std::size_t(i)] && corners[std::size_t(i + 1)] && corners[std::size_t(width + 1 + i)] && corners[std::size_t(width + 2 + i)];
    }
    for (int j = 0; j < height; ++j)
      for (int i = 0; i < width; ++i)
        if (in_[at(i, j)] && (i == 0 || j == 0 || i + 1 == width || j + 1 == height || !in_[at(i - 1, j)] || !in_[at(i + 1, j)] || !in_[at(i, j - 1)] || !in_[at(i, j + 1)])) rim_.push_back({i, j});
    none_ = rim_.empty();
    if (none_) rim_.push_back({std::clamp(int(std::floor(m[4])), 0, width - 1), std::clamp(int(std::floor(m[5])), 0, height - 1)});
  }
  std::size_t of(int i, int j) const {
    if (in_[at(i, j)]) return at(i, j);
    std::size_t best = 0;
    std::int64_t least = INT64_MAX;
    for (const auto& [x, y] : rim_)
      if (const std::int64_t d = std::int64_t(x - i) * (x - i) + std::int64_t(y - j) * (y - j); d < least) least = d, best = at(x, y);
    return best;
  }

  /// No pixel lies in it: what it shows is not judged (the page), and nothing is known of its error.
  bool none() const { return none_; }

 private:
  std::size_t at(int i, int j) const { return std::size_t(j) * std::size_t(width_) + std::size_t(i); }
  int width_, height_;
  std::vector<char> in_;
  std::vector<std::pair<int, int>> rim_;
  bool none_ = false;
};

// The pixels that a region may reach: its box.
void reached(const Region& r, int width, int height, std::vector<std::uint8_t>& out) {
  double x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
  const auto take = [&](P2 p) { x0 = std::min(x0, p.x), y0 = std::min(y0, p.y), x1 = std::max(x1, p.x), y1 = std::max(y1, p.y); };
  for (const Contour& c : r.contours) {
    take(c.start);
    for (const Segment& s : c.segments)
      for (int k = 0; k < s.degree; ++k) take(s.p[std::size_t(k)]);
  }
  const double more = r.stroke ? r.half_width * std::max(1.5, r.join == Join::Miter ? r.miter_limit : 1) : 0;
  const auto held = [](double v, int most) { return int(std::clamp(v, 0.0, double(most))); };
  for (int j = held(std::floor(y0 - more), height); j < held(std::ceil(y1 + more), height); ++j)
    for (int i = held(std::floor(x0 - more), width); i < held(std::ceil(x1 + more), width); ++i) out[std::size_t(j) * std::size_t(width) + std::size_t(i)] = 1;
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
FlatFrame mean_of(std::vector<Picture> each, int width, int height, const Open& open, double tolerance_codes, const std::uint8_t* only, int threads) {
  const std::size_t all = each.size();
  auto [pictures, times, traced, farthest] = Instants(std::move(each));
  if (std::any_of(pictures.begin(), pictures.end(), has_views)) show_views(pictures, open, kOfViews * tolerance_codes, only, threads), tolerance_codes *= 1 - kOfViews;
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
BeforeFinish before_finish(std::vector<Picture> each, std::vector<Picture> over, int width, int height, const Open& open, const UnderFinish& finish, double tolerance_codes, const std::uint8_t* only, int threads) {
  const double e = finish.exposure;
  const std::size_t pixels = std::size_t(width) * std::size_t(height), all = each.size();
  auto [pictures, times, traced, farthest] = Instants(std::move(each));
  if (std::any_of(pictures.begin(), pictures.end(), has_views) || std::any_of(over.begin(), over.end(), has_views)) {
    const double most = kOfViews * tolerance_codes / std::max(1.0, std::pow(e, 1 / 2.4));
    show_views(pictures, open, most, only, threads), show_views(over, open, kOfViews * tolerance_codes, only, threads);
    tolerance_codes *= 1 - kOfViews;
  }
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
    std::vector<std::array<double, 3>> shown;  // where a view may be off: the pixel,
    std::vector<float> of_views;               // and by how much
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
      if (!image.of_views.empty()) {
        of_views = image.of_views, shown.resize(pixels);
        for (std::size_t p = 0; p < pixels; ++p) shown[p] = {image.rgba[p * 4], image.rgba[p * 4 + 1], image.rgba[p * 4 + 2]};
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
      for (std::size_t p = 0; p < of_views.size(); ++p) {  // of what it gives there, as much as the view may be off
        if (!(of_views[p] > 0)) continue;
        const auto given = [&](double by) { return gives({std::max(shown[p][0] + by, 0.0), std::max(shown[p][1] + by, 0.0), std::max(shown[p][2] + by, 0.0), 1}); };
        const double e = double(of_views[p]) / 255;
        const Rgba at = given(0), more = given(e), less = given(-e);
        const std::array<double, 4> by{std::max(std::fabs(more.r - at.r), std::fabs(less.r - at.r)), std::max(std::fabs(more.g - at.g), std::fabs(less.g - at.g)),
                                       std::max(std::fabs(more.b - at.b), std::fabs(less.b - at.b)), std::max(std::fabs(more.a - at.a), std::fabs(less.a - at.a))};
        for (std::size_t q = 0; q < 4; ++q) to.off[p * 4 + q] += part * by[q];
      }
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

Open since_opening(const eval::SceneEvaluator& evaluator, std::span<const std::int64_t> instants) {
  Open out;
  const std::int64_t opens = evaluator.grid().frame_start(evaluator.grid().frame_at(instants.front()));
  for (const std::int64_t t : instants) out.since.push_back(t - opens);
  return out;
}

}  // namespace

ViewsDrawn drawn_elsewhere;
void views_drawn_by(ViewsDrawn draws) { drawn_elsewhere = std::move(draws); }

void show_views(std::span<Picture> pictures, const Open& open, double tolerance_codes, const std::uint8_t* only, int threads) {
  struct One {
    std::shared_ptr<const View> view;
    int width, height;
    std::vector<std::uint8_t> asked;
    std::shared_ptr<Seen> seen;
  };
  std::vector<One> all;  // each view once, for all that show it
  const auto each = [&](auto&& take) {
    for (Picture& p : pictures)
      for (Draw& d : p.draws)
        if (d.paint.kind == Paint::Kind::View && !d.paint.seen) {
          auto one = std::find_if(all.begin(), all.end(), [&](const One& o) { return *o.view == *d.paint.view && o.width == p.width && o.height == p.height; });
          if (one == all.end()) one = all.insert(all.end(), {d.paint.view, p.width, p.height, std::vector<std::uint8_t>(std::size_t(p.width) * std::size_t(p.height)), std::make_shared<Seen>()});
          take(*one, p, d);
        }
  };
  each([](One& one, const Picture& p, const Draw& d) { reached(p.regions[d.region], p.width, p.height, one.asked); });
  // What was drawn last: a view that stands still in a frame of many instants, each asked for by itself.
  struct Had {
    One one;
    Open open;
    double tolerance;
  };
  static std::mutex mutex;
  static std::deque<Had> had;
  for (One& one : all) {
    if (only != nullptr)
      for (std::size_t p = 0; p < one.asked.size(); ++p) one.asked[p] = one.asked[p] != 0 && only[p] != 0;
    {
      std::scoped_lock lock(mutex);
      const auto same = std::find_if(had.begin(), had.end(), [&](const Had& h) {
        return *h.one.view == *one.view && h.one.width == one.width && h.one.height == one.height && h.open == open && h.tolerance <= tolerance_codes && h.one.asked == one.asked;
      });
      if (same != had.end()) {
        one.seen = same->one.seen;
        continue;
      }
    }
    const std::size_t pixels = one.asked.size();
    const Inside inside(*one.view, one.width, one.height);
    std::vector<std::size_t> from(pixels);
    std::vector<std::uint8_t> needed(pixels);
    for (std::size_t p = 0; p < pixels; ++p)
      if (one.asked[p] != 0) needed[from[p] = inside.of(int(p % std::size_t(one.width)), int(p / std::size_t(one.width)))] = 1;
    ir::Diagnostics said;
    const eval::SceneEvaluator* evaluator = one.view->scene->evaluator(said);
    if (evaluator == nullptr) throw Refused("a view whose scene can't be evaluated");
    const ir::Container& package = one.view->scene->container();
    FlatFrame drawn;
    if (drawn_elsewhere && drawn_elsewhere(*one.view, open, one.width, one.height, tolerance_codes, needed.data(), threads, drawn)) {
    } else if (open.since.empty()) {
      drawn = draw_flat(package, *evaluator, one.view->frame, open.shutter, one.width, one.height, tolerance_codes, needed.data(), threads, &one.view->laid);
    } else {
      std::vector<std::int64_t> instants;
      for (const std::int64_t t : open.since) instants.push_back(evaluator->grid().frame_start(one.view->frame) + t);
      drawn = draw_flat(package, *evaluator, instants, one.width, one.height, tolerance_codes, needed.data(), threads, &one.view->laid);
    }
    Seen& s = *one.seen;
    s.width = one.width, s.height = one.height;
    s.rgb.assign(pixels * 3, 0), s.error.assign(pixels, 0);
    const std::vector<float>& shown = drawn.bent.empty() ? drawn.rgb : drawn.bent;
    for (std::size_t p = 0; p < pixels; ++p)
      if (one.asked[p] != 0)
        for (std::size_t q = 0; q < 3; ++q) {
          s.rgb[p * 3 + q] = std::clamp(double(shown[from[p] * 3 + q]), 0.0, 1.0);
          s.error[p] = inside.none() ? 255.0F : std::max(s.error[p], drawn.error[from[p] * 3 + q]);
        }
    std::scoped_lock lock(mutex);
    had.push_front({one, open, tolerance_codes});
    if (had.size() > 8) had.pop_back();
  }
  each([](const One& one, const Picture&, Draw& d) { d.paint.seen = one.seen; });
}

FlatFrame draw_flat(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::int64_t frame,
                    const eval::Shutter& shutter, int width, int height, double tolerance_codes, const std::uint8_t* only,
                    int threads, const std::array<double, 6>* laid) {
  if (const std::string fault = shutter.fault(); !fault.empty()) throw Refused(fault);
  Before b = before_the_camera(package, evaluator, frame, shutter, width, height, false, laid);
  if (!b.in_world) return mean_of(std::move(b.flat), width, height, {.shutter = shutter, .since = {}}, tolerance_codes, only, threads);
  OverlayOptions options;
  options.tolerance_codes = tolerance_codes;
  options.threads = threads;
  if (has_views(b.flat.front())) show_views(b.flat, {.shutter = shutter, .since = {}}, kOfViews * tolerance_codes, only, threads), options.tolerance_codes *= 1 - kOfViews;
  const std::size_t pixels = std::size_t(width) * std::size_t(height);
  FlatFrame out;
  out.width = width;
  out.height = height;
  out.layers = int(b.world.layers.size());
  out.traced = int(b.flat.front().traced.size());
  out.traced_departure = b.flat.front().traced_times * height * 0x1p-16;
  if (!b.flat.front().draws.empty()) options.tolerance_codes *= 0.5;  // two errors add up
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
                    int width, int height, double tolerance_codes, const std::uint8_t* only, int threads, const std::array<double, 6>* laid) {
  if (instants.empty()) throw Refused("a frame of no instant");
  refuse_finish(package, evaluator.evaluate(evaluator.grid().frame_start(evaluator.grid().frame_at(instants.front()))));
  std::vector<Picture> each;
  for (std::int64_t t : instants) each.push_back(picture_of(package, evaluator, evaluator.evaluate(t), width, height, laid));
  return mean_of(std::move(each), width, height, since_opening(evaluator, instants), tolerance_codes, only, threads);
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
  Before b = before_the_camera(package, evaluator, frame, shutter, width, height, true);
  if (!b.in_world) return before_finish(std::move(b.flat), std::move(b.fixed), width, height, {.shutter = shutter, .since = {}}, finish, tolerance_codes, only, threads);
  // What lies on the layers by itself is a picture that nothing has to be drawn behind.
  if (has_views(b.flat.front())) throw Refused("a view under a finish with layers in the world");
  OverlayOptions options;
  options.tolerance_codes = 0.5 * tolerance_codes / std::max(1.0, std::pow(finish.exposure, 1 / 2.4)), options.threads = threads;
  const std::size_t pixels = std::size_t(width) * std::size_t(height);
  const int traced = int(b.flat.front().traced.size());
  const double farthest = b.flat.front().traced_times;
  const WorldImage behind = draw_layers(b.world, options, only);
  const Overlay flat(std::move(b.flat.front()), options);
  const OverlayImage on_it = flat.draw(Ground::Nothing, only);
  // Of nothing, for what is fixed to the frame.
  BeforeFinish out = before_finish({}, std::move(b.fixed), width, height, {.shutter = shutter, .since = {}}, {}, tolerance_codes, only, threads);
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
    Parted p = parted_picture(package, evaluator, evaluator.evaluate(t), width, height);
    under.push_back(std::move(p.under)), over.push_back(std::move(p.over));
  }
  return before_finish(std::move(under), std::move(over), width, height, since_opening(evaluator, instants), finish, tolerance_codes, only, threads);
}

}  // namespace palladion::reference
