// pld-exact-judge: a real frame's pixels by exact area against points of the definition.
//
//   pld-exact-judge PACKAGE --frame N --size WxH [--pixels N] [--draws D] [--seed S] [--threads N]
//                   [--under-effects]     (the picture that the package's own effects are given; else a frame with any is refused)
//                   [--view NODE]          (the scene that this Footage's view sees, by itself; where views show, their insides are taken as drawn)
//                   [--steps S --angle A]  (with a layer in the world: of the light of those layers over that shutter)
//   pld-exact-judge PACKAGE --frame N --size WxH --tell X,Y    (what covers the middle of that pixel)
//   pld-exact-judge PACKAGE --frame N --size WxH --screen X,Y  (the overlay of a frame with 3D, at a point)
//   pld-exact-judge PACKAGE --frame N --cards PPU --local X,Y  (each card at a point of its own plane)
//
// Takes N pixels, most of them where something changes from one pixel to the next, and for each the mean of 16 batches of
// 256 points (of 256 batches where 16 don't agree with the picture); with --draws D, of 16 points at each of which a blurred
// picture is the mean over D. With layers in the world a batch has 32 instants with 64 points of each layer, or one with
// 1,024 where nothing moves. Exit status 1 where one is further off than the two errors allow.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <exception>
#include <iostream>
#include <mutex>
#include <optional>
#include <random>
#include <thread>

#include "../../scene/clips.h"
#include "../../scene/package.h"
#include "../../scene/paints.h"
#include "../../tools/cli.h"
#include "palladion/eval/opened_package.h"
#include "palladion/reference/flat_frame.h"
#include "palladion/reference/image.h"
#include "palladion/reference/overlay.h"
#include "palladion/reference/point_picture.h"
#include "palladion/reference/point_world.h"
#include "palladion/reference/scene_picture.h"
#include "palladion/reference/world.h"

using namespace palladion;
using namespace palladion::reference;

// The picture with only the regions that can reach pixel (i, j): their control points' box, grown by the stroke.
Picture near(const Picture& f, int i, int j) {
  Picture out;
  out.width = f.width;
  out.height = f.height;
  out.background = f.background;
  out.groups = f.groups;
  out.draws = f.draws;
  out.tilts = f.tilts;
  for (const Region& r : f.regions) {
    double x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
    const auto take = [&](P2 p) {
      x0 = std::min(x0, p.x), x1 = std::max(x1, p.x), y0 = std::min(y0, p.y), y1 = std::max(y1, p.y);
    };
    for (const Contour& c : r.contours) {
      take(c.start);
      for (const Segment& s : c.segments)
        for (int k = 0; k < s.degree; ++k) take(s.p[std::size_t(k)]);
    }
    const double grow = r.stroke ? r.half_width * std::max(1.5, r.miter_limit) : 0;
    const bool reaches = r.tilt >= 0 || (x0 - grow <= i + 1 && x1 + grow >= i && y0 - grow <= j + 1 && y1 + grow >= j);
    out.regions.push_back(reaches ? r : Region{});
  }
  return out;
}

