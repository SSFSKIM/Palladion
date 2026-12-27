// pld-mixes: frames of packages, recorded by the frame loop as for a video and never drawn: the devices are the GPU layer's trace
// devices, which compute nothing and refuse what the layer refuses on a card (gpu/trace.h). check.py asks it and judges.
//
// A line of standard input: PACKAGE vulkan|metal 1|areas|8|8v|film FRAME... For each frame a line of JSON: where it was refused why
// ("refused"), else how many draws and dispatches it recorded, by pipeline ("runs"). The third word is the shutter's steps, as
// pld-frame-stages has them: "v" with the views that two moments need, "film" as a film is delivered. Edges are a video's, by samples,
// but in "areas", which is a sharp frame as `--edges areas` asks for it.
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "palladion/daemon/jobs/build.h"
#include "palladion/eval/scene.h"
#include "palladion/gpu/trace.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/view3d/lit.h"

namespace {
using namespace palladion;
using namespace palladion::render;
using U = std::uint32_t;
using Snapshot = std::shared_ptr<const graph::RegistrySnapshot>;
constexpr U kWidth = 320, kHeight = 180;

void require(bool ok, const std::string& why) {
  if (!ok) throw std::runtime_error(why);
}

// A kernel's report is never written here, so what judges it would refuse every frame at its first submission, and what the
// frame records after that would not be seen.
struct Unjudged : graph::Registry {
  explicit Unjudged(const graph::RegistrySnapshot& of) : Registry(of) {
    for (auto& i : implementations_)
      if (i->exec.judge) i = without(*i);
    for (auto& [id, f] : fused_)
      if (f->exec.judge) f = without(*f);
  }
  template <class T>
  static std::shared_ptr<const T> without(T item) {
    item.exec.judge = nullptr;
    return std::make_shared<const T>(std::move(item));
  }
};

// One of the devices, whose submissions end as they are made, and the engine on it.
struct Stage {
  std::unique_ptr<gpu::trace::TraceDevice> trace;
  std::atomic<bool> over{false};
  std::thread ends;
  std::unique_ptr<loop::Engine> engine;
  std::map<std::tuple<bool, bool, bool>, Snapshot> bases;  // by two views, a world, and planes in it
  loop::JobId last = 0;

