#include "palladion/daemon/jobs/jobs.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <random>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

#include <flatbuffers/flatbuffers.h>

#include "palladion/daemon/jobs/build.h"
#include "palladion/daemon/lint/lint.h"
#include "palladion/daemon/lint/motion.h"
#include "palladion/daemon/lint/storyboard.h"
#include "palladion/daemon/jobs/schema_id.h"
#include "palladion/daemon/jobs/wire/jobs_generated.h"
#include "palladion/daemon/ipc/frame_path.h"
#include "palladion/eval/frame_of.h"
#include "palladion/ir/build.h"
#include "palladion/ir/container.h"
#include "palladion/ir/keys.h"
#include "palladion/ir/look.h"
#include "palladion/media/sink.h"
#include "palladion/media/video.h"
#include "palladion/render/delegate/delegate.h"
#include "palladion/render/delegate/frame_bound.h"
#include "palladion/render/source/package.h"
#include "box_filter.h"
#include "caption.h"
#include "encode_seam.h"
#include "exposure.h"
#include "frame_files.h"
#include "frame_keys.h"
#include "mixed.h"
#include "png.h"
#include "publish_order.h"
#include "render_job.h"
#include "hang_report.h"
#include "opened_packages.h"
#include "saved_shaders.h"
#include "picture_path.h"

