// pld-w3d: W-3d (palladion/perf/w3d.h) replayed through the production frame pipeline, timed
// (FD16: S3's F2, F3, F4 and F9 rows on production code).
//
//   pld-w3d [--size 1080p|4k|WxH] [--frames N] [--steps N] [--transparency abuf_px_cs|tile] [--sync derived|oracle]
//           [--slots K] [--view NAME] [--entity] [--validation] [--backend metal|vulkan] [--png DIR [--png-frames a,b,...]]
//           [--passes all|NAME,NAME,...] [--no-profile]
//   pld-w3d --fixture NAME [--frames N] [...]   the same timing of a closed-form fixture (K4.b's registry), its
//                                               one frame rendered N times at its own size and preset
//   pld-w3d --flat scene|display [--size ...] [--steps N] [--view NAME] [...]   one opaque quad over the whole
//                                               frame, scene-referred (the view runs at every pixel) or
//                                               display-referred (no view runs). A view's cost: the composite's
//                                               time on `--flat scene` under it, less under test:reinhard-w4
//
// One JSON line a run: the pipelined rate over every frame (K frames in flight), the GPU time of a
// frame from the frame pipeline's own pair of timestamps around each recording (FrameOptions::profile:
// median, 90th percentile, and how many frames had it Measured or Missing; --no-profile writes none,
// the arm the timestamps' cost is read against), per pass with --passes (FrameOptions::passes: a pair
// around every instance of each named pass, FrameStats::passes; per frame the sum over its brackets,
// median and minimum over the frames, with the brackets read and missing), the expression pre-pass's
// evaluations per frame by evaluator, the CPU time of submit (median), the A-buffer's peak demand and
// the load average. Pass names are frame.h's pass_name: prepass, tier0, step3d, opaque, build,
// resolve, tile, tile_depth, composite. Each timestamp costs GPU time and, on Metal, orders the queue
// (frame.h, FrameOptions::passes), so a split is taken a few passes at a time and its figures are read
// against the same run's fps without --passes. Before the timed pass every frame is rendered once
// (pipelines, caches, pools at their size). Validation is off unless asked: a timed run under
// validation measures the validator.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

#include <flatbuffers/flatbuffers.h>

#include <map>
#include <memory>

#include "closedform_render.h"
#include "palladion/reference/closedform_kit.h"
#include "palladion/ir/schema.h"
#include "palladion/reference/closedform.h"
#include "palladion/perf/w3d.h"
#include "palladion/reference/image.h"
#include "palladion/render/frame/frame.h"
#include "palladion/rhi/rhi.h"

namespace fr = palladion::render::frame;
namespace rhi = palladion::rhi;
namespace w3d = palladion::perf::w3d;
namespace cf = palladion::reference::closedform;
namespace S = palladion::schema;
using palladion::ir::Hash;

