// Every pipeline that the frame loop can make on this machine's GPU, each once, and all that it refuses by name, with why: the
// limit of the device that each broke. A frame loop whose set has one refused draws nothing, so one such kernel stops every
// picture on the machine, and a gate's other jobs then say so a job at a time (ci/jobs.d/c4.toml, `pipelines`).
//   pld-source-pipelines [THREADS [PACKAGE...]]
// A scene's own shaders and what reads them come with the scene: of each PACKAGE they are made beside the rest. Not here: the kernels
// generated of formulas and tables (tests/landing/first.py draws some).
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <memory>
#include <mutex>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include "palladion/gpu/gpu.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/scene/frame_program.h"

namespace {
using namespace palladion;
using Snapshot = std::shared_ptr<const graph::RegistrySnapshot>;

// Those that a daemon makes for the scenes there are (cpp/daemon/jobs/src/loop_request.cpp, drawing_of).
std::vector<Snapshot> registries(const gpu::Device& device, std::span<char* const> packages) {
  namespace source = render::source;
  const bool vulkan = device.deviceClass() == gpu::DeviceClass::VulkanCore;
  std::vector<Snapshot> out;
  const auto add = [&](Snapshot s) {
    if (s) out.push_back(s);
    return s;
  };
  for (const char* overlay : {"coverage2d", "tier0"})
    for (const bool mirrors : {true, false}) {
      source::Parts parts;
      parts.overlay = overlay, parts.rays = device.facts().rays.enabled, parts.mirrors = mirrors;
      const Snapshot base = add(source::make_registry(device.deviceClass(), parts));
      add(source::add_kernels(*base, std::make_shared<const render::exprnodes::Package>()));
      for (const auto& more : {source::add_finish, source::add_meter}) add(more(*base));
      if (vulkan) add(source::add_layers(*base));  // on a Mac a scene with a coat, a sheen or an anisotropy is refused by name
      add(source::add_two_views(*base));
      add(source::add_all_light(*base));  // none without rays
      if (overlay != std::string_view("coverage2d")) continue;
      if (vulkan) add(source::add_kept_layers(*base));
      const Snapshot world = add(source::add_world(*base)), planes = add(source::add_planes(*world));
      add(source::add_two_views(*world)), add(source::add_two_views(*planes));
      for (const char* file : packages) {
        ir::Diagnostics d;
        const auto scene = scene::OpenedScene::open_file(file, d);
        if (!scene) throw std::runtime_error(std::string(file) + " is no package");
        if (const auto shaders = source::brought_by(scene).shaders) add(source::add_shaders(*base, shaders));
      }
    }
  return out;
}

struct Asked {
  std::shared_ptr<const void> item;  // holds `desc`
  const graph::PipelineDesc* desc;
  std::string of;
};

int run(int argc, char** argv) {
  gpu::DeviceOptions options;
  options.validation = false;  // Metal's comes from the environment
  options.rays = true;
  if (const char* asked = std::getenv("PALLADION_GPU_ADAPTER")) options.adapter = asked;
  std::string why;
  const auto device = gpu::Device::create(options, &why);
  if (!device) throw std::runtime_error(why);

  std::vector<Asked> all;
  std::set<const void*> seen;
  const auto add = [&](std::shared_ptr<const void> item, const graph::Executable& e, const std::string& of) {
    if (!seen.insert(item.get()).second) return;
    for (const auto& d : e.pipelines)
      if (std::ranges::none_of(all, [&](const Asked& a) { return *a.desc == d; })) all.push_back({item, &d, of});
  };
  const auto held = registries(*device, {argv + std::min(argc, 2), argv + argc});  // so that no item's address is another's
  for (const Snapshot& r : held) {
    for (const auto& i : r->implementations())
      if (i->runs_on(device->deviceClass()) && std::ranges::all_of(i->needs, [&](const auto& n) { return n.holds(device->facts()); }))
        add(i, i->exec, i->kind + ", " + i->id);
    for (const graph::FusedForm* f : r->fused_forms())
      if (f->runs_on(device->deviceClass())) add(std::shared_ptr<const void>(r, f), f->exec, "fused form " + f->id);
  }

  const std::size_t threads = argc > 1 ? std::stoul(argv[1]) : std::max(1u, std::thread::hardware_concurrency() / 2);
  const auto from = std::chrono::steady_clock::now();
  std::atomic<std::size_t> next{0}, made{0};
  std::mutex m;
  std::vector<std::string> refused;
  const auto work = [&] {
    for (std::size_t at; (at = next++) < all.size();) {
      const std::string label = std::visit([](const auto& d) { return d.label; }, *all[at].desc);
      std::string what;
      try {
        if (graph::make_pipeline(*device, *all[at].desc)) {
          ++made;
          continue;
        }
        const std::lock_guard l(m);
        for (const gpu::Incident& i : device->errors(0).incidents)
          if (i.text.find("'" + label + "'") != std::string::npos) what = i.text;
      } catch (const std::exception& e) {
        what = e.what();
      }
      const std::lock_guard l(m);
      refused.push_back("FAIL " + label + " (" + all[at].of + "): " + (what.empty() ? "refused, and the device says nothing" : what));
      std::printf("%s\n", refused.back().c_str()), std::fflush(stdout);
    }
  };
  {
    std::vector<std::jthread> beside;
    while (beside.size() + 1 < threads) beside.emplace_back(work);
    work();
  }
  std::printf("%s: %zu of %zu pipelines made in %.0f s, %zu refused\n", device->facts().adapter.c_str(), made.load(), all.size(),
              std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count(), refused.size());
  device->wait(device->mark());
  return all.empty() || !refused.empty();
}
}  // namespace

int main(int argc, char** argv) try {
  return run(argc, argv);
} catch (const std::exception& e) {
  std::fprintf(stderr, "FAIL pld-source-pipelines: %s\n", e.what());
  return 1;
}