namespace palladion::daemon::jobs {

namespace W = palladion::daemon::jobs::wire;
namespace dl = palladion::render::delegate;
namespace fs = std::filesystem;
namespace lint = palladion::daemon::lint;
namespace S = palladion::schema;
namespace media = palladion::media;

std::string_view jobs_schema_id() noexcept { return kJobsSchemaId; }

namespace detail {

// ------------------------------------------------------------------ the daemon's GPU

bool env_on(const char* name) {
  const char* v = std::getenv(name);
  return v && std::string(v) == "1";
}

// Never destroyed: at exit the GPU driver's own teardown may already have run (the L4's
// Vulkan driver segfaulted under a static Gpu's destructor), and the daemon is crash-only, so
// the process's end releases the device.
Gpu& present_gpu() {
  static Gpu& g = *new Gpu;
  return g;
}

bool drop_present_renderers() {
  Gpu& g = present_gpu();
  const std::lock_guard l(g.use);
  if (g.delegates.empty()) return false;
  g.delegates.clear();
  return true;
}

Gpu& gpu() {
  if (ipc::frame_path_from_env() == ipc::FramePath::Loop)
    throw JobError("this daemon draws through the frame loop (PALLADION_FRAME_PATH=loop), which has no pick and no encode "
                   "of its own yet: unset the variable for this command");
  static Gpu& g = present_gpu();
  static std::mutex making;
  const std::lock_guard l(making);
  if (!g.device) {
#ifdef __APPLE__
    const rhi::Backend backend = rhi::Backend::Metal;
    const bool validation = env_on("MTL_DEBUG_LAYER");
#else
    const rhi::Backend backend = rhi::Backend::Vulkan;
    const bool validation = env_on("PALLADION_GPU_VALIDATION");
#endif
    rhi::DeviceOptions o;
    o.validation = validation;
    o.onError = [](const char* m) {
      if (g.errors.fetch_add(1) < 20) std::fprintf(stderr, "palladiond: backend error: %s\n", m);
    };
    g.device = rhi::createDevice(backend, o);
    if (!g.device)
      throw JobError(std::string("no ") + rhi::backendName(backend) +
                     " device on this host can be used: palladiond's log, beside its socket, says what each one lacks");
    // A device whose creation reported an error is not used: a job's baseline would absorb it.
    if (const std::uint32_t e = std::max(g.errors.load(), g.device->errorCount()); e != 0) {
      g.device.reset();
      g.errors = 0;
      throw JobError(std::string("the ") + rhi::backendName(backend) + " device reported " + std::to_string(e) +
                     " error(s) while it was created (see palladiond's log); the next job tries again");
    }
    const auto& caps = g.device->caps();
    const auto setting = [](const char* key) -> std::string_view {
      const char* value = std::getenv(key);
      return value ? value : "";
    };
    const char* level = caps.validation ? "on" : "off";
    if (caps.backend == rhi::Backend::Metal) {
      // The older validation entry misses shader-only instrumentation.
      level = "unknown";
      for (const auto& [name, value] : caps.manifest)
        if (name == "validation_layers") level = value.c_str();
    } else if (!caps.validation &&
               (!setting("VK_INSTANCE_LAYERS").empty() || !setting("VK_LOADER_LAYERS_ENABLE").empty() ||
                !setting("VK_LOADER_LAYERS_ALLOW").empty() || setting("VK_LOADER_LAYERS_DISABLE") != "~implicit~")) {
      // Vulkan cannot enumerate implicitly enabled layers. Only the controlled
      // launcher (as in graph-cost) excludes them, including path overrides.
      level = "unknown";
    }
    std::fprintf(stderr, "palladiond: device: backend=%s adapter=%s driver=%s validation=%s\n",
                 rhi::backendName(caps.backend), caps.adapter.c_str(), caps.driverVersion.c_str(), level);
  }
  return g;
}

std::uint32_t backend_errors(Gpu& g) { return std::max(g.errors.load(), g.device->errorCount()); }

// A job whose renders raised a backend error fails whole, before it writes a manifest or returns
// pixels: a failed GPU submission can still hand back an output (on Metal the wait returns
// normally after a failed command buffer), so nothing of such a job may be published or reused.
// Until the RHI refuses the frame itself (K2.g), the job is the guard.
// Every renderer goes with it: one may hold GPU resources (a mesh cache's buffers, say) that a
// failed submission left incomplete and marked reusable, which a later job would draw from.
bool drop_renderers_on_backend_errors(Gpu& g, std::uint32_t before) {
  if (backend_errors(g) == before) return false;
  g.delegates.clear();
  return true;
}

void refuse_on_backend_errors(Gpu& g, std::uint32_t before, const char* job) {
  const std::uint32_t now = backend_errors(g);
  if (drop_renderers_on_backend_errors(g, before))
    throw JobError(std::string(job) + ": the GPU backend reported " + std::to_string(now - before) +
                   " error(s) during this job (see palladiond's log), so its frames are not trusted and "
                   "nothing was published");
}

std::string preset_name(const W::RenderSettings* s) {
  return s && s->preset() && s->preset()->size() ? s->preset()->str() : "preview";
}
bool finished(const W::RenderSettings* s) { return preset_name(s).starts_with("master-"); }

std::string overlay_name(const W::RenderSettings* s) { return s && s->overlay() ? s->overlay()->str() : ""; }

// A 2D function that the request's renderer does not have. And #360: an output of another aspect than the package's frame is
// refused from the request alone,
// before the device is opened, a renderer is made or anything is written (an old manifest stays).
// The delegate decides (output_matches_frame), and its render_frames holds callers that do not
// come through here to the same check. An unknown preset is resolve_builtin's to refuse.
void require_drawable(const W::RenderSettings* s, const std::array<double, 2>& frame_size, bool by_loop, bool video) {
  if (const ir::OutputTransform output = output_name(s); output != ir::OutputTransform::Srgb && !video)
    throw JobError("FRAME_OUTPUT_TRANSFORM_UNAVAILABLE: " + std::string(ir::name(output)) +
                   " is for a finished video of 10 bits, by palladion master or chunks; every other picture is sRGB");
  if (const std::string overlay = overlay_name(s); !by_loop && !overlay.empty() && overlay != ipc::kTodaysOverlay)
    throw JobError(std::string(ipc::kOverlayVar) + "=" + overlay.substr(0, 40) + ": the present renderer has one 2D function, " +
                   ipc::kTodaysOverlay + "; another is the frame loop's to draw with");
  const std::string name = preset_name(s);
  const std::optional<std::array<std::uint32_t, 2>> size =
      dl::builtin_output_size(name, s ? s->width() : 0, s ? s->height() : 0);
  std::string error;
  if (size && !dl::output_matches_frame(frame_size, (*size)[0], (*size)[1], &error))
    throw JobError("preset " + name + ": " + error);
}

// The package's, asked of it once.
PackageFacts known_facts(const dl::PackageFrames& pkg) {
  const std::optional<PackageFacts> known = facts_of(pkg.container().package_hash);
  return known ? *known : facts_of(pkg);
}
// What only the loop draws in the package, here.
std::string loop_only_in(const JobRequest& q, const dl::PackageFrames& pkg) {
  return the_loops_alone(known_facts(pkg), [&] { return loop_traces_rays(q.roots.cache); });
}

void set_shutter(schema::PresetSettingsT& settings, const W::RenderSettings* s) {
  const std::uint32_t steps = s ? s->shutter_steps() : 0, angle = s ? s->shutter_angle() : 0;
  if (steps > 8) throw JobError("shutter steps: from 1 to 8, not " + std::to_string(steps));
  if (angle > 360) throw JobError("shutter angle: from 1 to 360 degrees, not " + std::to_string(angle));
  eval::choose_shutter(settings, steps, angle);
}

void set_look(schema::PresetSettingsT& settings, const W::RenderSettings* s) {
  const std::string look = s && s->look() ? s->look()->str() : "";
  if (look.empty()) return;
  const std::string_view view = ir::look_view_transform(look);
  if (view.empty()) throw JobError("no look \"" + look.substr(0, 40) + "\": " + std::string(ir::kLookNames));
  settings.view_transform = view;
}

ir::OutputTransform output_name(const W::RenderSettings* s) {
  const std::string output = s && s->output_transform() ? s->output_transform()->str() : "";
  if (output.empty()) return ir::OutputTransform::Srgb;
  const std::optional<ir::OutputTransform> t = ir::output_transform_of(output);
  if (!t) throw JobError("FRAME_OUTPUT_TRANSFORM_UNAVAILABLE: no output \"" + output.substr(0, 40) + "\": " +
                         std::string(ir::kOutputTransformNames));
  return *t;
}

void set_output(schema::PresetSettingsT& settings, const W::RenderSettings* s) { settings.output_transform = ir::name(output_name(s)); }

// The request's preset resolved against this device, before any renderer is made for it.
rhi::ResolvedPreset resolve_preset(Gpu& g, const W::RenderSettings* s, bool opening) {
  const std::string name = preset_name(s);
  const std::uint32_t w = s ? s->width() : 0, h = s ? s->height() : 0;
  std::string error;
  std::optional<rhi::ResolvedPreset> preset = dl::resolve_builtin(
      name, g.device->caps(), w, h, &error, [&](schema::PresetSettingsT& p) {
        set_shutter(p, s), set_look(p, s);
        if (opening) eval::choose_shutter(p, 1, 0);
      });
  if (!preset) throw JobError("preset " + name + ": " + error);
  return std::move(*preset);
}

dl::RenderDelegate& delegate_for(Gpu& g, rhi::ResolvedPreset preset, ir::Diagnostics& d) {
  drop_loop_memory();  // one that is kept takes more as it draws, too
  const std::string key = preset.key.hex();
  auto it = std::find_if(g.delegates.begin(), g.delegates.end(), [&](const auto& e) { return e.first == key; });
  if (it != g.delegates.end()) {
    std::rotate(g.delegates.begin(), it, it + 1);
  } else {
    if (g.delegates.size() >= Gpu::kDelegates) g.delegates.pop_back();  // before the new one takes its memory
    render::frame::FrameOptions o;
    g.delegates.emplace(g.delegates.begin(), key, std::make_unique<dl::RenderDelegate>(*g.device, std::move(preset), o));
  }
  (void)d;
  return *g.delegates.front().second;
}

// ------------------------------------------------------------------ requests and replies

fs::path resolve(const JobRequest& q, const flatbuffers::String* p, const char* what) {
  if (p == nullptr || p->size() == 0) throw JobError(std::string("the request names no ") + what);
  fs::path path(p->str());
  if (path.is_relative()) {
    if (q.roots.output.empty()) throw JobError(std::string(what) + " is relative and the request has no output root");
    path = q.roots.output / path;
  }
  return path;
}

std::vector<std::string> json_of(const ir::Diagnostics& d) {
  std::vector<std::string> out;
  for (const ir::Diagnostic& x : d.items()) out.push_back(x.to_json());
  return out;
}

flatbuffers::Offset<W::Outcome> outcome(flatbuffers::FlatBufferBuilder& fbb, bool ok, const ir::Diagnostics& d) {
  const std::vector<std::string> j = json_of(d);
  return W::CreateOutcome(fbb, ok, fbb.CreateVectorOfStrings(j));
}

void write(const fs::path& path, std::span<const std::uint8_t> bytes) {
  std::string error;
  std::error_code ec;
  fs::create_directories(path.parent_path(), ec);
  if (!ir::write_file_atomic(path, bytes, error)) throw JobError("writing " + path.string() + ": " + error);
}

void write_in_order(const JobRequest& q, const fs::path& path, std::span<const std::uint8_t> bytes) {
  publish_in_order(q.arrival, path, [&] { write(path, bytes); });
}

EncodeSinkWrapper& encode_sink_wrapper() {
  static EncodeSinkWrapper w;
  return w;
}

void link_frame(const fs::path& existing, const fs::path& path, std::span<const std::uint8_t> bytes) {
  std::error_code ec;
  if (fs::equivalent(existing, path, ec)) return;  // renaming one inode's name over another leaves both
  const fs::path tmp = path.string() + ".link.tmp";
  fs::remove(tmp, ec);
  ec.clear();
  fs::create_hard_link(existing, tmp, ec);
  if (!ec) fs::rename(tmp, path, ec);
  if (ec) {
    fs::remove(tmp, ec);
    if (!bytes.empty()) {
      write(path, bytes);  // the fast path's fallback: the frame's bytes, written as a rendered frame is
      return;
    }
    // A repeat whose pixels the job no longer holds: a copy of the file, renamed into place.
    ec.clear();
    fs::copy_file(existing, tmp, fs::copy_options::overwrite_existing, ec);
    if (!ec) fs::rename(tmp, path, ec);
    if (ec) {
      fs::remove(tmp, ec);
      throw JobError("copying " + existing.string() + " to " + path.string() + ": " + ec.message());
    }
  }
}

std::string device_name(const rhi::Device& dev) {
  return std::string(rhi::backendName(dev.caps().backend)) + " " + dev.caps().adapter;
}

double seconds_since(std::chrono::steady_clock::time_point t0) {
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

void Laps::operator()(const char* part) {
  const auto now = std::chrono::steady_clock::now();
  char ms[32];
  std::snprintf(ms, sizeof ms, " %.1f", std::chrono::duration<double, std::milli>(now - last_).count());
  text_ += (text_.empty() ? "" : ", ") + std::string(part) + ms;
  last_ = now;
}

ir::Hash build_id(const JobRequest& q) {
  std::optional<ir::Hash> h = ir::Hash::from_hex(q.build_id);
  if (!h) throw JobError("the daemon's build id is not 64 hex digits");
  return *h;
}

// Y8: a replayable job's effects are fixed by its request, not by what the file holds when the
// job runs (on replay, or after the queue), so a request names its package's hash too.
bool same_package(const flatbuffers::String* want, const ir::Hash& have, ir::Diagnostics& d) {
  const std::string_view w = want ? want->string_view() : std::string_view();
  if (w == have.hex()) return true;
  d.add(ir::code("PACKAGE_CHANGED"), w.empty() ? "the request names no package hash"
                                               : "the request names package " + std::string(w) +
                                                     "; the file now holds package " + have.hex());
  return false;
}

// The frame cache a render-side request uses: its cache root's frames/, under this process's
// epoch, unless the request turned it off or names no cache root.
std::optional<dl::FrameCache> cache_of(const JobRequest& q, bool wanted, const ir::Hash& epoch) {
  if (!wanted || q.roots.cache.empty()) return std::nullopt;
  dl::frame_cache_grew(q.roots.cache / "frames", 0);
  return dl::FrameCache(q.roots.cache / "frames", epoch);
}

// The options every render-side job passes: the cache (when any), and the job's guard against
// publishing a frame of a job whose GPU reported an error: an entry is published, in frame order,
// only while the backend's error count is still the job's baseline (dl::EntryWriter).
dl::RenderOptions render_options(Gpu& g, std::uint32_t errors, const ir::Hash& epoch,
                                 const std::optional<dl::FrameCache>& cache) {
  dl::RenderOptions o;
  o.epoch = epoch;
  o.cache = cache ? &*cache : nullptr;
  o.may_store = [&g, errors](std::int64_t) { return backend_errors(g) == errors; };
  return o;
}

void report_store_errors(const dl::RenderStats& s, ir::Diagnostics& d) {
  if (s.store_errors)
    d.add(ir::code("FRAME_CACHE_WRITE_FAILED"), std::to_string(s.store_errors) +
                                                    " frame cache entr" + (s.store_errors == 1 ? "y" : "ies") +
                                                    " could not be written (each is only a later miss): " + s.store_error);
}

#ifdef __APPLE__
constexpr const char* kNoShadows = "shadows are not drawn on a Mac yet";
#else
constexpr const char* kNoShadows = "this device traces no rays";
#endif

void tell_shadows(const JobRequest& q, const PackageFacts& f, bool by_the_loop, ir::Diagnostics& d) {
  if (f.casts.empty() || (by_the_loop && loop_traces_rays(q.roots.cache))) return;
  d.add(ir::code("LAMP_SHADOWS_NOT_DRAWN"), f.casts + ", which these pictures do not show: " +
                                                (by_the_loop ? kNoShadows : "the present renderer drew them"));
}

// Every frame-making job needs a frame to make (frame 0 of an empty scene is not one).
void require_frames(const dl::PackageFrames& pkg, const char* job) {
  if (pkg.frame_count() <= 0) throw JobError(std::string(job) + ": the package has no frames (its scene lasts 0 frames)");
}

// ------------------------------------------------------------------ frames into a sink

std::array<std::int64_t, 2> rate_of(const dl::PackageFrames& pkg) {
  const S::Rational* rate = pkg.container().package()->frame_rate();
  return rate ? std::array<std::int64_t, 2>{rate->num(), rate->den()} : std::array<std::int64_t, 2>{0, 0};
}

media::VideoFormat video_format(const dl::PackageFrames& pkg, const schema::PresetSettingsT& settings, const char* job) {
  return video_format(rate_of(pkg), settings, job);
}

media::VideoFormat video_format(std::array<std::int64_t, 2> rate, const schema::PresetSettingsT& settings, const char* job) {
  if (rate[0] <= 0 || rate[1] <= 0 || rate[0] > 0xFFFFFFFFll || rate[1] > 0xFFFFFFFFll)
    throw JobError(std::string(job) + ": the package's frame rate is not one a stream can carry");
  media::VideoFormat format;
  format.width = settings.output_width;
  format.height = settings.output_height;
  format.rate = {std::uint32_t(rate[0]), std::uint32_t(rate[1])};
  if (const std::string why = media::validate(format); !why.empty()) throw JobError(std::string(job) + ": " + why);
  return format;
}

// The way out when an encode finds the device holding an open encoder it cannot end. Every later
// job on this device would be refused, and the daemon is crash-only: it ends, with the jobs beside
// this one, and their clients start a fresh one. `last_words` runs first (a temporary to remove), since no
// unwinding will, and nothing here touches the device, which may never answer.
// _Exit, not abort: SIGABRT would have the system write a crash report or a core before the
// socket closes, delaying the client's recovery (the server's own abrupt exit does the same).
[[noreturn]] void end_daemon_on_open_encoder(const std::function<void()>& last_words, const char* what,
                                             const char* detail) {
  if (last_words) last_words();
  if (detail) std::fprintf(stderr, "palladiond: %s (%s); exiting\n", what, detail);
  else std::fprintf(stderr, "palladiond: %s; exiting\n", what);
  std::fflush(stderr);
  std::_Exit(EXIT_FAILURE);
}

SinkFeed::SinkFeed(Gpu& g, const media::VideoFormat& format, std::function<void()> last_words)
    : g_(g), format_(format), last_words_(std::move(last_words)) {}

void SinkFeed::release() {
  if (upload_) g_.device->destroy(upload_);
  upload_ = nullptr;
  upload_holds_.reset();
}

void SinkFeed::feed(media::FrameSink& sink, const dl::FrameResult& f, const char* job) {
  rhi::Texture* target = f.output ? f.output->target : nullptr;
  if (!target) {
    // A frame that is not on the GPU (served from the cache) is uploaded into one texture for the
    // sink. One is enough: an upload is ordered after every submission made before it, so the
    // sink's pass over the previous frame has read it first.
    if (!upload_) {
      rhi::TextureDesc t;
      t.format = rhi::Format::RGBA8Unorm;
      t.width = format_.width;
      t.height = format_.height;
      t.usage = rhi::kTexSampled | rhi::kTexCopyDst | rhi::kTexCopySrc;
      t.label = "encode upload";
      upload_ = g_.device->createTexture(t);
      if (!upload_) throw JobError(std::string(job) + ": the upload texture cannot be made");
    }
    // A hold of a cached frame uploads it once: every frame of the hold is still submitted.
    if (upload_holds_ != f.render_key) {
      g_.device->writeTexture(upload_, f.pixels().rgba8.data(), format_.width * 4);
      upload_holds_ = f.render_key;
    }
    target = upload_;
  }
  rhi::CommandEncoder* enc = g_.device->beginCommands();
  // Null only while another encoder is open on the device: jobs of its lane run one at a time, so one
  // was left open (a submit that threw before ending it, say).
  if (!enc)
    end_daemon_on_open_encoder(last_words_, "the device refused an encode's command encoder (one was left open)",
                               nullptr);
  bool ok = false;
  try {
    ok = sink.record(*enc, *target);
  } catch (...) {
    // A device records one encoder at a time and only submit ends one: the open encoder is
    // submitted (with whatever record left in it) before the sink and its tickets go, or the
    // next job's beginCommands is refused. A submit that throws here leaves it open.
    try {
      g_.device->submit(enc);
    } catch (const std::exception& e) {
      end_daemon_on_open_encoder(last_words_, "an encode's open encoder could not be submitted", e.what());
    } catch (...) {
      end_daemon_on_open_encoder(last_words_, "an encode's open encoder could not be submitted", nullptr);
    }
    throw;
  }
  const rhi::SubmitSerial serial = g_.device->submit(enc);
  if (!ok) throw JobError(std::string(job) + ": frame " + std::to_string(f.frame) + ": " + sink.error());
  sink.submitted(serial);
}

}  // namespace detail

using namespace detail;

namespace {

using detail::write;  // beside the one for text below

std::span<const std::uint8_t> bytes_of(const std::string& text) {
  return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()};
}

void write(const fs::path& path, const std::string& text) { write(path, bytes_of(text)); }

std::string json_escape(std::string_view s) {
  std::string o = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') o += '\\', o += c;
    else if (static_cast<unsigned char>(c) < 0x20) {
      char b[8];
      std::snprintf(b, sizeof b, "\\u%04x", c);
      o += b;
    } else o += c;
  }
  return o + "\"";
}

std::vector<std::int64_t> frames_of(const flatbuffers::Vector<std::int64_t>* v, const dl::PackageFrames& pkg) {
  std::vector<std::int64_t> out;
  if (v && v->size()) {
    for (std::int64_t f : *v) {
      if (f < 0 || f >= pkg.frame_count())
        throw JobError("frame " + std::to_string(f) + " is outside the scene's " + std::to_string(pkg.frame_count()) +
                       " frames");
      out.push_back(f);
    }
  } else {
    for (std::int64_t f = 0; f < pkg.frame_count(); ++f) out.push_back(f);
  }
  return out;
}

// The index each of a keys request's descriptors names (eval::frame_of, the one resolver of both
// forms); every frame when there are none. Nothing, with a FRAME_UNRESOLVED for each descriptor
// that names no frame, when any does.
std::optional<std::vector<std::int64_t>> resolve_descriptors(
    const flatbuffers::Vector<flatbuffers::Offset<W::FrameDescriptor>>* v, const dl::PackageFrames& pkg,
    ir::Diagnostics& d) {
  const schema::ScenePackage& package = *pkg.container().package();
  std::vector<std::int64_t> out;
  if (!v || v->size() == 0) {
    for (std::int64_t f = 0; f < pkg.frame_count(); ++f) out.push_back(f);
    return out;
  }
  bool ok = true;
  for (const W::FrameDescriptor* x : *v) {
    // One form or the other, never both, and an edge the schema knows: a client that sends either
    // otherwise names no frame unambiguously.
    if (x->anchor() && (x->frame() != 0 || (x->edge() != W::FrameEdge::Start && x->edge() != W::FrameEdge::End)))
      throw JobError("a frame descriptor holds both forms, or an edge the jobs schema does not name");
    if (!x->anchor() && (x->offset() != 0 || x->edge() != W::FrameEdge::Start))
      throw JobError("a frame descriptor of the index form holds an edge or an offset");
    const std::optional<std::int64_t> f =
        x->anchor() ? eval::frame_of(package, x->anchor()->string_view(),
                                     x->edge() == W::FrameEdge::End ? eval::FrameEdge::End : eval::FrameEdge::Start,
                                     x->offset(), d)
                    : eval::frame_of(package, x->frame(), d);
    if (f) out.push_back(*f);
    else ok = false;
  }
  if (!ok) return std::nullopt;
  return out;
}

std::string frame_name(std::int64_t f) {
  char b[32];
  std::snprintf(b, sizeof b, "%06lld", static_cast<long long>(f));
  return b;
}

enum class Painter { Present, Loop };

std::unique_ptr<PicturePath> pictures(Painter by, const PictureAsk& a) {
  return by == Painter::Loop ? loop_pictures(a) : present_pictures(a);
}

bool loop_alone() { return ipc::frame_path_from_env() == ipc::FramePath::Loop; }

Painter daemons_own() { return loop_alone() ? Painter::Loop : Painter::Present; }

const char* name(Painter by) { return by == Painter::Loop ? "loop" : "present"; }

// The present renderer's picture, drawn beside the frame loop's video: its memory is the video's again once it is over.
JobReply beside_the_video(const JobRequest& q, const std::function<JobReply(const JobRequest&)>& job) {
  const auto leave = [] {
    if (loop_beside() == Beside::Now) drop_present_renderers();
  };
  try {
    JobReply reply = job(q);
    leave();
    return reply;
  } catch (...) {
    leave();
    throw;
  }
}

// Who draws a package's pictures where nobody named a renderer. While the loop makes a video the present one would have them
// wait for a part of it, or empty its memory; and what it alone draws here is its whatever that takes.
Painter usual_painter(const JobRequest& q, const dl::PackageFrames& pkg, const W::RenderSettings* s) {
  const std::string overlay = overlay_name(s);
  return known_facts(pkg).sooner_by_present && !loop_draws_pictures() && (overlay.empty() || overlay == ipc::kTodaysOverlay) &&
                 loop_only_in(q, pkg).empty()
             ? Painter::Present : Painter::Loop;
}

// Before the present renderer draws what the loop refused: it would leave out the shadows that the loop draws here.
void keep_shadows(const JobRequest& q, const dl::PackageFrames& pkg) {
  if (const PackageFacts f = known_facts(pkg); !f.casts.empty() && loop_traces_rays(q.roots.cache))
    throw JobError(f.casts + ", which only the frame loop draws");
}

// Whose frames `render` writes and `keys` names, so that the two agree: whom the request names, else the loop where it alone
// can draw the package, else the daemon's own.
Painter frames_painter(const JobRequest& q, const char* job, const flatbuffers::String* asked, const dl::PackageFrames& pkg) {
  const std::string by = asked ? asked->str() : "";
  if (!by.empty() && by != name(Painter::Loop) && by != name(Painter::Present))
    throw JobError(std::string(job) + ": renderer " + by.substr(0, 40) + " is not \"loop\" or \"present\"");
  if (by == name(Painter::Loop) || (by.empty() && !loop_only_in(q, pkg).empty())) return Painter::Loop;
  return daemons_own();
}

bool mixes(const W::FrameRequest& r) { return r.mixed() != nullptr; }
bool mixes(const W::PickRequest&) { return false; }
bool mixes(const W::SheetPart& p) { return p.mixed() && p.mixed()->size(); }
bool mixes(const W::SheetRequest& r) {
  return r.parts() && std::ranges::any_of(*r.parts(), [](const W::SheetPart* p) { return mixes(*p); });
}

// One of a request's several packages. Its diagnostics name it.
std::unique_ptr<dl::PackageFrames> open_named(const JobRequest& q, const flatbuffers::String* path, const flatbuffers::String* hash,
                                              ir::Diagnostics& d) {
  ir::Diagnostics said;
  std::unique_ptr<dl::PackageFrames> pkg = dl::PackageFrames::open(opened_packages().open(resolve(q, path, "package"), said), said);
  if (pkg && !same_package(hash, pkg->container().package_hash, said)) pkg.reset();
  const std::string name = path->str();
  for (const ir::Diagnostic& i : said.items()) {
    ir::Diagnostic& to = d.add(*i.code, {});
    to = i;
    if (to.message.find(name) == std::string::npos) to.message = name + ": " + to.message;
  }
  return pkg;
}

// The packages of frames that are each made of two pictures. None where one could not be opened, and `d` says why. JobError,
// opening with `what`, where the frames are not of them, or the loop does not draw one.
using Packages = std::vector<std::unique_ptr<dl::PackageFrames>>;
Packages open_mixed(const JobRequest& q, const std::string& what, const flatbuffers::Vector<flatbuffers::Offset<W::PackageRef>>* refs,
                    std::span<const W::MixedFrame> mixed, const W::RenderSettings* settings, ir::Diagnostics& d) {
  check_mixed(what, mixed, refs ? refs->size() : 0);
  Packages out;
  std::vector<std::int64_t> frames;
  for (const W::PackageRef* p : *refs) {
    if (!p->path() || !p->path()->size()) throw JobError(what + " names a package with no path");
    out.push_back(open_named(q, p->path(), p->hash(), d));
    if (!out.back()) return {};
    try {
      require_drawable(settings, *out.back(), true);
    } catch (const JobError& e) {
      throw JobError(p->path()->str() + ": " + e.what());
    }
    frames.push_back(out.back()->frame_count());
  }
  check_mixed(what, mixed, std::uint32_t(out.size()), frames);
  return out;
}

// What a request's packages hold that only the loop draws (loop_only), for its refusal to be the job's.
std::string only_the_loops(const JobRequest& q, const flatbuffers::String* path, const flatbuffers::String* hash) {
  if (!path) return {};
  std::optional<PackageFacts> facts;
  if (const std::optional<ir::Hash> h = hash ? ir::Hash::from_hex(hash->str()) : std::nullopt) facts = facts_of(*h);
  if (!facts) {
    ir::Diagnostics d;
    if (const auto pkg = dl::PackageFrames::open(opened_packages().open(resolve(q, path, "package"), d), d)) facts = known_facts(*pkg);
  }
  return facts ? facts->loop_only : "";
}
std::string only_the_loops(const JobRequest& q, const W::FrameRequest& r) { return only_the_loops(q, r.package(), r.package_hash()); }
std::string only_the_loops(const JobRequest& q, const W::PickRequest& r) { return only_the_loops(q, r.package(), r.package_hash()); }
std::string only_the_loops(const JobRequest& q, const W::SheetRequest& r) {
  if (!r.parts()) return only_the_loops(q, r.package(), r.package_hash());
  for (const W::SheetPart* p : *r.parts())
    if (const std::string what = only_the_loops(q, p->package(), p->package_hash()); !what.empty()) return p->package()->str() + ": " + what;
  return {};
}

std::vector<fs::path> files_of(const JobRequest& q, const flatbuffers::Vector<flatbuffers::Offset<W::PackageRef>>& refs) {
  std::vector<fs::path> out;
  for (const W::PackageRef* p : refs) out.push_back(resolve(q, p->path(), "package"));
  return out;
}

// A picture that somebody waits for, with who draws it (ipc/frame_path.h): whom the request names, and else each package's
// usual_painter. What the loop refuses by default the present renderer draws, unless a package holds what the loop alone
// can draw: the job begins again, and writes over what it had written. Of a sheet with a film's passages on it, every cell but theirs.
template <class Request, JobReply (*Job)(const JobRequest&, std::optional<Painter>, bool after_the_loop)>
JobReply painted(const JobRequest& q) {
  const Request& r = request<Request>(q);
  if (mixes(r) && r.renderer() && r.renderer()->string_view() == name(Painter::Present))
    throw JobError("only the frame loop makes a frame of two pictures, as a film's passage has them");
  const std::string_view by = r.renderer() ? r.renderer()->string_view() : std::string_view();
  if (!by.empty() && by != name(Painter::Loop) && by != name(Painter::Present))
    throw JobError("renderer " + std::string(by.substr(0, 40)) + " is not \"loop\" or \"present\"");
  if (loop_alone() || by == name(Painter::Loop)) return Job(q, Painter::Loop, false);
  std::string refused;
  if (by.empty()) try {
      return Job(q, std::nullopt, false);
    } catch (const LoopRefusal& e) {
      // A frame made of two pictures is the loop's or nobody's, and so is a 2D function that was asked for by name.
      if (e.of_mixed) throw;
      if (const std::string overlay = overlay_name(r.settings()); !overlay.empty() && overlay != ipc::kTodaysOverlay) throw;
      refused = e.what();
      if (const std::string what = only_the_loops(q, r); !what.empty()) throw JobError(refused + "; " + what);
      std::fprintf(stderr, "palladiond: FRAME_LOOP_REFUSED: the present renderer draws this picture: %s\n", refused.c_str());
    }
  try {
    return beside_the_video(q, [&](const JobRequest& r) { return Job(r, Painter::Present, !refused.empty()); });
  } catch (const LoopRefusal&) {  // of a passage's cell, now that the others are drawn
    throw;
  } catch (const JobError& e) {
    if (refused.empty()) throw;
    throw JobError(std::string(e.what()) + "; and the frame loop: " + refused);
  }
}

std::string source_name(dl::FrameSource source, std::int64_t repeats) {
  if (repeats >= 0) return "repeated";
  switch (source) {
    case dl::FrameSource::Rendered: return "rendered";
    case dl::FrameSource::Reused: return "reused";
    case dl::FrameSource::Cached: return "cached";
  }
  return "";
}

std::vector<std::int64_t> spread(std::int64_t n, std::uint32_t cells, std::int64_t first = 0) {
  std::vector<std::int64_t> frames;
  for (std::uint32_t k = 0; k < cells; ++k)
    frames.push_back(first + (cells == 1 || n <= 1 ? 0 : std::int64_t(std::llround(double(k) * double(n - 1) / double(cells - 1)))));
  return frames;
}

// ------------------------------------------------------------------ build

JobReply build_job(const JobRequest& q) {
  const auto job_start = std::chrono::steady_clock::now();
  const W::BuildRequest& r = request<W::BuildRequest>(q);
  if (q.resources.size() != 1) throw JobError("build takes the wire container as its one resource");
  const fs::path out = resolve(q, r.package(), "package");
  const std::uint64_t calls = typeset_calls_on_this_thread();
  ir::Diagnostics d;
  BuildOptions o;
  o.threads = r.threads();
  o.blob_root = q.roots.blobs;
  std::vector<std::pair<std::string, double>> stage_seconds;
  o.stage_seconds = &stage_seconds;
  const detail::HangReport hang(q.hung);
  std::optional<ir::BuiltPackage> built = build_package(q.resources[0], d, o);
  if (r.shader_files()) {
    std::vector<std::string> files;
    for (const auto* f : *r.shader_files()) files.push_back(f->str());
    detail::saved_shaders().built(out.string(), q.resources[0], o, files);
  }
  flatbuffers::FlatBufferBuilder fbb;
  auto stages = [&] {
    std::vector<flatbuffers::Offset<W::StageTime>> v;
    for (const auto& [name, seconds] : stage_seconds) v.push_back(W::CreateStageTimeDirect(fbb, name.c_str(), seconds));
    return fbb.CreateVector(v);
  };
  if (!built) {
    const auto oc = outcome(fbb, false, d);
    const auto st = stages();
    W::BuildReplyBuilder b(fbb);
    b.add_stages(st);
    b.add_outcome(oc);
    b.add_job_seconds(seconds_since(job_start));
    b.add_typeset_calls(typeset_calls_on_this_thread() - calls);
    return reply_of(fbb, b.Finish());
  }
  const auto opened = detail::opened_packages().built(std::move(built->file));
  const auto write_start = std::chrono::steady_clock::now();
  write_in_order(q, out, opened->container().file);
  const double write_seconds = seconds_since(write_start);
  std::int64_t frames = 0, num = 0, den = 1;
  const schema::ScenePackage& package = *opened->container().package();
  if (package.frame_rate()) {
    num = package.frame_rate()->num();
    den = package.frame_rate()->den();
  }
  if (const auto* b = package.baked(); b && b->solved() && package.composition() && package.composition()->timing()) {
    const std::uint32_t root = package.composition()->timing()->root();
    if (root < b->solved()->size()) frames = b->solved()->Get(root)->end();
  }
  const auto oc = outcome(fbb, true, d);
  const auto path = fbb.CreateString(out.string());
  const auto ph = fbb.CreateString(built->package_hash.hex());
  const auto ih = fbb.CreateString(built->ir_hash.hex());
  const auto st = stages();
  W::BuildReplyBuilder b(fbb);
  b.add_stages(st);
  b.add_write_seconds(write_seconds);
  b.add_outcome(oc);
  b.add_job_seconds(seconds_since(job_start));
  b.add_package(path);
  b.add_package_hash(ph);
  b.add_ir_hash(ih);
  b.add_frames(frames);
  b.add_rate_num(num);
  b.add_rate_den(den);
  b.add_typeset_calls(typeset_calls_on_this_thread() - calls);
  return reply_of(fbb, b.Finish());
}

// ------------------------------------------------------------------ render

// By the daemon's own renderer, whatever runs beside it: the frames are named by the keys that `keys` gives.
JobReply render_job(const JobRequest& q) {
  const auto job_start = std::chrono::steady_clock::now();
  const W::RenderRequest& r = request<W::RenderRequest>(q);
  const std::uint64_t calls = typeset_calls_on_this_thread();
  ir::Diagnostics d;
  flatbuffers::FlatBufferBuilder fbb;
  std::unique_ptr<dl::PackageFrames> pkg = open_package(q, r, d);
  if (!pkg) {
    const auto oc = outcome(fbb, false, d);
    W::RenderReplyBuilder b(fbb);
    b.add_outcome(oc);
    b.add_job_seconds(seconds_since(job_start));
    return reply_of(fbb, b.Finish());
  }
  require_frames(*pkg, "render");
  const Painter by = frames_painter(q, "render", r.renderer(), *pkg);
  const fs::path out = resolve(q, r.out(), "output directory");
  require_drawable(r.settings(), *pkg, by == Painter::Loop);
  const std::unique_ptr<PicturePath> path = pictures(by, {.q = q, .job = "render", .package = *pkg, .settings = r.settings(), .entity = r.entity(),
                                                              .files = {resolve(q, r.package(), "package")}});
  const PictureMaker& maker = path->maker();
  const std::vector<std::int64_t> frames = frames_of(r.frames(), *pkg);
  path->ready(d);

  // An older manifest names files this render overwrites: it goes before the first frame does,
  // and the new one appears by rename once every frame it names is written.
  {
    std::error_code ec;
    fs::remove(out / "frames.json", ec);
    if (ec) throw JobError("removing the old " + (out / "frames.json").string() + ": " + ec.message());
  }
  std::string manifest;
  // A frame not rendered is its render key's one file: another name for the frame it repeats,
  // so an output directory costs its distinct frames, not its length.
  std::string previous;
  std::map<std::int64_t, std::string> digest_of;  // frame -> BLAKE3, for repeats' manifest lines
  // "tier1" (palladion frame's: FrameOutput.stats.tier1, the frame ran the 3D pass) on every line when no frame can
  // come from the cache (no cache, or entity ids, which the cache never serves), so the manifest stays fixed by the
  // request; a repeat carries its first frame's.
  const bool classed = !r.cache() || q.roots.cache.empty() || r.entity();
  std::map<std::int64_t, bool> tier1_of;
  const auto deliver = [&](const Picture& f) {
    const std::string name = frame_name(f.frame);
    std::string digest;
    std::int64_t same_as = -1;  // the frame whose file this one's is (a function of the request)
    if (f.repeats >= 0) {
      same_as = f.repeats;
      detail::link_frame(out / "frames" / (frame_name(f.repeats) + ".rgba"), out / "frames" / (name + ".rgba"), {});
      digest = digest_of.at(f.repeats);
    } else {
      const Pixels px = f.pixels();
      if (f.source == dl::FrameSource::Reused && !previous.empty()) {
        detail::link_frame(out / "frames" / (previous + ".rgba"), out / "frames" / (name + ".rgba"), px.rgba8);
        if (r.entity())
          detail::link_frame(out / "frames" / (previous + ".entity"), out / "frames" / (name + ".entity"),
                             std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(px.entity.data()),
                                                           px.entity.size() * 4));
        same_as = std::stoll(previous);
        digest = digest_of.at(same_as);
      } else {
        write(out / "frames" / (name + ".rgba"), px.rgba8);
        if (r.entity())
          write(out / "frames" / (name + ".entity"),
                std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(px.entity.data()),
                                              px.entity.size() * 4));
        digest = (f.digest ? *f.digest : ir::blake3(px.rgba8)).hex();
      }
      previous = name;
    }
    digest_of.emplace(f.frame, digest);
    const bool tier1 = f.repeats >= 0 ? tier1_of.at(f.repeats) : f.has_3d;
    tier1_of.emplace(f.frame, tier1);
    if (!manifest.empty()) manifest += ",\n";
    manifest += "    {\"frame\": " + std::to_string(f.frame) + ", \"file\": \"frames/" + name +
                ".rgba\", \"frame_key\": \"" + f.frame_key.hex() + "\", \"render_key\": \"" + f.render_key.hex() +
                "\", \"blake3\": \"" + digest + "\"" +
                (same_as >= 0 ? ", \"same_as\": " + std::to_string(same_as) : std::string()) +
                (classed ? std::string(", \"tier1\": ") + (tier1 ? "true" : "false") : std::string()) + "}";
  };
  // Where it fails, no manifest names the files written.
  const dl::RenderStats stats =
      path->draw(frames, {.reuse = r.reuse(), .repeat = true, .cache = r.cache(), .many = true}, deliver, d);
  tell_shadows(q, known_facts(*pkg), by == Painter::Loop, d);
  // What the scene has and these frames don't show: a host that draws it makes other ones.
  const bool undrawn = std::ranges::any_of(d.items(), [](const ir::Diagnostic& i) { return i.code->code == std::string_view("LAMP_SHADOWS_NOT_DRAWN"); });
  write(out / "frames.json", "{\n  \"format\": \"palladion.raw-frames/0\",\n  \"layout\": \"rgba8\",\n  \"width\": " +
                                 std::to_string(maker.width) + ",\n  \"height\": " + std::to_string(maker.height) +
                                 ",\n  \"preset_key\": \"" + maker.preset_key.hex() + "\",\n  \"render_epoch\": \"" +
                                 maker.render_epoch.hex() + "\",\n  \"renderer\": \"" + name(by) + "\",\n  \"device\": " + json_escape(maker.device) +
                                 (undrawn ? ",\n  \"undrawn\": [\"LAMP_SHADOWS_NOT_DRAWN\"]" : "") + ",\n  \"frames\": [\n" + manifest + "\n  ]\n}\n");
  const auto oc = outcome(fbb, true, d);
  const auto ep = fbb.CreateString(maker.render_epoch.hex());
  const auto pk = fbb.CreateString(maker.preset_key.hex());
  const auto dev = fbb.CreateString(maker.device);
  W::RenderReplyBuilder b(fbb);
  b.add_outcome(oc);
  b.add_job_seconds(seconds_since(job_start));
  b.add_frames(stats.frames);
  b.add_rendered(stats.rendered);
  b.add_reused(stats.reused);
  b.add_width(maker.width);
  b.add_height(maker.height);
  b.add_render_epoch(ep);
  b.add_preset_key(pk);
  b.add_device(dev);
  b.add_typeset_calls(typeset_calls_on_this_thread() - calls);
  b.add_backend_errors(path->errors());
  b.add_cached(stats.cached);
  b.add_cache_stored(stats.stored);
  b.add_cache_errors(stats.store_errors);
  return reply_of(fbb, b.Finish());
}