namespace {

struct Args {
  uint32_t width = 1920, height = 1080, frames = 120, slots = 3, steps = 8;
  std::string transparency = "abuf_px_cs", sync = "derived", backend, png, view = "AgX", fixture, flat;
  std::vector<uint32_t> png_frames = {0, 60};
  bool entity = false, validation = false, profile = true;
  uint32_t passes = 0;  // FrameOptions::passes
  uint32_t first = 0, stride = 1;  // K6.d experiments: frames first + k * stride
  bool per_frame = false;          // K6.d experiments: one line per frame on stderr
};

[[noreturn]] void usage(const std::string& why) {
  std::fprintf(stderr,
               "pld-w3d: %s\nusage: pld-w3d [--size 1080p|4k|WxH] [--frames N] [--steps N] [--transparency abuf_px_cs|tile] [--sync derived|oracle]\n"
               "               [--slots K] [--view NAME] [--entity] [--validation] [--backend metal|vulkan] [--png DIR [--png-frames a,b]]\n"
               "       pld-w3d --fixture NAME [--frames N] [...]\n"
               "       pld-w3d --flat scene|display [--size ...] [--steps N] [--view NAME] [...]\n"
               "       [--passes all|NAME,...] [--no-profile]\n",
               why.c_str());
  std::exit(2);
}

Args parse(int argc, char** argv) {
  Args a;
  for (int i = 1; i < argc; ++i) {
    const std::string k = argv[i];
    auto value = [&]() -> std::string {
      if (i + 1 >= argc) usage(k + " needs a value");
      return argv[++i];
    };
    if (k == "--size") {
      const std::string v = value();
      if (v == "1080p") a.width = 1920, a.height = 1080;
      else if (v == "4k") a.width = 3840, a.height = 2160;
      else if (std::sscanf(v.c_str(), "%ux%u", &a.width, &a.height) != 2 || !a.width || !a.height) usage("bad size " + v);
    } else if (k == "--frames") a.frames = uint32_t(std::stoul(value()));
    else if (k == "--steps") a.steps = uint32_t(std::stoul(value()));
    else if (k == "--view") a.view = value();
    else if (k == "--fixture") a.fixture = value();
    else if (k == "--flat") a.flat = value();
    else if (k == "--transparency") a.transparency = value();
    else if (k == "--sync") a.sync = value();
    else if (k == "--slots") a.slots = uint32_t(std::stoul(value()));
    else if (k == "--backend") a.backend = value();
    else if (k == "--png") a.png = value();
    else if (k == "--png-frames") {
      a.png_frames.clear();
      std::string v = value();
      for (size_t p = 0; p < v.size();) {
        const size_t q = v.find(',', p);
        a.png_frames.push_back(uint32_t(std::stoul(v.substr(p, q - p))));
        p = q == std::string::npos ? v.size() : q + 1;
      }
    } else if (k == "--passes") {
      const std::string v = value();
      if (v == "all") {
        a.passes = fr::kAllPasses;
        continue;
      }
      for (size_t p = 0; p < v.size();) {
        const size_t q = std::min(v.find(',', p), v.size());
        const std::string name = v.substr(p, q - p);
        bool found = false;
        for (size_t i = 0; i < fr::kPassCount; ++i)
          if (fr::pass_name(fr::Pass(i)) == name) a.passes |= fr::pass_bit(fr::Pass(i)), found = true;
        if (!found) usage("unknown pass " + name);
        p = q + 1;
      }
    } else if (k == "--first") a.first = uint32_t(std::stoul(value()));
    else if (k == "--stride") a.stride = uint32_t(std::stoul(value()));
    else if (k == "--per-frame") a.per_frame = true;
    else if (k == "--no-profile") a.profile = false;
    else if (k == "--entity") a.entity = true;
    else if (k == "--validation") a.validation = true;
    else usage("unknown argument " + k);
  }
  if (a.sync != "derived" && a.sync != "oracle") usage("--sync is derived or oracle");
  if (!a.flat.empty() && a.flat != "scene" && a.flat != "display" && a.flat.rfind("layers:", 0) != 0) usage("--flat is scene, display or layers:N");
  if (!a.frames || !a.slots || !a.steps) usage("--frames, --steps and --slots are at least 1");
  return a;
}

double median(std::vector<double> v) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  return v[v.size() / 2];
}
// A JSON number of milliseconds, or null when nothing was measured.
std::string ms_or_null(const std::vector<double>& v, double ms) {
  if (v.empty()) return "null";
  char b[32];
  std::snprintf(b, sizeof b, "%.4f", ms);
  return b;
}
double percentile(std::vector<double> v, double p) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  return v[std::min(v.size() - 1, size_t(p * double(v.size())))];
}

std::string load_average() {
  double l[3] = {0, 0, 0};
  if (getloadavg(l, 3) != 3) return "null";
  char b[96];
  std::snprintf(b, sizeof b, "[%.2f, %.2f, %.2f]", l[0], l[1], l[2]);
  return b;
}

}  // namespace

