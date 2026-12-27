// The render delegate (C1 FD6, gate K9.a): how a built package becomes frames, in two halves
// that FD6's purity rule keeps apart.
//
// - PackageFrames is the package side. It opens a .pldn, evaluates it with K1.d's
//   SceneEvaluator and hands out, per frame, the FrameSnapshot (root I3: a pure function of
//   the package, the time and the preset's shutter) and the bytes of every resource
//   that snapshot names by hash.
// - RenderDelegate is the render side. It reads exactly what FD6 lets a delegate read: the
//   snapshot, the resolved preset it was made with, resources and blobs by the hashes the
//   snapshot names, and the device. It has no package, timeline, frame index or clock, so a
//   frame's render key (keys.h) describes everything its pixels depend on. It wraps K6's
//   frame entry point (palladion/render/frame/frame.h), which renders 2D-only and Tier-1
//   frames alike (FD9: one composite).
//
// The Tier-1 half (K9.b) is the same path: a snapshot's Tier-1 section (lit draws of meshes and
// of ExprIR surfaces as kernel geometry, in-world cards, lights, the view) goes to the entry
// point as it is, and resources() serves what it names: the package's meshes and paths, and the
// ExprGraph kernels the evaluator derived. The preset fixes the rest: `tier1.transparency`
// (`abuf_px_cs`, or `tile` on Metal) and the expression evaluator (`tape` in `preview`, `kernel`
// in `master-1080p` and `master-4k`), both in its key.
//
// render_frames joins the two for a list of frames, with the delegate's frames in flight,
// and reuses a frame whose frame key equals the one rendered before it (FD6: a static
// interval is a run of equal frame keys, rendered once).
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/eval/loose_curves.h"
#include "palladion/eval/opened_package.h"
#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/keys.h"
#include "palladion/render/delegate/frame_cache.h"
#include "palladion/render/frame/frame.h"
#include "palladion/rhi/preset.h"
#include "palladion/rhi/rhi.h"

namespace palladion::render::delegate {

// ------------------------------------------------------------------ presets and epoch

/// The variants the renderer registers (K6's Tier-1 variants), from which built-in presets
/// take their preference lines.
const rhi::VariantRegistry& registry();

/// The largest side of a 2D texture `device` allocates: the backend's reported figure
/// (Vulkan's maxImageDimension2D, in the capability manifest), else the documented limit of
/// the device class the backend accepts.
std::uint32_t max_texture_dimension(const rhi::Caps& device);

/// A built-in preset (K2.c's builtinPreset: "preview", "master-1080p", "master-4k") resolved
/// for `device`, its output size replaced by `width` x `height` when both are non-zero (the
/// size enters the preset key), and its settings edited by `change`. Nothing, with the reason in
/// `error`, for an unknown name, an output side of 0 or above max_texture_dimension(device), or a
/// preset the device cannot resolve.
std::optional<rhi::ResolvedPreset> resolve_builtin(std::string_view name, const rhi::Caps& device,
                                                   std::uint32_t width = 0, std::uint32_t height = 0,
                                                   std::string* error = nullptr,
                                                   const std::function<void(schema::PresetSettingsT&)>& change = {});

/// The output size resolve_builtin gives preset `name` (the preset's own, or `width` x `height`
/// when both are non-zero), without a device; nothing for an unknown name. Whether a device can
/// allocate it is resolve_builtin's to say.
std::optional<std::array<std::uint32_t, 2>> builtin_output_size(std::string_view name, std::uint32_t width,
                                                                std::uint32_t height);

/// Whether an output of `width` x `height` pixels shows the frame `frame_size` (its width and
/// height in units) at the frame's own aspect, to within a pixel of rounding on each side
/// (#360: both renderers scale both axes by output width over frame width, so an output of
/// another aspect would show more or less than the frame). The reason, naming both aspects, in
/// `error` when not. A frame without a positive, finite size has no aspect to keep: true.
bool output_matches_frame(const std::array<double, 2>& frame_size, std::uint32_t width, std::uint32_t height,
                          std::string* error = nullptr);

/// The shader pack hash of FD6's render epoch. The shaders are compiled into the rendering
/// executable's image (tools/shaders' pld_shader_library emits them as C++), so the engine
/// build id already names their bytes; until a shader pack exists apart from the image this
/// is a fixed, domain-tagged value that says so.
ir::Hash shader_pack_hash();

ir::DeviceFingerprint fingerprint(const rhi::Caps& device);

/// FD6's render epoch for frames this process's delegate renders on `device`, where
/// `engine_build_id` is the image of the process that renders (palladiond's, or a tool's own);
/// its colour configuration is K6.b's frame::colour_configuration_hash().
ir::Hash render_epoch(const ir::Hash& engine_build_id, const rhi::Caps& device);

// ------------------------------------------------------------------ the package side

class PackageFrames {
 public:
  /// Opens a built package from its bytes, which it keeps. Adds PACKAGE_INVALID (or the
  /// evaluator's codes) and returns nothing on error.
  static std::unique_ptr<PackageFrames> open(std::vector<std::uint8_t> bytes, ir::Diagnostics& diagnostics);
  static std::unique_ptr<PackageFrames> open(const std::filesystem::path& path, ir::Diagnostics& diagnostics);
  /// The same of a package opened before.
  static std::unique_ptr<PackageFrames> open(std::shared_ptr<const eval::OpenedPackage> package,
                                             ir::Diagnostics& diagnostics);
  /// The package may be kept by others: what its evaluator holds for more frames goes with this.
  ~PackageFrames();
  PackageFrames(const PackageFrames&) = delete;
  PackageFrames& operator=(const PackageFrames&) = delete;

