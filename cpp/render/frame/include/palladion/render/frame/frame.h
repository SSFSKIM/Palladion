// The frame entry point (C1 FD6, FD10; gate K6.a): one FrameSnapshot becomes one output frame on
// either backend. Every frame of Phase 1 leaves through it, 2D-only frames included: K9's
// RenderDelegate wraps it and K7's sinks record from its target (Y11).
//
// Reads. Exactly what FD6 lets a delegate read: the snapshot (root FrameSnapshot), the resolved
// preset given at construction (output size, 3D samples, shutter steps n, view and output transform,
// Tier-0 mode, the resolved variant of `tier1.transparency`), the resources the snapshot names by
// hash (MeshData and ExprGraph kernels for Tier-1 draws, PathData for overlay paths) through
// FrameInput::resources, and the
// device. No package, timeline, frame index or clock; blobs are not read in K6.a.
//
// Does, per frame. Validates the snapshot (validate_snapshot with n); Tier 0 builds the overlay's
// strips on the CPU and resolves them on the GPU (Y5, one or n steps); when the Tier-1 section has
// content, Tier 1 runs its 3D pass once if every per-step vector of the view and the Tier-1 section
// has length 1, else once per step (Y10); the composite of root I4 runs per step by runs
// (shaders/frame/composite_*.slang) into the target. A frame whose Tier-1 section is empty runs no 3D pass and takes
// the same composite with the background as its backdrop, so its pixels equal those of the same
// overlay beside 3D content wherever the 3D does not reach. Entity fields reach only the entity
// buffer: colour never depends on them.
//
// Returns (FrameOutput). `target`: an RGBA8Unorm texture of the preset's output size holding
// sRGB-encoded values (alpha 255), usage sampled | storage | copy source (Y11: K7's sink records
// from it). `entity`, when FrameInput::entity asked for it: a storage buffer of width x height uint32
// (row-major from the top row), FD5's buffer: Tier 0's entity where it is non-zero, else the 3D
// pass's at sample 0, else 0, taken at the first shutter step. Both belong to the renderer, one set
// per frame slot, and hold the frame from finish() until the next submit() on the same slot (with
// frames in flight, `slots` submits later); read them with passes recorded after finish() returned,
// declaring them as usual (derived synchronisation orders them after the frame's writes, and the
// slot's next frame after those reads). `overlay` (Y5, every overlay step) is the slot's, valid like
// the target.
//
// Y10 through the capture seam. The 3D pass's buffers (Y10, palladion/render/tier1/tier1.h) are one
// set shared by every slot and rewritten by each 3D step of every frame, so finish() does not return
// them. A caller that reads them (C4, C5, tests) passes FrameInput::capture: the renderer calls it
// once per shutter step k = 0..n-1, on the recording thread, with the frame's open encoder, right
// after it recorded step k's composite, with the Y10 that composite read (the same 3D step for every
// k when the frame has one 3D step) and the frame's Y5. The capture records its reads into that
// encoder (copies, passes; it must not submit it or open another), and its commands see exactly that
// step's Y10. Y10 pointers are valid only during the call. When finish renders the frame again
// after a pool overflow, the capture is called again for every step, and those later commands
// supersede the earlier ones' results (they run after them and see the exact frame). The renderer
// keeps the capture from submit until finish returns or throws, then drops it. A capture must not
// throw. If it does, the frame is lost, not refused: the renderer ends the interface pass the capture
// left open (not a native pass: a capture ends its own), submits the frame's encoder, and throws
// FrameLost from submit or finish, with the capture's exception nested in it as its cause
// (std::throw_with_nested; std::rethrow_if_nested reaches it), whatever its type (a Refused
// included), with no pass or encoder open and no backend error. The frame's slot is
// consumed (the rotation has moved on, no ticket is returned, or the ticket ended); its target,
// entity buffer and Y5 hold nothing valid, neither this frame nor the slot's previous one.
//
// Threads and frame slots. One recording thread: construction, submit, finish, read and the
// destructor are not thread-safe among themselves, and no other encoder of the device may be open
// across a call (a device records one encoder at a time). submit records the whole frame into one
// submission and returns without waiting, except that it blocks while every slot is in flight
// (palladion/rhi/frames.h). finish(ticket) waits for that frame, checks that its pools held it, and
// returns its output; each ticket is finished once, in any order, before its slot comes round again
// (a submit that finds its slot's frame unfinished throws std::logic_error). A frame whose A-buffer
// node pool or unresolved-sample store overflowed is rendered again inside finish with larger pools,
// or more A-buffer bands, until it is exact (the larger pools carry over to later frames); it never
// returns a truncated frame. render() is submit then finish.
//
// Refusals. Every refusal is a Refused exception carrying registered diagnostics (SNAPSHOT_INVALID
// from K1's registry, the rest from cpp/ir/diagnostics/k6.toml); a frame refused by submit takes no
// slot and records nothing:
//   at construction  FRAME_OUTPUT_TRANSFORM_UNAVAILABLE (not "sRGB"), FRAME_SAMPLES_UNSUPPORTED (not 4)
//   at submit        SNAPSHOT_INVALID; FRAME_OVERLAY_INVALID; FRAME_OVERLAY_TOO_LARGE (Y5TooLarge);
//                    on a frame with Tier-1 content: FRAME_VARIANT_UNAVAILABLE (the resolved preset's
//                    `tier1.transparency` is neither `abuf_px_cs` nor `tile`),
//                    TIER1_CARD_UNSUPPORTED (a card draw that is a stroke, has a paint other than a
//                    solid one, a blend mode, a colour or opacity outside [0, 1], no transform or
//                    geometry, or more than 65535 on a card; or a card with a group that shows as
//                    one), TIER1_LIGHTS_EXCEEDED (more than 8),
//                    TIER1_DRAWS_EXCEEDED (more than 65535 draws and cards), TIER1_RESOURCE_INVALID
//                    (a mesh, a path or an ExprGraph kernel missing or malformed), TIER1_KERNEL_GEOMETRY_INVALID (a
//                    KernelGeometry the expression pre-pass refuses); on a frame with SceneReferred content (the only content whose pixels
//                    read it): FRAME_VIEW_TRANSFORM_UNAVAILABLE, naming the view transform. A frame of
//                    overlays, background and DisplayReferred draws renders under any view transform;
//                    on the first frame with Tier-1 content, when Tier 1's pass is made:
//                    TIER1_POOL_EXHAUSTED, the storage-binding limit (FrameOptions::limits, else the
//                    device's) holds not even the node pool's sentinel, or for abuf_px_cs its list heads.
//   at finish        TIER1_POOL_EXHAUSTED: the frame cannot be made exact within one storage binding;
//                    TIER1_LAYERS_EXCEEDED: a pixel's transparency list is longer than 4096 fragments.
// Every refusal at submit (a Refused thrown by submit itself; a capture's never escapes as one, see
// FrameLost), and the std::logic_error for a slot whose frame is unfinished, comes before the frame
// takes its slot: every limit (Tier 0's binding, the pre-pass's jobs) is checked before anything is
// recorded, so the slot rotation is as it was, nothing is recorded and no encoder is open. A refusal
// at finish ends that ticket. Any other exception once the slot is taken (a capture that throws,
// above; a device failure, std::runtime_error, a pre-pass job the device fails included) consumes
// the slot the same way, with the frame's encoder submitted.
//
// Device failures (C1 K2.g). A renderer returns a frame only if no submission on its device failed
// with a serial after the renderer was made and at or before the frame's last serial (rhi.h:
// SubmitOutcome, Device::failedBetween). Uploads cached across frames ride the next submission on the
// device, whoever made it (Tier 1's meshes and Slug cards, the view tables, the pre-pass's buffers), so
// a failure anywhere in that window may have left what later frames read wrong. An upload refused
// for want of staging memory is one such failure (C1 K2.i): it fails the submission it would have
// ridden (rhi.h, writeBuffer), so a cached upload that never landed spends the renderer. Otherwise finish
// throws FrameFailed, a std::runtime_error carrying FRAME_SUBMISSION_FAILED (never a Refused: the input
// was not wrong; the device's rhi::SubmissionFailed nested when the frame's own submission failed); the
// ticket ends, the slot is consumed, and nothing of the frame is returned. So the failed frame and
// every frame after it in serial order throw, frames before it finish normally, and a renderer whose
// window holds a failure is spent: make a new FrameRenderer on the same device and submit the input
// again (a failure such as a watchdog timeout is transient). The refusal comes at finish, not at submit:
// a spent renderer still accepts submissions, and finish throws for each. read() and read_entities() throw FrameFailed
// when its copy fails, or when the window up to the last frame submitted on the output's slot holds a
// failure. A capture's results come from the frame's submission: valid only once finish has returned
// normally (a readback buffer the failed submission wrote is also refused by its mapRead).
// Construction throws std::runtime_error when the device cannot run the passes.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