// ------------------------------------------------------------------ sheet

constexpr std::uint32_t kSheetCells = 1024, kSheetSide = 16384;
constexpr std::uint64_t kSheetPixels = std::uint64_t(1) << 26;  // 64 Mpx, 192 MiB of RGB

// Runs `f`; a JobError of it names the part's package first. No part: the request's one package. Of a part whose frames are
// made of two pictures the loop's refusal names the package itself.
template <class F>
auto naming(const W::SheetPart* part, F&& f) {
  if (!part || mixes(*part)) return f();
  try {
    return f();
  } catch (const LoopRefusal& e) {
    throw LoopRefusal(part->package()->str() + ": " + e.what());
  } catch (const JobError& e) {
    throw JobError(part->package()->str() + ": " + e.what());
  }
}

// What a sheet of parts is refused for before a package is opened. A field of one package's request is set where it
// differs from the schema's default.
void require_parts(const W::SheetRequest& r) {
  const char* set = r.package() && r.package()->size()             ? "package"
                    : r.package_hash() && r.package_hash()->size() ? "package_hash"
                    : r.cells() != 12                              ? "cells"
                    : r.frames() && r.frames()->size()             ? "frames"
                    : r.first_frame() != 0                         ? "first_frame"
                    : r.last_frame() != -1                         ? "last_frame"
                                                                   : nullptr;
  if (set) throw JobError(std::string("a sheet's request with parts sets ") + set + " too, which is one package's");
  for (std::uint32_t k = 0; k < r.parts()->size(); ++k) {
    const W::SheetPart& p = *r.parts()->Get(k);
    const std::string which = "part " + std::to_string(k + 1) + " of the sheet";
    if (mixes(p)) {
      if ((p.package() && p.package()->size()) || (p.frames() && p.frames()->size()))
        throw JobError(which + " has frames made of two pictures, and frames of one package");
      check_mixed(which, frames_in(*p.mixed()), p.packages() ? p.packages()->size() : 0);
      if (p.labels() && p.labels()->size() != p.mixed()->size())
        throw JobError(which + " has " + std::to_string(p.labels()->size()) + " labels for " + std::to_string(p.mixed()->size()) + " frames");
      continue;
    }
    if (!p.package() || !p.package()->size()) throw JobError(which + " names no package");
    const std::uint32_t frames = p.frames() ? p.frames()->size() : 0;
    if (!frames) throw JobError(which + " (" + p.package()->str() + ") names no frames");
    if (p.labels() && p.labels()->size() != frames)
      throw JobError(which + " (" + p.package()->str() + ") has " + std::to_string(p.labels()->size()) + " labels for " +
                     std::to_string(frames) + " frames");
  }
}

