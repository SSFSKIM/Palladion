// Chunks drawn by the frame loop (chunk_path.h; C12's plan, M3): the daemon's own gpu::Device, one engine a request, and
// the loop's sinks. The present renderer's rhi::Device may stand beside it with memory of its own (render_job.h, gpu()).
//
// While an engine runs, nothing else allocates on its device. So a request loads the package's meshes and makes the
// encoder's surfaces first, then makes the engine with what the budget has left, and lets it settle before it goes. The
// device, its pipelines, the encoder's host and the last session stay for the next request.
#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <future>
#include <map>
#include <mutex>
#include <thread>
#include <utility>

#include "chunk_path.h"
#include "palladion/daemon/ipc/frame_path.h"
#include "palladion/gpu/gpu.h"
#include "palladion/graph/today.h"
#include "palladion/ir/look.h"
#ifdef PLD_LOOP_ENCODER
#include "palladion/media/loop_encoder.h"
#endif
#include "palladion/media/loop_sinks.h"
#include "palladion/media/sink.h"
#include "palladion/render/coverage2d/frame_data.h"
#include "palladion/render/frame/view_transform.h"
#include "palladion/render/loop/engine.h"
#include "palladion/render/source/meshes.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/scene/frame_program.h"

namespace palladion::daemon::jobs::detail {
namespace {

namespace loop = palladion::render::loop;
namespace source = palladion::render::source;
using namespace std::chrono_literals;

// An engine has nothing left to do once its jobs ended, so one that has not settled by then never will.
constexpr auto kSettles = 60s;

// What the frames of one 2D function are drawn with.
struct Drawing {
  std::shared_ptr<const graph::RegistrySnapshot> registry;  // every scene's part, which names the frames' epoch
  std::shared_ptr<const graph::RegistrySnapshot> plain;     // with no formula's kernels: a scene's that has none
  // The plain one's by the groups a preset chose, being made since the first request for one, which is a plan: beside the
  // frames' keys. Asked for by make(), before anything is drawn. The process's end waits for no thread of it
  // (palladiond.cpp).
  using Pipelines = std::shared_future<std::shared_ptr<const graph::Pipelines>>;
  std::map<std::string, Pipelines> pipelines;
};

struct LoopGpu {
  std::unique_ptr<gpu::Device> device;
  std::string kept_in;  // where the device's pipelines wait for the next daemon; empty: nowhere
  std::map<std::string, Drawing> drawings;  // by the function's name, each made when first asked for
#ifdef PLD_LOOP_ENCODER
  std::shared_ptr<media::LoopEncoderHost> host;
  std::shared_ptr<media::LoopEncoder> encoder;
#endif
};

std::string setting(const char* name) {
  const char* v = std::getenv(name);
  return v ? v : "";
}

// The folder under the first request's cache root for the pipelines of the daemons to come, made here. Every build's are in
// it, since most of one build's are the last one's too; past the bound all go, and the next daemon compiles once more.
// They are saved with a preset's, once a daemon as a rule: a file rewritten for each formula edited is worth less.
std::string pipelines_folder([[maybe_unused]] const std::filesystem::path& cache_root) {
#ifndef __APPLE__  // whose system keeps a program's by itself, and whose layer would save them only at a close
  constexpr std::uintmax_t kBound = 32u << 20;  // a preset's are 5 MB, and the driver reads all at a daemon's start
  if (cache_root.empty()) return {};
  namespace fs = std::filesystem;
  const fs::path dir = cache_root / "pipelines";
  std::error_code ec;
  fs::create_directories(dir, ec);
  if (ec) return {};
  std::uintmax_t bytes = 0;
  std::vector<fs::path> files;
  for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code gone;  // another daemon's, moved to its place meanwhile
    if (const auto size = it->file_size(gone); !gone) bytes += size, files.push_back(it->path());
  }
  if (bytes > kBound)
    for (const fs::path& f : files) fs::remove(f, ec);
  return dir.string();
#else
  return {};
#endif
}

// The daemon's one device on this path. Never destroyed, as gpu()'s is not: the process's end releases it.
LoopGpu& loop_state() {
  static LoopGpu& g = *new LoopGpu;
  return g;
}
LoopGpu& loop_gpu(const std::filesystem::path& cache_root) {
  LoopGpu& g = loop_state();
  if (g.device) return g;
  gpu::DeviceOptions o;
#ifdef __APPLE__
  o.validation = setting("MTL_DEBUG_LAYER") == "1" && setting("MTL_SHADER_VALIDATION") == "1";
#else
  o.validation = setting("PALLADION_GPU_VALIDATION") == "1";
#endif
  // Part of a device's name. For the checks: the CPU's driver is taken only when it is asked for ("llvmpipe").
  o.adapter = setting("PALLADION_GPU_ADAPTER");
  // A machine's cap on what the frames of a job may take, in MB, where others need the device's memory too.
  if (const std::string mb = setting("PALLADION_LOOP_FRAMES_MB"); !mb.empty())
    o.budgets.frame = std::max<std::uint64_t>(1, std::strtoull(mb.c_str(), nullptr, 10)) << 20;
  o.pipelineCache = pipelines_folder(cache_root);
  std::string why;
  std::unique_ptr<gpu::Device> device = gpu::Device::create(o, &why);
  if (!device) throw LoopRefusal("the frame loop has no device on this host: " + why);
  end_at_once();  // palladiond.cpp says why
  const gpu::DeviceFacts& f = device->facts();
  std::fprintf(stderr, "palladiond: device: backend=%s adapter=%s driver=%s validation=%s\n",
               gpu::backendName(f.backend), f.adapter.c_str(), f.driver.c_str(),
               device->validationState().on() ? "on" : "off");
  if (device->errorCount())
    throw JobError("the device reported " + std::to_string(device->errorCount()) + " error(s) while it was created");
  g.device = std::move(device);
  g.kept_in = o.pipelineCache;
  return g;
}

// The request's 2D function, by its name in make_registry's Parts.
std::string overlay_of(const W::RenderSettings* s) {
  const std::string asked = overlay_name(s);
  return asked.empty() ? render::coverage2d::kGroup : asked;
}

// A registry names the epoch, so the frames and chunks of two functions never share a key.
Drawing& drawing_of(LoopGpu& g, const std::string& overlay) {
  if (const auto it = g.drawings.find(overlay); it != g.drawings.end()) return it->second;
  // Not one of N5's members either: the epoch does not tell them apart.
  if (overlay != ipc::kTodaysOverlay && overlay != render::coverage2d::kGroup)
    throw JobError(std::string(ipc::kOverlayVar) + "=" + overlay.substr(0, 40) + " names no 2D function: \"" +
                   render::coverage2d::kGroup + "\" is N5's, which unset is too, and \"" + ipc::kTodaysOverlay + "\" today's");
  source::Parts parts;
  parts.overlay = overlay;
  Drawing d;
  d.registry = source::make_registry(g.device->deviceClass(), parts);
  d.plain = source::add_kernels(*d.registry, std::make_shared<const render::exprnodes::Package>());
  return g.drawings.emplace(overlay, std::move(d)).first->second;
}

// Into the log: what the backend reported since it had counted `before` errors.
void tell_errors(const gpu::Device& device, std::uint64_t before) {
  int told = 0;
  for (const gpu::Incident& i : device.errors(before).incidents)
    if (told++ < 20) std::fprintf(stderr, "palladiond: backend error: %s: %s\n", i.codeName.c_str(), i.text.c_str());
}

// A preset's pipelines: started, or started again where that failed. The driver's reason is in the log, since the request
// that meets the failure may count its errors from after it.
Drawing::Pipelines warm(LoopGpu& g, Drawing& by, const std::shared_ptr<const graph::ResolvedPreset>& preset) {
  std::string groups;
  for (const auto& i : preset->table.implementations) groups += i->node + "=" + i->group + ";";
  // Where they are there; null while they are made, or where that failed.
  const auto made_by = [](const Drawing::Pipelines& p) -> std::shared_ptr<const graph::Pipelines> {
    if (p.wait_for(0s) == std::future_status::ready) try {
        return p.get();
      } catch (const std::exception&) {
      }
    return nullptr;
  };
  if (const auto it = by.pipelines.find(groups);
      it != by.pipelines.end() && (it->second.wait_for(0s) != std::future_status::ready || made_by(it->second)))
    return it->second;
  std::shared_ptr<const graph::Pipelines> base;  // another preset's, for what both use
  for (const auto& [_, other] : by.pipelines)
    if (!base) base = made_by(other);
  return by.pipelines[groups] = std::async(std::launch::async, [&g, plain = by.plain, preset, base] {
    const auto start = std::chrono::steady_clock::now();
    const std::uint64_t before = g.device->errorCount();
    try {
      auto made = source::warm_pipelines(*plain, *preset, *g.device, base.get());
      std::fprintf(stderr, "palladiond: the frame loop's %zu pipelines were ready in %.2f s, %zu of them made\n", made->size(),
                   seconds_since(start), made->created());
      tell_errors(*g.device, before);
      if (!g.kept_in.empty() && !g.device->savePipelines())
        std::fprintf(stderr, "palladiond: the pipelines could not be kept in %s\n", g.kept_in.c_str());
      return made;
    } catch (...) {
      tell_errors(*g.device, before);
      throw;
    }
  });
}

[[noreturn]] void end_daemon(const JobRequest& q, const std::string& why) {
  std::fprintf(stderr, "palladiond: %s\n", why.c_str());
  if (!q.hung) std::_Exit(EXIT_FAILURE);
  (*q.hung)(why);
  for (;;) std::this_thread::sleep_for(1h);  // the daemon ends with this thread still here
}

// The request's engine. However the request ends, its jobs end and settle first: no callback of the device's may reach an
// engine that is gone.
class Running {
 public:
  Running(const JobRequest& q, gpu::Device& device, const loop::EngineOptions& o) : engine(device, o), q_(q) {}
  ~Running() {
    if (last_) engine.cancel(last_);
    settle();
  }
  loop::JobId add(loop::EngineJob job) {
    job.spec.id = ++last_;
    engine.add(std::move(job));
    return last_;
  }
  void settle() {
    if (!engine.settle(kSettles)) end_daemon(q_, "the frame loop did not settle after a job; the daemon ends");
  }
  loop::Engine engine;

