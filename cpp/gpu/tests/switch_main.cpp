// pld-gpu-switch: how soon the device goes over to another process's work while one of ours runs.
//   hold X Y ITERS DISPATCHES SUBMITS   so many groups of 64 along x and y, each busy for ITERS turns
//   draw X Y ITERS COPIES SUBMITS DRAWS one draw, or DRAWS in one pass, of COPIES triangles over a target of X x Y, each pixel busy for ITERS turns
//   wild read|write HEX                 one group whose 64 threads read or write a word each at that address, plus our own buffer's
//                                       where it begins with +
//   ping SECONDS                        a small dispatch at a time, and how long each took from its submission on
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

#include "battery/battery.h"

using namespace palladion::gpu;
using namespace palladion::gpu::battery;
using Clock = std::chrono::steady_clock;

int main(int argc, char** argv) {
  const auto arg = [&](int k) { return k < argc ? std::strtoull(argv[k], nullptr, 10) : 0ull; };
  const bool hold = argc > 1 && std::string(argv[1]) == "hold";
  DeviceOptions o = testkit::options();
  o.validation = false, o.submissionTiming = true;
  std::string why;
  auto d = testkit::open(o, &why);
  if (!d) return std::fprintf(stderr, "%s\n", why.c_str()), 1;
  const auto write = d->computePipeline({palladion::gpu::battery::basics(), "csWrite", "busy"});
  const std::uint32_t x = hold ? std::uint32_t(arg(2)) : 1, y = hold ? std::uint32_t(arg(3)) : 1, dispatches = hold ? std::uint32_t(arg(5)) : 1;
  const auto begun = Clock::now();
  const auto run = [&](std::uint32_t iters) {
    Builder b;
    const std::uint32_t s = b.scratch(std::uint64_t(x) * 256);
    b.compute({{s, W, kStageCompute}});
    const PassGraph g = b.build();
    auto f = testkit::admit(*d, g);
    auto r = d->record(f, g);
    PassEncoder* e = r->list(0)->compute(0);
    WritePush w;
    w.dst = e->address(0), w.n = x * 64, w.iters = iters;
    for (std::uint32_t k = 0; k < dispatches; ++k) e->dispatch(write.get(), &w, sizeof w, x, y);
    e->end();
    r->list(0)->end();
    const SegmentRef ref{r, 0};
    const Completion c = d->wait(d->submit({&ref, 1}));
    f->release();
    if (c.outcome != Outcome::Completed) std::printf("%s: lost, %.1f s after its first\n", argv[1], std::chrono::duration<double>(Clock::now() - begun).count()), std::fflush(stdout), std::_Exit(3);
    return double(c.gpuEndNs - c.gpuStartNs) / 1e6;
  };
  run(1);
  if (argc > 3 && std::string(argv[1]) == "wild") {
    const auto add = d->computePipeline({palladion::gpu::battery::basics(), "csScaleAdd", "wild"});
    const bool write = std::string(argv[2]) == "write";
    Builder b;
    const std::uint32_t s = b.scratch(1 << 20);
    b.compute({{s, W, kStageCompute}});
    const PassGraph g = b.build();
    auto f = testkit::admit(*d, g);
    auto r = d->record(f, g);
    PassEncoder* e = r->list(0)->compute(0);
    const std::uint64_t own = e->address(0), at = argv[3][0] == '+' ? own + std::strtoull(argv[3] + 1, nullptr, 16) : std::strtoull(argv[3], nullptr, 16);
    WritePush w;
    w.dst = write ? at : own, w.src = write ? own : at, w.n = 64, w.scale = 1, w.iters = 1;
    e->dispatch(add.get(), &w, sizeof w, 1, 1);
    e->end();
    r->list(0)->end();
    const SegmentRef ref{r, 0};
    const auto t = Clock::now();
    const Completion c = d->wait(d->submit({&ref, 1}));
    std::printf("wild %s at %llx (our buffer is at %llx): %s after %.0f ms\n", argv[2], (unsigned long long)at, (unsigned long long)own,
                c.outcome == Outcome::Completed ? "went through" : "lost", std::chrono::duration<double, std::milli>(Clock::now() - t).count());
    std::fflush(stdout);
    std::_Exit(c.outcome == Outcome::Completed ? 0 : 3);
  }
  if (argc > 1 && std::string(argv[1]) == "draw") {
    Kernels k(*d);
    auto draw = k.render(palladion::gpu::battery::basics(), "vsFull", "fsBusy", Format::R32Uint);
    const std::uint32_t w = std::uint32_t(arg(2)), h = std::uint32_t(arg(3));
    for (std::uint32_t n = 0; n < arg(6); ++n) {
      Builder b;
      const std::uint32_t t = b.texture(kTexColorTarget | kTexCopySrc, Format::R32Uint, w, h), back = b.readback(std::uint64_t(w) * h * 4);
      b.render({{t, W, kStageColorTarget}});
      b.copy(t, back);
      const PassGraph g = b.build();
      auto f = testkit::admit(*d, g);
      auto r = d->record(f, g);
      Attachment a;
      PassEncoder* e = r->list(0)->render(0, {&a, 1}, RenderArea{0, 0, w, h});
      DrawPush p{0, std::uint32_t(arg(4)), 0};
      for (std::uint32_t j = 0; j < std::max<std::uint32_t>(1, std::uint32_t(arg(7))); ++j) e->draw(draw.get(), &p, sizeof p, 3, std::uint32_t(arg(5)));
      e->end();
      r->list(0)->copy(1, 0, 0, 0);
      r->list(0)->end();
      const SegmentRef ref{r, 0};
      const Completion c = d->wait(d->submit({&ref, 1}));
      f->release();
      if (c.outcome != Outcome::Completed) return std::fprintf(stderr, "lost\n"), 3;
      std::printf("draw %u x %u pixels, %llu turns, %llu triangles: %.1f ms\n", w, h, arg(4), arg(5), double(c.gpuEndNs - c.gpuStartNs) / 1e6);
    }
    return 0;
  }
  if (hold) {
    for (std::uint32_t k = 0; k < arg(6); ++k) std::printf("hold %u x %u groups, %llu turns, %u dispatches: %.1f ms\n", x, y, arg(4), dispatches, run(std::uint32_t(arg(4))));
    return 0;
  }
  std::vector<double> all;
  const auto from = Clock::now();
  while (Clock::now() - from < std::chrono::seconds(arg(2))) {
    const auto t = Clock::now();
    run(1);
    all.push_back(std::chrono::duration<double, std::milli>(Clock::now() - t).count());
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  std::ranges::sort(all);
  std::printf("ping %zu: median %.2f, 9 in 10 %.2f, 99 in 100 %.1f, longest", all.size(), all[all.size() / 2], all[all.size() * 9 / 10], all[all.size() * 99 / 100]);
  for (std::size_t k = 0; k < std::min<std::size_t>(5, all.size()); ++k) std::printf(" %.1f", all[all.size() - 1 - k]);
  std::printf(" ms\n");
}
