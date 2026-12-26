// N3's test implementations (the executable half of its `t.*` kinds) and its stand-ins for today's kinds, for its own
// tests and the tool `pld-graph` only (the plan's D19): no engine pass. Every record callback names a pipeline from a
// module with no code, by id, and pushes nothing (those entries describe no pushed block), which is all the trace
// backend takes.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "palladion/gpu/device_class.h"
#include "palladion/gpu/trace.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/registry.h"

namespace palladion::graph::test {

/// A module with no code (the trace device's: entries "main", "vs" and "fs"), with the noContract mark or without.
std::shared_ptr<const gpu::ShaderModule> module(const std::string& id, bool no_contract = true);

// ---- Fragment builders ------------------------------------------------------------------------------------------

UseTemplate use(SlotRef s, gpu::Access a, std::uint32_t stages, std::uint16_t parts = 0, bool accumulate = false,
                std::uint16_t part = 0);
/// PLACEHOLDER estimate, not measured (the plan's Cost row): 10 us a dispatch and 0.5 ns a texel of the work's raster
/// (the lowering's count `texels`). Every test implementation and stand-in declares it on each pass that dispatches or
/// draws, so apple_tile, which refuses a compute dispatch with no estimate, lowers them; real coefficients come from
/// graph-cost's sweep of an engine implementation, and none of these is one. The fixed term stays under the smallest
/// value of dispatch_ns's sweep (100 us), with room for 64 by 64 to 160 by 160 rasters.
Cost placeholder_cost();
/// A pass template; one that is no Copy or Fill carries placeholder_cost().
PassTemplate pass(std::string name, gpu::PassKind k, std::vector<UseTemplate> uses, Axis repeat = Axis::None);
SlotTemplate bytes(std::string role, gpu::Memory m = gpu::Memory::Scratch);
SlotTemplate texture(std::string role, gpu::Format f, std::uint32_t usage, std::uint32_t samples = 1);
/// Every element of every input port read, the main product written (and the ids, from every input, when demanded):
/// one compute pass, "main".
Fragment generic(std::span<const NodeShape> s, const PlanContext&);
/// An implementation for both classes, recording through a module of its own (marked noContract unless `no_contract`
/// is false), dispatching the module's "main" for every Compute pass.
Implementation impl(std::string kind, std::string id, std::string group, PortForms forms,
                    std::function<Fragment(std::span<const NodeShape>, const PlanContext&)> plan, bool no_contract = true);
/// Makes `x` record through module `m`: its record callback dispatches the module's "main" for every Compute pass,
/// through the one pipeline it declares (made when it is warmed).
void runs(Executable& x, std::shared_ptr<const gpu::ShaderModule> m);
/// Registers it, throwing on a refusal.
void add(Registry& r, Implementation i);
/// The kind's line on both classes.
void line(Registry& r, const std::string& kind, std::initializer_list<std::string_view> groups);
/// A fused form over `chain` on both classes, with a generic fragment (every link's other inputs read, the last link's
/// output written; with `ids`, each link's ids written where they are demanded, from its other inputs' ids), throwing
/// on a refusal; or the registry's error when `error` is given.
bool fused(Registry& r, std::string id, std::vector<ChainLink> chain, bool no_contract = true, std::string* error = nullptr,
           bool ids = false, bool regional = false,
           const std::function<void(const std::string& id, Executable&)>& wrap = {},
           std::vector<gpu::DeviceClass> classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore});

/// Test forms:
///   t.rgba16      RGBA16Float, rounding roundHalf          t.rgba16.raw  the same, with no rounding function
///   t.r32f        R32Float data, exact (rounding exact)    t.picture     RGBA16Float, roundHalf (the stand-in picture)
///   t.overlay     RGBA16Float colour, R32Uint coverage (a stand-in for Y5), roundHalf
///   t.readback8   4-byte records in Readback memory (an output the CPU reads)
///   t.surface8    one RGBA8Unorm plane of an encoder surface
void register_test_forms(Registry& r, bool lies_as_inputs = false);

/// Beside the kinds of test_kinds.h, the kinds the executable tests need:
///   t.tint, t.offset   stage 6 pointwise: `in`; `colour` (3 floats) / `amount`
///   t.rawtint          as t.tint, writing t.rgba16.raw (no rounding function)
///   t.tint_shared      as t.tint, reuse shared
///   t.pool             stage 6: `in`, `seed`; bump-allocates into a pool (capacity "pool") and is judged
///   t.pool_shared      as t.pool, reuse shared
///   t.encode_surface   stage 7: an output encode into an encoder surface
///   t.sneaky           stage 6: `in`; its fragment reads the capacity table through sneaky_table (the test hook)
///   t.mix              stage 6: `a`, `b` (two display inputs)
///   t.window           stage 6: `in`, and `frames`, a list port that reads other frames (a window of k: offsets -k..k
///                      but 0); `strength`
///   t.stack            stage 6: `layers`, a list: per step, its element added into the output (an accumulator)
/// Those whose names end in _shared have `shared` as their reuse.
void register_exec_kinds(Registry& r, Reuse shared = Reuse::Shared);

