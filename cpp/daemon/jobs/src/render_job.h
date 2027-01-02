// What the jobs that make frames share (jobs.cpp, chunks.cpp): the daemon's device and renderers, a request read and
// refused, the replies' common parts, and the hand-over of delivered frames to a video sink. Private to this library.
#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <flatbuffers/flatbuffers.h>

#include "palladion/daemon/core/jobs.h"
#include "palladion/daemon/jobs/build.h"
#include "palladion/daemon/jobs/jobs.h"
#include "palladion/daemon/jobs/wire/jobs_generated.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/output_transform.h"
#include "palladion/media/sink.h"
#include "palladion/media/video.h"
#include "palladion/render/delegate/delegate.h"
#include "palladion/render/traced/traced.h"
#include "bake_progress.h"
#include "opened_packages.h"

namespace palladion::daemon::jobs::detail {

namespace W = palladion::daemon::jobs::wire;
namespace dl = palladion::render::delegate;
namespace fs = std::filesystem;

// ------------------------------------------------------------------ the daemon's GPU

struct Gpu {
  std::mutex use;  // held while its renderers draw, or go: the frame loop's requests may run beside it
  std::atomic<std::uint32_t> errors{0};
  std::unique_ptr<rhi::Device> device;
  // Renderers by preset key, the most recently used first: each holds its compiled pipelines,
  // frame slots at the preset's output size and its own Tier-0 workers, so only the last few
  // stay (a run alternates a preview and a master preset; each --size is another key). A
  // renderer outlives its job: once K2.g makes FrameRenderer::finish and read throw
  // frame::FrameFailed for a failed submission, the job that meets it drops that renderer.
  static constexpr std::size_t kDelegates = 2;
  std::vector<std::pair<std::string, std::unique_ptr<dl::RenderDelegate>>> delegates;
};

// The folder where this user's daemons keep the pipelines they made, of every project and build
// (gpu.h, DeviceOptions::pipelineCache): ${XDG_CACHE_HOME:-~/.cache}/palladion/pipelines, made here. "" where there is none,
// and on a Mac, whose system keeps a program's by itself.
std::string kept_pipelines();
// Where the files below it are more than `most` bytes in all, takes away those longest not used, down to three quarters of that. How
// many went. One counts as used where a process makes its pipeline, so this is for after a daemon has made its own. What was not used
// for long is otherwise kept, since whoever comes back to it would wait for minutes: only a "vulkan-" folder, which no build of now
// reads (palladion/gpu/kept_pipeline.h), loses what nobody used for as long as `unused`.
std::size_t let_go_of_old(const std::filesystem::path& folder, std::uintmax_t most, std::chrono::hours unused);

// Has the shader compiler's answers (cpp/shaderc) kept beside those pipelines, in palladion/shaders: a new daemon then compiles no author's
// shader that one of the same build did. Before the first build. Not on a Mac, where an answer has the system's Metal compiler in it.
void keep_answers();

// What the frame loop does not draw, by its device, the preset, the sink or the scene: nothing failed, and the present
// renderer may draw it. Anything else that a loop's job throws is a failure, which no other renderer covers up.
struct ChunkFile;
struct LoopRefusal : JobError {
  explicit LoopRefusal(const std::string& why, std::uint32_t of = 0, bool bits = false) : JobError(why), package(of), of_bits(bits) {}
  LoopRefusal(const std::string&, bool) = delete;  // it would be taken for the package
  std::uint32_t package;  // of the request's packages, the one whose frames it is about; the first where it is about none
  bool of_bits;           // no encoder for a stream of 10 bits, by either renderer: one of 8 may do
  bool of_blur = false;   // the video is blurred though nobody asked for it, and may well be drawn sharp: it is asked for again so
  std::uint64_t needs = 0;  // the bytes of a frame that is larger than all that frames may hold, where that is why
  std::string where;        // the frame it is about, where that is known: "frame 12 of scene.pldn"
  bool of_mixed = false;  // it is about a picture made of two, which nobody else draws
  const ChunkFile* file = nullptr;  // of a chunk job's files, the one with the frame it is about; none where it is about none
  std::uint64_t processor_frames = 0;  // of what was drawn before it, as ChunkCounts has them
  std::uint32_t processor_draws = 0;
  std::string processor_why;
};

/// The present renderer's device, created by the first job that needs it. The frame loop's is loop_request.cpp's.
Gpu& gpu();
/// Lets go of the memory the present renderer keeps between jobs, for the frame loop's device beside it, once it draws
/// nothing. False where it keeps none.
bool drop_present_renderers();
/// The other way round (loop_request.cpp): before the present renderer draws. Waits for a picture that the loop draws; while
/// it makes a video it keeps all.
void drop_loop_memory();
/// Whether the loop makes a video, or did a moment ago. From any thread, as the next two.
bool loop_draws_pictures();
/// Whether the loop is at a picture that somebody waits for.
bool loop_draws_for_authors();
/// The queue's answer for the videos' jobs: Now while the loop makes one, ahead of whose frames it draws pictures, and Soon
/// where the next one is expected to be the loop's.
Beside loop_beside();
/// A new daemon's first job: opens the loop's device beside it, with the registry and the pipelines that a preview draws with,
/// where this daemon's pictures are the loop's. A request that draws meanwhile waits for what is under way. What fails is
/// dropped, and the first request that draws meets it again.
void open_ahead(const std::filesystem::path& cache_root, std::string_view build_id);
void loop_makes_videos(bool);  // who made the last one, or began to: the expectation. At first the loop.
std::uint32_t backend_errors(Gpu& g);
/// Whether the backend reported an error since `before`; then every renderer is dropped (jobs.cpp says why).
bool drop_renderers_on_backend_errors(Gpu& g, std::uint32_t before);
/// The same, thrown as the job's error.
void refuse_on_backend_errors(Gpu& g, std::uint32_t before, const char* job);

std::string preset_name(const W::RenderSettings* s);
ir::OutputTransform output_name(const W::RenderSettings* s);  // JobError for a name there is none of
/// Whether the preset is a finished video's, and not a quick look's. Where the request does not say, a finished video's
/// samples have 10 bits, and its frames of 3D motion blur (owner's rulings, 2026-12-22).
bool finished(const W::RenderSettings* s);
/// Whether a video by these settings is blurred without being asked to: a finished one of whose shutter nothing is said.
bool blurred_unasked(const W::RenderSettings* s);
std::string overlay_name(const W::RenderSettings* s);  // as asked for: empty where it was not
/// How good a picture with all of its light is to be; false: without that.
render::traced::Enough all_light(const W::RenderSettings* s);
inline constexpr std::uint32_t kMostLightSamples = 1 << 16;  // a pixel, in the mean, after which it is given out as it is
bool quick_light(const W::RenderSettings* s);  // whether without what is mirrored; JobError for a word there is none of
bool plain_light(const W::RenderSettings* s);  // whether by a Mac's plain light (render/view3d/plain.h), by the same words; JobError where it has a shutter
/// JobError for an output beside sRGB too, except of `video`: a video of 10 bits, whose job says itself what it can make.
void require_drawable(const W::RenderSettings* s, const std::array<double, 2>& frame_size, bool by_loop = false, bool video = false);
inline void require_drawable(const W::RenderSettings* s, const dl::PackageFrames& pkg, bool by_loop = false) {
  require_drawable(s, pkg.frame_size(), by_loop);
}
/// The request's shutter written into a preset's settings (eval::choose_shutter), for the resolvers of both renderers.
void set_shutter(schema::PresetSettingsT& settings, const W::RenderSettings* s);
/// The same of the look, where the request names one.
void set_look(schema::PresetSettingsT& settings, const W::RenderSettings* s);
/// The same of where what moves is developed place by place, where the request says it.
void set_moving_places(schema::PresetSettingsT& settings, const W::RenderSettings* s);
/// The same of the output.
void set_output(schema::PresetSettingsT& settings, const W::RenderSettings* s);
/// `opening`: with one step, whatever shutter the request has.
rhi::ResolvedPreset resolve_preset(Gpu& g, const W::RenderSettings* s, bool opening = false);
/// The caller holds Gpu::use, for as long as it draws.
dl::RenderDelegate& delegate_for(Gpu& g, rhi::ResolvedPreset preset, ir::Diagnostics& d);
std::string device_name(const rhi::Device& dev);

// ------------------------------------------------------------------ requests and replies

template <class T>
const T& request(const JobRequest& q) {
  const T& r = *flatbuffers::GetRoot<T>(q.payload.data());
  const std::string_view id = r.jobs_schema() ? r.jobs_schema()->string_view() : std::string_view();
  if (id != jobs_schema_id())
    throw JobError("the request was written for jobs schema " + std::string(id.empty() ? "(none)" : id) +
                   "; this daemon reads " + std::string(jobs_schema_id()) +
                   ": the client's source tree and the daemon come from different builds");
  return r;
}

void register_bake_job(JobRegistry& registry);

fs::path resolve(const JobRequest& q, const flatbuffers::String* p, const char* what);
flatbuffers::Offset<W::Outcome> outcome(flatbuffers::FlatBufferBuilder& fbb, bool ok, const ir::Diagnostics& d);

template <class T>
JobReply reply_of(flatbuffers::FlatBufferBuilder& fbb, flatbuffers::Offset<T> root) {
  fbb.Finish(root);
  JobReply r;
  r.payload.assign(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
  return r;
}

/// As `write`, for a job that runs beside others of its kind (Lane::Processor): where two requests name one path, the
/// file of the one that arrived last stays, whichever ends first. Of the other nothing is written, as if it had been
/// replaced at once.
void write_in_order(const JobRequest& q, const fs::path& path, std::span<const std::uint8_t> bytes);

double seconds_since(std::chrono::steady_clock::time_point t0);
/// Where a job's time went, part after part, for the daemon's log.
class Laps {
 public:
  /// Ends a part: what passed since the one before it, or since this was made.
  void operator()(const char* part);
  const std::string& text() const { return text_; }  // "package 1.2, picture 3.4"; in ms

 private:
  std::chrono::steady_clock::time_point last_ = std::chrono::steady_clock::now();
  std::string text_;
};
ir::Hash build_id(const JobRequest& q);

bool same_package(const flatbuffers::String* want, const ir::Hash& have, ir::Diagnostics& d);
// The package of a render-side request, or the outcome that says why there is none.
template <class R>
std::unique_ptr<dl::PackageFrames> open_package(const JobRequest& q, const R& r, ir::Diagnostics& d) {
  std::unique_ptr<dl::PackageFrames> pkg =
      dl::PackageFrames::open(opened_packages().open(resolve(q, r.package(), "package"), d), d);
  if (pkg && !same_package(r.package_hash(), pkg->container().package_hash, d)) return nullptr;
  return pkg;
}

std::optional<dl::FrameCache> cache_of(const JobRequest& q, bool wanted, const ir::Hash& epoch);
dl::RenderOptions render_options(Gpu& g, std::uint32_t errors, const ir::Hash& epoch,
                                 const std::optional<dl::FrameCache>& cache);
void report_store_errors(const dl::RenderStats& s, ir::Diagnostics& d);
/// Whether the frame loop's device traces rays, which is what it draws lamps' shadows with. Opens the device.
bool loop_traces_rays();
struct PackageFacts;  // frame_keys.h
/// What a package's pictures don't show of its light: a warning where its lamps cast shadows and they show none, or under plain light one's alone.
/// And where plain light was asked for and isn't what drew them, why.
void tell_shadows(const JobRequest&, const PackageFacts&, const W::RenderSettings*, bool by_the_loop, ir::Diagnostics&);
/// Whether the loop's device runs a package's shaders on surfaces. Opens the device.
bool loop_draws_materials();
/// Whether it follows light through clear solids (engine.clear). Opens the device.
bool loop_bends_light();
/// And one where a surface has a plain look in the place of its shader's, and one where a clear solid is a film.
void tell_looks(const PackageFacts&, bool by_the_loop, ir::Diagnostics&);
void require_frames(const dl::PackageFrames& pkg, const char* job);

// ------------------------------------------------------------------ frames into a sink

/// The format of a video of `rate` at the settings' output size. JobError when no stream can carry it.
media::VideoFormat video_format(std::array<std::int64_t, 2> rate, const schema::PresetSettingsT& preset, const char* job);
/// Frames a second as the package has it, {num, den}, whatever it is; 0 and 0 where it has none.
std::array<std::int64_t, 2> rate_of(const dl::PackageFrames& pkg);

/// Hands the frames dl::render_frames delivers to a video sink, one submission each; a frame served from the cache is
/// uploaded first.
class SinkFeed {
 public:
  SinkFeed(Gpu& g, const media::VideoFormat& format);
  ~SinkFeed() { release(); }
  SinkFeed(const SinkFeed&) = delete;
  SinkFeed& operator=(const SinkFeed&) = delete;
  /// Throws JobError, its message opening with `job`, when the sink refuses the frame.
  void feed(media::FrameSink& sink, const dl::FrameResult& f, const char* job);
  /// Lets the upload's texture go: once the sink that read it has finished.
  void release();

 private:
  Gpu& g_;
  media::VideoFormat format_;
  rhi::Texture* upload_ = nullptr;
  std::optional<ir::Hash> upload_holds_;  // the render key of the frame in `upload_`
};

/// The jobs of chunks.cpp.
void register_chunk_jobs(JobRegistry& registry);

}  // namespace palladion::daemon::jobs::detail