// Where a sheet's cells lie, in pixels.
struct SheetGrid {
  std::uint32_t columns = 1, cell_w = 0, cell_h = 0, strip = 0, width = 0, height = 0;
  static constexpr std::uint32_t kGap = 4;

  SheetGrid(std::uint32_t cells, std::uint32_t columns_, std::uint32_t cell_w_, std::uint32_t strip_, const PictureMaker& maker)
      : columns(columns_), cell_w(cell_w_), strip(strip_) {
    // In 64 bits, and bounded before anything is allocated: the cell's height follows the output's
    // aspect, which a narrow portrait size makes as large as it likes.
    const std::uint32_t rows = (cells + columns - 1) / columns;
    const double tall = std::max(1.0, std::round(double(cell_w) * maker.height / std::max(1u, maker.width)));
    const std::uint64_t w = std::uint64_t(columns) * cell_w + (columns + 1) * kGap,
                        h = tall > kSheetSide ? ~std::uint64_t(0) : rows * (std::uint64_t(tall) + strip) + (rows + 1) * kGap;
    if (w > kSheetSide || h > kSheetSide || w * h > kSheetPixels)
      throw JobError("the sheet would be larger than " + std::to_string(kSheetSide) + " pixels a side or " +
                     std::to_string(kSheetPixels) + " pixels: ask for fewer or narrower cells");
    cell_h = std::uint32_t(tall), width = std::uint32_t(w), height = std::uint32_t(h);
  }
  std::uint32_t x(std::uint32_t cell) const { return kGap + cell % columns * (cell_w + kGap); }
  std::uint32_t y(std::uint32_t cell) const { return kGap + cell / columns * (cell_h + strip + kGap); }
};

