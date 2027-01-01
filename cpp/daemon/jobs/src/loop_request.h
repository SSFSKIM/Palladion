// What the jobs of a daemon on the frame loop share (chunks_loop.cpp, pictures_loop.cpp; C12's plan, M3): the daemon's own
// gpu::Device with the engine on it, and for each request its preset, its scene and its jobs. The present renderer's
// rhi::Device may stand beside it with memory of its own (render_job.h, gpu()).
//
// The engine stays from one request to the next, with the meshes it loaded, its products and the buffer sizes it learned,
// and so do the pipelines, the strokes' outlines, the encoders' host and the last video's encoders. While a job runs,
// nothing but the engine allocates on the device: what a sink needs is made before its job is added, and where the device
// has no room for that, the engine lets go of all that nobody reads (LoopRequest::let_go). It does the same after a while
// in which nobody asked, and then the encoders go too (loop_request.cpp, rest). The opened scenes are kept beside it
// (frame_keys.cpp, scenes).
#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "palladion/gpu/gpu.h"
#include "palladion/graph/today.h"
#ifdef PLD_LOOP_ENCODER
#include "palladion/media/loop_encoder.h"
#endif
#include "palladion/render/loop/engine.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/source/sums.h"
#include "palladion/render/tier0/thread_pool.h"
#include "render_job.h"
#include "squeeze.h"

namespace palladion::daemon::jobs::detail {

// What the frames of one 2D function are drawn with, and of one form of motion blur: plain steps, or two views of what
// moves in 3D with a lookup (render/view3d/shutter.h). Each has an epoch of its own, so their frames never share a key.
// And of the scenes with nothing in the world, with layers that stand there, or with some that lie on planes: each brings
// kernels that take long to compile, which nobody waits for who has no use for them.
enum class World : std::uint8_t { None, Upright, Planes };
struct Drawing {
  // The function's, whether with what keeps layers, two_views, which layers in the world, whether with all the light,
  // whether quick (quick_light), and whether by a Mac's plain light (plain_light).
  using Name = std::tuple<std::string, bool, bool, World, bool, bool, bool>;
  bool two_views = false;
  std::shared_ptr<const graph::RegistrySnapshot> registry;  // every scene's part, which names the frames' epoch
  std::shared_ptr<const graph::RegistrySnapshot> plain;     // with no formula's kernels: a scene's that has none
  // The plain one's by the groups a preset chose, being made since the first request for one that will draw: what frames
  // ask for beside them, and the rest while no request is there (graph::Pipelines::begin). The process's end waits for no
  // thread of it (palladiond.cpp).
  std::map<std::string, std::shared_ptr<const graph::Pipelines>> pipelines;
};

// Who is in the loop: requests, side by side, or one thread alone, which may then empty or replace what they share. Nobody
// comes in while a thread waits to be alone. It counts the requests that make a video apart: those may be long.
class Presence {
 public:
  void enter(bool video);
  void leave(bool video);
  std::uint32_t videos() const { return videos_; }
  std::uint32_t pictures() const { return pictures_; }
  // Whether nobody is in, and nobody has been for half a second: one command asks in several requests. For work that would
  // take processors from who draws (graph::Pipelines::begin).
  bool idle() const;
  // Alone at once, or not at all: from outside, or from a request (`inside`), which stays in.
  bool try_alone(bool inside);
  // From outside: alone once those in it have left, or not at all where one of them makes a video.
  bool alone_but_for_videos();
  void over();
  // From a request: runs `f` alone once the others have left. The request is out until then, and holds nothing of theirs.
  template <class F>
  void alone(F&& f) {
    step_out();
    f();
    over();
    step_in();
  }

 private:
  void step_out();
  void step_in();
  mutable std::mutex m_;
  std::condition_variable cv_;
  std::uint32_t in_ = 0, wanted_ = 0;
  std::chrono::steady_clock::time_point left_ = {};  // when the last one did
  std::atomic<std::uint32_t> pictures_{0};
  std::atomic<std::uint32_t> videos_{0};  // one that is out for a moment is one still
  bool alone_ = false;
};

class LoopRequest;

struct LoopGpu {
  std::unique_ptr<gpu::Device> device;
  Presence presence;  // each request is in for its whole life
  std::atomic<std::chrono::steady_clock::duration> last_video{};  // when it had made one (loop_draws_pictures)
  // The request whose job the load guard may hold back: it is told, by the engine's thread, and may be over by then.
  struct Held {
    std::mutex m;
    const LoopRequest* request = nullptr;
    std::optional<bool> told;  // the last it was told: whether it is held back
  } held;