 private:
  const JobRequest& q_;
  loop::JobId last_ = 0;
};

#ifdef PLD_LOOP_ENCODER
// The encoder's bytes, into a file for each chunk. bytes() and written() are its collecting thread's.
class PartFiles {
 public:
  explicit PartFiles(std::span<const ChunkFile> files) : files_(files) {}
  ~PartFiles() {
    if (out_) std::fclose(out_);
  }
  void bytes(std::uint32_t part, std::span<const std::uint8_t> b) {
    if (failed_) return;
    if (!out_ && !(out_ = std::fopen(files_[part].path.c_str(), "wb"))) return fail(part);
    if (std::fwrite(b.data(), 1, b.size(), out_) != b.size()) fail(part);
  }
  void written(std::uint32_t part) {
    if (failed_) return;
    if (std::fclose(std::exchange(out_, nullptr)) != 0) return fail(part);
    std::lock_guard l(m_);
    whole_.push_back(part);
  }
  // From any thread: the parts whole since the last call, and why one could not be written.
  std::vector<std::uint32_t> take() {
    std::lock_guard l(m_);
    return std::exchange(whole_, {});
  }
  std::string failure() const {
    std::lock_guard l(m_);
    return failure_;
  }

 private:
  void fail(std::uint32_t part) {
    const std::string why = std::strerror(errno);
    failed_ = true;
    std::lock_guard l(m_);
    failure_ = "writing " + files_[part].path.string() + ": " + why;
  }
  const std::span<const ChunkFile> files_;
  std::FILE* out_ = nullptr;
  bool failed_ = false;
  mutable std::mutex m_;
  std::vector<std::uint32_t> whole_;
  std::string failure_;
};
#endif

class LoopChunks final : public ChunkPath {
 public:
  explicit LoopChunks(const ChunkAsk& a) : a_(a), g_(loop_gpu(a.q.roots.cache)), by_(drawing_of(g_, overlay_of(a.settings))),
                                       errors_(g_.device->errorCount()) {
    preset_ = preset_on(*by_.plain);
    if (const std::string overlay = overlay_of(a.settings); preset_->group("engine.overlay2d") != overlay)
      throw LoopRefusal("preset " + preset_name(a.settings) + " does not draw with the 2D function " + overlay);
    m_.format = video_format(a.package, *preset_->table.settings, a.job);
    m_.stream = a.sink == "hardware" ? hardware_stream() : readback_stream();
    const ir::Hash build = build_id(a.q);
    m_.render_epoch = source::render_epoch(build, *by_.registry, *g_.device);
    m_.preset_key = preset_->key;
    m_.shader_pack = by_.registry->content_hash();
    // The configuration that the present renderer's names is the loop's too. Its colour code is the build's, which is in
    // the epoch, and in engine_build where a chunk made elsewhere is judged.
    m_.colour_config = render::frame::colour_configuration_hash();
    m_.backend = gpu::backendName(g_.device->facts().backend);
    m_.device = m_.backend + " " + g_.device->facts().adapter;
    m_.shutter_steps = std::max(1u, preset_->table.settings->shutter_steps);
    warm(g_, by_, preset_);
  }