JobReply sheet_job(const JobRequest& q, std::optional<Painter> asked_for, bool after_the_loop) {
  const auto job_start = std::chrono::steady_clock::now();
  const W::SheetRequest& r = request<W::SheetRequest>(q);
  const std::uint64_t calls = typeset_calls_on_this_thread();
  ir::Diagnostics d;
  flatbuffers::FlatBufferBuilder fbb;
  const auto* parts = r.parts() && r.parts()->size() ? r.parts() : nullptr;
  if (parts) require_parts(r);
  // The package open now, or those of a part's mixed frames, and what draws it: one is closed before the next is opened.
  Packages open_now;
  std::unique_ptr<PicturePath> path;
  const auto open = [&](const W::SheetPart* part) {
    path.reset();
    open_now.clear();
    if (part && mixes(*part)) {
      open_now = open_mixed(q, "the sheet", part->packages(), frames_in(*part->mixed()), r.settings(), d);
      return !open_now.empty();
    }
    std::unique_ptr<dl::PackageFrames> pkg = part ? open_named(q, part->package(), part->package_hash(), d) : open_package(q, r, d);
    if (!pkg) return false;
    naming(part, [&] { require_frames(*pkg, "sheet"); });
    open_now.push_back(std::move(pkg));
    return true;
  };
  const auto refused = [&] {
    const auto oc = outcome(fbb, false, d);
    W::SheetReplyBuilder b(fbb);
    b.add_outcome(oc);
    b.add_job_seconds(seconds_since(job_start));
    return reply_of(fbb, b.Finish());
  };
  if (!open(parts ? parts->Get(0) : nullptr)) return refused();
  const fs::path out = resolve(q, r.out(), "sheet");

  const bool named = r.frames() && r.frames()->size();
  std::int64_t first = 0, last = open_now[0]->frame_count() - 1;  // of the even cells
  std::uint64_t asked = 0;
  // The cells that stay empty before a part that begins a row.
  const auto to_row = [across = std::uint64_t(std::max(1u, r.columns()))](const W::SheetPart& p, std::uint64_t at) {
    return p.new_row() ? (across - at % across) % across : 0;
  };
  if (parts) {
    for (const W::SheetPart* p : *parts) asked += to_row(*p, asked) + (mixes(*p) ? p->mixed()->size() : p->frames()->size());
  } else {
    const bool ranged = !named && (r.first_frame() != 0 || r.last_frame() != -1);
    if (ranged) first = r.first_frame();
    if (ranged && r.last_frame() != -1) last = r.last_frame();
    if (first < 0 || last < first || last >= open_now[0]->frame_count())
      throw JobError("frames " + std::to_string(first) + " to " + std::to_string(last) + " are not a run of the scene's " +
                     std::to_string(open_now[0]->frame_count()) + " frames");
    const std::uint32_t even = std::max(1u, r.cells());
    asked = named ? r.frames()->size() : ranged ? std::uint64_t(std::min<std::int64_t>(even, last - first + 1)) : even;
  }
  const std::uint32_t cw = std::max(8u, r.cell_width());
  if (asked > kSheetCells || cw > kSheetSide)
    throw JobError("a sheet takes at most " + std::to_string(kSheetCells) + " cells of at most " +
                   std::to_string(kSheetSide) + " pixels wide; the request asks for " + std::to_string(asked) +
                   " of " + std::to_string(r.cell_width()));
  const std::uint32_t cells = std::uint32_t(asked), columns = std::max(1u, std::min(r.columns(), cells));

  std::optional<SheetGrid> grid;
  std::vector<std::uint8_t> sheet;
  std::vector<std::int64_t> frames;  // each cell's, of the packages so far
  std::uint32_t empty = 0;           // cells before those of the part at hand
  std::string cells_json;
  std::uint64_t rendered = 0, cached = 0;
  std::uint32_t errors = 0;  // of the packages closed
  Painter by = Painter::Loop;  // the open package's
  std::set<std::string_view> painters;
  for (std::uint32_t k = 0; k < (parts ? parts->size() : 1); ++k) {
    const W::SheetPart* part = parts ? parts->Get(k) : nullptr;
    if (k) {
      errors += path->errors();
      if (!open(part)) return refused();
    }
    const dl::PackageFrames& pkg = *open_now[0];
    PictureAsk ask{q, "sheet", pkg, r.settings()};
    if (part && mixes(*part)) ask.mixed = frames_in(*part->mixed()), ask.packages = open_now, ask.files = files_of(q, *part->packages());
    else ask.files = {resolve(q, part ? part->package() : r.package(), "package")};
    // Each cell's frame, or the first picture's of one that is made of two, and the path's name for it.
    std::vector<std::int64_t> shown, by_path;
    for (const W::MixedFrame& m : ask.mixed) by_path.push_back(std::int64_t(shown.size())), shown.push_back(m.frame());
    if (!ask.mixed.empty()) by = Painter::Loop;
    else
      by_path = shown = naming(part, [&] {
        std::vector<std::int64_t> f = part    ? frames_of(part->frames(), pkg)
                                      : named ? frames_of(r.frames(), pkg)
                                              : spread(last - first + 1, cells, first);
        if (after_the_loop) keep_shadows(q, pkg);
        by = asked_for.value_or(usual_painter(q, pkg, r.settings()));
        require_drawable(r.settings(), pkg, by == Painter::Loop);
        return f;
      });
    painters.insert(name(by));
    path = pictures(by, ask);
    if (!grid) grid.emplace(cells, columns, cw, r.captions() ? caption_height() : 0, path->maker());
    naming(part, [&] { path->ready(d); });  // only a sheet that can be made takes (or evicts) a renderer
    for (const auto& p : open_now) tell_shadows(q, known_facts(*p), by == Painter::Loop, d);
    if (sheet.empty()) sheet.assign(std::size_t(grid->width) * grid->height * 3, 48);

    const auto package = [&](std::size_t i) { return ask.mixed.empty() ? 0 : ask.mixed[i].package(); };
    const auto seconds = [&](std::size_t i) {
      return eval::FrameGrid::seconds(open_now[package(i)]->evaluator().grid().frame_start(shown[i]));
    };
    const auto* labels = part ? part->labels() : nullptr;
    if (part) empty += std::uint32_t(to_row(*part, frames.size() + empty));
    const std::uint32_t before = std::uint32_t(frames.size()) + empty;
    std::uint32_t index = 0;
    const auto deliver = [&](const Picture& f) {
      const std::uint32_t cell = before + index;
      const Pixels p = f.pixels();
      constexpr std::uint32_t kBands = 8;
      path->threads().parallel_for(kBands, [&](int i, int) {
        box_filter(p.rgba8, p.width, p.height, cw, grid->cell_h, sheet, grid->width, grid->x(cell), grid->y(cell),
                   grid->cell_h * i / kBands, grid->cell_h * (i + 1) / kBands);
      });
      if (grid->strip)
        draw_caption(labels ? labels->Get(index)->str()
                            : caption_text(r.first_cell() + cell - empty, shown[index], seconds(index)),
                     sheet, grid->width, grid->x(cell), grid->y(cell) + grid->cell_h, cw);
      ++index;
    };
    const dl::RenderStats stats = naming(part, [&] { return path->draw(by_path, {.cache = r.cache()}, deliver, d); });
    rendered += stats.rendered, cached += stats.cached;
    for (std::uint32_t i = 0; i < shown.size(); ++i) {
      char t[64];
      std::snprintf(t, sizeof t, "%.4f", seconds(i));
      cells_json += (before + i ? ",\n" : "") + ("    {\"cell\": " + std::to_string(before + i)) + ", \"frame\": " +
                    std::to_string(shown[i]) + ", \"seconds\": " + t;
      if (part) cells_json += ", \"package\": " + json_escape((ask.mixed.empty() ? part->package() : part->packages()->Get(package(i))->path())->string_view());
      if (labels) cells_json += ", \"label\": " + json_escape(labels->Get(i)->string_view());
      cells_json += "}";
    }
    frames.insert(frames.end(), shown.begin(), shown.end());
  }
  // The old sidecar names the old image's frames: it goes before the image is replaced, and the
  // new one is written after it.
  const fs::path sidecar(out.string() + ".json");
  {
    std::error_code ec;
    fs::remove(sidecar, ec);
    if (ec) throw JobError("removing the old " + sidecar.string() + ": " + ec.message());
  }
  write(out, encode_png(sheet, grid->width, grid->height, 3, &path->threads()));
  write(sidecar, "{\n  \"format\": \"palladion.sheet/0\",\n  \"columns\": " + std::to_string(columns) +
                     ",\n  \"cells\": [\n" + cells_json + "\n  ]\n}\n");
  const auto oc = outcome(fbb, true, d);
  const auto o = fbb.CreateString(out.string());
  const auto fv = fbb.CreateVector(frames);
  const auto painter = fbb.CreateString(painters.size() > 1 ? "both" : name(by));
  W::SheetReplyBuilder b(fbb);
  b.add_outcome(oc);
  b.add_renderer(painter);
  b.add_job_seconds(seconds_since(job_start));
  b.add_out(o);
  b.add_frames(fv);
  b.add_typeset_calls(typeset_calls_on_this_thread() - calls);
  b.add_backend_errors(errors + path->errors());
  b.add_rendered(rendered);
  b.add_cached(cached);
  return reply_of(fbb, b.Finish());
}