  std::mutex m;  // what is below: each of it is stable once made, but for a thread that is alone
  std::map<Drawing::Name, Drawing> drawings;  // each made when first asked for
  std::mutex threads_use;
  std::unique_ptr<render::tier0::ThreadPool> threads;  // for a job's own work on a picture (picture_path.h), under the one above
  std::unique_ptr<render::loop::Engine> engine;
  render::source::OverlayStores overlay = render::source::OverlayStores::make();
  std::vector<ir::Hash> tried;  // packages whose blur had room at their heaviest frames, each under a drawing's name (chunks_loop.cpp, try_blur)
  render::loop::JobId last_job = 0;
  std::uint64_t positions = 0;  // of all the engine's jobs so far
  std::chrono::steady_clock::time_point last_request = {};  // that may have left memory; 0: none since it was let go of
  // What the frames' limit is lowered by, for each request that draws layers in a world (lower_frames), and the device's own.
  std::multiset<std::uint64_t> lowered;
  std::uint64_t frames_limit = 0;
  // The videos' alone, of which the daemon makes one at a time.
#ifdef PLD_LOOP_ENCODER
  std::shared_ptr<media::LoopEncoderHost> host;
  // Of one kind, for the last video's size, rate and depth. The second only where the card codes that faster with two.
  std::array<std::shared_ptr<media::LoopEncoder>, 2> encoders;
#endif
};

/// The loop's device, for a job that computes on it for long beside the frames that others draw (bake.cpp). It is no request
/// of the loop, which would hold up whoever wants to be alone in it: it has a frame of the device to itself, and holds little.
/// While there is one, loop_beside is Now.
class Computing {
 public:
  Computing();
  ~Computing();
  Computing(const Computing&) = delete;
  Computing& operator=(const Computing&) = delete;
  gpu::Device& device;
  const std::string name;  // the backend, the adapter and its driver
};

/// Solvers that a `bake` left on the device for the next one, where nobody asks now (bake.cpp).
bool let_go_of_bakes();  // whether there was one

class LoopRequest {
 public:
  enum class For : std::uint8_t { Pictures, Video, Openings };  // the last: pictures without the settings' blur
  // `job` opens the messages. What is given outlives the request. `draws_3d`: whether a package of it does
  // (PackageFacts), which decides only what it waits for.
  LoopRequest(const JobRequest&, const char* job, const W::RenderSettings*, For, Laps* = nullptr, bool draws_3d = true);

  const JobRequest& q;
  const char* const job;
  LoopGpu& g;
  struct In {
    In(Presence& p, For f) : of(p), video(f == For::Video) { of.enter(video); }
    ~In() { of.leave(video); }
    Presence& of;
    const bool video;
  } const in;
  const W::RenderSettings* const settings;
  // How motion blur is drawn, and of what (loop_request.cpp, blur_of); the shutter itself is in `blur`.
  struct How { bool two_views = false, only_3d = false; } const how;
  const bool layers;  // whether its frames read kept pictures (loop_request.cpp, keeps_layers)
  const render::traced::Enough light;  // with all the light, until it is good enough (W::RenderSettings); false: as it is drawn otherwise
  const bool quick;  // quick_light: what is polished mirrors no things, and planes that meet are laid by fewer looks
  const bool plain;  // plain_light
  Drawing& drawing;  // of the 2D function asked for
  std::shared_ptr<const graph::ResolvedPreset> preset;
  ir::Hash render_epoch;
  std::string device;  // the backend and the adapter
  render::source::Blur blur;  // as it is drawn
  const std::shared_ptr<render::source::InSteps> in_steps = std::make_shared<render::source::InSteps>();  // of its frames

  void lap(const char* part) const {
    if (laps_) (*laps_)(part);
  }
  bool kernels_ = false;  // its formulas are drawn by kernels whatever its preset says (make)

  // Starts the pipelines beside what the request does next, where none are there.
  void warm();