  const ChunkMaker& maker() const override { return m_; }
  std::uint32_t errors() const override { return std::uint32_t(g_.device->errorCount() - errors_); }

  ChunkCounts draw(const ChunkOrder& order, ir::Diagnostics& d) override {
    if (order.cache_write)
      d.add(ir::code("FRAME_CACHE_UNUSED"), "the frame loop keeps no frames yet, so none was stored or looked up");
    std::size_t whole = 0;
    ChunkOrder counted = order;
    counted.whole = [&](std::size_t i) { order.whole(i), ++whole; };
    for (bool again = false;; again = true) try {
        return drawn(counted);
      } catch (const LoopRefusal& e) {
        ended();
        if (errors()) throw JobError(in_job(e.what()));  // something did fail
        // It may be the daemon's own other renderer that holds the memory.
        if (again || whole || !drop_present_renderers()) throw LoopRefusal(in_job(e.what()));
        std::fprintf(stderr, "palladiond: the frame loop tries again without what the present renderer kept: %s\n", e.what());
        for (ChunkFile& f : order.files) f.sources.clear();
      } catch (const std::runtime_error& e) {
        ended();
        throw JobError(in_job(e.what()));
      }
  }

 private:
  // After a draw that did not end well.
  void ended() {
#ifdef PLD_LOOP_ENCODER
    g_.encoder.reset();  // one that failed takes no other stream
    if (g_.host && !g_.host->opened().empty()) g_.host.reset();
#endif
    tell_errors(*g_.device, errors_);
  }
  std::string in_job(const std::string& why) const { return why.starts_with(a_.job) ? why : std::string(a_.job) + ": " + why; }