int main(int argc, char** argv) try {
  const Args a = parse(argc, argv);
  using clock = std::chrono::steady_clock;
  auto seconds = [](clock::time_point t0) { return std::chrono::duration<double>(clock::now() - t0).count(); };

  const auto t_build = clock::now();
  w3d::Options wo;
  wo.frames = a.first + (a.frames - 1) * a.stride + 1;
  wo.steps = a.steps;
  std::unique_ptr<w3d::Workload> work;
  std::vector<std::vector<uint8_t>> snapshots;
  std::vector<uint8_t> preset;
  const std::map<Hash, std::vector<uint8_t>>* res = nullptr;
  cf::Built fixture;
  if (!a.flat.empty()) {
    namespace kit = cf::kit;
    kit::Scene sc(a.width, a.height, a.steps);
    const bool scene = a.flat == "scene";
    if (a.flat.rfind("layers:", 0) == 0) {
      // K6.d experiments: N full-frame translucent SceneReferred quads at distinct depths, every
      // sample's list N long (a shallow or deep scene for the sort's capacity).
      const uint32_t n = uint32_t(std::stoul(a.flat.substr(7)));
      for (uint32_t k = 0; k < n; ++k)
        sc.draw(sc.quad_mesh({0, 0, double(a.width), double(a.height)}, 10.0 + 0.5 * k), 1 + k, S::RadiometricDomain::SceneReferred, true,
                {0.2 + 0.05 * (k % 8), 0.3, 0.5 - 0.03 * (k % 8)}, 0.25, {0.1, 0.1, 0.1});
    } else
    sc.draw(sc.quad_mesh({0, 0, double(a.width), double(a.height)}, 10.0), 1,
            scene ? S::RadiometricDomain::SceneReferred : S::RadiometricDomain::DisplayReferred, false, {0.5, 0.4, 0.3}, 1,
            scene ? cf::Rgb{2.0, 1.5, 1.0} : cf::Rgb{0, 0, 0});
    sc.finish(fixture, a.view, 4);
    snapshots.assign(a.frames, fixture.snapshot);
    preset = fixture.preset;
    res = &fixture.resources;
  } else if (a.fixture.empty()) {
    work = std::make_unique<w3d::Workload>(wo);
    for (uint32_t f = 0; f < a.frames; ++f) snapshots.push_back(work->snapshot(a.first + f * a.stride));
    preset = work->preset(a.width, a.height, a.view);
    res = &work->resources();
  } else {
    const cf::Fixture* fx = nullptr;
    for (const cf::Fixture& f : cf::fixtures())
      if (f.name == a.fixture) fx = &f;
    if (!fx) usage("no fixture " + a.fixture);
    fixture = fx->build();
    snapshots.assign(a.frames, fixture.snapshot);
    preset = fixture.preset;
    res = &fixture.resources;
  }
  const double build_s = seconds(t_build);

  rhi::DeviceOptions o;
  o.validation = a.validation;
  o.sync = a.sync == "oracle" ? rhi::SyncMode::Oracle : rhi::SyncMode::Derived;
  o.onError = [](const char*) {};  // counted (errorCount), not printed: a message can name a local path
  rhi::Backend backend =
#ifdef __APPLE__
      rhi::Backend::Metal;
#else
      rhi::Backend::Vulkan;
#endif
  if (a.backend == "metal") backend = rhi::Backend::Metal;
  else if (a.backend == "vulkan") backend = rhi::Backend::Vulkan;
  else if (!a.backend.empty()) usage("unknown backend " + a.backend);
  auto dev = rhi::createDevice(backend, o);
  if (!dev) throw std::runtime_error("no device");
  if (a.validation && !dev->caps().validation) throw std::runtime_error("validation is not active");

  fr::FrameOptions fo;
  fo.profile = a.profile;  // FrameStats::gpu_ns
  fo.passes = a.passes;    // FrameStats::passes
  fo.slots = a.slots;
  fr::FrameRenderer r(*dev, fr::testing::resolve(preset, dev->caps(), a.transparency), fo);
  auto input = [&](uint32_t f) {
    fr::FrameInput in;
    in.snapshot = snapshots[f];
    in.resources = [res](const Hash& h) -> std::span<const uint8_t> {
      auto it = res->find(h);
      return it == res->end() ? std::span<const uint8_t>() : std::span<const uint8_t>(it->second);
    };
    in.entity = a.entity;
    return in;
  };

  // One pass over every frame, K in flight; the frame's stats as finish reports them.
  std::vector<fr::FrameStats> stats(a.frames);
  auto pass = [&](bool keep_png) {
    std::deque<std::pair<fr::Ticket, uint32_t>> queue;
    auto drain_one = [&] {
      const auto [ticket, f] = queue.front();
      queue.pop_front();
      const fr::FrameOutput out = r.finish(ticket);
      stats[f] = out.stats;
      if (keep_png && std::find(a.png_frames.begin(), a.png_frames.end(), f) != a.png_frames.end()) {
        const fr::CpuFrame c = r.read(out);
        palladion::reference::ImageU8 img;
        img.width = int(c.width), img.height = int(c.height), img.channels = 4;
        img.v = c.rgba8;
        palladion::reference::write_png((std::filesystem::path(a.png) / ("w3d-" + a.transparency + "-" + std::to_string(f) + ".png")).string(), img);
      }
    };
    for (uint32_t f = 0; f < a.frames; ++f) {
      if (queue.size() == a.slots) drain_one();
      queue.emplace_back(r.submit(input(f)), f);
    }
    while (!queue.empty()) drain_one();
  };
  if (!a.png.empty()) std::filesystem::create_directories(a.png);
  const auto t_warm = clock::now();
  pass(!a.png.empty());
  const double warm_s = seconds(t_warm);
  const rhi::SyncCounters sync0 = dev->syncCounters();
  const auto t_run = clock::now();
  pass(false);
  const double run_s = seconds(t_run);
  const rhi::SyncCounters sync1 = dev->syncCounters();
  auto per_frame = [&](uint64_t a1, uint64_t a0) { return double(a1 - a0) / a.frames; };

  if (a.per_frame)
    for (uint32_t f = 0; f < a.frames; ++f) {
      const fr::FrameStats& s = stats[f];
      std::fprintf(stderr, "{\"frame\": %u, \"gpu_ms\": %.4f, \"nodes\": %llu, \"layers\": %u, \"unresolved\": %llu, \"renders\": %u",
                   a.first + f * a.stride, s.gpu_time == fr::GpuTime::Measured ? double(s.gpu_ns) * 1e-6 : -1.0, (unsigned long long)s.nodes,
                   s.max_layers, (unsigned long long)s.unresolved, unsigned(s.renders));
      for (size_t i = 0; i < fr::kPassCount; ++i)
        if (s.passes[i].measured && !s.passes[i].missing)
          std::fprintf(stderr, ", \"%s\": %.4f", std::string(fr::pass_name(fr::Pass(i))).c_str(), double(s.passes[i].ns) * 1e-6);
      std::fprintf(stderr, "}\n");
    }
  std::vector<double> gpu, cpu;
  std::vector<std::vector<double>> pass_ms(fr::kPassCount);
  std::vector<uint64_t> pass_measured(fr::kPassCount), pass_missing(fr::kPassCount);
  uint64_t gpu_measured = 0, gpu_missing = 0, prepass_tape = 0, prepass_kernel = 0;
  uint64_t renders = 0, nodes = 0, unresolved = 0;
  uint32_t layers = 0, bands = 0;
  uint64_t tier1_bytes = 0;
  for (const fr::FrameStats& s : stats) {
    if (s.gpu_time == fr::GpuTime::Measured) gpu.push_back(double(s.gpu_ns) * 1e-6), ++gpu_measured;
    if (s.gpu_time == fr::GpuTime::Missing) ++gpu_missing;
    for (size_t i = 0; i < fr::kPassCount; ++i) {
      const fr::PassTime& t = s.passes[i];
      // A frame's figure for a pass is the sum over its brackets, kept only when none of them was missing.
      if (t.measured && !t.missing) pass_ms[i].push_back(double(t.ns) * 1e-6);
      pass_measured[i] += t.measured;
      pass_missing[i] += t.missing;
    }
    prepass_tape += s.prepass_tape;
    prepass_kernel += s.prepass_kernel;
    cpu.push_back(double(s.cpu_submit_ns) * 1e-6);
    renders += s.renders;
    nodes = std::max(nodes, s.nodes);
    unresolved = std::max(unresolved, s.unresolved);
    layers = std::max(layers, s.max_layers);
    bands = std::max(bands, s.bands);
    tier1_bytes = std::max(tier1_bytes, s.tier1_bytes);
  }
  std::string passes;
  for (size_t i = 0; i < fr::kPassCount; ++i) {
    if (!(a.passes & fr::pass_bit(fr::Pass(i)))) continue;
    const std::vector<double>& v = pass_ms[i];
    char b[256];
    std::snprintf(b, sizeof b, "%s\"%s\": {\"ms_median\": %s, \"ms_min\": %s, \"frames\": %zu, \"measured\": %llu, \"missing\": %llu}",
                  passes.empty() ? "" : ", ", std::string(fr::pass_name(fr::Pass(i))).c_str(), ms_or_null(v, median(v)).c_str(),
                  ms_or_null(v, v.empty() ? 0.0 : *std::min_element(v.begin(), v.end())).c_str(), v.size(),
                  (unsigned long long)pass_measured[i], (unsigned long long)pass_missing[i]);
    passes += b;
  }
  const w3d::Summary sm = work ? work->summary() : w3d::Summary{};
  const S::PresetSettings& ps = *flatbuffers::GetRoot<S::Preset>(preset.data())->settings();
  std::printf(
      "{\"workload\": \"%s\", \"backend\": \"%s\", \"view\": \"%s\", \"transparency\": \"%s\", \"sync\": \"%s\", \"slots\": %u, \"width\": %u, "
      "\"height\": %u, \"frames\": %u, \"steps\": %u, \"entity\": %s, \"validation\": %s, \"fps\": %.2f, \"ms_per_frame\": %.3f, "
      "\"profile\": %s, \"gpu_ms_median\": %s, \"gpu_ms_p90\": %s, \"gpu_ms_min\": %s, \"gpu_ms_max\": %s, \"gpu_measured\": %llu, "
      "\"gpu_missing\": %llu, \"passes\": {%s}, \"prepass_tape_per_frame\": %.2f, \"prepass_kernel_per_frame\": %.2f, "
      "\"barriers_per_frame\": %.1f, \"layout_changes_per_frame\": %.1f, \"cpu_submit_ms_median\": %.3f, \"renders\": %llu, \"nodes_max\": %llu, "
      "\"unresolved_max\": %llu, \"layers_max\": %u, \"bands_max\": %u, \"tier1_mib\": %.1f, \"draws\": %u, \"cards\": %u, \"glyphs\": %u, "
      "\"triangles\": %llu, \"build_s\": %.2f, \"warm_s\": %.2f, \"backend_messages\": %llu, \"load\": %s}\n",
      !a.flat.empty() ? (a.flat == "scene" ? "flat scene" : a.flat == "display" ? "flat display" : a.flat.c_str()) : a.fixture.empty() ? "W-3d" : a.fixture.c_str(), rhi::backendName(backend), ps.view_transform()->c_str(), a.transparency.c_str(),
      a.sync.c_str(), a.slots, ps.output_width(), ps.output_height(), a.frames, ps.shutter_steps(),
      a.entity ? "true" : "false", a.validation ? "true" : "false", double(a.frames) / run_s, run_s * 1e3 / a.frames,
      a.profile ? "true" : "false", ms_or_null(gpu, median(gpu)).c_str(), ms_or_null(gpu, percentile(gpu, 0.9)).c_str(),
      ms_or_null(gpu, gpu.empty() ? 0.0 : *std::min_element(gpu.begin(), gpu.end())).c_str(),
      ms_or_null(gpu, gpu.empty() ? 0.0 : *std::max_element(gpu.begin(), gpu.end())).c_str(), (unsigned long long)gpu_measured,
      (unsigned long long)gpu_missing, passes.c_str(), double(prepass_tape) / a.frames, double(prepass_kernel) / a.frames, per_frame(sync1.barriers, sync0.barriers),
      per_frame(sync1.layoutTransitions, sync0.layoutTransitions), median(cpu), (unsigned long long)renders, (unsigned long long)nodes, (unsigned long long)unresolved, layers,
      bands, double(tier1_bytes) / (1024.0 * 1024.0), sm.draws, sm.cards, sm.glyphs, (unsigned long long)(sm.triangles_opaque + sm.triangles_translucent), build_s, warm_s,
      (unsigned long long)dev->errorCount(), load_average().c_str());
  return dev->errorCount() ? 1 : 0;
} catch (const std::exception& e) {
  std::fprintf(stderr, "pld-w3d: %s\n", e.what());
  return 1;
}
