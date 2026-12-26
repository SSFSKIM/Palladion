// How a video's plan (src/plan_ahead.h) keeps up with a draw that takes a given time a picture: no device, no files.
//
//   pld-plan-times PACKAGE.pldn [--frames N] [--picture-us N] [--steps N]
//
// The draw takes the chunks as they are settled, and draws their pictures one after another, each for --picture-us (300:
// a flat 1080p picture on an L4), by the description that the plan made. One line of JSON: when the first chunk was there
// and the last picture drawn, how long the draw stood dry, what the processors spent, and how much of their time was idle
// while it did. Pin it (taskset) to as many processors as the machine in question has.
#include <sys/resource.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <thread>

#include "frame_keys.h"
#include "palladion/media/chunks.h"
#include "palladion/render/loop/engine.h"
#include "plan_ahead.h"

using namespace palladion;
using namespace palladion::daemon::jobs::detail;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

static double ms(Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }
static double spent() {
  rusage u{};
  getrusage(RUSAGE_SELF, &u);
  return double(u.ru_utime.tv_sec + u.ru_stime.tv_sec) * 1e3 + double(u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1e3;
}

int main(int argc, char** argv) {
  std::string package;
  std::int64_t frames = 0, picture_us = 300;
  std::uint32_t steps = 1;
  for (int i = 1; i < argc; ++i) {
    const auto value = [&] { return i + 1 < argc ? std::atoll(argv[++i]) : 0; };
    if (!std::strcmp(argv[i], "--frames")) frames = value();
    else if (!std::strcmp(argv[i], "--picture-us")) picture_us = value();
    else if (!std::strcmp(argv[i], "--steps")) steps = std::uint32_t(value());
    else package = argv[i];
  }
  ir::Diagnostics d;
  const auto opened = package.empty() ? nullptr : dl::PackageFrames::open(opened_packages().open(package, d), d);
  if (!opened) return std::fprintf(stderr, "usage: pld-plan-times PACKAGE.pldn [--frames N] [--picture-us N] [--steps N]\n"), 2;
  const std::vector<ChunkPackage> packages{{{package, opened->package()->container().package_hash}, facts_of(*opened)}};
  opened_scene(packages[0].file);
  const std::int64_t count = frames ? std::min(frames, packages[0].facts.frames) : packages[0].facts.frames;
  render::source::Blur blur;
  if (steps > 1) blur.shutter = {steps, 180};

  const auto start = Clock::now();
  const double before = spent();
  double first = -1, dry = 0, idle = 0;
  std::int64_t drawn = 0, again = 0;
  {
    PlanAhead plan({.packages = packages, .parts = {{0, 0, count, {}}}, .blur = blur, .rule = media::CutRule::at({60, 1}),
                    .name = [](std::span<const ir::Hash> keys) { return media::chunkKey("", {}, keys).hex(); },
                    .there = [](const PlanAhead::Chunk&) { return false; }, .give_way = {}});
    std::deque<std::int64_t> pictures;
    while (!plan.over() || !pictures.empty()) {
      const auto at = Clock::now();
      const double cpu = spent();
      for (const PlanAhead::Chunk* c : plan.take(pictures.empty() ? 1ms : 0ms))
        for (std::int64_t k = 0; k < c->count; ++k)
          if (!k || c->keys[std::size_t(k)] != c->keys[std::size_t(k - 1)]) pictures.push_back(c->first + k);
      plan.to_draw(pictures.size());
      if (pictures.empty()) {
        const double took = ms(Clock::now() - at);
        dry += took, idle += std::max(0., took * render::loop::usableCpus() - (spent() - cpu));
        continue;
      }
      if (first < 0) first = ms(at - start);
      again += !plan.description(0, pictures.front());
      pictures.pop_front(), ++drawn;
      std::this_thread::sleep_until(at + std::chrono::microseconds(picture_us));
    }
    if (plan.failed(d)) return std::fprintf(stderr, "a frame has no description\n"), 1;
  }
  const double all = ms(Clock::now() - start);
  std::printf("{\"package\": \"%s\", \"frames\": %lld, \"processors\": %u, \"picture_us\": %lld, \"first_ms\": %.1f, \"all_ms\": %.1f, "
              "\"dry_ms\": %.1f, \"idle_while_dry\": %.2f, \"cpu_ms\": %.1f, \"drawn\": %lld, \"without_description\": %lld}\n",
              package.c_str(), static_cast<long long>(count), render::loop::usableCpus(), static_cast<long long>(picture_us), first, all, dry,
              dry > 0 ? idle / (dry * render::loop::usableCpus()) : 0., spent() - before, static_cast<long long>(drawn), static_cast<long long>(again));
  return 0;
}