  // A job of the loop's that did not finish: refused where it asked for what the loop cannot make or never has the memory
  // for, or the encoder never opened.
  [[noreturn]] void not_drawn(const source::PreloadedStore& meshes, const loop::Engine& engine, loop::Failure failure,
                              const std::string& why) const {
    if ((failure == loop::Failure::Impossible || failure == loop::Failure::Instantiation) && !engine.faulted() &&
        !meshes.failed())
      throw LoopRefusal(why);
#ifdef PLD_LOOP_ENCODER
    if (failure == loop::Failure::Sink && a_.sink == "hardware" && g_.encoder && !g_.encoder->opened().empty())
      throw LoopRefusal(why);
#endif
    throw JobError(why);
  }

  std::shared_ptr<const graph::ResolvedPreset> preset_on(const graph::RegistrySnapshot& registry) const {
    const std::uint32_t w = a_.settings ? a_.settings->width() : 0, h = a_.settings ? a_.settings->height() : 0;
    const std::string name = preset_name(a_.settings), look = look_name(a_.settings);
    const std::string_view view = ir::look_view_transform(look);
    if (!look.empty() && view.empty()) throw JobError("no look \"" + look.substr(0, 40) + "\" (" + std::string(ir::kLookNames) + ")");
    try {
      return source::make_preset(name, registry, *g_.device, [&](schema::PresetT& p) {
        if (w && h) p.settings->output_width = w, p.settings->output_height = h;
        if (!view.empty()) p.settings->view_transform = view;
      });
    } catch (const std::runtime_error& e) {
      throw LoopRefusal("preset " + name + ": " + e.what());
    }
  }

