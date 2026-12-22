// What the jobs of a daemon on the frame loop share (chunks_loop.cpp, pictures_loop.cpp; C12's plan, M3): the daemon's own
// gpu::Device, and for each request its preset, its scene, and an engine. The present renderer's rhi::Device may stand
// beside it with memory of its own (render_job.h, gpu()).
//
// While an engine runs, nothing else allocates on its device. So a request loads the package's meshes and makes what its
// sinks need first, then makes the engine with what the budget has left, and lets it settle before it goes. The device, its
// pipelines, the encoder's host and the last session stay for the next request.
#pragma once
#include <cstdint>
#include <future>
#include <map>
#include <memory>
#include <string>

#include "palladion/gpu/gpu.h"
#include "palladion/graph/today.h"
#ifdef PLD_LOOP_ENCODER
#include "palladion/media/loop_encoder.h"
#endif
#include "palladion/render/loop/engine.h"
#include "palladion/render/source/meshes.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/tier0/thread_pool.h"
#include "render_job.h"

namespace palladion::daemon::jobs::detail {

// What the frames of one 2D function are drawn with.
struct Drawing {
  std::shared_ptr<const graph::RegistrySnapshot> registry;  // every scene's part, which names the frames' epoch
  std::shared_ptr<const graph::RegistrySnapshot> plain;     // with no formula's kernels: a scene's that has none
  // The plain one's by the groups a preset chose, being made since the first request for one that will draw. The process's
  // end waits for no thread of it (palladiond.cpp).
  using Pipelines = std::shared_future<std::shared_ptr<const graph::Pipelines>>;
  std::map<std::string, Pipelines> pipelines;
};

struct LoopGpu {
  std::unique_ptr<gpu::Device> device;
  std::string kept_in;  // where the device's pipelines wait for the next daemon; empty: nowhere
  std::map<std::string, Drawing> drawings;  // by the function's name, each made when first asked for
  std::unique_ptr<render::tier0::ThreadPool> threads;  // for a job's own work on a picture (picture_path.h)
#ifdef PLD_LOOP_ENCODER
  std::shared_ptr<media::LoopEncoderHost> host;
  std::shared_ptr<media::LoopEncoder> encoder;
#endif
};

class LoopRequest {
 public:
  // `job` opens the messages. What is given outlives the request.
  LoopRequest(const JobRequest&, const char* job, const dl::PackageFrames&, const W::RenderSettings*, Laps* = nullptr);

  const JobRequest& q;
  const char* const job;
  LoopGpu& g;
  Drawing& drawing;  // of the 2D function asked for
  std::shared_ptr<const graph::ResolvedPreset> preset;
  ir::Hash render_epoch;
  std::string device;  // the backend and the adapter
  eval::Shutter shutter;  // as it is drawn

  void lap(const char* part) const {
    if (laps_) (*laps_)(part);
  }
  // Starts the pipelines beside what the request does next, where none are there.
  void warm();
  // The package's scene, opened at the first call.
  const std::shared_ptr<render::source::SceneWorkers>& scene();

  // What an engine's jobs are made with. `store` outlives the engine.
  struct Making {
    std::shared_ptr<const graph::RegistrySnapshot> registry;
    std::shared_ptr<const graph::ResolvedPreset> preset;
    std::shared_ptr<const graph::Pipelines> pipelines;
    std::shared_ptr<render::source::PreloadedStore> store;
    std::uint32_t window = 0;
    render::loop::EngineOptions engine;
  };
  Making make();
  // One stream of the source's positions into a sink. A master is what the load guard holds back on a busy host.
  render::loop::EngineJob job_of(const Making&, std::shared_ptr<render::source::PackageSource>,
                                 std::shared_ptr<render::loop::Sink>, render::loop::Class = render::loop::Class::Master) const;

  // Errors the backend has reported since the request began.
  std::uint32_t errors() const { return std::uint32_t(g.device->errorCount() - errors_); }
  void refuse_on_errors() const;
  // Throws where a job of an engine that was made with these did not end well. A LoopRefusal where it asked for what the
  // loop cannot make, or never has the memory for, and nothing failed.
  void refuse_failure(const Making&, render::loop::Engine&, render::loop::JobId) const;
  // The request's error for what failed under it, with the backend's own words in the log.
  [[noreturn]] void refuse(const std::runtime_error&) const;
  std::string in_job(const std::runtime_error&) const;

 private:
  std::shared_ptr<const graph::ResolvedPreset> preset_on(const graph::RegistrySnapshot&) const;
  const dl::PackageFrames& package_;
  const W::RenderSettings* const settings_;
  Laps* const laps_;
  const std::uint64_t errors_;
  std::shared_ptr<render::source::SceneWorkers> scene_;
};

// A request's engine. However the request ends, its jobs end and settle first: no callback of the device's may reach an
// engine that is gone.
class Running {
 public:
  Running(const JobRequest& q, gpu::Device& device, const render::loop::EngineOptions& o) : engine(device, o), q_(q) {}
  ~Running() {
    if (last_) engine.cancel(last_);
    settle();
  }
  render::loop::JobId add(render::loop::EngineJob job) {
    job.spec.id = ++last_;
    engine.add(std::move(job));
    return last_;
  }
  // Ends the daemon where the engine does not settle.
  void settle();
  render::loop::Engine engine;

 private:
  const JobRequest& q_;
  render::loop::JobId last_ = 0;
};

}  // namespace palladion::daemon::jobs::detail