  const std::shared_ptr<const eval::OpenedPackage>& package() const { return package_; }
  const ir::Container& container() const { return package_->container(); }
  const eval::SceneEvaluator& evaluator() const { return *evaluator_; }
  /// The scene's frames, 0 to frame_count() - 1.
  std::int64_t frame_count() const;
  /// The 2D frame's width and height in units (Composition.frame_size); 0 x 0 when unset.
  std::array<double, 2> frame_size() const;

  /// The serialized FrameSnapshot of `frame` under `shutter` (SceneEvaluator::snapshot, `loose` too).
  std::optional<std::vector<std::uint8_t>> snapshot(std::int64_t frame, const eval::Shutter& shutter,
                                                    ir::Diagnostics& diagnostics,
                                                    eval::LooseCurves* loose = nullptr) const;
  /// Bytes by hash: a resource of the package or a kernel the evaluator derived. Empty for
  /// any other hash. Valid while this object lives.
  std::span<const std::uint8_t> resource(const ir::Hash& hash) const;
  frame::ResourceFn resources() const;

 private:
  PackageFrames() = default;
  std::shared_ptr<const eval::OpenedPackage> package_;
  const eval::SceneEvaluator* evaluator_ = nullptr;  // the package's
};

// ------------------------------------------------------------------ the render side

class RenderDelegate {
 public:
  RenderDelegate(rhi::Device& device, rhi::ResolvedPreset preset, frame::FrameOptions options = {});
  ~RenderDelegate();
  RenderDelegate(const RenderDelegate&) = delete;
  RenderDelegate& operator=(const RenderDelegate&) = delete;

  const rhi::ResolvedPreset& preset() const { return preset_; }
  rhi::Device& device() { return device_; }
  eval::Shutter shutter() const;
  std::uint32_t slots() const;
  tier0::ThreadPool& workers() { return renderer_->workers(); }  // frame.h

  /// FD6's whole input: the snapshot (root FrameSnapshot) and the resources it names.
  frame::Ticket submit(std::span<const std::uint8_t> snapshot, const frame::ResourceFn& resources,
                       bool entity = false);
  frame::FrameOutput finish(frame::Ticket ticket);
  frame::CpuFrame read(const frame::FrameOutput& output);
  std::vector<std::uint32_t> read_entities(const frame::FrameOutput& output, std::span<const std::uint64_t> pixels);
  /// frame::FrameRenderer's reads that do not wait for their copy (frame.h).
  std::optional<frame::PendingRead> read_async(const frame::FrameOutput& output, std::uint32_t buffers);
  bool read_completed(const frame::PendingRead& read);
  frame::ReadPixels map_read(const frame::PendingRead& read);
  void cancel_read(const frame::PendingRead& read);
  void wait_read_released(std::uint32_t buffers);
  void trim_reads();

 private:
  rhi::Device& device_;
  rhi::ResolvedPreset preset_;
  std::unique_ptr<frame::FrameRenderer> renderer_;
};

// ------------------------------------------------------------------ frames, in order

/// Where a delivered frame's pixels came from.
enum class FrameSource : std::uint8_t {
  Rendered,  // through the frame entry point
  Reused,    // its frame key equals the frame delivered before it: that frame's pixels
  Cached,    // its render key's entry in the frame cache (frame_cache.h)
};

class FrameResult {
 public:
  std::int64_t frame = 0;
  ir::Hash frame_key;
  ir::Hash render_key;  // H(frame key, preset key, RenderOptions::epoch)
  FrameSource source = FrameSource::Rendered;
  bool rendered = false;  // source == Rendered
  /// With RenderOptions::repeat, the earlier frame this one repeats (its frame key's first
  /// frame in this call), not adjacent to it; else -1. Such a frame has no output and no pixels
  /// of its own: the consumer uses what it kept of that frame.
  std::int64_t repeats = -1;
  /// The BLAKE3 of the pixels when it is known without hashing them (a cached frame's header).
  std::optional<ir::Hash> digest;
  /// The frame on the GPU, valid during the callback: the final target of the rendered frame
  /// this is or repeats (frame.h: read it with passes recorded after finish, on this thread, as
  /// K7's sinks do). Null when the pixels came from the cache, or repeat a cached frame.
  const frame::FrameOutput* output = nullptr;
  /// The frame's pixels (and entity ids with RenderOptions::entity). A frame on the GPU is read
  /// back on the first call, which blocks; a frame from the cache is already on the CPU.
  const frame::CpuFrame& pixels() const { return *fetch_(); }
  /// The same, to keep past the callback.
  std::shared_ptr<const frame::CpuFrame> shared_pixels() const { return fetch_(); }

