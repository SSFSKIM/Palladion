// The render delegate (C1 FD6, gate K9.a): how a built package becomes frames, in two halves
// that FD6's purity rule keeps apart.
//
// - PackageFrames is the package side. It opens a .pldn, evaluates it with K1.d's
//   SceneEvaluator and hands out, per frame, the FrameSnapshot (root I3: a pure function of
//   the package, the time and the preset's shutter steps) and the bytes of every resource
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
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/keys.h"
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
/// size enters the preset key). Nothing, with the reason in `error`, for an unknown name, an
/// output side of 0 or above max_texture_dimension(device), or a preset the device cannot
/// resolve.
std::optional<rhi::ResolvedPreset> resolve_builtin(std::string_view name, const rhi::Caps& device,
                                                   std::uint32_t width = 0, std::uint32_t height = 0,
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

  const ir::Container& container() const { return container_; }
  const eval::SceneEvaluator& evaluator() const { return *evaluator_; }
  /// The scene's frames, 0 to frame_count() - 1.
  std::int64_t frame_count() const;

  /// The serialized FrameSnapshot of `frame` under `shutter_steps` (SceneEvaluator::snapshot).
  std::optional<std::vector<std::uint8_t>> snapshot(std::int64_t frame, std::uint32_t shutter_steps,
                                                    ir::Diagnostics& diagnostics) const;
  /// Bytes by hash: a resource of the package or a kernel the evaluator derived. Empty for
  /// any other hash. Valid while this object lives.
  std::span<const std::uint8_t> resource(const ir::Hash& hash) const;
  frame::ResourceFn resources() const;

 private:
  PackageFrames() = default;
  std::vector<std::uint8_t> bytes_;
  ir::Container container_;
  std::optional<eval::SceneEvaluator> evaluator_;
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
  std::uint32_t shutter_steps() const;
  std::uint32_t slots() const;

  /// FD6's whole input: the snapshot (root FrameSnapshot) and the resources it names.
  frame::Ticket submit(std::span<const std::uint8_t> snapshot, const frame::ResourceFn& resources,
                       bool entity = false);
  frame::FrameOutput finish(frame::Ticket ticket);
  frame::CpuFrame read(const frame::FrameOutput& output);

 private:
  rhi::Device& device_;
  rhi::ResolvedPreset preset_;
  std::unique_ptr<frame::FrameRenderer> renderer_;
};

// ------------------------------------------------------------------ frames, in order

struct FrameResult {
  std::int64_t frame = 0;
  ir::Hash frame_key;
  bool rendered = false;  // false: equal to the previous frame's key, its pixels reused
  const frame::CpuFrame* pixels = nullptr;  // valid during the callback
};

struct RenderStats {
  std::uint64_t frames = 0;    // delivered
  std::uint64_t rendered = 0;  // through the frame entry point
  std::uint64_t reused = 0;    // a run of equal frame keys after its first frame
};

/// Renders `frames` in the order given, keeping the delegate's frames in flight, and calls
/// `deliver` once per frame in that order. A frame whose frame key equals the previously
/// delivered frame's is not rendered: its pixels are that frame's. With `entity`, the
/// snapshots must also be equal, since the frame key leaves entity ids out. `reuse` false
/// renders every frame (the test that the reuse changes no pixel). Throws std::runtime_error
/// naming the frame, with the evaluator's or the renderer's diagnostics, when a frame cannot be
/// made; frame::Refused, and whatever `deliver` throws, pass through. Every frame in flight is
/// finished before anything is thrown, so the delegate renders the next call.
RenderStats render_frames(RenderDelegate& delegate, const PackageFrames& package, std::span<const std::int64_t> frames,
                          const std::function<void(const FrameResult&)>& deliver, bool entity = false,
                          bool reuse = true);

}  // namespace palladion::render::delegate