  std::string hardware_stream() {
#ifdef PLD_LOOP_ENCODER
    std::string why;
    // Opens beside the plan: most of what a first session costs.
    if (!g_.host) g_.host = media::createLoopEncoderHost(*g_.device, &why);
    if (!g_.host) throw LoopRefusal(std::string(a_.job) + ": no hardware sink on this device: " + why);
    media::LoopEncoderOptions o;
    o.format = m_.format;
    return media::streamSettings(o);
#else
    throw LoopRefusal(std::string(a_.job) + ": the frame loop has no hardware encoder on this platform yet; --sink readback "
                      "makes a lossless video");
#endif
  }
  // The loop's command line is the present sink's (cpp/media's readback_args.h), and so is its name.
  std::string readback_stream() const {
    media::ReadbackSinkOptions o;
    o.format = m_.format;
    o.layout = media::FrameLayout::Rgba8;
    return media::streamSettings(o);
  }

  void refuse_on_errors() const {
    if (const std::uint32_t n = errors())
      throw JobError(std::string(a_.job) + ": the GPU backend reported " + std::to_string(n) +
                     " error(s) during this job (see palladiond's log), so its frames are not trusted");
  }

  // Where each file's frames came from: a run of equal frames is drawn at its first.
  static void tell_sources(const source::PackageSource& s, std::span<ChunkFile> files) {
    std::size_t file = 0;
    for (std::uint32_t pos = 0; pos < s.positions(); ++pos)
      for (std::uint32_t k = 0; k < s.frames(0, pos); ++k) {
        while (std::int64_t(files[file].sources.size()) == files[file].count) ++file;
        files[file].sources.push_back(k ? W::ChunkFrameSource::Reused : W::ChunkFrameSource::Rendered);
      }
  }

  // What every job of a request is made with. `store` outlives the engine.
  struct Making {
    std::shared_ptr<source::SceneWorkers> workers;
    std::shared_ptr<source::PreloadedStore> store;
    std::shared_ptr<const graph::RegistrySnapshot> registry;
    std::shared_ptr<const graph::ResolvedPreset> preset;
    std::shared_ptr<const graph::Pipelines> pipelines;
    std::uint32_t window = 0;
    loop::EngineOptions engine;
  };

  Making make() {
    ir::Diagnostics said;
    std::shared_ptr<const scene::OpenedScene> scene = scene::OpenedScene::open_file(a_.package_file, said);
    if (!scene || scene->package_hash() != a_.package.container().package_hash)
      throw JobError("the package at " + a_.package_file.string() + " changed while it was read");
    const std::shared_ptr<const graph::Pipelines> pipelines = warm(g_, by_, preset_).get();  // throws what the compile threw
    Making out;
    out.store = std::make_shared<source::PreloadedStore>(*g_.device);
    try {
      out.store->load(*scene);
      out.engine.core.residentLimit = out.store->seal();
    } catch (const std::runtime_error& e) {
      if (out.store->failed()) throw;
      throw LoopRefusal(e.what());
    }
    out.workers = std::make_shared<source::SceneWorkers>(std::move(scene));
    out.registry = by_.plain, out.preset = preset_, out.pipelines = pipelines;
    if (preset_->table.settings->expr_evaluator == schema::ExprEvaluator::Kernel && !out.workers->formulas->surfaces().empty()) {
      const auto start = std::chrono::steady_clock::now();
      out.registry = source::add_kernels(*by_.registry, out.workers->formulas);
      out.preset = preset_on(*out.registry);  // the same key: a preset names the kernels' group, whichever scene's
      out.pipelines = source::warm_pipelines(*out.registry, *out.preset, *g_.device, pipelines.get());
      std::fprintf(stderr, "palladiond: the formulas' %zu pipelines were ready in %.3f s\n", out.pipelines->created(),
                   seconds_since(start));
    }
    out.engine.poolThreads = loop::defaultPoolThreads(loop::usableCpus());
    out.window = loop::defaultWindow(out.engine.poolThreads, 1);
    return out;
  }

