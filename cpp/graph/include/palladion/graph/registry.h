// The registry (C12 N3, contract NX8): node kinds, their implementations, the built-in presets' lines per node kind and
// device class, and the tuning fields. New code beside cpp/rhi's VariantRegistry, which stays as it is for the present
// path until N7 removes it; the two key by different things (pass and backend there; node kind and device class here).
//
// A child registers in one function the engine calls when it builds its registry, e.g.
//   void registerView3d(graph::Registry& r) {
//     r.add_kind(view3d_kind());
//     r.add_implementation({"engine.view3d", "abuf", {AppleTile, VulkanCore}, {subgroup32, msaa4}, "abuf"});
//     r.add_implementation({"engine.view3d", "tile", {AppleTile}, {}, "tile"});
//     r.prefer("engine.view3d", AppleTile, {"tile", "abuf"});
//     r.prefer("engine.view3d", VulkanCore, {"abuf"});
//   }
// Registration is explicit (no static initialisers: a static library drops them). An implementation carries what
// resolution reads (kind, id, classes, needs, identity group) and its executable half (exec.h: forms, the plan fragment,
// sizes, record, judge, CPU work). One registered without an executable half resolves, and fails when it is lowered.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/graph/kind.h"
#include "palladion/gpu/device_class.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/schema.h"

namespace palladion::graph {

/// What an implementation needs beyond its class's guarantees (a subgroup of 32, 4x multisampling), as a named
/// predicate over the device's facts. Unmet, the preset fails to resolve, by name; nothing falls through.
struct Need {
  std::string name;
  std::function<bool(const gpu::DeviceFacts&)> holds;
};

struct Implementation {
  std::string kind;  // a registered node kind
  std::string id;    // stable; unique per kind
  std::vector<gpu::DeviceClass> classes;
  std::vector<Need> needs;
  /// The identity group: implementations of one kind in one group give the same bytes for every input, and only the
  /// group reaches the preset key. Empty: a group of one under the implementation's own id. The members of a group
  /// declare the same forms (what one member stored another reads); what differs between them is inside the node. A
  /// group of more than one member has a compare arm (graph-check) that runs every member on the same inputs.
  std::string group;
  /// The executable half (exec.h): the forms it writes and reads, and its functions.
  PortForms forms;
  Executable exec;

  const std::string& group_id() const { return group.empty() ? id : group; }
  bool runs_on(gpu::DeviceClass c) const;
};

/// A tuning field: outside the preset key, and so a field only with a registered sweep (the values `graph-check` runs,
/// showing equal bytes over each). Its default comes from the device's facts and the class the preset is resolved for.
struct TuningField {
  std::string name;
  std::function<std::uint64_t(const gpu::DeviceFacts&, gpu::DeviceClass)> default_value;
  std::vector<std::uint64_t> sweep;
};

/// What a registry holds, read-only: the readers of RegistrySnapshot and Registry. Its items (kinds, implementations,
/// forms, tuning fields, fused forms) are immutable once registered and shared, by pointer, between a builder and
/// every snapshot made from it, so a snapshot made from another plus a package's items copies pointers only.
class RegistryContent {
 public:
  const NodeKind* kind(std::string_view id) const;
  /// Every implementation, in registration order.
  const std::vector<std::shared_ptr<const Implementation>>& implementations() const { return implementations_; }
  /// The members of a kind's identity group, in registration order.
  std::vector<const Implementation*> members(std::string_view kind, std::string_view group) const;
  /// Every kind with an implementation, sorted.
  std::vector<std::string> implemented_kinds() const;
  /// The built-in presets' lines, in registration order.
  const std::vector<schema::ClassPreferenceT>& preferences() const { return preferences_; }
  const TuningField* tuning(std::string_view name) const;
  /// Every tuning field, sorted by name.
  std::vector<const TuningField*> tuning_fields() const;
  const Form* form(std::string_view id) const;
  /// Every fused form, sorted by id.
  std::vector<const FusedForm*> fused_forms() const;
  /// An implementation by kind and id, or null.
  const Implementation* implementation(std::string_view kind, std::string_view id) const;
  /// A hash of what the registry holds that a plan depends on: every kind's declaration (its id, stage, conversion,
  /// scene form, ports with their types and flags, parameters with their types and which are shape, ids port, identity
  /// input, entity rule, reuse and stochastic flag, and of its functions whether each is there), every implementation's
  /// kind, id, group, classes, needs' names, forms, modules (id and marks) and regional declaration, every form, every
  /// fused form, every tuning field's name, in registration order. The plan's memo is keyed by it, so the plans of two snapshots never
  /// mix. The functions themselves are code of the engine build, which the render epoch holds.
  const ir::Hash& content_hash() const { return content_; }
  /// How many items of each sort it holds (each an immutable item shared by pointer), and its preset lines (copied
  /// with the snapshot: the one part of a registry a freeze copies by value).
  struct Counts {
    std::size_t kinds = 0, implementations = 0, forms = 0, tuning = 0, fused = 0, lines = 0;
  };
  Counts counts() const {
    return {kinds_.size(), implementations_.size(), forms_.size(), tuning_.size(), fused_.size(), preferences_.size()};
  }