struct Tally {
  double spread = 0, worst = 0;
  long n = 0;
  int failed = 0;
};
// `batches(i, j)` gives a function that draws a mean over `points` points of pixel (i, j), again at each call.
template <class Batches>
Tally judge(const std::vector<double>& image, const std::vector<float>& error_of, int width, int height, int pixels, unsigned seed,
            int threads, int points, Batches&& batches) {
  std::mt19937_64 random(seed);
  std::vector<std::size_t> chosen, edges;
  for (int j = 1; j < height; ++j)
    for (int i = 1; i < width; ++i) {
      const std::size_t p = std::size_t(j) * std::size_t(width) + std::size_t(i);
      double d = 0;
      for (std::size_t q = 0; q < 3; ++q)
        d = std::max({d, std::fabs(image[p * 3 + q] - image[p * 3 + q - 3]),
                      std::fabs(image[p * 3 + q] - image[(p - std::size_t(width)) * 3 + q])});
      if (d > 1.0 / 255) edges.push_back(p);
    }
  for (int k = 0; k < pixels; ++k)
    chosen.push_back(k % 8 == 0 || edges.empty() ? random() % (std::size_t(width) * std::size_t(height)) : edges[random() % edges.size()]);
  std::atomic<int> next{0};
  std::mutex mutex;
  double z2 = 0, worst = 0;
  long n = 0;
  int failed = 0;
  std::exception_ptr stopped;
  std::vector<std::thread> pool;
  for (int t = 0; t < threads; ++t)
    pool.emplace_back([&] {
      try {
        for (int k; (k = next.fetch_add(1)) < pixels;) {
          std::mt19937_64 r(seed * 1000003ull + std::uint64_t(k));
          const std::size_t p = chosen[std::size_t(k)];
          const int i = int(p % std::size_t(width)), j = int(p / std::size_t(width));
          const auto batch = batches(i, j);
          double sum[3] = {}, squares[3] = {};
          int drawn = 0;
          const auto draw_until = [&](int last) {
            for (; drawn < last; ++drawn) {
              const std::array<double, 3> part = batch(r);
              for (std::size_t q = 0; q < 3; ++q) {
                sum[q] += part[q];
                squares[q] += part[q] * part[q];
              }
            }
          };
          const auto measured = [&](std::size_t q) {
            const double mean = sum[q] / drawn;
            const double error = 255 * std::sqrt(std::max(0.0, squares[q] / drawn - mean * mean) / (drawn - 1));
            return std::array<double, 3>{mean, error, 6 * error + double(error_of[p * 3 + q]) + 255.0 / (drawn * points)};
          };
          draw_until(16);
          // Sixteen batches that all missed a corner agree with each other and say nothing of it: a pixel that would fail is
          // measured by sixteen times as many before it is judged.
          for (std::size_t q = 0; q < 3; ++q)
            if (const auto m = measured(q); std::fabs(255 * (image[p * 3 + q] - m[0])) > m[2]) {
              draw_until(256);
              break;
            }
          std::scoped_lock lock(mutex);
          for (std::size_t q = 0; q < 3; ++q) {
            const auto [mean, error, bound] = measured(q);
            const double off = 255 * (image[p * 3 + q] - mean);
            if (error > 0.02) {
              z2 += off * off / (error * error);
              ++n;
            }
            worst = std::max(worst, std::fabs(off) / bound);
            if (std::fabs(off) > bound && failed++ < 10)
              std::printf("pixel %d,%d channel %zu: area %.6f, points %.6f, off by %.3f codes (points' error %.3f, stated %.3f)\n", i, j,
                          q, image[p * 3 + q], mean, off, error, double(error_of[p * 3 + q]));
          }
        }
      } catch (...) {
        std::scoped_lock lock(mutex);
        stopped = std::current_exception();
        next = pixels;
      }
    });
  for (auto& t : pool) t.join();
  if (stopped) std::rethrow_exception(stopped);
  return {n > 0 ? std::sqrt(z2 / double(n)) : 0, worst, n, failed};
}