// ------------------------------------------------------------------ encode

// A name beside `out` for the stream while it is written, keeping `out`'s extension (ffmpeg
// takes the container from it), never one another writer holds.
fs::path temporary_beside(const fs::path& out) {
  std::random_device rd;
  char b[20];
  std::snprintf(b, sizeof b, "%08x%08x", rd(), rd());
  return out.parent_path() / ("." + out.stem().string() + "." + b + ".tmp" + out.extension().string());
}

JobReply encode_job(const JobRequest& q) {
  const auto job_start = std::chrono::steady_clock::now();
  const W::EncodeRequest& r = request<W::EncodeRequest>(q);
  const std::uint64_t calls = typeset_calls_on_this_thread();
  ir::Diagnostics d;
  flatbuffers::FlatBufferBuilder fbb;
  std::unique_ptr<dl::PackageFrames> pkg = open_package(q, r, d);
  if (!pkg) {
    const auto oc = outcome(fbb, false, d);
    W::EncodeReplyBuilder b(fbb);
    b.add_outcome(oc);
    b.add_job_seconds(seconds_since(job_start));
    return reply_of(fbb, b.Finish());
  }
  require_frames(*pkg, "encode");
  const fs::path out = resolve(q, r.out(), "output file");
  const std::string sink_kind = r.sink() && r.sink()->size() ? r.sink()->str() : "hardware";
  if (sink_kind != "hardware" && sink_kind != "readback" && sink_kind != "nv12")
    throw JobError("encode: sink " + sink_kind + " is not \"hardware\", \"readback\" or \"nv12\"");
  require_drawable(r.settings(), *pkg);
  Gpu& g = gpu();
  const std::lock_guard alone(g.use);
  const std::uint32_t errors = backend_errors(g);
  dl::RenderDelegate& delegate = delegate_for(g, resolve_preset(g, r.settings()), d);
  const media::VideoFormat format = video_format(*pkg, *delegate.preset().table.settings, "encode");
  const std::vector<std::int64_t> frames = frames_of(r.frames(), *pkg);
  const ir::Hash epoch = dl::render_epoch(build_id(q), g.device->caps());
  const std::optional<dl::FrameCache> cache = cache_of(q, r.cache(), epoch);

  std::error_code ec;
  fs::create_directories(out.parent_path(), ec);
  const fs::path tmp = temporary_beside(out);
  // The temporary goes on every exit but the publishing rename (which disarms this), however the
  // job leaves: declared before the sink and the NV12 stream, it is removed after both are gone.
  struct RemoveTemporary {
    const fs::path& path;
    bool armed = true;
    ~RemoveTemporary() {
      std::error_code e;
      if (armed) fs::remove(path, e);
    }
  } remove_tmp{tmp};
  std::string error;
  std::unique_ptr<media::FrameSink> sink;
  std::unique_ptr<std::ofstream> nv12;
  if (sink_kind == "hardware") {
    media::HardwareSinkOptions o;
    o.format = format;
    o.output = tmp.string();
    sink = media::createHardwareSink(*g.device, o, &error);
  } else if (sink_kind == "readback") {
    media::ReadbackSinkOptions o;
    o.format = format;
    o.output = tmp.string();
    o.layout = media::FrameLayout::Rgba8;
    sink = media::createReadbackSink(*g.device, o, &error);
  } else {
    // The GPU conversion's NV12 itself, frames concatenated: the sources decode-and-compare
    // judges a decoded stream against (FD15).
    nv12 = std::make_unique<std::ofstream>(tmp, std::ios::binary | std::ios::trunc);
    if (!*nv12) throw JobError("encode: cannot write " + tmp.string());
    media::RawSinkOptions o;
    o.format = format;
    o.layout = media::FrameLayout::Nv12;
    o.deliver = [&nv12](std::uint64_t, std::span<const std::uint8_t> bytes) {
      nv12->write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    };
    sink = media::createRawSink(*g.device, o, &error);
  }
  if (sink && detail::encode_sink_wrapper()) sink = detail::encode_sink_wrapper()(std::move(sink));
  if (!sink) throw JobError("encode: no " + sink_kind + " sink on this device: " + error);

  SinkFeed feed(g, format, [&tmp] {
    std::error_code e;
    fs::remove(tmp, e);
  });
  const std::uint64_t cpu_bytes = media::frameBytesReadOnCpu();
  const std::uint64_t host_barriers = g.device->syncCounters().hostBarriers;
  std::string listing;
  dl::RenderStats stats;
  dl::RenderOptions opts = render_options(g, errors, epoch, cache);
  opts.cache_write = r.cache_write();  // reads whenever the cache is on; writes only on request
  std::uint64_t readbacks = 0;
  try {
    stats = dl::render_frames(delegate, *pkg, frames, [&](const dl::FrameResult& f) {
      feed.feed(*sink, f, "encode");
      if (f.source == dl::FrameSource::Rendered && opts.cache && opts.cache_write) ++readbacks;  // read for its entry
      if (!listing.empty()) listing += ",\n";
      listing += "    {\"frame\": " + std::to_string(f.frame) + ", \"render_key\": \"" + f.render_key.hex() +
                 "\", \"source\": \"" + source_name(f.source, f.repeats) + "\"}";
    }, opts);
  } catch (const render::frame::Refused& e) {
    sink.reset();
    feed.release();
    drop_renderers_on_backend_errors(g, errors);
    throw JobError(std::string("the renderer refused a frame: ") + e.what());
  } catch (const std::runtime_error& e) {
    sink.reset();
    feed.release();
    drop_renderers_on_backend_errors(g, errors);
    throw JobError(e.what());
  }
  bool finished = sink->finish();
  const media::SinkStats ss = sink->stats();
  std::string sink_error = sink->error();
  sink.reset();
  feed.release();
  if (nv12) {
    nv12->close();
    if (!*nv12) finished = false, sink_error = "writing " + tmp.string() + " failed";
  }
  if (!finished) {
    // A final drain that failed on the GPU leaves the renderers as any backend error does.
    if (drop_renderers_on_backend_errors(g, errors))
      throw JobError("encode: the " + sink_kind + " sink failed (" + sink_error + ") and the GPU backend reported " +
                     std::to_string(backend_errors(g) - errors) +
                     " error(s) during this job (see palladiond's log); nothing was published");
    throw JobError("encode: the " + sink_kind + " sink failed: " + sink_error);
  }
  refuse_on_backend_errors(g, errors, "encode");
  report_store_errors(stats, d);
  tell_shadows(q, known_facts(*pkg), false, d);
  report_loose(*pkg, stats.loose, d);
  // The old sidecar describes the old stream: it goes first, the stream takes its name, and the
  // new sidecar is written last, so a sidecar never describes another stream.
  const fs::path sidecar(out.string() + ".json");
  fs::remove(sidecar, ec);
  if (ec) {
    throw JobError("encode: removing the old " + sidecar.string() + ": " + ec.message());
  }
  fs::rename(tmp, out, ec);
  if (ec) throw JobError("encode: renaming the stream to " + out.string() + ": " + ec.message());
  remove_tmp.armed = false;
  write(sidecar,
        "{\n  \"format\": \"palladion.encode/0\",\n  \"sink\": \"" + sink_kind + "\",\n  \"width\": " +
            std::to_string(format.width) + ",\n  \"height\": " + std::to_string(format.height) + ",\n  \"rate\": \"" +
            format.rate.str() + "\",\n  \"preset_key\": \"" + delegate.preset().key.hex() +
            "\",\n  \"render_epoch\": \"" + epoch.hex() + "\",\n  \"frames\": [\n" + listing + "\n  ]\n}\n");
  const auto oc = outcome(fbb, true, d);
  const auto o = fbb.CreateString(out.string());
  const auto sk = fbb.CreateString(sink_kind);
  const auto ep = fbb.CreateString(epoch.hex());
  const auto pk = fbb.CreateString(delegate.preset().key.hex());
  const auto dev = fbb.CreateString(device_name(*g.device));
  W::EncodeReplyBuilder b(fbb);
  b.add_outcome(oc);
  b.add_job_seconds(seconds_since(job_start));
  b.add_out(o);
  b.add_sink(sk);
  b.add_frames(stats.frames);
  b.add_rendered(stats.rendered);
  b.add_reused(stats.reused);
  b.add_cached(stats.cached);
  b.add_width(format.width);
  b.add_height(format.height);
  b.add_rate_num(format.rate.num);
  b.add_rate_den(format.rate.den);
  b.add_bitstream_bytes(ss.bitstreamBytes);
  b.add_sink_cpu_frame_bytes(ss.cpuFrameBytes);
  b.add_frame_bytes_read_on_cpu(media::frameBytesReadOnCpu() - cpu_bytes);
  b.add_host_barriers(g.device->syncCounters().hostBarriers - host_barriers);
  b.add_readbacks(readbacks);
  b.add_cache_readback_bytes(stats.readback_bytes);
  b.add_render_epoch(ep);
  b.add_preset_key(pk);
  b.add_device(dev);
  b.add_typeset_calls(typeset_calls_on_this_thread() - calls);
  b.add_backend_errors(backend_errors(g) - errors);
  return reply_of(fbb, b.Finish());
}

// ------------------------------------------------------------------ frame

