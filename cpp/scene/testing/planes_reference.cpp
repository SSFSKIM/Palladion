#include "palladion/scene/testing/planes_reference.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <thread>

#include "palladion/scene/planes.h"

namespace palladion::scene {

namespace {

double decoded(double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }

using Spot = std::array<double, 2>;
/// Places spread evenly over the unit disc, in pairs that lie across its middle from one another, so that their mean is it.
std::vector<Spot> disc(std::uint32_t count) {
  std::vector<Spot> out;
  const std::uint32_t half = std::max(1u, count / 2);
  for (std::uint32_t k = 0; k < half; ++k) {
    const double r = std::sqrt((k + 0.5) / half), a = k * std::numbers::pi * (3 - std::sqrt(5.));
    out.push_back({r * std::cos(a), r * std::sin(a)}), out.push_back({-r * std::cos(a), -r * std::sin(a)});
  }
  return out;
}

/// A value that goes on a parabola through three over the shutter, at `t` of it.
double through(double first, double middle, double last, double t) {
  return first * (1 - t) * (1 - 2 * t) + middle * 4 * t * (1 - t) + last * t * (2 * t - 1);
}

struct Sum {
  std::array<double, 4> of{};
  double count = 0;
  void add(const std::array<double, 4>& v) {
    for (std::size_t c = 0; c < 4; ++c) of[c] += v[c];
    ++count;
  }
};

}  // namespace

std::vector<std::array<double, 3>> planes_reference(const FrameDescription& frame, const LayerDrawing& drawing, const PlanesReference& settings) {
  const View& view = *frame.view;
  const std::size_t steps = moving_steps(frame);
  const LayerLens lens = layer_lens(view);
  const std::vector<Spot> eyes = disc(settings.lens);
  std::vector<const Card*> cards;
  for (const Card& c : frame.scene3->cards)
    if (c.layer && c.layer->ground) cards.push_back(&c);
  std::vector<std::vector<std::optional<PlaneSeen>>> seen;
  for (const Card* c : cards) {
    auto& at = seen.emplace_back();
    for (std::size_t s = 0; s < steps; ++s) at.push_back(plane_seen(*c, view, s));
  }
  const std::size_t uprights = frame.world.size(), planes = cards.size();
  std::vector<std::size_t> card_of(uprights);  // of one that leans
  for (std::size_t k = 0; k < uprights; ++k) {
    if (!frame.world[k].leans) continue;
    const auto c = std::ranges::find_if(frame.scene3->cards, [&](const Card& c) { return c.layer && !c.layer->ground && c.layer->rank == frame.world[k].rank; });
    card_of[k] = cards.size(), cards.push_back(&*c);
  }
  std::vector<std::array<double, 3>> out;
  for (std::uint32_t row = 0; row < settings.height; ++row)
    for (std::uint32_t column = 0; column < settings.width; ++column) {
      const auto place = [&](std::uint32_t i, std::uint32_t j) {
        const double scale = double(view.frame_size[1]) / settings.height;
        return Spot{(column + (i + 0.5) / settings.across - settings.width / 2.) * scale, (settings.height / 2. - row - (j + 0.5) / settings.across) * scale};
      };
      const auto each = [&](auto&& f) {
        for (std::size_t s = 0; s < steps; ++s)
          for (std::uint32_t i = 0; i < settings.across; ++i)
            for (std::uint32_t j = 0; j < settings.across; ++j)
              for (const Spot& e : eyes) f(s, place(i, j), e);
      };
      // Each layer's own mean.
      std::vector<LayerShare> shares(uprights + planes);
      for (std::size_t k = 0; k < shares.size(); ++k) {
        LayerShare& share = shares[k];
        Sum light, encoded;
        const auto take = [&](std::uint32_t entity, double x, double y, double by) {
          const std::array<double, 4> v = drawing(entity, x, y);
          const double a = v[3] * by;
          light.add({decoded(v[0]) * a, decoded(v[1]) * a, decoded(v[2]) * a, a}), encoded.add({v[0] * a, v[1] * a, v[2] * a, a});
        };
        double opacity = 0, brightness = 0;
        bool in_light = true;
        const auto lying = [&](std::size_t of) {
          const Card& c = *cards[of];
          each([&](std::size_t s, const Spot& at, const Spot& e) {
            const std::optional<PlaneSeen>& plane = seen[of][s];
            if (!plane) return light.add({}), encoded.add({});
            const Spot p = place_behind(*plane, lens, e, at);
            const Map3& m = plane->from_picture;
            const double third = m[6] * p[0] + m[7] * p[1] + m[8], near = plane->nearness.at(p[0], p[1]);
            const double left = third > 0 ? near_share(*c.layer, near) : 0;
            if (left > 0)
              take(c.entity, (m[0] * p[0] + m[1] * p[1] + m[2]) / third, (m[3] * p[0] + m[4] * p[1] + m[5]) / third, left);
            else
              light.add({}), encoded.add({});
          });
        };
        if (k < uprights && frame.world[k].leans) {
          const SeenLayer& l = frame.world[k];
          share.blend = l.blend, share.rank = l.rank, share.stands = l.ground, opacity = l.opacity, brightness = l.brightness;
          lying(card_of[k]);
        } else if (k < uprights) {
          const SeenLayer& l = frame.world[k];
          share.blend = l.blend, share.rank = l.rank, share.stands = l.ground;
          opacity = l.opacity, brightness = l.brightness, in_light = l.blur > 0 || l.seen.size() > 1;
          each([&](std::size_t s, const Spot& at, const Spot& e) {
            Affine2d m = l.seen[0].transform;
            if (l.seen.size() == 3)
              for (std::size_t c = 0; c < 6; ++c) m[c] = through(l.seen[0].transform[c], l.seen[1].transform[c], l.seen[2].transform[c], (s + 0.5) / steps);
            const double x = at[0] - e[0] * l.blur / 2 - m[4], y = at[1] - e[1] * l.blur / 2 - m[5], area = m[0] * m[3] - m[1] * m[2];
            take(l.entity, (m[3] * x - m[2] * y) / area, (m[0] * y - m[1] * x) / area, 1);
          });
        } else {
          const Card& c = *cards[k - uprights];
          share.blend = c.layer->blend, share.rank = c.layer->rank, share.plane = c.layer->ground;
          opacity = c.layer->opacity, brightness = c.layer->brightness;
          lying(k - uprights);
        }
        const std::array<double, 4>& mean = in_light ? light.of : encoded.of;
        const double alpha = mean[3] / light.count;
        share.alpha = alpha * opacity;
        for (std::size_t c = 0; c < 3; ++c)
          share.light[c] = opacity * brightness * (in_light ? mean[c] / light.count : alpha > 0 ? alpha * decoded(mean[c] / mean[3]) : 0);
      }
      // Laid on one another in the order that each ray meets them in.
      std::array<double, 3> pixel{};
      double count = 0;
      each([&](std::size_t s, const Spot& at, const Spot& e) {
        for (std::size_t k = 0; k < shares.size(); ++k)
          if (k < uprights) {
            const SeenLayer& l = frame.world[k];
            shares[k].nearness = 1 / (l.rank ? through(l.ends[0], l.z, l.ends[1], (s + 0.5) / steps) : l.z);
          } else if (const std::optional<PlaneSeen>& plane = seen[k - uprights][s]) {
            const Spot p = place_behind(*plane, lens, e, at);
            shares[k].nearness = plane->nearness.at(p[0], p[1]);
          }
        const Laid laid = lay_down(shares, order_along(shares));
        for (std::size_t c = 0; c < 3; ++c) pixel[c] += laid.light[c] + laid.left[c] * decoded(view.background[c]);
        ++count;
      });
      for (double& v : pixel) v /= count;
      out.push_back(pixel);
    }
  return out;
}

std::vector<std::array<double, 3>> planes_by_rays(const FrameDescription& frame, const LayerDrawing& drawing, std::uint32_t width, std::uint32_t height, std::uint32_t rays) {
  const View& view = *frame.view;
  const std::size_t steps = moving_steps(frame), uprights = frame.world.size();
  const LayerLens lens = layer_lens(view);
  std::vector<const Card*> cards;  // of the upright ones first, null of one that doesn't lean
  for (const SeenLayer& l : frame.world) {
    const auto c = l.leans ? std::ranges::find_if(frame.scene3->cards, [&](const Card& c) { return c.layer && !c.layer->ground && c.layer->rank == l.rank; }) : frame.scene3->cards.end();
    cards.push_back(l.leans ? &*c : nullptr);
  }
  for (const Card& c : frame.scene3->cards)
    if (c.layer && c.layer->ground) cards.push_back(&c);
  std::vector<std::vector<std::optional<PlaneSeen>>> seen(cards.size());
  for (std::size_t k = 0; k < cards.size(); ++k)
    for (std::size_t s = 0; s < steps && cards[k]; ++s) seen[k].push_back(plane_seen(*cards[k], view, s));
  struct Ray {
    double x, y;
    Spot lens;
    std::size_t step;
  };
  std::vector<Ray> all;
  for (std::uint32_t n = 0; n < rays; ++n) {
    // Evenly over the five by multiples of the powers of one number, which is the root of x^6 = x + 1.
    std::array<double, 5> u;
    double power = 1;
    for (double& v : u) power /= 1.1347241384015194, v = std::fmod(0.5 + (n + 1) * power, 1);
    const double r = std::sqrt(u[2]), a = 2 * std::numbers::pi * u[3];
    all.push_back({u[0], u[1], {r * std::cos(a), r * std::sin(a)}, std::min(std::size_t(u[4] * double(steps)), steps - 1)});
  }
  std::vector<std::array<double, 3>> out(std::size_t(width) * height);
  const double scale = double(view.frame_size[1]) / height;
  const auto rows = [&](std::uint32_t from, std::uint32_t by) {
    std::vector<LayerShare> shares(cards.size());
    for (std::size_t k = 0; k < cards.size(); ++k) {
      if (k < uprights) shares[k].blend = frame.world[k].blend, shares[k].rank = frame.world[k].rank, shares[k].stands = frame.world[k].ground;
      else shares[k].blend = cards[k]->layer->blend, shares[k].rank = cards[k]->layer->rank, shares[k].plane = cards[k]->layer->ground;
    }
    for (std::uint32_t row = from; row < height; row += by)
      for (std::uint32_t column = 0; column < width; ++column) {
        std::array<double, 3> sum{};
        for (const Ray& ray : all) {
          const Spot at{(column + ray.x - width / 2.) * scale, (height / 2. - row - ray.y) * scale};
          for (std::size_t k = 0; k < cards.size(); ++k) {
            LayerShare& share = shares[k];
            share.alpha = 0, share.light = {};
            const auto take = [&](std::uint32_t entity, double x, double y, double opacity, double brightness) {
              const std::array<double, 4> v = drawing(entity, x, y);
              share.alpha = v[3] * opacity;
              for (std::size_t c = 0; c < 3; ++c) share.light[c] = decoded(v[c]) * share.alpha * brightness;
            };
            const double t = (double(ray.step) + 0.5) / double(steps);
            if (k < uprights) {
              const SeenLayer& l = frame.world[k];
              share.nearness = 1 / (l.rank ? through(l.ends[0], l.z, l.ends[1], t) : l.z);
              if (!l.leans) {
                Affine2d m = l.seen[0].transform;
                if (l.seen.size() == 3)
                  for (std::size_t c = 0; c < 6; ++c) m[c] = through(l.seen[0].transform[c], l.seen[1].transform[c], l.seen[2].transform[c], t);
                const double radius = lens.radius(1 / l.z) < 0 ? -l.blur / 2 : l.blur / 2;  // which way round, as a plane's there
                const double x = at[0] - ray.lens[0] * radius - m[4], y = at[1] - ray.lens[1] * radius - m[5], area = m[0] * m[3] - m[1] * m[2];
                take(l.entity, (m[3] * x - m[2] * y) / area, (m[0] * y - m[1] * x) / area, l.opacity, l.brightness);
                continue;
              }
            }
            const std::optional<PlaneSeen>& plane = seen[k][ray.step];
            if (!plane) continue;
            const Spot p = place_behind(*plane, lens, ray.lens, at);
            const Map3& m = plane->from_picture;
            const double third = m[6] * p[0] + m[7] * p[1] + m[8], near = plane->nearness.at(p[0], p[1]);
            if (k >= uprights) share.nearness = near;
            const double left = third > 0 ? near_share(*cards[k]->layer, near) : 0;
            const double opacity = k < uprights ? frame.world[k].opacity : cards[k]->layer->opacity, brightness = k < uprights ? frame.world[k].brightness : cards[k]->layer->brightness;
            if (left > 0) take(cards[k]->entity, (m[0] * p[0] + m[1] * p[1] + m[2]) / third, (m[3] * p[0] + m[4] * p[1] + m[5]) / third, left * opacity, brightness);
          }
          const Laid laid = lay_down(shares, order_along(shares));
          for (std::size_t c = 0; c < 3; ++c) sum[c] += laid.light[c] + laid.left[c] * decoded(view.background[c]);
        }
        for (double& v : sum) v /= rays;
        out[std::size_t(row) * width + column] = sum;
      }
  };
  std::vector<std::jthread> threads;
  const std::uint32_t many = std::clamp(std::thread::hardware_concurrency(), 1u, 16u);
  for (std::uint32_t k = 0; k < many; ++k) threads.emplace_back(rows, k, many);
  threads.clear();
  return out;
}

}  // namespace palladion::scene