int main(int argc, char** argv) {
  try {
    cli::Args a{{argv + 1, argv + argc}};
    std::string package;
    long long frame = -1;
    int width = 0, height = 0, pixels = 400, threads = std::max(1, int(std::thread::hardware_concurrency()) / 4);
    unsigned seed = 1;
    eval::Shutter shutter;
    std::optional<std::uint32_t> view;
    bool under_effects = false;  // the picture that they are given
    int draws = 1;  // of each blurred picture at each point
    std::string tell, screen, local;
    double per_unit = 0;
    while (a.more()) {
      const std::string k = a.next("argument");
      if (k == "--frame") frame = std::stoll(a.next(k));
      else if (k == "--size") std::tie(width, height) = cli::parse_size(a.next(k));
      else if (k == "--steps") shutter.steps = std::uint32_t(std::stoul(a.next(k)));
      else if (k == "--angle") shutter.angle = std::uint32_t(std::stoul(a.next(k)));
      else if (k == "--pixels") pixels = std::stoi(a.next(k));
      else if (k == "--draws") draws = std::stoi(a.next(k));
      else if (k == "--view") view = std::uint32_t(std::stoul(a.next(k)));
      else if (k == "--under-effects") under_effects = true;
      else if (k == "--tell") tell = a.next(k);
      else if (k == "--screen") screen = a.next(k);
      else if (k == "--local") local = a.next(k);
      else if (k == "--cards") per_unit = std::stod(a.next(k));
      else if (k == "--seed") seed = unsigned(std::stoul(a.next(k)));
      else if (k == "--threads") threads = std::stoi(a.next(k));
      else package = k;
    }
    ir::Diagnostics said;
    auto opened = eval::OpenedPackage::open(read_file(package), said);
    if (opened && view) {
      std::string shown;
      for (const std::uint32_t n : opened->views()) shown += " " + std::to_string(n);
      if (std::find(opened->views().begin(), opened->views().end(), *view) == opened->views().end()) throw std::runtime_error("the scene shows the views of nodes" + shown);
      opened = eval::OpenedPackage::view(opened, *view, said);
    }
    const eval::SceneEvaluator* evaluator = opened ? opened->evaluator(said) : nullptr;
    if (evaluator == nullptr) {
      for (const auto& d : said.items()) std::cerr << d.to_json() << "\n";
      return 2;
    }
    scene::refuse_read_otherwise(opened->container());
    const scene::ShaderPaints paints(threads);
    const Views views(opened);
    const scene::Clips clips(scene::Clips::usual_blobs());
    const auto scene = evaluator->evaluate(evaluator->grid().frame_start(frame));
    if (!under_effects) refuse_effects(opened->container(), scene);
    const auto point = [](const std::string& v) {
      const std::size_t comma = v.find(',');
      return P2{std::stod(v.substr(0, comma)), std::stod(v.substr(comma + 1))};
    };
    const auto say = [&](const Overlay& o, P2 p) {
      const Rgba v = o.at(p.x, p.y), w = at_point(o.picture(), p, false);
      std::printf("%.6f %.6f %.6f %.6f", v.r, v.g, v.b, v.a);
      const double off = std::max({std::fabs(v.r - w.r), std::fabs(v.g - w.g), std::fabs(v.b - w.b), std::fabs(v.a - w.a)});
      std::printf(off < 1e-6 ? "\n" : " (points of the definition: %.6f %.6f %.6f %.6f)\n", w.r, w.g, w.b, w.a);
    };
    if (!screen.empty()) {
      say(Overlay(screen_picture(opened->container(), *evaluator, scene, width, height)), point(screen));
      return 0;
    }
    if (per_unit > 0) {
      for (Card& c : cards(opened->container(), *evaluator, scene, per_unit)) {
        const P2 q = point(local);
        std::printf("%u %s ", c.node, c.display_referred ? "display" : "lit");
        const P2 p{c.origin.x + per_unit * q.x, c.origin.y - per_unit * q.y};
        say(Overlay(std::move(c.picture)), p);
      }
      return 0;
    }
    if (const Before b = before_the_camera(opened->container(), *evaluator, frame, shutter, width, height); b.in_world) {
      OverlayOptions options;
      options.threads = threads;
      const WorldImage image = draw_layers(b.world, options);
      const auto encoded = [](double v) { return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055; };
      std::vector<double> rgb;
      for (double v : image.light) rgb.push_back(encoded(v));
      const int moments = image.moments > 1 ? 32 : 1, side = image.moments > 1 ? 8 : 32;
      const Tally t = judge(rgb, image.error, width, height, pixels, seed, threads, moments * side * side, [&](int i, int j) {
        return [&, i, j](std::mt19937_64& r) {
          std::uniform_real_distribution<double> unit(0, 1);
          auto v = light_by_points(b.world, i, j, moments, side, [&] { return unit(r); }, draws);
          for (double& c : v) c = encoded(c);
          return v;
        };
      });
      std::printf("%d pixels of %zu layers in the world: spread %.3f over %ld values (1.07 expected), worst %.2f of the bound, %d failed\n",
                  pixels, b.world.layers.size(), t.spread, t.n, t.worst, t.failed);
      return t.failed > 0 ? 1 : 0;
    }
    refuse_finish(opened->container(), scene);
    Picture f = picture_of(opened->container(), *evaluator, scene, width, height);
    if (!tell.empty()) {
      const std::size_t comma = tell.find(',');
      const P2 p{std::stod(tell.substr(0, comma)) + 0.5, std::stod(tell.substr(comma + 1)) + 0.5};
      for (const Draw& d : f.draws) {
        const Region& r = f.regions[d.region];
        if (!covers(f, d.region, p)) continue;
        std::printf("node %u %s alpha %.4f half width %.4f join %d cap %d colour %.3f %.3f %.3f\n", d.node, r.stroke ? "stroke" : "fill",
                    d.alpha, r.half_width, int(r.join), int(r.cap), d.paint.color[0], d.paint.color[1], d.paint.color[2]);
        if (d.paint.kind == Paint::Kind::Soft) {
          const auto& m = d.paint.to_gradient;
          std::printf("  blurred by %.4f and %.4f pixels, %zu draws\n", d.paint.sigma[0] / std::hypot(m[0], m[2]),
                      d.paint.sigma[1] / std::hypot(m[1], m[3]), d.paint.source->draws.size());
        }
        for (const Contour& c : r.contours) {
          if (c.segments.size() > 6) continue;
          std::printf("  %s from %.17g %.17g\n", c.closed ? "closed" : "open", c.start.x, c.start.y);
          for (const Segment& s : c.segments) std::printf("    degree %d to %.17g %.17g\n", s.degree, s.end().x, s.end().y);
        }
      }
      return 0;
    }
    OverlayOptions options;
    options.threads = threads;
    show_views({&f, 1}, {}, 0.1, nullptr, threads);
    const OverlayImage image = Overlay(f, options).draw(Ground::Background);
    // One point of a blurred picture is right in the mean where what comes after mixes linearly. A sum that is held at white isn't, and more.
    if (draws == 1 && std::any_of(f.draws.begin(), f.draws.end(), [](const Draw& d) { return d.paint.kind == Paint::Kind::Soft; }) &&
        std::any_of(f.groups.begin(), f.groups.end(), [](const Group& g) { return g.blend != Blend::Normal; }))
      draws = 16;
    const int side = draws > 1 ? 4 : 16;  // points across a pixel, sixteen times
    std::vector<double> rgb;
    std::vector<float> error;
    for (std::size_t p = 0; p < image.rgba.size(); ++p)
      if (p % 4 != 3) rgb.push_back(image.rgba[p]), error.push_back(image.error[p]);
    const Tally t = judge(rgb, error, width, height, pixels, seed, threads, side * side, [&](int i, int j) {
      return [&, i, j, here = near(f, i, j)](std::mt19937_64& r) {
        std::uniform_real_distribution<double> unit(0, 1);
        const std::function<double()> random = [&] { return unit(r); };
        std::array<double, 3> part{0, 0, 0};
        for (int s = 0; s < side * side; ++s) {
          const double x = i + (s % side + unit(r)) / side, y = j + (double(s / side) + unit(r)) / side;
          const Rgba v = at_point(here, {x, y}, true, &random, true, draws);
          part[0] += v.r / (side * side);
          part[1] += v.g / (side * side);
          part[2] += v.b / (side * side);
        }
        return part;
      };
    });
    std::printf("%d pixels of %zu regions, %zu draws: spread %.3f over %ld values (1.07 expected), worst %.2f of the bound, %d failed\n",
                pixels, f.regions.size(), f.draws.size(), t.spread, t.n, t.worst, t.failed);
    return t.failed > 0 ? 1 : 0;
  } catch (const Refused& e) {
    std::cerr << "refused: " << e.what() << "\n";
    return 3;
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 2;
  }
}