/// The test hook t.sneaky's fragment reads: when it points at a table holding any capacity, the fragment adds a pass.
extern CapacityTable* sneaky_table;

struct ExecOptions {
  bool fusions = true;            // the fused forms below
  bool grade_two_members = true;  // t.grade's group "grade" has two members with different passes and scratch
  /// A third member of group "grade", "grade.need", with this need (registered for both classes).
  std::optional<Need> grade_two_need;
  bool fused_ids = false;         // t.fuse.ids_shared_offset writes ids
  /// t.ids_shared and t.ids_offset write their ids in t.ids.hits (an entity texture and "hits", 4-byte records, a byte
  /// component), its size laid out by `outputs` from their capacity "hits" (first size 64 records).
  bool ids_bytes = false;
  /// L8: t.blur, t.tint, t.offset, t.mix, t.tint_shared and t.ids_offset declare themselves regional (their generic
  /// fragments compute any rectangle), and so does t.fuse.tint_offset unless `regional_fused` is false.
  bool regional = false;
  bool regional_fused = true;
  /// The graph tuning fields (register_graph_tuning); false leaves a registry with none, whose plans read every field at
  /// its fallback.
  bool tuning = true;
  bool lies_as_inputs = false;  // the products of form t.rgba16 do (Form::lies_as_inputs)
  /// For a kind it answers, the implementation registered in place of the usual one (a seeded bad implementation).
  std::function<std::optional<Implementation>(const std::string& kind)> replace;
  /// Called with the id and the executable of each implementation and fused form register_exec (or, for a world of
  /// stand-ins, register_standins) registers, before it is registered: a test wraps its functions (counting the calls
  /// of `sizes`, say) and keeps the fused forms.
  std::function<void(const std::string& id, Executable&)> wrap;
};

/// The test forms, the kinds of test_kinds.h and register_exec_kinds, their implementations (registered for both
/// classes, each with its preset line), and the fused forms:
///   t.fuse.tint_offset           t.tint -> t.offset
///   t.fuse.fill_tint_offset      t.fill -> t.tint -> t.offset
///   t.fuse.rawtint_offset        t.rawtint -> t.offset          (never fuses: no rounding function)
///   t.fuse.tintshared_offset     t.tint_shared -> t.offset      (never fuses: shared)
///   t.fuse.offset_encode         t.offset -> t.encode           (elides the picture)
///   t.fuse.ids_shared_offset     t.ids_shared -> t.ids_offset   (across a `shared` product; ids with `fused_ids`)
/// and the graph tuning fields. t.ids_shared (reuse shared) and t.ids_offset are pointwise kinds with an ids port, in
/// form t.ids.
void register_exec(Registry& r, const ExecOptions& o = {});

/// An ExecOptions::wrap that declares own slot `slot` of implementation `id`'s fragments lifetime-local
/// (SlotTemplate::lifetime_local), then calls `then`.
std::function<void(const std::string& id, Executable&)> lifetime_local(
    std::string id, std::uint32_t slot, std::function<void(const std::string& id, Executable&)> then = {});

/// Today's kinds (today.h), the engine's forms, and stand-in implementations of the present passes' shape for both
/// classes, with t.denoise (stage 3, spreading: the view of its step and, on a list port that reads other frames, the
/// same place at other frames; y10.v1 in and out): engine.overlay2d (Tier 0: stream draws, bin, coarse, fine), engine.view3d (Tier 1's abuf_px_cs per step: an
/// opaque render pass, cleared heads and counters, per band a build render pass, a counter copy and a resolve, and the
/// counters' copy, judged on the node and store pools), engine.composite (per step, accumulating), engine.out.rgba8 (into
/// Readback memory). Also registers the graph tuning fields if `with_tuning`.
/// `wrap`, as ExecOptions::wrap, is called with each implementation's id and executable before it is registered.
void register_standins(Registry& r, bool with_tuning = true,
                       const std::function<void(const std::string& id, Executable&)>& wrap = {});

/// The preset "preview" resolved for a class over the trace device's facts (or `facts`), with tuning overrides, settings
/// `shutter_steps` and the extent.
std::optional<ResolvedPreset> preset_for(const Registry& r, gpu::DeviceClass c,
                                         const std::vector<std::pair<std::string, std::uint64_t>>& tuning = {},
                                         std::uint32_t shutter_steps = 1, std::uint32_t width = 64,
                                         std::uint32_t height = 64, std::string* error = nullptr,
                                         const gpu::DeviceFacts* facts = nullptr);

// ---- Demo graphs ----------------------------------------------------------------------------------------------

