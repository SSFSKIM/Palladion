// The resolved preset on the new path (C12 N3, contract NX8): a preset resolved by device class into a ClassPreset,
// whose canonical hash is the preset key, so the class enters the render key through it. Beside
// cpp/rhi/include/palladion/rhi/preset.h, which is not edited and resolves the present path's ResolvedPreset.
//
// A preset's line is per node kind and device class: an ordered list of identity-group ids (FD8's list, with "pass"
// read as node kind, "backend" as class and "variant" as a group of implementations that cannot differ in a byte).
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/graph/registry.h"
#include "palladion/ir/hash.h"

namespace palladion::graph {

/// The device class in the schema's terms (schema::DeviceClass, a key field of ClassPreset) and in the layer's
/// (gpu::DeviceClass, which cpp/gpu keeps without the schema's header): the one place the two are mapped. A schema value
/// that names no class of the layer (`unset`, or one the layer lacks) maps to none.
schema::DeviceClass schema_class(gpu::DeviceClass c);
std::optional<gpu::DeviceClass> gpu_class(schema::DeviceClass c);
/// Whether the schema names the layer's class `c` (so that schema_class does not truncate it or map it to `unset`).
bool named_class(gpu::DeviceClass c);

/// The built-in presets are "preview", "master-1080p", "master-4k" and "shared". Their lines are the registry's, except
/// "shared"'s, which pins each kind to one group with a member on every class (the first whose members need nothing,
/// else the first), on every class's line; and except the line of kExprSurface, whose group the preset's own evaluator
/// names (expr_group), whatever line the registry holds for it; so is that of every other kind whose line is "tape" alone,
/// for its members ask formulas too. "shared" keeps its rule there, and has to arrive at the
/// group its setting names, or it does not resolve.
/// The kind whose groups are the expression evaluators, "tape" and "kernel": they differ in bytes, so a preset's
/// `expr_evaluator` and its line both say what is drawn, and must say the same. This library names the kind and does
/// not register it; where no package does, no preset has a line for it. Whoever registers it registers "tape", whose
/// members need nothing, before "kernel", or gives a member of "kernel" a need: "shared" pins the first group that needs
/// nothing, and its setting names the tape.
inline constexpr std::string_view kExprSurface = "engine.expr_surface";
/// The same evaluators over the points of a mesh: whatever is said of kExprSurface is said of this.
inline constexpr std::string_view kExprBend = "engine.bend";
/// And over them once for each form that rows of a table say.
inline constexpr std::string_view kExprForms = "engine.forms";
inline bool by_evaluator(std::string_view kind) { return kind == kExprSurface || kind == kExprBend || kind == kExprForms; }
/// The group of kExprSurface an evaluator is; "" for a value the schema does not name.
std::string_view expr_group(schema::ExprEvaluator e);

std::vector<std::string> builtin_preset_names();
std::optional<schema::PresetT> builtin_preset(std::string_view name, const RegistrySnapshot& registry);

struct ResolvedPreset {
  schema::ClassPresetT table;   // implementations sorted by kind, one per kind implemented on the class
  std::vector<std::uint8_t> buffer;  // the table as a finished FlatBuffer (root ClassPreset)
  ir::Hash key;                 // the preset key: canonical hash of the table
  /// Per kind, the members of its group whose needs hold, in registration order: the chooser picks among them.
  std::vector<std::pair<std::string, std::vector<std::string>>> runnable;

  /// The group resolved for `kind` ("" for a kind the class does not implement).
  std::string_view group(std::string_view kind) const;
  /// A tuning field's resolved value; none for a name the registry does not hold. The one reading of an entry: the
  /// lowering reads each key through it (admission refuses a key given twice).
  std::optional<std::uint64_t> tuning(std::string_view name) const;
};

/// The one way a ClassPreset that did not come from resolve_preset enters (read back from a store, a file or the wire):
/// it verifies the buffer (root ClassPreset) and refuses, by name, an enum value or union member the schema does not
/// list (with its path), a table without settings, a device class that is
/// `unset` or that the layer does not name, an implementation with an empty node or group, a group of kExprSurface other
/// than the settings' evaluator's, and implementations that are
/// not sorted by node or hold a node twice, so that one resolved preset has one encoding and one key. On success the
/// table, its buffer packed afresh from the table (never the caller's bytes) and its key, as resolve_preset gives them,
/// with two differences only resolution can fill: no runnable members, and the tuning as stored, which may be absent
/// (resolution always fills it; `tuning()` then answers none). Tuning is outside the key either way.
std::optional<ResolvedPreset> admit_class_preset(std::span<const std::uint8_t> buffer, std::string* error = nullptr);

/// Resolves `preset` for a device of class `device_class` with `facts`. For each kind implemented on the class it takes
/// the first group of the kind's line for the class that has a member registered for the class; the group resolves
/// when at least one member's needs hold, and otherwise resolution fails naming the kind, each member and its unmet
/// need, never looking at a later entry of the line. It fails too, with the reason in `error`, when the settings are
/// missing, a line's class is `unset` or names no class of the layer, a kind has no line for the class, a (kind, class)
/// has two lines, a line names a kind or group the registry
/// does not hold, the group kExprSurface resolves to is not the settings' evaluator's (expr_group; by group, never by
/// member), `device_class` is no class the schema names, or the tuning names a field the registry holds no sweep for or names one twice. Each tuning field
/// takes the preset's value, else the default the facts and `device_class` give. On apple_tile it fails too when
/// `dispatch_ns` is 0 (no bound) or above its ceiling there, 25 ms (registry.h, kDispatchNsCeiling).
std::optional<ResolvedPreset> resolve_preset(const schema::PresetT& preset, const RegistrySnapshot& registry,
                                             gpu::DeviceClass device_class, const gpu::DeviceFacts& facts,
                                             std::string* error = nullptr);

}  // namespace palladion::graph