 protected:
  friend class Pipelines;  // warms from the items themselves, held, as their identity (exec.h)
  RegistryContent() = default;
  std::map<std::string, std::shared_ptr<const NodeKind>, std::less<>> kinds_;
  std::vector<std::shared_ptr<const Implementation>> implementations_;
  std::vector<schema::ClassPreferenceT> preferences_;
  std::map<std::string, std::shared_ptr<const TuningField>, std::less<>> tuning_;
  std::map<std::string, std::shared_ptr<const Form>, std::less<>> forms_;
  std::map<std::string, std::shared_ptr<const FusedForm>, std::less<>> fused_;
  ir::Hash content_;
};

/// A registry as frames read it: an immutable value, its content hash computed once (Registry::freeze). Everything a
/// frame does takes one: preset resolution (resolve_preset), lowering (lower, PlanMemo), warming (Pipelines::warm) and
/// instantiation (InstanceContext::registry), so nothing on a frame's path can be handed the builder, which a package
/// that opens changes. An instance holds the snapshot it was made against (Instance::registry), kept as long as the
/// instance is (until every recording made from it is done: instance.h), and its retry uses that one, not the newest. Shared by const pointer across threads.
class RegistrySnapshot final : public RegistryContent {
 private:
  friend class Registry;
  RegistrySnapshot() = default;
};

/// The way a snapshot is made: registration (an Owner's work, off every frame's path). A builder starts empty or from
/// a snapshot (a package's items on top of what the engine registered), and `freeze` makes the next snapshot, which
/// shares every item it did not add; making it takes no lock a frame's path takes, and frames reading earlier snapshots
/// go on reading them.
class Registry : public RegistryContent {
 public:
  Registry() = default;
  /// A builder holding what `base` holds, to extend it.
  explicit Registry(const RegistrySnapshot& base) : RegistryContent(base) {}
  /// The registry as it is now, as an immutable value. Null, with the reason in `error`, where a fused form's link names
  /// a member its group has not (ChainLink::member): the two may be registered in either order, so it is seen here.
  std::shared_ptr<const RegistrySnapshot> freeze(std::string* error = nullptr) const;