/// Today's 2D-only frame: one overlay, the composite, an encode root; and the ids root and the cache root on the
/// composite when asked.
BuildResult today_2d(const RegistrySnapshot& r, bool ids = false, bool cache = false);
/// Today's 3D frame at `steps` shutter steps: a 3D view per step (the step selector), one overlay in every step, the
/// composite, an encode root; and the ids root and the cache root when asked.
BuildResult today_3d(const RegistrySnapshot& r, std::uint32_t steps, bool ids = false, bool cache = false);
/// Frame `f` of a scene whose place "src" (fill -> t.tint at "tinted", its colour following the frame unless `still` ->
/// t.offset at "src") is read by t.window over a window of `k`: the window's other frames as nodes of the graph, each
/// with its own fill and tint, absent outside `scene`. The window is the picture, under an encode root.
BuildResult temporal_frame(const RegistrySnapshot& r, std::int64_t f, std::uint32_t k, const SceneFrames& scene, bool still = false);
/// Frame `f` of today's 3D frame at `steps` steps with t.denoise over each step's view at a window of `k`: each view's
/// place read at the window's other frames (their views as nodes of the graph, following the frame unless `still`).
BuildResult today_3d_window(const RegistrySnapshot& r, std::uint32_t steps, std::int64_t f, std::uint32_t k,
                            const SceneFrames& scene, bool still = false);
/// A test graph of `n` nodes of t.* kinds (fields, fills, grades, tints, offsets, blurs) ending in an encode root; the
/// same for a given `n` and `shuffle` 0, its nodes added in another topological order for each other `shuffle`.
BuildResult test_graph(const RegistrySnapshot& r, std::uint32_t n, std::uint32_t shuffle = 0);

/// What a graph is planned and instantiated against.
struct Planned {
  Canonical canonical;
  std::shared_ptr<const Plan> plan;
  std::string error;
  std::optional<Refusal> refusal;  // Lowered::refusal
};
Planned plan_of(const Graph& g, const ResolvedPreset& p, const Registry& r);

/// A resolver answering every request one way, or as `by` says: Read and Publish with a product made once per key and
/// held (so a later Read of it is a hit), Keep with none; a fresh request (`no_reuse`) Keep. Every request is recorded in
/// `asked`. Its Read of a product nothing produced is a seeded bad answer, which an instance refuses before it is
/// recorded (L5.read).
class FixedResolver final : public Resolver {
 public:
  FixedResolver(gpu::Device& device, Answer answer) : answer(answer), device_(&device) {}
  Resolution resolve(const ProductRequest& r) override;
  Answer answer;
  std::function<Answer(const ProductRequest&)> by;
  std::function<bool(const ProductRequest&)> own_unit;  // Resolution::own_unit of a Publish; empty: true
  std::function<bool(const ProductRequest&)> trusted;   // Resolution::trusted of a Read; empty: once it is complete
  std::vector<ProductRequest> asked;
  std::shared_ptr<gpu::Product> find(const ir::Hash& key) const;

 private:
  struct Held {
    std::shared_ptr<gpu::Product> product;
    std::vector<std::uint32_t> split;
  };
  gpu::Device* device_;
  std::map<ir::Hash, Held> store_;
};

/// Runs an instance on the trace device as N4 would: each unit admitted with its reservation on a frame of its own (a
/// unit that continues one of the previous run's units on that unit's frame), prepared, recorded with the pipelines the
/// instance was made against (its lists on `threads` threads at once when above one), and submitted segment by segment,
/// the test playing the GPU. Before each segment completes, `before` may write what the GPU would have (a judged
/// point's readback words); each judged segment's onSegment hook calls `judge` and rejects the segment when the verdict
/// says so. A segment judged to have overflowed ends the unit's submissions (the recording is dropped), as do a failure
/// (`fail` names the (unit, segment) to complete as failed) and a refusal. A run that stops early, with an error, first
/// completes what it submitted, so its device can close as the layer's contract asks.
class Runner {
 public:
  /// Pipelined: every unit's segments are submitted before any completes, then completed in order (a host's segment is
  /// then in flight when its producer's is judged). Otherwise each segment completes before the next is submitted.
  bool pipelined = false;
  /// The threads a unit's lists are recorded on (each list by one thread).
  std::uint32_t threads = 1;
  Runner(gpu::trace::TraceDevice& td) : td_(&td) {}
  /// One outcome per unit; empty with `error` set when the instance has no warmed pipelines or a unit could not be
  /// admitted, prepared or recorded.
  std::vector<UnitOutcome> run(const Instance& inst, const InstanceContext& ctx, std::string* error = nullptr);
  std::function<void(std::uint32_t unit, std::uint32_t segment, gpu::Recording&)> before;
  std::function<bool(std::uint32_t unit, std::uint32_t segment)> fail;
  /// Called in each completed segment's onSegment hook, before its judgement, on the hook's thread: where an owner
  /// reads or holds a readback (Recording::holdReadback).
  std::function<void(std::uint32_t unit, std::uint32_t segment, gpu::Recording&)> hook;
  /// Writes a pool's header into record `k` of a judged point's readback, in the layer's bump layout, where the GPU
  /// would have.
  void words(gpu::Recording& rec, std::uint32_t slot, gpu::BumpCounterWords w, std::size_t k = 0);
  /// Releases the last run's frames (a retry's run first takes the frames it continues).
  void release();
  /// The last run's frames and recordings, per unit.
  std::vector<std::shared_ptr<gpu::Frame>> frames;
  std::vector<std::shared_ptr<gpu::Recording>> recordings;
  gpu::trace::TraceDevice& trace() { return *td_; }

 private:
  gpu::trace::TraceDevice* td_;
};

}  // namespace palladion::graph::test