JobReply frame_job(const JobRequest& q, std::optional<Painter> asked_for, bool after_the_loop) {
  const auto job_start = std::chrono::steady_clock::now();
  Laps laps;
  const W::FrameRequest& r = request<W::FrameRequest>(q);
  const std::uint64_t calls = typeset_calls_on_this_thread();
  ir::Diagnostics d;
  flatbuffers::FlatBufferBuilder fbb;
  Packages packages;  // one, or those of a frame that is made of two pictures
  if (mixes(r)) packages = open_mixed(q, "frame", r.packages(), {r.mixed(), 1}, r.settings(), d);
  else if (std::unique_ptr<dl::PackageFrames> pkg = open_package(q, r, d)) packages.push_back(std::move(pkg));
  // The index resolved as keys resolves a descriptor's (eval::frame_of), so the two agree; a
  // frameless scene is refused there too, naming the index and the count.
  if (packages.empty() || (!mixes(r) && !eval::frame_of(*packages[0]->container().package(), r.frame(), d))) {
    const auto oc = outcome(fbb, false, d);
    W::FrameReplyBuilder b(fbb);
    b.add_outcome(oc);
    b.add_job_seconds(seconds_since(job_start));
    return reply_of(fbb, b.Finish());
  }
  const std::int64_t shown = mixes(r) ? r.mixed()->frame() : r.frame();
  const fs::path out = resolve(q, r.out(), "PNG");
  if (after_the_loop) keep_shadows(q, *packages[0]);
  const Painter by = mixes(r) ? Painter::Loop : asked_for.value_or(usual_painter(q, *packages[0], r.settings()));
  if (!mixes(r)) require_drawable(r.settings(), *packages[0], by == Painter::Loop);
  laps("package");
  PictureAsk ask{.q = q, .job = "frame", .package = *packages[0], .settings = r.settings(), .laps = &laps};
  if (mixes(r)) ask.mixed = {r.mixed(), 1}, ask.packages = packages, ask.files = files_of(q, *r.packages());
  else ask.files = {resolve(q, r.package(), "package")};
  const std::unique_ptr<PicturePath> path = pictures(by, ask);
  const PictureMaker& maker = path->maker();
  path->ready(d);
  std::vector<std::uint8_t> png;
  ir::Hash frame_key, render_key;
  std::string source;
  bool tier1 = false;
  const std::int64_t frames[] = {mixes(r) ? 0 : r.frame()};
  std::function<void()> later;
  path->draw(frames, {.cache = r.cache(), .later = &later}, [&](const Picture& f) {
    const Pixels px = f.pixels();
    laps("picture");
    png = encode_png(px.rgba8, px.width, px.height, 4, &path->threads());
    laps("PNG");
    frame_key = f.frame_key;
    render_key = f.render_key;
    source = source_name(f.source, f.repeats);
    tier1 = f.has_3d;
  }, d);
  write(out, png);
  laps("file");
  std::fprintf(stderr, "palladiond: frame %lld in %.1f ms: %s\n", static_cast<long long>(shown), 1e3 * seconds_since(job_start),
               laps.text().c_str());
  for (const auto& p : packages) tell_shadows(q, known_facts(*p), by == Painter::Loop, d);
  const auto oc = outcome(fbb, true, d);
  const auto o = fbb.CreateString(out.string());
  const auto fk = fbb.CreateString(frame_key.hex());
  const auto rk = fbb.CreateString(render_key.hex());
  const auto ep = fbb.CreateString(maker.render_epoch.hex());
  const auto pk = fbb.CreateString(maker.preset_key.hex());
  const auto src = fbb.CreateString(source), painter = fbb.CreateString(name(by));
  W::FrameReplyBuilder b(fbb);
  b.add_outcome(oc);
  b.add_job_seconds(seconds_since(job_start));
  b.add_out(o);
  b.add_frame(shown);
  b.add_frame_key(fk);
  b.add_render_key(rk);
  b.add_render_epoch(ep);
  b.add_preset_key(pk);
  b.add_source(src);
  b.add_tier1(tier1);
  b.add_width(maker.width);
  b.add_height(maker.height);
  b.add_typeset_calls(typeset_calls_on_this_thread() - calls);
  b.add_backend_errors(path->errors());
  b.add_renderer(painter);
  JobReply reply = reply_of(fbb, b.Finish());
  reply.after = std::move(later);
  return reply;
}

// ------------------------------------------------------------------ keys

JobReply keys_job(const JobRequest& q) {
  const W::KeysRequest& r = request<W::KeysRequest>(q);
  ir::Diagnostics d;
  flatbuffers::FlatBufferBuilder fbb;
  std::unique_ptr<dl::PackageFrames> pkg = open_package(q, r, d);
  if (!pkg) {
    const auto oc = outcome(fbb, false, d);
    W::KeysReplyBuilder b(fbb);
    b.add_outcome(oc);
    return reply_of(fbb, b.Finish());
  }
  // Descriptors are resolved before the device is opened: one that names no frame costs nothing.
  const std::optional<std::vector<std::int64_t>> resolved = resolve_descriptors(r.frames(), *pkg, d);
  if (!resolved) {
    const auto oc = outcome(fbb, false, d);
    W::KeysReplyBuilder b(fbb);
    b.add_outcome(oc);
    return reply_of(fbb, b.Finish());
  }
  const std::vector<std::int64_t>& frames = *resolved;
  const Painter by = frames_painter(q, "keys", r.renderer(), *pkg);
  require_drawable(r.settings(), *pkg, by == Painter::Loop);
  // Keys draw nothing, so path->ready() is not asked.
  const std::unique_ptr<PicturePath> path = pictures(by, {q, "keys", *pkg, r.settings()});
  const PictureMaker& maker = path->maker();
  const std::optional<std::vector<ir::Hash>> keys = path->keys(frames, d);
  if (!keys) {
    const auto oc = outcome(fbb, false, d);
    W::KeysReplyBuilder b(fbb);
    b.add_outcome(oc);
    return reply_of(fbb, b.Finish());
  }
  std::vector<std::string> fk, rk;
  std::vector<flatbuffers::Offset<W::ClipKeys>> within;
  for (std::size_t k = 0; k < frames.size(); ++k) {
    fk.push_back((*keys)[k].hex());
    rk.push_back(ir::render_key((*keys)[k], maker.preset_key, maker.render_epoch).hex());
    std::vector<flatbuffers::Offset<flatbuffers::String>> clips;
    for (std::string_view clip : eval::clips_within(*pkg->container().package(), frames[k]))
      clips.push_back(fbb.CreateString(clip.data(), clip.size()));
    within.push_back(W::CreateClipKeys(fbb, fbb.CreateVector(clips)));
  }
  const auto oc = outcome(fbb, true, d);
  const auto ep = fbb.CreateString(maker.render_epoch.hex());
  const auto pk = fbb.CreateString(maker.preset_key.hex());
  const auto fv = fbb.CreateVector(frames);
  const auto fkv = fbb.CreateVectorOfStrings(fk);
  const auto rkv = fbb.CreateVectorOfStrings(rk);
  const auto wv = fbb.CreateVector(within);
  W::KeysReplyBuilder b(fbb);
  b.add_outcome(oc);
  b.add_render_epoch(ep);
  b.add_preset_key(pk);
  b.add_frames(fv);
  b.add_frame_keys(fkv);
  b.add_render_keys(rkv);
  b.add_within(wv);
  return reply_of(fbb, b.Finish());
}

// ------------------------------------------------------------------ lint and dump

JobReply lint_job(const JobRequest& q) {
  const auto job_start = std::chrono::steady_clock::now();
  const W::LintRequest& r = request<W::LintRequest>(q);
  ir::Diagnostics d;
  flatbuffers::FlatBufferBuilder fbb;
  std::unique_ptr<dl::PackageFrames> pkg = open_package(q, r, d);
  if (pkg) lint::lint(pkg->container(), pkg->evaluator(), d);
  std::uint32_t errors = 0, warnings = 0;
  for (const ir::Diagnostic& x : d.items()) (x.severity() == ir::Severity::Error ? errors : warnings) += 1;
  const auto oc = outcome(fbb, pkg && errors == 0, d);
  W::LintReplyBuilder b(fbb);
  b.add_outcome(oc);
  b.add_job_seconds(seconds_since(job_start));
  b.add_errors(errors);
  b.add_warnings(warnings);
  return reply_of(fbb, b.Finish());
}

JobReply storyboard_job(const JobRequest& q) {
  const auto job_start = std::chrono::steady_clock::now();
  const W::StoryboardRequest& r = request<W::StoryboardRequest>(q);
  ir::Diagnostics d;
  flatbuffers::FlatBufferBuilder fbb;
  std::unique_ptr<dl::PackageFrames> pkg = open_package(q, r, d);
  fs::path out;
  lint::Storyboard board;
  if (pkg) {
    require_frames(*pkg, "storyboard");
    out = resolve(q, r.out(), "storyboard");
    if (!(r.every() >= 0 && std::isfinite(r.every()))) throw std::invalid_argument("storyboard: `every` is not a number of seconds");
    board = lint::storyboard(pkg->container(), pkg->evaluator(), r.every());
    write_in_order(q, out, bytes_of(board.markdown));
  }
  const auto oc = outcome(fbb, pkg != nullptr, d);
  const auto o = fbb.CreateString(out.string());
  const auto fv = fbb.CreateVector(board.frames);
  W::StoryboardReplyBuilder b(fbb);
  b.add_outcome(oc);
  b.add_out(o);
  b.add_frames(fv);
  b.add_page(lint::kStoryboardPage);
  b.add_job_seconds(seconds_since(job_start));
  return reply_of(fbb, b.Finish());
}

JobReply motion_job(const JobRequest& q) {
  const auto job_start = std::chrono::steady_clock::now();
  const W::MotionRequest& r = request<W::MotionRequest>(q);
  ir::Diagnostics d;
  flatbuffers::FlatBufferBuilder fbb;
  std::unique_ptr<dl::PackageFrames> pkg = open_package(q, r, d);
  lint::Motion motion;
  if (pkg) {
    require_frames(*pkg, "motion");
    const std::int64_t frames = pkg->frame_count(), last = r.last_frame() == -1 ? frames - 1 : r.last_frame();
    if (r.first_frame() < 0 || last < r.first_frame() || last >= frames)
      throw JobError("frames " + std::to_string(r.first_frame()) + " to " + std::to_string(last) + " are not a run of the scene's " +
                     std::to_string(frames) + " frames");
    motion = lint::motion(*pkg->container().package()->composition(), pkg->evaluator(), r.first_frame(), last);
  }
  std::vector<std::int64_t> frames;
  std::vector<float> picture, part;
  std::vector<std::int32_t> which;
  for (const lint::Motion::Step& s : motion.steps)
    frames.push_back(s.frame), picture.push_back(s.picture), part.push_back(s.part), which.push_back(s.which);
  std::vector<flatbuffers::Offset<W::MotionPart>> parts;
  for (const lint::Motion::Part& p : motion.parts) parts.push_back(W::CreateMotionPartDirect(fbb, p.name.c_str(), p.where.c_str()));
  const auto oc = outcome(fbb, pkg != nullptr, d);
  return reply_of(fbb, W::CreateMotionReplyDirect(fbb, oc, &frames, &picture, &part, &which, &parts, seconds_since(job_start)));
}

JobReply dump_job(const JobRequest& q) {
  const auto job_start = std::chrono::steady_clock::now();
  const W::DumpRequest& r = request<W::DumpRequest>(q);
  ir::Diagnostics d;
  flatbuffers::FlatBufferBuilder fbb;
  std::unique_ptr<dl::PackageFrames> pkg = open_package(q, r, d);
  if (!pkg) {
    const auto oc = outcome(fbb, false, d);
    W::DumpReplyBuilder b(fbb);
    b.add_outcome(oc);
    b.add_job_seconds(seconds_since(job_start));
    return reply_of(fbb, b.Finish());
  }
  require_frames(*pkg, "dump");
  const fs::path out = resolve(q, r.out(), "dump");
  const std::vector<std::int64_t> frames =
      r.frames() && r.frames()->size() ? frames_of(r.frames(), *pkg) : spread(pkg->frame_count(), 12);
  write_in_order(q, out, bytes_of(lint::layout_dump(pkg->container(), pkg->evaluator(), frames)));
  const auto oc = outcome(fbb, true, d);
  const auto o = fbb.CreateString(out.string());
  const auto fv = fbb.CreateVector(frames);
  W::DumpReplyBuilder b(fbb);
  b.add_outcome(oc);
  b.add_job_seconds(seconds_since(job_start));
  b.add_out(o);
  b.add_frames(fv);
  return reply_of(fbb, b.Finish());
}

// ------------------------------------------------------------------ pick