  /// Each refuses, with the reason in `error` and nothing registered: a kind that is not well formed or whose id is
  /// taken; an implementation of a kind not registered, with an empty or taken id, with no class, on a class the
  /// schema does not name (named_class), declaring a pipeline from a module that is not one of its modules, or joining
  /// a group that a registered fused form replaces with a module that lacks the noContract mark and that the form does
  /// not run too, or with a fit check (Executable::fits) where the form has none, unless the form's link names another
  /// member; a line on a class the
  /// schema does not name, for a kind or class that already has one, that is empty, or that names a group with no
  /// member registered for the class; a tuning field with an empty or taken name, no default or no sweep.
  bool add_kind(NodeKind k, std::string* error = nullptr);
  bool add_implementation(Implementation i, std::string* error = nullptr);
  /// The same implementation, by kind and id, with other modules in the places of its own: the same pipelines, made from those. For
  /// a package whose surfaces need more code of the shaders that are there. False where it is not registered.
  bool replace_modules(std::string_view kind, std::string_view id,
                       const std::function<std::shared_ptr<const gpu::ShaderModule>(const std::shared_ptr<const gpu::ShaderModule>&)>& by,
                       std::string* error = nullptr);
  bool prefer(std::string_view kind, gpu::DeviceClass c, std::initializer_list<std::string_view> groups,
              std::string* error = nullptr);
  /// In place of a line: a preset draws no node of the kind on the class, unless it names a group for it itself.
  bool leave_out(std::string_view kind, gpu::DeviceClass c, std::string* error = nullptr);
  bool add_tuning(TuningField f, std::string* error = nullptr);
  /// A form: refused when its id is empty or taken, it has no component, a texture component has no format or a byte
  /// component no record size, or is in stream memory. A surface form's components are the surface's planes, in order: a
  /// texture, or linear bytes.
  bool add_form(Form f, std::string* error = nullptr);
  /// A fused form: refused when its id is empty or taken, it both writes ids and is without them, its chain has fewer than two links, a link names a kind not
  /// registered, or a group with no member and names none (ChainLink::member), it runs on no class, a link after the
  /// first names a port its kind has not or a port reading other frames (same-frame lists need one step or an explicit reduction), a link's `absent` names a
  /// port its kind has not, the port it reads the chain on or one that cannot be absent, it declares a pipeline from
  /// outside its modules, a shader module of it or of a member it replaces (the one a link names, where it names one)
  /// lacks the layer's noContract mark (fusion's fourth condition) and is not one that both the form and a named member
  /// run (FusedForm), or a member it replaces has a fit check (Executable::fits) and it has none. Register it after the
  /// members of the groups it replaces; only a member it names may come later, and not where the form runs an unmarked
  /// module of it.
  bool add_fused(FusedForm f, std::string* error = nullptr);

