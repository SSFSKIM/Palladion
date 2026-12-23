// What the jobs of a daemon on the frame loop share (chunks_loop.cpp, pictures_loop.cpp; C12's plan, M3): the daemon's own
// gpu::Device with the engine on it, and for each request its preset, its scene and its jobs. The present renderer's
// rhi::Device may stand beside it with memory of its own (render_job.h, gpu()).
//
// The engine stays from one request to the next, with the meshes it loaded, its products and the buffer sizes it learned,
// and so do the pipelines, the strokes' outlines, the encoders' host and the last video's encoders. While a job runs,
// nothing but the engine allocates on the device: what a sink needs is made before its job is added, and where the device
// has no room for that, the engine lets go of all that nobody reads (LoopRequest::let_go). It does the same after a while
// in which nobody asked, and then the encoders go too (loop_request.cpp, rest).
#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <string>

#include "palladion/gpu/gpu.h"
#include "palladion/graph/today.h"
#ifdef PLD_LOOP_ENCODER
#include "palladion/media/loop_encoder.h"
#endif
#include "palladion/render/loop/engine.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/tier0/thread_pool.h"
#include "render_job.h"

namespace palladion::daemon::jobs::detail {

// What the frames of one 2D function are drawn with, and of one form of motion blur: plain steps, or two views of what
// moves in 3D with a lookup (render/view3d/shutter.h). Each has an epoch of its own, so their frames never share a key.
struct Drawing {
  bool two_views = false;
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
  std::map<std::pair<std::string, bool>, Drawing> drawings;  // by the function's name and two_views, each made when first asked for
  std::unique_ptr<render::tier0::ThreadPool> threads;  // for a job's own work on a picture (picture_path.h)
  // The daemon runs one request at a time, which holds this for its whole life; what is below is under it.
  std::mutex requests;
  std::unique_ptr<render::loop::Engine> engine;
  render::source::OverlayStores overlay = render::source::OverlayStores::make();
  render::loop::JobId last_job = 0;
  std::uint64_t positions = 0;  // of all the engine's jobs so far
  std::chrono::steady_clock::time_point last_request = {};  // that may have left memory; 0: none since it was let go of
  std::atomic<const char*> held{nullptr};  // the job that the load guard may hold back, which the log then names
#ifdef PLD_LOOP_ENCODER
  std::shared_ptr<media::LoopEncoderHost> host;
  // Of one kind, for the last video's size, rate and depth. The second only where the card codes that faster with two.
  std::array<std::shared_ptr<media::LoopEncoder>, 2> encoders;
#endif
};

// The frames of a finished video, or a look at some: a still, a sheet, a frame's key.
enum class Look { Quick, Finished };

class LoopRequest {
 public:
  // `job` opens the messages. What is given outlives the request.
  LoopRequest(const JobRequest&, const char* job, Look, const dl::PackageFrames&, const W::RenderSettings*, Laps* = nullptr);

  const JobRequest& q;
  const char* const job;
  LoopGpu& g;
  const std::unique_lock<std::mutex> alone;

 private:
  const dl::PackageFrames& package_;
  const W::RenderSettings* const settings_;
  const std::uint32_t angle_;  // of a shutter drawn from two views; 0: plain steps, or none

 public:
  Drawing& drawing;  // of the 2D function asked for, and of that shutter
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

  // What a request's jobs are made with.
  struct Making {
    std::shared_ptr<const graph::RegistrySnapshot> registry;
    std::shared_ptr<const graph::ResolvedPreset> preset;
    std::shared_ptr<const graph::Pipelines> pipelines;
  };
  Making make();
  // The daemon's engine, made at the first request that draws.
  render::loop::Engine& engine();
  // Has the engine give the device back what nobody reads. No job may be running. False where no request had left anything
  // since it last did.
  bool let_go();
  // A stream's window in the engine: this machine's.
  static std::uint32_t window();
  // One stream of the source's positions into a sink. A master is what the load guard holds back on a busy host.
  render::loop::EngineJob job_of(const Making&, std::shared_ptr<render::source::PackageSource>,
                                 std::shared_ptr<render::loop::Sink>, render::loop::Class = render::loop::Class::Master) const;

  // Errors the backend has reported since the request began.
  std::uint32_t errors() const { return std::uint32_t(g.device->errorCount() - errors_); }
  void refuse_on_errors() const;
  // The request's error for what failed under it, with the backend's own words in the log.
  [[noreturn]] void refuse(const std::runtime_error&) const;
  std::string in_job(const std::runtime_error&) const;

  ~LoopRequest();

 private:
  std::shared_ptr<const graph::ResolvedPreset> preset_on(const graph::RegistrySnapshot&) const;
  Laps* const laps_;
  const std::uint64_t errors_;
  std::shared_ptr<render::source::SceneWorkers> scene_;
};

// One request's jobs in the daemon's engine, one after another. However the request ends, no sink or source of it is called
// afterwards: one that leaves a job running cancels it, and waits until the engine has let go of it.
class Running {
 public:
  explicit Running(LoopRequest& by) : engine(by.engine()), by_(by) {}
  ~Running();
  render::loop::JobId add(render::loop::EngineJob job);
  void wait();    // until the last job has ended
  void settle();  // and until nothing of it is left: ends the daemon where that does not come
  // Throws where this job did not end well, or the last one where none is named. A LoopRefusal where it asked for what the
  // loop cannot make, or never has the memory for, and nothing failed (loop::Engine::faults).
  void refuse_failure(render::loop::JobId = 0) const;
  render::loop::Engine& engine;

 private:
  LoopRequest& by_;
  render::loop::JobId first_ = 0, last_ = 0;  // one after another; none: 0
  std::uint64_t faults_ = 0;                  // the engine's before the first
};

}  // namespace palladion::daemon::jobs::detail
