// pld-exact-judge: a real frame's pixels by exact area against points of the definition.
//
//   pld-exact-judge PACKAGE --frame N --size WxH [--pixels N] [--draws D] [--seed S] [--threads N]
//   pld-exact-judge PACKAGE --frame N --size WxH --tell X,Y    (what covers the middle of that pixel)
//   pld-exact-judge PACKAGE --frame N --size WxH --screen X,Y  (the overlay of a frame with 3D, at a point)
//   pld-exact-judge PACKAGE --frame N --cards PPU --local X,Y  (each card at a point of its own plane)
//
// Takes N pixels, most of them where something changes from one pixel to the next, and for each the mean of
// 16 batches of 256 points; with --draws D, of 16 points at each of which a blurred picture is the mean over D. Exit status 1 where one is further off than the two errors allow.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <exception>
#include <iostream>
#include <mutex>
#include <random>
#include <thread>

#include "../../tools/cli.h"
#include "palladion/eval/opened_package.h"
#include "palladion/reference/image.h"
#include "palladion/reference/overlay.h"
#include "palladion/reference/point_picture.h"
#include "palladion/reference/scene_picture.h"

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
    const bool reaches = x0 - grow <= i + 1 && x1 + grow >= i && y0 - grow <= j + 1 && y1 + grow >= j;
    out.regions.push_back(reaches ? r : Region{});
  }
  return out;
}

int main(int argc, char** argv) {
  try {
    cli::Args a{{argv + 1, argv + argc}};
    std::string package;
    long long frame = -1;
    int width = 0, height = 0, pixels = 400, threads = std::max(1, int(std::thread::hardware_concurrency()) / 4);
    unsigned seed = 1;
    int draws = 1;  // of each blurred picture at each point
    std::string tell, screen, local;
    double per_unit = 0;
    while (a.more()) {
      const std::string k = a.next("argument");
      if (k == "--frame") frame = std::stoll(a.next(k));
      else if (k == "--size") std::tie(width, height) = cli::parse_size(a.next(k));
      else if (k == "--pixels") pixels = std::stoi(a.next(k));
      else if (k == "--draws") draws = std::stoi(a.next(k));
      else if (k == "--tell") tell = a.next(k);
      else if (k == "--screen") screen = a.next(k);
      else if (k == "--local") local = a.next(k);
      else if (k == "--cards") per_unit = std::stod(a.next(k));
      else if (k == "--seed") seed = unsigned(std::stoul(a.next(k)));
      else if (k == "--threads") threads = std::stoi(a.next(k));
      else package = k;
    }
    ir::Diagnostics said;
    const auto opened = eval::OpenedPackage::open(read_file(package), said);
    const eval::SceneEvaluator* evaluator = opened ? opened->evaluator(said) : nullptr;
    if (evaluator == nullptr) {
      for (const auto& d : said.items()) std::cerr << d.to_json() << "\n";
      return 2;
    }
    const auto scene = evaluator->evaluate(evaluator->grid().frame_start(frame));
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
    const Picture f = picture_of(opened->container(), *evaluator, scene, width, height);
    if (!tell.empty()) {
      const std::size_t comma = tell.find(',');
      const P2 p{std::stod(tell.substr(0, comma)) + 0.5, std::stod(tell.substr(comma + 1)) + 0.5};
      for (const Draw& d : f.draws) {
        const Region& r = f.regions[d.region];
        if (!covers(r, p)) continue;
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
    const OverlayImage image = Overlay(f, options).draw(Ground::Background);
    std::mt19937_64 random(seed);
    std::vector<std::size_t> chosen, edges;
    for (int j = 1; j < height; ++j)
      for (int i = 1; i < width; ++i) {
        const std::size_t p = std::size_t(j) * std::size_t(width) + std::size_t(i);
        double d = 0;
        for (std::size_t q = 0; q < 3; ++q)
          d = std::max({d, std::fabs(image.rgba[p * 4 + q] - image.rgba[p * 4 + q - 4]),
                        std::fabs(image.rgba[p * 4 + q] - image.rgba[(p - std::size_t(width)) * 4 + q])});
        if (d > 1.0 / 255) edges.push_back(p);
      }
    for (int k = 0; k < pixels; ++k)
      chosen.push_back(k % 8 == 0 || edges.empty() ? random() % (std::size_t(width) * std::size_t(height)) : edges[random() % edges.size()]);
    const int side = draws > 1 ? 4 : 16;  // points across a pixel, sixteen times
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
            std::uniform_real_distribution<double> unit(0, 1);
            const std::size_t p = chosen[std::size_t(k)];
            const int i = int(p % std::size_t(width)), j = int(p / std::size_t(width));
            const Picture here = near(f, i, j);
            const std::function<double()> random = [&] { return unit(r); };
            double sum[3] = {}, squares[3] = {};
            for (int b = 0; b < 16; ++b) {
              double part[3] = {};
              for (int s = 0; s < side * side; ++s) {
                const double x = i + (s % side + unit(r)) / side, y = j + (double(s / side) + unit(r)) / side;
                const Rgba v = at_point(here, {x, y}, true, &random, true, draws);
                part[0] += v.r / (side * side);
                part[1] += v.g / (side * side);
                part[2] += v.b / (side * side);
              }
              for (int q = 0; q < 3; ++q) {
                sum[q] += part[q] / 16;
                squares[q] += part[q] * part[q] / 16;
              }
            }
            std::scoped_lock lock(mutex);
            for (std::size_t q = 0; q < 3; ++q) {
              const double error = 255 * std::sqrt(std::max(0.0, squares[q] - sum[q] * sum[q]) / 15);
              const double off = 255 * (image.rgba[p * 4 + q] - sum[q]);
              const double bound = 6 * error + double(image.error[p * 4 + q]) + 255.0 / (16 * side * side);
              if (error > 0.02) {
                z2 += off * off / (error * error);
                ++n;
              }
              worst = std::max(worst, std::fabs(off) / bound);
              if (std::fabs(off) > bound && failed++ < 10)
                std::printf("pixel %d,%d channel %zu: area %.6f, points %.6f, off by %.3f codes (points' error %.3f, stated %.3f)\n", i, j,
                            q, image.rgba[p * 4 + q], sum[q], off, error, double(image.error[p * 4 + q]));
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
    std::printf("%d pixels of %zu regions, %zu draws: spread %.3f over %ld values (1.07 expected), worst %.2f of the bound, %d failed\n",
                pixels, f.regions.size(), f.draws.size(), n > 0 ? std::sqrt(z2 / double(n)) : 0, n, worst, failed);
    return failed > 0 ? 1 : 0;
  } catch (const Refused& e) {
    std::cerr << "refused: " << e.what() << "\n";
    return 3;
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 2;
  }
}