  std::function<const std::shared_ptr<frame::CpuFrame>&()> fetch_;
};

struct RenderStats {
  std::uint64_t frames = 0;    // delivered
  std::uint64_t rendered = 0;  // through the frame entry point
  std::uint64_t reused = 0;    // a run of equal frame keys after its first frame
  std::uint64_t cached = 0;    // served from the frame cache
  std::uint64_t stored = 0;    // entries published to the frame cache
  std::uint64_t store_errors = 0;
  std::string store_error;     // the first store's failure
  std::uint64_t readback_bytes = 0;  // frame bytes read back off the GPU (FrameResult::pixels, entries)
  /// Copies for entries submitted without waiting (RenderOptions::cache_store_sync false; 0 on the
  /// synchronous route, and for a frame the consumer had read itself, whose pixels are reused).
  std::uint64_t cache_async_copies = 0;
  /// Times a copy could not be submitted because every read buffer was busy, so the producer
  /// waited for the oldest copy or for a writer to release a buffer (back-pressure).
  std::uint64_t cache_ring_waits = 0;
  EntryWriter::Counts cache_writes;  // where the cache's writes spent their time (the cost table)
  eval::LooseCurves loose;           // the curves the frames drew unresolved
  /// Drawn with all of their light (cpp/render/traced): by how many codes of 255 the picture that is furthest off is so, at all places but
  /// one in a thousand, and how many samples a pixel has in the mean of the picture that took most. 0: none was.
  float light_grain = 0, light_samples = 0;
};

struct RenderOptions {
  bool entity = false;  // also the entity-id buffer (FD5); never served from or written to the cache
  bool reuse = true;    // false: every frame not served from the cache is rendered
  /// With `reuse`: a frame whose frame key an earlier, non-adjacent frame of this call had is
  /// not rendered either, and is delivered with FrameResult::repeats (no output, no pixels).
  bool repeat = false;
  ir::Hash epoch;       // FD6's render epoch of this process's frames, for render keys
  /// The frame cache, or null: neither read nor written (--no-cache), with the same arithmetic.
  const FrameCache* cache = nullptr;
  bool cache_read = true;   // serve a frame whose entry verifies
  bool cache_write = true;  // write an entry for each frame rendered (which reads it back)
  unsigned cache_writers = 0;  // the writers' threads; 0: EntryWriter's default
  /// How a rendered frame's pixels reach the cache's writers. false (production): the copy is
  /// submitted and not waited for; the frame's entry is queued once its copy has completed, seen at
  /// the producer's next frame, and the writers read the pixels from the GPU read buffer (one of the
  /// writers' threads + 2; when all are busy, the producer waits for the oldest copy or a writer).
  /// true: the frame is read back on this thread (FrameResult::pixels: copy, wait, de-pad) before
  /// its entry is queued, the route before asynchronous stores, kept for interleaved timings. The
  /// entries' bytes, and which entries are published, are the same either way.
  bool cache_store_sync = false;
  /// Whether `frame`'s entry may be published, asked on this call's thread before the entry is
  /// queued and again when its turn to be published comes (EntryWriter): false at a frame ends the
  /// cache's writes for the rest of the call, and no entry from that frame on is published (the
  /// job's GPU reported an error). Entries published before stay: each was of a frame known good.
  std::function<bool(std::int64_t frame)> may_store;
};

/// Renders `frames` in the order given, keeping the delegate's frames in flight, and calls
/// `deliver` once per frame in that order. A frame whose render key has an entry in the cache
/// is not rendered: its pixels are the entry's. A frame whose frame key equals the previously
/// delivered frame's is not rendered: its pixels are that frame's (with `entity`, the snapshots
/// must also be equal, since the frame key leaves entity ids out). Each rendered frame's entry is
/// written by background writers under staged names and published in frame order as each is
/// known good (EntryWriter, RenderOptions::may_store); the writers are joined before this
/// returns. A call that throws publishes nothing more: its staged entries are unlinked. Throws std::runtime_error, before
/// any frame, when the delegate's output size does not match the package's frame (output_matches_frame), and naming
/// the frame, with the evaluator's or the renderer's diagnostics, when a frame cannot be made;
/// frame::Refused, and whatever `deliver` throws, pass through. Every frame in flight is finished
/// and every queued entry written (and discarded) before anything is thrown, so the delegate
/// renders the next call.
RenderStats render_frames(RenderDelegate& delegate, const PackageFrames& package, std::span<const std::int64_t> frames,
                          const std::function<void(const FrameResult&)>& deliver, const RenderOptions& options);

/// The same with no cache: `entity` and `reuse` as RenderOptions has them.
RenderStats render_frames(RenderDelegate& delegate, const PackageFrames& package, std::span<const std::int64_t> frames,
                          const std::function<void(const FrameResult&)>& deliver, bool entity = false,
                          bool reuse = true);

}  // namespace palladion::render::delegate