 private:
  void extend(const std::vector<std::uint8_t>& item);
};

/// N3's own tuning fields (NX8's table): unfused, no_reuse, timed, lists_per_frame, slot_bytes_limit, dispatch_limit,
/// target_memory, capacities, band_bytes, dispatch_ns. `target_memory` is 0 for a frame target in device memory with a
/// copy out, 1 for one in readback memory. `band_bytes` is the bytes one row band of a run touches across the run's
/// products (L8), per class; 0 lowers every run whole-extent. `dispatch_ns` is the bound on one dispatch's estimated GPU
/// time (exec.h, Cost and CutAxis), 0 holding none: it changes the plan (through the tuning's hash) and no byte.
void register_graph_tuning(Registry& r);

/// `dispatch_ns`'s default on apple_tile (8 ms) and the most it may be set to there (25 ms, provisional). Resolution on
/// apple_tile refuses a value of 0 (no bound) or above that, by name.
inline constexpr std::uint64_t kAppleTileDispatchNs = 8'000'000;
inline constexpr std::uint64_t kDispatchNsCeiling = 25'000'000;

/// The hard ceiling on one compute dispatch's estimate, per class, in ns; 0: none. Separate from dispatch_ns and from
/// its tuning ceiling (kDispatchNsCeiling): a pass whose finest unit (its finest chunk, one row, or the whole pass with
/// no axis) estimates above dispatch_ns lowers as one over-bound chunk per finest unit, recorded (PassCut::over,
/// Instance::over_bound_chunks, the instance print and a named line of Instance::reports); a compute pass above its
/// class's hard ceiling is refused (Refusal::Kind::DispatchBound), whose remedy is a finer cut axis in the kind (CutAxis).
/// A render pass has none on any class: it is lowered and reported.
///   apple_tile: 25 ms, provisional, for a price that says nothing of its margin: some lie within a few hundredths of the
///     time measured, and reads far apart can take 2.3 times theirs (cpp/render/package/src/node.cpp). 150 ms for a price
///     that covers twice the time (kAppleTileHardDispatchTwiceNs). What is known of when Metal ends a dispatch, all on one
///     M2 Pro (C12 N2's plan, 2026-12-14):
///     - The limit is on one dispatch and not on a submission: dispatches of a few ms never failed in submissions of up
///       to about 0.9 s.
///     - Single dispatches of up to about 150 ms ended well 360 times of 360, and under API validation all did up to
///       about 0.5 s; of about 1 s, three in ten were ended. With the shaders validated too, one in 20 was at 0.5 s.
///       KosmicKrisp (Vulkan on Metal) was fine at 0.2 s, 20 times of 20, and lost the device at 0.5 s.
///     - It has no fixed length: a dispatch of about 5 s was ended after about 0.1 s of its time, and another time ran to
///       its end. That 0.1 s was once read as the shortest dispatch that Metal ends, and the 25 ms set from it.
///     Not covered: a dispatch after a pause, or beside other work on the GPU; 0.5 s and more without validation; other
///     Apple GPUs; and #341's rare timeouts of short work, unexplained.
///   vulkan_core: none. dispatch_ns defaults to 0 there, so the cut checks no bound; no per-dispatch limit is measured
///     on the L4, today's lowering never refuses there, and the gate's NVIDIA hosts drive no display; if a
///     display-driving Vulkan host ever joins the gate, its ceiling is measured then.
inline constexpr std::uint64_t kAppleTileHardDispatchNs = 25'000'000;
constexpr std::uint64_t hard_dispatch_ns(gpu::DeviceClass c) {
  switch (c) {
    case gpu::DeviceClass::AppleTile: return kAppleTileHardDispatchNs;
    case gpu::DeviceClass::VulkanCore: return 0;
  }
  return 0;
}

/// The hard ceiling of a price that covers twice the time (Cost::Fs::covering_twice), per class, in ns; 0: the class's own
/// stands. On apple_tile 150 ms, provisional: such a price is at least twice the median lap of every chunk it was timed at,
/// so that is about 75 ms of the GPU's time, half of the longest dispatch that never failed there.
inline constexpr std::uint64_t kAppleTileHardDispatchTwiceNs = 150'000'000;
constexpr std::uint64_t hard_dispatch_twice_ns(gpu::DeviceClass c) {
  return c == gpu::DeviceClass::AppleTile ? kAppleTileHardDispatchTwiceNs : 0;
}

/// A Vulkan device whose hard ceiling was measured: the adapter it is named by (DeviceFacts::adapter, exactly), the
/// driver it was measured under (recorded, not matched: a driver update does not lift a safety limit) and the ceiling
/// in ns, not 0.
struct MeasuredCeiling {
  std::string_view adapter, driver;
  std::uint64_t ns = 0;
};
/// The measured Vulkan devices: none yet. An entry holds every kind on its device, so it lands only with its rows run
/// under it (C12 N3's plan, item `C`).
inline constexpr std::array<MeasuredCeiling, 0> kMeasuredVulkanCeilings{};
/// The hard ceiling on a device: its class's figure, or on a Vulkan device `measured` names, that entry's; every other
/// Vulkan device keeps none. A safety limit, so no tuning and no preset moves it. An instance reads it from its device's
/// facts (one with no device, to inspect only, from its class); the one-argument form is for code with no device at
/// hand, and is every device's answer while nothing is measured.
std::uint64_t hard_dispatch_ns(gpu::DeviceClass c, const gpu::DeviceFacts& facts,
                               std::span<const MeasuredCeiling> measured = kMeasuredVulkanCeilings);
/// The bound an instance cuts its passes by: the smaller of dispatch_ns and the hard ceiling, of those that are not 0
/// (0: neither holds one). So a device with a ceiling is cut within it though its preset sets no bound.
constexpr std::uint64_t held_dispatch_ns(std::uint64_t dispatch_ns, std::uint64_t ceiling_ns) {
  return !dispatch_ns ? ceiling_ns : !ceiling_ns ? dispatch_ns : dispatch_ns < ceiling_ns ? dispatch_ns : ceiling_ns;
}

}  // namespace palladion::graph
