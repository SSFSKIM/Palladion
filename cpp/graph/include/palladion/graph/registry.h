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
// Registration is explicit (no static initialisers: a static library drops them). Implementations carry only what
// resolution reads here; their executable half (forms, plan fragments, record, judge) is M2's.
#pragma once
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/graph/kind.h"
#include "palladion/gpu/device_class.h"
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
  /// group reaches the preset key. Empty: a group of one under the implementation's own id.
  std::string group;

  const std::string& group_id() const { return group.empty() ? id : group; }
  bool runs_on(gpu::DeviceClass c) const;
};

/// A tuning field: outside the preset key, and so a field only with a registered sweep (the values `graph-check` runs,
/// showing equal bytes over each). Its default comes from the device's facts.
struct TuningField {
  std::string name;
  std::function<std::uint64_t(const gpu::DeviceFacts&)> default_value;
  std::vector<std::uint64_t> sweep;
};

class Registry {
 public:
  /// Each refuses, with the reason in `error` and nothing registered: a kind that is not well formed or whose id is
  /// taken; an implementation of a kind not registered, with an empty or taken id, with no class, or on a class the
  /// schema does not name (named_class); a line on a class the schema does not name, for a kind or class that already
  /// has one, that is empty, or that names a group with no member registered for the class; a
  /// tuning field with an empty or taken name, no default or no sweep.
  bool add_kind(NodeKind k, std::string* error = nullptr);
  bool add_implementation(Implementation i, std::string* error = nullptr);
  bool prefer(std::string_view kind, gpu::DeviceClass c, std::initializer_list<std::string_view> groups,
              std::string* error = nullptr);
  bool add_tuning(TuningField f, std::string* error = nullptr);

  const NodeKind* kind(std::string_view id) const;
  const std::vector<Implementation>& implementations() const { return implementations_; }
  /// The members of a kind's identity group, in registration order.
  std::vector<const Implementation*> members(std::string_view kind, std::string_view group) const;
  /// Every kind with an implementation, sorted.
  std::vector<std::string> implemented_kinds() const;
  /// The built-in presets' lines, in registration order.
  const std::vector<schema::ClassPreferenceT>& preferences() const { return preferences_; }
  const TuningField* tuning(std::string_view name) const;
  /// Every tuning field, sorted by name.
  std::vector<const TuningField*> tuning_fields() const;

 private:
  std::map<std::string, NodeKind, std::less<>> kinds_;
  std::vector<Implementation> implementations_;
  std::vector<schema::ClassPreferenceT> preferences_;
  std::map<std::string, TuningField, std::less<>> tuning_;
};

/// N3's own tuning fields (NX8's table): unfused, no_reuse, timed, lists_per_frame, slot_bytes_limit, dispatch_limit,
/// target_memory, capacities. `target_memory` is 0 for a frame target in device memory with a copy out, 1 for one in
/// readback memory.
void register_graph_tuning(Registry& r);

}  // namespace palladion::graph