  std::shared_ptr<source::PackageSource> source_of(const Making& by, std::span<ChunkFile> files, graph::OutputKind kind) {
    std::vector<std::int64_t> frames;
    std::vector<ir::Hash> keys;
    for (const ChunkFile& f : files) {
      for (std::int64_t k = 0; k < f.count; ++k) frames.push_back(f.first + k);
      keys.insert(keys.end(), f.keys.begin(), f.keys.end());
    }
    auto s = std::make_shared<source::PackageSource>(by.workers, std::move(frames), by.registry, by.preset, by.store,
                                                     graph::TodayRoots{{kind}, false, false}, source::ViewBounds::Whole,
                                                     source::Positions::Runs, keys);
    tell_sources(*s, files);
    return s;
  }

  loop::EngineJob job_of(const Making& by, const std::shared_ptr<source::PackageSource>& s, std::shared_ptr<loop::Sink> sink) {
    loop::EngineJob job;
    job.registry = by.registry;
    job.preset = by.preset;
    job.pipelines = by.pipelines;
    job.renderEpoch = m_.render_epoch;
    job.spec.window = by.window;
    job.spec.streams.push_back({s->positions(), 0});
    job.source = s;
    job.sinks.push_back(std::move(sink));
    return job;
  }

  ChunkCounts drawn(const ChunkOrder& order) {
    const Making by = make();
    ChunkCounts out;
    const std::size_t made = a_.sink == "hardware" ? hardware(order, by, out) : readback(order, by, out);
    for (const ChunkFile& f : order.files.first(made)) {
      out.frames += std::uint64_t(f.count);
      out.rendered += std::uint64_t(std::ranges::count(f.sources, W::ChunkFrameSource::Rendered));
    }
    out.reused = out.frames - out.rendered;
    return out;
  }