JobReply pick_job(const JobRequest& q, std::optional<Painter> asked_for, bool) {
  const W::PickRequest& r = request<W::PickRequest>(q);
  const std::uint64_t calls = typeset_calls_on_this_thread();
  ir::Diagnostics d;
  flatbuffers::FlatBufferBuilder fbb;
  std::unique_ptr<dl::PackageFrames> pkg = open_package(q, r, d);
  if (!pkg) {
    const auto oc = outcome(fbb, false, d);
    W::PickReplyBuilder b(fbb);
    b.add_outcome(oc);
    return reply_of(fbb, b.Finish());
  }
  require_frames(*pkg, "pick");
  if (r.frame() < 0 || r.frame() >= pkg->frame_count())
    throw JobError("frame " + std::to_string(r.frame()) + " is not a frame of the package (0 to " +
                   std::to_string(pkg->frame_count() - 1) + ")");
  if (!r.points() || r.points()->size() % 2) throw JobError("pick takes points as x, y pairs");
  const Painter by = asked_for.value_or(usual_painter(q, *pkg, r.settings()));
  require_drawable(r.settings(), *pkg, by == Painter::Loop);
  // Whatever blur is asked for: what drew a pixel is of one instant, the frame's opening, where no step of a blur stands.
  const std::unique_ptr<PicturePath> path = pictures(by, {.q = q, .job = "pick", .package = *pkg, .settings = r.settings(), .opening = true,
                                                          .files = {resolve(q, r.package(), "package")}});
  const std::uint32_t width = path->maker().width, height = path->maker().height;
  std::vector<std::uint64_t> pixels;
  pixels.reserve(r.points()->size() / 2);
  for (std::uint32_t k = 0; k < r.points()->size(); k += 2) {
    const std::uint32_t x = r.points()->Get(k), y = r.points()->Get(k + 1);
    if (x >= width || y >= height)
      throw JobError("point " + std::to_string(x) + "," + std::to_string(y) + " is outside the " +
                     std::to_string(width) + "x" + std::to_string(height) + " output");
    pixels.push_back(std::uint64_t(y) * width + x);
  }
  const std::vector<std::uint32_t> entity = path->pick(r.frame(), pixels, d);
  const S::ScenePackage& sp = *pkg->container().package();
  const auto* entities = sp.entities();
  const auto* nodes = sp.composition() ? sp.composition()->nodes() : nullptr;
  std::vector<flatbuffers::Offset<W::Picked>> picked;
  for (std::uint32_t k = 0; k + 1 < r.points()->size(); k += 2) {
    const std::uint32_t x = r.points()->Get(k), y = r.points()->Get(k + 1);
    const std::uint32_t e = entity[k / 2];
    flatbuffers::Offset<flatbuffers::String> id, type, key, file;
    std::int32_t node = -1, sub = -1;
    std::uint32_t line = 0;
    if (e != 0 && entities && e < entities->size()) {
      const S::Entity* en = entities->Get(e);
      node = std::int32_t(en->node());
      sub = en->sub_element();
      char hex[24];
      std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(en->node_id()));
      id = fbb.CreateString(hex);
      const S::Provenance* p = en->provenance();
      if (nodes && en->node() < nodes->size()) {
        const S::Node* n = nodes->Get(en->node());
        if (n->type_name()) type = fbb.CreateString(n->type_name()->str());
        if (n->key()) key = fbb.CreateString(n->key()->str());
        if (!p) p = n->provenance();
      }
      if (p) {
        if (p->file()) file = fbb.CreateString(p->file()->str());
        line = p->line();
      }
    }
    W::PickedBuilder b(fbb);
    b.add_x(x);
    b.add_y(y);
    b.add_entity(e);
    b.add_node(node);
    b.add_sub_element(sub);
    if (!id.IsNull()) b.add_node_id(id);
    if (!type.IsNull()) b.add_type(type);
    if (!key.IsNull()) b.add_key(key);
    if (!file.IsNull()) b.add_file(file);
    b.add_line(line);
    picked.push_back(b.Finish());
  }
  const auto oc = outcome(fbb, true, d);
  const auto v = fbb.CreateVector(picked);
  const auto who = fbb.CreateString(name(by));
  W::PickReplyBuilder b(fbb);
  b.add_outcome(oc);
  b.add_width(width);
  b.add_height(height);
  b.add_picked(v);
  b.add_renderer(who);
  b.add_typeset_calls(typeset_calls_on_this_thread() - calls);
  b.add_backend_errors(path->errors());
  return reply_of(fbb, b.Finish());
}

// ------------------------------------------------------------------ meter

JobReply meter_job(const JobRequest& q) {
  const auto job_start = std::chrono::steady_clock::now();
  const W::MeterRequest& r = request<W::MeterRequest>(q);
  ir::Diagnostics d;
  flatbuffers::FlatBufferBuilder fbb;
  std::unique_ptr<dl::PackageFrames> pkg = open_package(q, r, d);
  std::shared_ptr<const scene::FrameDescription> shown;
  if (pkg && !eval::frame_of(*pkg->container().package(), r.frame(), d)) pkg.reset();
  if (pkg) shown = render::source::Describer(opened_scene(*pkg)).describe(r.frame(), {}, d);
  if (!shown) {
    const auto oc = outcome(fbb, false, d);
    W::MeterReplyBuilder b(fbb);
    b.add_outcome(oc);
    b.add_job_seconds(seconds_since(job_start));
    return reply_of(fbb, b.Finish());
  }
  require_drawable(r.settings(), *pkg, true);
  const S::Composition& composition = *pkg->container().package()->composition();
  if (r.nodes())
    for (const std::uint32_t n : *r.nodes())
      if (n >= composition.nodes()->size()) throw JobError("meter: node " + std::to_string(n) + " is none of the package's");
  detail::Metering m;
  detail::Ends ends;
  const double stated = shown->finish ? std::log2(double(shown->finish->exposure)) : 0;
  std::uint32_t errors = 0;
  const bool drawn = !render::source::has_3d(*shown) && shown->world.empty() && !shown->finish;
  if (!drawn) {
    const std::unique_ptr<PicturePath> path =
        loop_pictures({.q = q, .job = "meter", .package = *pkg, .settings = r.settings(), .measured = true, .files = {resolve(q, r.package(), "package")}});
    path->ready(d);
    detail::MeterAsk ask;
    ask.width = path->maker().width, ask.height = path->maker().height;
    const eval::EvaluatedScene now = pkg->evaluator().evaluate(pkg->evaluator().grid().frame_start(r.frame()));
    detail::see_by(ask, r.nodes() ? std::span(r.nodes()->data(), r.nodes()->size()) : std::span<const std::uint32_t>(), composition,
                   pkg->evaluator(), now, *shown);
    const std::string look = r.settings() && r.settings()->look() ? std::string(ir::look_view_transform(r.settings()->look()->string_view())) : "";
    ends = detail::ends_of(ask.has_3d ? ir::shown_by(look, shown->view->look) : "");
    const std::int64_t frames[] = {r.frame()};
    path->draw(frames, {.cache = false}, [&](const Picture& f) {
      ask.numbers = f.pixels().rgba8;
      m = detail::meter(ask, ends);
    }, d);
    errors = path->errors();
  }
  const auto oc = outcome(fbb, true, d);
  W::MeterReplyBuilder b(fbb);
  b.add_outcome(oc);
  b.add_none(drawn ? W::Unmetered::Drawn : W::Unmetered(m.none));
  b.add_of(W::Metered(m.of));
  b.add_exposure(m.stops);
  b.add_stated(stated);
  b.add_light(m.light);
  b.add_share(m.share);
  b.add_nearest(m.nearest);
  b.add_farthest(m.farthest);
  b.add_above_white(m.above);
  b.add_below_black(m.below);
  b.add_white(ends.white);
  b.add_black(ends.black);
  b.add_backend_errors(errors);
  b.add_job_seconds(seconds_since(job_start));
  return reply_of(fbb, b.Finish());
}

// ------------------------------------------------------------------ blobs

JobReply blobs_job(const JobRequest& q) {
  const W::BlobsRequest& r = request<W::BlobsRequest>(q);
  ir::Diagnostics d;
  flatbuffers::FlatBufferBuilder fbb;
  std::optional<ir::Container> c;
  std::vector<std::uint8_t> bytes;
  {
    const fs::path path = resolve(q, r.package(), "package");
    std::string error;
    std::optional<std::vector<std::uint8_t>> read = ir::read_file(path, error);
    if (!read) throw JobError("cannot read the package " + path.string());
    bytes = std::move(*read);
    // Full: a built container whose package hash describes its IR, as the other readers require.
    c = ir::parse_container(bytes, ir::Verify::Full, d);
    if (c && !c->built()) {
      d.add(ir::code("PACKAGE_INVALID"), "a wire container, not a built package: build it first");
      c.reset();
    }
    // The build path's semantic checks (a blob with a digest, the table sorted), which
    // list_blobs relies on.
    if (c && (!ir::check_structure(*c->package(), d) || !same_package(r.package_hash(), c->package_hash, d))) c.reset();
  }
  std::vector<flatbuffers::Offset<W::BlobInfo>> infos;
  if (c) {
    for (const BlobEntry& e : list_blobs(*c->package(), q.roots.blobs)) {
      const auto id = fbb.CreateString(e.id);
      const auto role = fbb.CreateString(e.role);
      W::BlobInfoBuilder b(fbb);
      b.add_id(id);
      b.add_size(e.size);
      b.add_role(role);
      b.add_present(e.present);
      b.add_stored(e.stored);
      infos.push_back(b.Finish());
    }
  }
  const auto oc = outcome(fbb, c.has_value(), d);
  const auto store = fbb.CreateString(q.roots.blobs.string());
  const auto v = fbb.CreateVector(infos);
  W::BlobsReplyBuilder b(fbb);
  b.add_outcome(oc);
  b.add_store(store);
  b.add_blobs(v);
  return reply_of(fbb, b.Finish());
}

void register_k9_jobs(JobRegistry& registry) { register_jobs(registry); }

}  // namespace

// Lane::Processor is said of what opens no device; the rest need it. `keys` and `chunk_plan` draw nothing, but a render epoch
// holds what the device says of itself. What an author waits for is Lane::Picture; `render` and `encode` may be a whole
// video, so they take turns with the masters.
void register_jobs(JobRegistry& registry) {
  registry.add_flatbuffer<W::BuildRequest>("build", Replay::Yes, build_job, Lane::Processor);
  registry.pictures_beside(loop_beside);
  registry.beside_the_first_job(open_ahead);
  registry.add_flatbuffer<W::RenderRequest>("render", Replay::Yes, render_job, Calls::No, Patient::Yes);
  registry.add_flatbuffer<W::SheetRequest>("sheet", Replay::Yes, painted<W::SheetRequest, sheet_job>, Lane::Picture);
  registry.add_flatbuffer<W::KeysRequest>("keys", Replay::Yes, keys_job, Lane::Picture);
  registry.add_flatbuffer<W::LintRequest>("lint", Replay::Yes, lint_job, Lane::Processor);
  // No: a dump writes each node's provenance (file, line), which the package hash leaves out,
  // so the request's hash does not fix the bytes it writes (Y8's condition for Replay::Yes).
  registry.add_flatbuffer<W::DumpRequest>("dump", Replay::No, dump_job, Lane::Processor);
  registry.add_flatbuffer<W::StoryboardRequest>("storyboard", Replay::No, storyboard_job, Lane::Processor);  // as a dump
  registry.add_flatbuffer<W::MotionRequest>("motion", Replay::Yes, motion_job, Lane::Processor);
  registry.add_flatbuffer<W::BlobsRequest>("blobs", Replay::Yes, blobs_job, Lane::Processor);
  registry.add_flatbuffer<W::PickRequest>("pick", Replay::Yes, painted<W::PickRequest, pick_job>, Lane::Picture);
  registry.add_flatbuffer<W::MeterRequest>("meter", Replay::Yes, meter_job, Lane::Picture);
  // No: a hardware encoder's bytes are not fixed by the request.
  registry.add_flatbuffer<W::EncodeRequest>("encode", Replay::No, encode_job, Calls::No, Patient::Yes);
  detail::register_chunk_jobs(registry);
  registry.add_flatbuffer<W::FrameRequest>("frame", Replay::Yes, painted<W::FrameRequest, frame_job>, Lane::Picture);
}

PALLADION_DAEMON_JOBS(register_k9_jobs);

}  // namespace palladion::daemon::jobs