  explicit Stage(gpu::DeviceClass cls) {
    gpu::DeviceOptions o;
    o.rays = true;
    trace = gpu::trace::TraceDevice::create(cls, o);
    ends = std::thread([this] {
      for (; !over; std::this_thread::sleep_for(std::chrono::microseconds(50))) trace->completeAll();
    });
    loop::EngineOptions options;
    options.poolThreads = 2;
    options.core.loadCeiling = 1'000'000;  // no guard for a machine's display: nothing here runs on a GPU
    engine = std::make_unique<loop::Engine>(trace->device(), options);
  }
  ~Stage() {
    engine.reset();
    over = true;
    ends.join();
  }
  // As the daemon has it for a video (cpp/daemon/jobs/src/loop_request.cpp, drawing_of).
  const Snapshot& base(bool two_views, bool world, bool planes) {
    auto& at = bases[{two_views, world, planes}];
    if (at) return at;
    gpu::Device& d = trace->device();
    if (two_views) at = source::add_two_views(*base(false, world, planes));
    else if (planes) at = source::add_planes(*base(false, true, false));
    else if (world) at = source::add_world(*base(false, false, false));
    else {
      source::Parts parts;
      parts.overlay = "coverage2d", parts.rays = d.facts().rays.enabled;
      at = source::make_registry(d.deviceClass(), parts);
      if (d.deviceClass() == gpu::DeviceClass::VulkanCore) at = source::add_kept_layers(*at);
    }
    return at;
  }
};

// What a package's frames are drawn with, by one shutter.
struct Made {
  loop::EngineJob job;
  std::shared_ptr<const graph::ResolvedPreset> flat;
  bool two_views = false;
};
Made make(Stage& s, const std::shared_ptr<source::SceneWorkers>& workers, const std::string& steps) {
  const auto& b = workers->brought;
  const bool areas = steps == "areas", film = steps == "film", two_views = film || steps.ends_with('v');
  gpu::Device& device = s.trace->device();
  Made made{.two_views = two_views};
  loop::EngineJob& job = made.job;
  const bool worlds = device.deviceClass() == gpu::DeviceClass::VulkanCore;  // elsewhere a frame with a layer in the world is refused by name
  Snapshot r = source::add_kernels(*s.base(two_views, worlds && b.world, worlds && b.planes), b.formulas);
  if (b.finish) r = source::add_finish(*r);
  if (b.layers) r = source::add_layers(*r);
  if (b.shaders) r = source::add_shaders(*r, b.shaders);
  if (b.rows) r = source::add_rows(*r, b.rows);
  std::string why;
  job.registry = Unjudged(*r).freeze(&why);
  require(job.registry != nullptr, why);
  const auto preset = [&](U n) {
    return source::make_preset("master-1080p", *job.registry, device, [&](schema::PresetT& p) {
      p.settings->output_width = kWidth, p.settings->output_height = kHeight;
      p.settings->shutter_steps = n, p.settings->shutter_angle = n > 1 ? 180 : 360;
      if (!areas)
        for (auto& line : p.class_preferences)
          if (view3d::cleans(line->node)) line->implementations.clear();
    });
  };
  job.preset = preset(film ? 8 : areas ? 1 : U(std::stoul(steps)));
  if (film) made.flat = preset(1);
  job.pipelines = source::warm_pipelines(*job.registry, *job.preset, device);
  return made;
}

void answer(Stage& s, const std::shared_ptr<source::SceneWorkers>& workers, const Made& made, std::int64_t frame, std::ostream& out) {
  loop::EngineJob job = made.job;
  const std::string own = std::to_string(++s.last);  // no product of a frame before
  job.renderEpoch = ir::blake3(std::span(reinterpret_cast<const std::uint8_t*>(own.data()), own.size()));
  job.spec.id = s.last, job.spec.window = 1;
  job.spec.streams.push_back({1, 0});
  const bool film = made.flat != nullptr;  // as an encoder has it, the others as a picture
  graph::TodayRoots roots{{film ? graph::OutputKind::Nv12 : graph::OutputKind::Rgba8}, false, false, made.two_views};
  roots.cards = true;
  job.source = std::make_shared<source::PackageSource>(workers, std::vector<std::int64_t>{frame}, job.registry, job.preset, s.engine->residents(), roots,
                                                       source::ViewBounds::Whole, source::Positions::Frames, std::span<const ir::Hash>{}, source::OverlayStores{},
                                                       std::shared_ptr<graph::PlanMemo>{}, made.flat);
  std::string why;
  media::LoopRawSinkOptions raw;
  raw.format = {kWidth, kHeight, {30, 1}};
  raw.layout = film ? media::BytesLayout::Nv12 : media::BytesLayout::Rgba8, raw.deliver = [](U, std::span<const std::uint8_t>) { return true; };
  job.sinks.push_back(media::createLoopRawSink(raw, &why));
  require(job.sinks.back() != nullptr, why);
  const auto before = s.trace->commands();
  const auto errors = [&] { return s.trace->device().errorCount() + s.trace->lifetimeViolations(); };
  const std::uint64_t had = errors();
  const loop::JobId id = job.spec.id;
  s.engine->add(std::move(job));
  if (!s.engine->wait(id, std::chrono::seconds(120)) || !s.engine->settle(std::chrono::seconds(60))) {
    std::cerr << "pld-mixes: a frame did not end\n";
    std::_Exit(2);
  }
  require(s.engine->failure(id) == loop::Failure::None, s.engine->failureText(id));
  require(errors() == had, "the device counted " + std::to_string(errors() - had) + " errors or frees of what a list still reads");
  out << ",\"runs\":{";
  const char* comma = "";
  for (const auto& [label, n] : s.trace->commands())
    if (const auto it = before.find(label); n != (it == before.end() ? 0 : it->second))
      out << comma << '"' << label << "\":" << n - (it == before.end() ? 0 : it->second), comma = ",";
  out << '}';
}

std::string quoted(std::string s) {
  for (char& c : s) c = c == '"' ? '\'' : c == '\\' ? '/' : c < ' ' ? ' ' : c;
  return '"' + s + '"';
}
}  // namespace

int main() try {
  std::map<std::string, std::unique_ptr<Stage>> stages;
  std::string open;
  std::shared_ptr<source::SceneWorkers> workers;
  for (std::string line; std::getline(std::cin, line);) {
    std::istringstream words(line);
    std::string package, on, steps;
    words >> package >> on >> steps;
    auto& stage = stages[on];
    if (!stage) stage = std::make_unique<Stage>(on == "metal" ? gpu::DeviceClass::AppleTile : gpu::DeviceClass::VulkanCore);
    if (package != open) {
      ir::Diagnostics diagnostics;
      const auto scene = scene::OpenedScene::open_file(package, diagnostics);
      require(scene && !diagnostics.has_errors(), "no such package: " + package);
      source::Brought given;  // the store that check.py had the packages built with
      if (const char* root = std::getenv("PALLADION_BLOB_ROOT")) given.blobs = daemon::jobs::blobs_at(root);
      workers = std::make_shared<source::SceneWorkers>(scene, given), open = package;
    }
    std::optional<Made> made;
    for (std::int64_t frame; words >> frame;) {
      std::ostringstream out;
      out << "{\"package\":" << quoted(package) << ",\"on\":\"" << on << "\",\"steps\":\"" << steps << "\",\"frame\":" << frame;
      try {
        if (!made) made = make(*stage, workers, steps);
        answer(*stage, workers, *made, frame, out);
      } catch (const std::exception& e) {
        out << ",\"refused\":" << quoted(e.what());
      }
      std::cout << out.str() << "}" << std::endl;
    }
  }
  return 0;
} catch (const std::exception& e) {
  std::cerr << "pld-mixes: " << e.what() << '\n';
  return 1;
}