#include "palladion/render/tier0/gpu_resolve.h"
#include "palladion/render/tier0/thread_pool.h"
#include "palladion/render/tier1/tier1.h"
#include "palladion/rhi/preset.h"
#include "palladion/rhi/rhi.h"

namespace palladion::render::frame {

using Refused = tier1::Refused;

// A frame lost after it took its slot because its capture threw (header: the capture seam); the
// capture's exception is nested in it (std::rethrow_if_nested). Never a Refused.
struct FrameLost : std::runtime_error {
  using std::runtime_error::runtime_error;
};
// A frame refused for a failed submission on its device (header: Device failures), with
// FRAME_SUBMISSION_FAILED; the device's rhi::SubmissionFailed nested when it was the frame's own. Never a
// Refused.
struct FrameFailed : std::runtime_error {
  explicit FrameFailed(ir::Diagnostics d) : std::runtime_error(d.items().empty() ? std::string() : d.items().front().message), diagnostics(std::move(d)) {}
  ir::Diagnostics diagnostics;
};
using ResourceFn = tier1::ResourceFn;

// One shutter step as the capture seam sees it (header: Y10 through the capture seam).
struct StepCapture {
  std::uint32_t step = 0;                       // shutter step k, 0..n-1
  const tier1::Resolved3D* backdrop = nullptr;  // the Y10 step k's composite read; null without Tier-1 content
  const tier0::GpuOutput* overlay = nullptr;    // the frame's Y5 (its steps: 0, 1 or n)
};
using CaptureFn = std::function<void(rhi::CommandEncoder&, const StepCapture&)>;

struct FrameInput {
  std::span<const std::uint8_t> snapshot;  // root FrameSnapshot; read during submit only
  ResourceFn resources;                    // read during submit only
  bool entity = false;                     // also write FD5's entity buffer
  CaptureFn capture;                       // optional: reads of Y10 per step, kept until finish
};

// The passes a frame's GPU time is split into (FrameOptions::passes, FrameStats::passes). One frame
// records, in order: Prepass once on a frame with Tier-1 content (the expression pre-pass of its
// KernelGeometry draws, K8; empty without one), Tier0 once (the overlay's GPU resolve, Y5; in the
// frame's first recording only), then per
// shutter step its 3D step (Step3D, when the step has one: tier1::Tier1Pass::record, which holds
// Opaque, then per band Build and Resolve under abuf_px_cs, or per band Tile and TileDepth under
// tile) and its Composite. Step3D brackets the whole step, so it contains the passes after it in
// this list and the clears and copies between them.
enum class Pass : std::uint8_t { Prepass, Tier0, Step3D, Opaque, Build, Resolve, Tile, TileDepth, Composite };
inline constexpr std::size_t kPassCount = 9;
constexpr std::uint32_t pass_bit(Pass p) { return 1u << unsigned(p); }
inline constexpr std::uint32_t kAllPasses = (1u << kPassCount) - 1;
// The name tools print: "prepass", "tier0", "step3d", "opaque", "build", "resolve", "tile",
// "tile_depth", "composite".
std::string_view pass_name(Pass);

// What became of a GPU time the frame asked its timestamps for.
enum class GpuTime : std::uint8_t {
  Off,       // not asked for (FrameOptions), or the device's timestamps do not bracket work (rhi Caps::timestamps)
  Measured,  // read: the figure holds it
  Missing,   // asked for and not read: refused by the device (rhi.h readTimestamps: a bracket a queued
             // wait's time-out broke, an error), or past the frame's share of the device's timestamps
};

// One pass's GPU time in one recording: every bracket around an instance of it (a step's, a band's),
// summed. On Metal each timestamp also orders the queue and splits the command buffer (rhi.h,
// writeTimestamp), so what was bracketed ran without overlapping its neighbours; whole-frame
// wall-clock without brackets is the reference these are checked against.
struct PassTime {
  std::uint64_t ns = 0;         // over the brackets read
  std::uint32_t measured = 0;   // brackets read
  std::uint32_t missing = 0;    // brackets asked for and not read (GpuTime::Missing's causes)
};

struct FrameStats {
  bool tier1 = false;              // the 3D pass ran (the Tier-1 section has content)
  std::uint32_t steps = 1;         // shutter steps composited (the preset's n)
  std::uint32_t steps_3d = 0;      // 3D steps rendered: 0, 1 or n
  std::uint32_t overlay_steps = 0; // Y5's steps: 0 (empty overlay), 1 or n
  std::uint32_t renders = 1;       // recordings of the frame: 1, plus one per pool overflow
  std::uint64_t nodes = 0;         // A-buffer nodes the busiest band asked for
  std::uint64_t unresolved = 0;    // unresolved pixels of the busiest step
  std::uint32_t max_layers = 0;    // most translucent layers at one sample
  std::uint32_t bands = 0;         // A-buffer bands of the last recording
  std::uint64_t cpu_submit_ns = 0; // CPU time in submit: validation, Tier-1 preparation, Tier 0's strips,
                                   // recording, and the device's submit
  GpuTime gpu_time = GpuTime::Off;  // what became of gpu_ns (FrameOptions::profile)
  std::uint64_t gpu_ns = 0;        // GPU time of the last recording, its first command to its last, when
                                   // gpu_time is Measured; else 0
  // Per pass (index: Pass), of the last recording, for the passes FrameOptions::passes names on a device
  // whose timestamps bracket work; all zero otherwise. A frame rendered again after a pool overflow
  // records Tier0 only in its first recording, so there it has neither a time nor a missing bracket.
  std::array<PassTime, kPassCount> passes{};
  // The expression pre-pass's evaluation passes over every recording of the frame, by evaluator
  // (expr::PrepassStats: tape_dispatches, kernel_dispatches). The two evaluators' frames agree within
  // S5's tolerance and not bit for bit (render/expr/prepass.h), so a picture need not show which one
  // ran: these counts tell a caller. Both 0 without KernelGeometry draws.
  std::uint64_t prepass_tape = 0;
  std::uint64_t prepass_kernel = 0;
  std::uint64_t tier1_bytes = 0;   // Tier 1's device memory after the frame (tier1::Tier1Pass::device_bytes)
};

struct FrameOutput {
  rhi::Texture* target = nullptr;
  rhi::Buffer* entity = nullptr;
  std::uint32_t width = 0, height = 0;
  FrameStats stats;
  tier0::GpuOutput overlay;  // Y5, the slot's
};

// A submitted frame, to be finished once.
struct Ticket {
  std::uint32_t slot = 0;
  std::uint64_t frame = 0;
};

struct FrameOptions {
  std::uint32_t slots = 0;          // frames in flight; 0: the preset's tuning.frames_in_flight (at least 1)
  int worker_threads = -1;          // Tier 0's strip builder; -1: the preset's tuning.worker_threads (0: one per core)
  tier1::Limits limits;             // Tier 1's pool sizes and binding limit (tests provoke overflow with small ones)
  std::uint64_t overlay_binding_limit = 0;  // Tier 0's binding limit (0: the device's)
  // GPU timestamps around each recording, for FrameStats::gpu_ns (timing tools: pld-w3d). Off by
  // default, so timing never touches rendering: a frame finished after 256 later submissions of the
  // device has lost its timestamps (rhi.h, readTimestamps), and reading them then counts a device
  // error; with this off nothing is read. finish reads the frame's timestamps once its submission has
  // completed; an entry the device has not yet checked (rhi Device::kTimestampNotYet: on Metal, a
  // recording that ran past 2 s) is read again after waiting for the device's last submission, which
  // is when the device vouches for it; an entry still unread is Missing, never a time.
  bool profile = false;
  // A pair of timestamps around every instance of each pass named here (bits pass_bit(Pass); 0: none),
  // for FrameStats::passes; read as profile's are, and independently of it. Each timestamp costs GPU
  // time and, on Metal, orders the queue and splits the command buffer (rhi.h, writeTimestamp: 2 to
  // 21 us a timestamp measured on Apple GPUs), so a split is taken one pass, or a few, at a time and
  // checked against the frame's time without them. A frame writes at most its share of the device's
  // timestamps (Caps::maxTimestampsPerSubmission, and Caps::maxTimestampsInFlight over the slots); a
  // bracket past that is not written and counts as missing, and so is profile's pair where the share is
  // below two. A capture's timestamps count against the share too: while the frame writes timestamps
  // of its own, a capture's writeTimestamp returns ~0u where one more would leave no room for the
  // frame's reserved ones (the closes of open brackets, the frame's last).
  std::uint32_t passes = 0;
};

// A frame read back to the CPU (tests, readback sinks).
struct CpuFrame {
  std::uint32_t width = 0, height = 0;
  std::vector<std::uint8_t> rgba8;     // row-major from the top row
  std::vector<std::uint32_t> entity;   // empty unless the frame has an entity buffer
};

// A copy of a finished frame's colour target that was submitted and not waited for
// (FrameRenderer::read_async). It holds one of the renderer's read buffers until map_read or
// cancel_read takes it.
struct PendingRead {
  std::uint32_t buffer = ~0u;  // the read buffer the copy writes
  rhi::SubmitSerial serial = 0;   // the copy's submission
  rhi::SubmitSerial through = 0;  // read()'s window: the output's slot's last frame at the copy
  std::uint32_t width = 0, height = 0, row_bytes = 0;
};

// A completed read's pixels where the copy left them, in the renderer's read buffer: `height` rows
// `row_bytes` apart (a multiple of 256, at least width x 4), top row first, each row's first
// width x 4 bytes the frame's (the bytes read() returns, before it drops the padding).
struct ReadPixels {
  std::uint32_t width = 0, height = 0, row_bytes = 0;
  // Holds the read buffer: while any copy lives the buffer is not reused. Any thread may read
  // through it and release it (the release calls nothing on the device).
  std::shared_ptr<const std::uint8_t> pixels;
};

class FrameRenderer {
 public:
  FrameRenderer(rhi::Device& device, const rhi::ResolvedPreset& preset, FrameOptions options = {});
  ~FrameRenderer();
  FrameRenderer(const FrameRenderer&) = delete;
  FrameRenderer& operator=(const FrameRenderer&) = delete;