  // Losslessly, one job a chunk, each into a file of its own muxer. How many files were made.
  std::size_t readback(const ChunkOrder& order, const Making& by, ChunkCounts& out) {
    Running run(a_.q, *g_.device, by.engine);
    std::size_t i = 0;
    for (; i < order.files.size() && (i == 0 || !order.make_room()); ++i) {
      media::LoopReadbackSinkOptions o;
      o.format = m_.format;
      o.output = order.files[i].path.string();
      std::string why;
      const std::shared_ptr<loop::Sink> sink = media::createLoopReadbackSink(o, &why);
      if (!sink) throw JobError("no readback sink: " + why);
      const auto s = source_of(by, order.files.subspan(i, 1), graph::OutputKind::Rgba8);
      const loop::JobId id = run.add(job_of(by, s, sink));
      while (!run.engine.wait(id, 1h)) {}
      run.settle();
      if (const loop::Failure f = run.engine.failure(id); f != loop::Failure::None)
        not_drawn(*by.store, run.engine, f, run.engine.failureText(id));
      if (sink->finish() != order.files[i].count || !sink->failure().empty())
        throw JobError("the readback sink failed: " + sink->failure());
      refuse_on_errors();
      out.frame_bytes_read_on_cpu += std::uint64_t(s->positions()) * media::frameBytes(m_.format, media::BytesLayout::Rgba8);
      order.whole(i);
    }
    return i;
  }

#ifdef PLD_LOOP_ENCODER
  // One job and one stream for the whole request, its chunks the stream's parts: a run of equal frames over a cut is drawn
  // once, and no session is opened between two chunks. How many files were made.
  std::size_t hardware(const ChunkOrder& order, const Making& by, ChunkCounts& out) {
    constexpr std::uint32_t kEncoderDepth = 16;  // what the encoder may hold beside the job's window
    std::string why;
    media::LoopEncoderOptions session;
    session.format = m_.format;
    session.ring = by.window + kEncoderDepth;
    session.host = g_.host;
    const auto same = [&](const media::VideoFormat& f) {
      return f.width == session.format.width && f.height == session.format.height && f.rate.num == session.format.rate.num &&
             f.rate.den == session.format.rate.den;
    };
    if (g_.encoder && !(same(g_.encoder->format()) && g_.encoder->ring() == session.ring)) g_.encoder.reset();
    if (!g_.encoder) g_.encoder = media::createLoopEncoder(*g_.device, session, &why);
    if (!g_.encoder) throw LoopRefusal("no hardware sink on this device: " + why);

    PartFiles parts(order.files);  // before the sink, which calls it until it has finished
    media::LoopEncoderSinkOptions o;
    for (const ChunkFile& f : order.files) o.parts.push_back(std::uint32_t(f.count));
    o.bytes = [&](std::uint32_t part, std::span<const std::uint8_t> b) { parts.bytes(part, b); };
    o.written = [&](std::uint32_t part) { parts.written(part); };
    const std::shared_ptr<media::LoopEncoderSink> sink = media::createLoopEncoderSink(g_.encoder, o, &why);
    if (!sink) throw JobError("no hardware sink on this device: " + why);

    Running run(a_.q, *g_.device, by.engine);
    std::size_t made = 0;
    const auto take = [&] {
      for (const std::uint32_t part : parts.take()) {
        refuse_on_errors();
        order.whole(part);
        ++made;
      }
      if (const std::string failure = parts.failure(); !failure.empty()) throw JobError(failure);
    };
    const loop::JobId id = run.add(job_of(by, source_of(by, order.files, graph::OutputKind::Surface), sink));
    bool stopped = false;
    while (!run.engine.wait(id, 10ms)) {
      const std::size_t before = made;
      take();
      if (stopped || made == before || made == order.files.size() || !order.make_room()) continue;
      // Just past a cut, so what is lost is what was drawn of the next chunk.
      run.engine.cancel(id);
      stopped = true;
    }
    run.settle();
    sink->finish();  // the engine's own call came first, or the job was stopped: nothing is collected from here on
    take();
    const loop::Failure failure = run.engine.failure(id);
    if (failure != loop::Failure::None && !(stopped && failure == loop::Failure::Cancelled))
      not_drawn(*by.store, run.engine, failure, run.engine.failureText(id));
    if (!sink->failure().empty()) throw JobError("the hardware sink failed: " + sink->failure());
    if (!stopped && made != order.files.size())
      throw JobError("the hardware sink ended after " + std::to_string(made) + " of " + std::to_string(order.files.size()) +
                     " chunks");
    refuse_on_errors();
    out.bitstream_bytes = sink->stats().bitstreamBytes;
    return made;
  }
#else
  std::size_t hardware(const ChunkOrder&, const Making&, ChunkCounts&) { return 0; }  // hardware_stream() refused it
#endif

  const ChunkAsk a_;
  LoopGpu& g_;
  Drawing& by_;
  const std::uint64_t errors_;
  std::shared_ptr<const graph::ResolvedPreset> preset_;
  ChunkMaker m_;
};

}  // namespace

void drop_loop_memory() {
  LoopGpu& g = loop_state();
  if (!g.device) return;
#ifdef PLD_LOOP_ENCODER
  g.encoder.reset();  // and its ring of surfaces
#endif
  // Idle memory goes at once only for a lowered limit (gpu.h, Release).
  const std::array<gpu::Budget*, 3> budgets{&g.device->frameBudget(), &g.device->derivedBudget(), &g.device->residentBudget()};
  std::array<std::uint64_t, 3> limits;
  for (std::size_t i = 0; i < budgets.size(); ++i) limits[i] = budgets[i]->limit(), budgets[i]->setLimit(1);
  // The device's own thread may have the frees in hand: until they are done the memory is not another renderer's to take.
  const auto until = std::chrono::steady_clock::now() + 1s;
  while (g.device->reclaim(), g.device->outstanding().pendingFrees && std::chrono::steady_clock::now() < until)
    std::this_thread::sleep_for(1ms);
  for (std::size_t i = 0; i < budgets.size(); ++i) budgets[i]->setLimit(limits[i]);
}

std::unique_ptr<ChunkPath> loop_chunks(const ChunkAsk& a) { return std::make_unique<LoopChunks>(a); }

}  // namespace palladion::daemon::jobs::detail