  // What a request's jobs are made with.
  struct Making {
    std::shared_ptr<const graph::RegistrySnapshot> registry;
    std::shared_ptr<const graph::ResolvedPreset> preset, flat;  // the latter as PackageSource has it
    std::shared_ptr<const graph::Pipelines> pipelines;
    ir::Hash epoch;  // the request's, or that of a package's shaders
    render::source::Kept kept = render::source::Kept::None;  // `blur`'s
  };
  // `brought`: by every scene it draws (render/source's brought_by and join).
  Making make(const render::source::Brought& brought);
  // The daemon's engine, made at the first request that draws.
  render::loop::Engine& engine();
  // Has the engine give the device back what nobody reads, once the other requests are over. This one may have no job, and
  // asks for the engine again afterwards. False where no request had left anything since it last did.
  bool let_go();
  // Of how many pictures one is made that is blurred by separate ones: 1 where it is sharp, or blurred from two views.
  std::uint32_t steps() const;
  // What would take less than such a picture, which needs so many bytes and has no room: a size, as far as that can be told
  // from here. A clause, or nothing.
  std::string less(std::uint64_t needs) const;
  // `of`, a source of frames with the first so many of their sums, as the source of them made one sum after another (source/sums.h).
  // `has`: by frame, whether it has 3D. `whole`: SumsSource::With's.
  std::shared_ptr<render::source::SumsSource> by_sums(const Making&, std::function<std::shared_ptr<render::loop::JobSource>(std::uint32_t sums)> of,
                                                      std::vector<bool> has, render::loop::Engine&, std::function<void(std::uint32_t frame, std::uint32_t sums)> whole = {}) const;
  // What a finished picture is named by, its epoch or its preset's key, with how good it is to be where it has all its light, and whether
  // it is quick or by plain light. That is in no product's key: a better one goes on from where another ended.
  ir::Hash as_good(const ir::Hash&) const;
  static std::uint32_t widest_window();  // a stream's in the engine, on this machine
  std::uint32_t window() const;          // ... of this request: a traced film has as many as it traces at once
  // JobSpec::begun: set where frames are blurred. Each of those holds about a gigabyte at 1080p: more at once keep the
  // GPU no busier, and wait for memory that the driver has to make.
  std::uint32_t begun() const;
  // One stream of the source's positions into a sink. A master is what the load guard holds back on a busy host.
  render::loop::EngineJob job_of(const Making&, std::shared_ptr<render::loop::JobSource>, std::uint32_t positions,
                                 std::shared_ptr<render::loop::Sink>, render::loop::Class = render::loop::Class::Master) const;

  // Why the job takes longer, or that it no longer does, for who waits for it and for the log: a clause whose subject is
  // the job. Any thread, while the request is there.
  void note(const std::string& what) const;

  // Errors the backend has reported since the request began.
  std::uint32_t errors() const { return std::uint32_t(g.device->errorCount() - errors_); }
  void refuse_on_errors() const;
  // The request's error for what failed under it, with the backend's own words in the log.
  [[noreturn]] void refuse(const std::runtime_error&) const;
  std::string in_job(const std::runtime_error&) const;

  ~LoopRequest();

 private:
  std::shared_ptr<const graph::ResolvedPreset> preset_on(const graph::RegistrySnapshot&, bool flat = false) const;
  std::shared_ptr<const graph::Pipelines> pipelines(World world = World::None) const;
  Laps* const laps_;
  const For what_;
  const bool draws_3d_;
  const std::uint64_t errors_;
  std::shared_ptr<void> lowered_;  // lower_frames'
};

// How good frames with all of their light have become, of a request.
class LightGrain {
 public:
  float worst = 0, samples = 0;  // of any: off by at most so many codes, and the most samples a pixel
  void add(const render::source::SumsSource&, std::uint32_t frames);  // once they are given out
  // Those that aren't what was asked for: how many, the furthest off and the fewest samples. `what`: a "picture" or a "frame".
  void tell(ir::Diagnostics&, const render::traced::Enough& asked, const std::string& what) const;

 private:
  struct Left {
    std::uint32_t frames = 0;
    float worst = 0, samples = 0;
  };
  Left ended_, found_late_;
};

// What the environment sets for the frame loop, or nothing.
std::string setting(const char* name);

// One request's jobs in the daemon's engine, whatever other requests' run beside them. However the request ends, no sink or
// source of it is called afterwards: one that leaves a job running cancels it, and waits until the engine has let go of it.
class Running {
 public:
  explicit Running(LoopRequest& by) : engine(by.engine()), by_(by) {}
  ~Running();
  render::loop::JobId add(render::loop::EngineJob job);
  void extend(render::loop::JobId, std::uint32_t had, render::loop::StreamMore);  // its first stream, which had so many positions
  void wait();    // until the last job has ended
  // Tells the request where its frames wait for memory; to be called now and then. False: not one has any, for what other
  // programs hold, and the request's client hung up, so there is nothing to wait for.
  bool look();
  void settle();  // until nothing of any is left: ends the daemon where that does not come
  // Throws where this job did not end well, or the last one where none is named. A LoopRefusal where it asked for what the
  // loop cannot make, or never has the memory for, and nothing failed (loop::Engine::faulted).
  void refuse_failure(render::loop::JobId = 0) const;
  render::loop::Engine& engine;

 private:
  LoopRequest& by_;
  std::vector<render::loop::JobId> jobs_;
  Squeeze squeeze_;
  Crowded crowded_;
};

}  // namespace palladion::daemon::jobs::detail
