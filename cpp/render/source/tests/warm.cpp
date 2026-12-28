// How long the frame loop's pipelines for a master preset take to make on a device. Once in a process, since a driver remembers them within
// one, and with a cache of the driver's that is empty where the first time ever is asked for: NVIDIA's is where
// __GL_SHADER_DISK_CACHE_PATH says, Apple's for this program is the folder org.palladion.source-warm in
// `getconf DARWIN_USER_CACHE_DIR`.
//   pld-source-warm each [LABEL...] | THREADS
// each: one after another, the time of each and whether it was kept or compiled, the slowest first; with a LABEL those alone
// whose label begins so, each told as it is made. THREADS: all of them as the daemon makes them, on that
// many. On the device that $PALLADION_GPU_ADAPTER names, or the default one. $PLD_PIPELINE_CACHE: the directory of the
// GPU layer's own cache, where each is kept as it is made; without it that cache is off. $PLD_OVERLAY: the
// 2D function by name (Parts::overlay), where it is not the usual one. $PLD_VIEWS: "two" for motion blur in 3D from two views too (Parts::two_views),
// as a film is drawn by default, and "one" for that from one view as well (Parts::middle), as `--blur-views one` asks.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "palladion/gpu/gpu.h"
#include "palladion/render/source/setup.h"

int main(int argc, char** argv) try {
  using namespace palladion;
  using Clock = std::chrono::steady_clock;
  const auto ms = [](Clock::time_point from) { return std::chrono::duration<double, std::milli>(Clock::now() - from).count(); };
  if (argc < 2 || (argc > 2 && std::string(argv[1]) != "each")) throw std::runtime_error("usage: pld-source-warm each [LABEL...] | THREADS");
  const std::string how = argv[1];
  const std::vector<std::string> only(argv + 2, argv + argc);
  gpu::DeviceOptions options;
  options.validation = false, options.rays = true;  // where it has them
  if (const char* asked = std::getenv("PALLADION_GPU_ADAPTER")) options.adapter = asked;
  if (const char* dir = std::getenv("PLD_PIPELINE_CACHE")) options.pipelineCache = dir;
  std::string why;
  const auto opened = Clock::now();
  const auto device = gpu::Device::create(options, &why);
  if (!device) throw std::runtime_error(why);
  std::printf("device %.0f ms, ", ms(opened));
  render::source::Parts parts;
  parts.rays = device->facts().rays.enabled;
  if (const char* overlay = std::getenv("PLD_OVERLAY")) parts.overlay = overlay;
  if (const std::string views = std::getenv("PLD_VIEWS") ? std::getenv("PLD_VIEWS") : ""; !views.empty()) parts.two_views = true, parts.middle = views == "one";
  const auto registry = render::source::add_kernels(*render::source::make_registry(device->deviceClass(), parts),
                                                    std::make_shared<const render::exprnodes::Package>());
  const auto preset = render::source::make_preset("master-1080p", *registry, *device);
  struct One {
    double ms;
    bool kept;
    std::string label;
  };
  std::vector<One> each;
  const auto start = Clock::now();
  if (how == "each") {
    const auto make = [&](const graph::Executable& e) {
      for (const auto& d : e.pipelines) {
        const std::string label = std::visit([](const auto& x) { return x.label; }, d);
        if (!only.empty() && std::ranges::none_of(only, [&](const std::string& o) { return label.starts_with(o); })) continue;
        const std::uint64_t kept = device->pipelineCounts().kept;
        const auto from = Clock::now();
        const bool made = graph::make_pipeline(*device, d) != nullptr;
        if (!made) throw std::runtime_error(label + " was refused");
        each.push_back({ms(from), device->pipelineCounts().kept != kept, label});
        if (!only.empty()) std::fprintf(stderr, "%8.1f  %s\n", ms(from), label.c_str());
      }
    };
    for (const auto& i : registry->implementations())
      if (i->runs_on(device->deviceClass()) && preset->group(i->kind) == i->group_id() &&
          std::ranges::all_of(i->needs, [&](const auto& n) { return n.holds(device->facts()); }))
        make(i->exec);
    for (const graph::FusedForm* f : registry->fused_forms())
      if (f->runs_on(device->deviceClass()) &&
          std::ranges::all_of(f->chain, [&](const auto& l) { return preset->group(l.kind) == l.group; }))
        make(f->exec);
  } else {
    render::source::warm_pipelines(*registry, *preset, *device, nullptr, std::uint32_t(std::stoul(how)));
  }
  std::printf("%s: %s: %.0f ms", device->facts().adapter.c_str(), how.c_str(), ms(start));
  std::printf(how == "each" ? " for %zu pipelines\n" : "\n", each.size());
  const gpu::Device::PipelineCounts counts = device->pipelineCounts();
  std::printf("%llu compiled, %llu as they were kept\n", (unsigned long long)counts.compiled, (unsigned long long)counts.kept);
  std::ranges::sort(each, std::greater{}, &One::ms);
  for (const One& x : each) std::printf("%8.1f  %s  %s\n", x.ms, x.kept ? "kept    " : "compiled", x.label.c_str());
  device->wait(device->mark());
  return 0;
} catch (const std::exception& e) {
  std::cerr << "pld-source-warm: " << e.what() << '\n';
  return 1;
}