  // The threads that build a frame's strips (FrameOptions::worker_threads). They are idle outside submit(), so the
  // recording thread may give them its own work between calls.
  tier0::ThreadPool& workers();

  Ticket submit(const FrameInput&);
  FrameOutput finish(Ticket);
  FrameOutput render(const FrameInput& in) { return finish(submit(in)); }

  // Copies a finished frame's target (and entity buffer) to the CPU; blocks.
  CpuFrame read(const FrameOutput&);

  // Colour reads that do not wait for their copy (no entity ids), for a consumer that must not stall
  // recording on one (the frame cache's writes, render/delegate). All on the recording thread, but for
  // the release of ReadPixels::pixels. read_async records a copy of a finished frame's target into one
  // of the renderer's read buffers and submits it without waiting; nothing (no copy) when `buffers` of
  // them exist and every one is busy: copying (a PendingRead not yet mapped or cancelled) or held (a
  // ReadPixels' pixels not yet released). Like read(), called while the output still owns its slot.
  std::optional<PendingRead> read_async(const FrameOutput&, std::uint32_t buffers);
  // Whether the copy has completed (rhi Device::completed): map_read then waits for no copy.
  bool read_completed(const PendingRead&);
  // The read's pixels, through read()'s gate (it waits for the copy if it has not completed): FrameFailed
  // when the copy failed, the window up to the output's slot's last frame at the copy holds a failure,
  // or the device refuses the buffer; the buffer is then free again. Once per PendingRead.
  ReadPixels map_read(const PendingRead&);
  // Frees a read's buffer without mapping it (its copy may still run: a later copy into the buffer is
  // ordered after it). Once per PendingRead, instead of map_read.
  void cancel_read(const PendingRead&);
  // Blocks until read_async(…, buffers) could take a buffer, or none of them is held (returns at once
  // then): for a caller that read_async refused and that holds no PendingRead it could map instead.
  void wait_read_released(std::uint32_t buffers);
  // Destroys the free read buffers (read_async makes them again when needed, up to its new limit).
  // Every ReadPixels is
  // released before the renderer is destroyed; one still held then keeps its buffer, which is not
  // destroyed (its memory stays readable, and is leaked).
  void trim_reads();

  // IDs in request order (including duplicates) at row-major pixel indices. No colour readback.
  // Requires a finished frame with entity IDs (invalid_argument); an index outside it throws
  // out_of_range. Like read(), blocks and must be called while the output still owns its slot.
  std::vector<std::uint32_t> read_entities(const FrameOutput&, std::span<const std::uint64_t> pixels);

  std::uint32_t slots() const;
  std::uint32_t width() const;
  std::uint32_t height() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace palladion::render::frame
