#include "palladion/graph/preset.h"

#include "palladion/ir/reflect.h"
#include "palladion/ir/verifier.h"

#include <algorithm>
#include <map>
#include <memory>
#include <set>

namespace palladion::graph {

namespace {

constexpr gpu::DeviceClass kClasses[] = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};

std::optional<ResolvedPreset> fail(std::string* error, std::string m) {
  if (error) *error = std::move(m);
  return std::nullopt;
}

std::string class_name(schema::DeviceClass c) {
  const auto g = gpu_class(c);
  return g ? gpu::className(*g) : "class " + std::to_string(unsigned(c)) + " (" + schema::EnumNameDeviceClass(c) + ")";
}

}  // namespace

schema::DeviceClass schema_class(gpu::DeviceClass c) { return schema::DeviceClass(std::uint16_t(c)); }

bool named_class(gpu::DeviceClass c) { return gpu_class(schema_class(c)) == std::optional(c); }

std::optional<gpu::DeviceClass> gpu_class(schema::DeviceClass c) {
  switch (c) {
    case schema::DeviceClass::apple_tile: return gpu::DeviceClass::AppleTile;
    case schema::DeviceClass::vulkan_core: return gpu::DeviceClass::VulkanCore;
    default: return std::nullopt;
  }
}

std::string_view expr_group(schema::ExprEvaluator e) {
  switch (e) {
    case schema::ExprEvaluator::Tape: return "tape";
    case schema::ExprEvaluator::Kernel: return "kernel";
  }
  return {};
}

std::vector<std::string> builtin_preset_names() { return {"preview", "master-1080p", "master-4k", "shared"}; }

std::optional<schema::PresetT> builtin_preset(std::string_view name, const RegistrySnapshot& registry) {
  struct Builtin {
    std::string_view name;
    std::uint32_t width, height;
    schema::ExprEvaluator evaluator;
  };
  static constexpr Builtin kBuiltins[] = {
      {"preview", 1920, 1080, schema::ExprEvaluator::Tape},
      {"master-1080p", 1920, 1080, schema::ExprEvaluator::Kernel},
      {"master-4k", 3840, 2160, schema::ExprEvaluator::Kernel},
      {"shared", 1920, 1080, schema::ExprEvaluator::Tape},
  };
  for (const Builtin& b : kBuiltins) {
    if (b.name != name) continue;
    schema::PresetT p;
    p.name = name;
    p.settings = std::make_unique<schema::PresetSettingsT>();
    p.settings->output_width = b.width;
    p.settings->output_height = b.height;
    p.settings->samples_3d = 4;
    p.settings->shutter_steps = 1;
    p.settings->output_transform = "sRGB";
    p.settings->expr_evaluator = b.evaluator;
    p.settings->tier0_mode = schema::Tier0Mode::Hybrid64;
    if (name == "shared") {
      // One group per kind with a member on every class: the first whose members need nothing, else the first. A
      // device that cannot run it fails to resolve rather than switching to another group.
      for (const std::string& kind : registry.implemented_kinds()) {
        const auto left_out = [&](const schema::ClassPreferenceT& line) { return line.node == kind && line.implementations.empty(); };
        if (std::ranges::any_of(registry.preferences(), left_out)) {  // on one class: on every one, as the rest of this preset
          for (gpu::DeviceClass c : kClasses) {
            auto line = std::make_unique<schema::ClassPreferenceT>();
            line->node = kind, line->device_class = schema_class(c);
            p.class_preferences.push_back(std::move(line));
          }
          continue;
        }
        std::vector<std::string> groups;  // in registration order
        for (const auto& ip : registry.implementations())
          if (const Implementation& i = *ip; i.kind == kind && std::find(groups.begin(), groups.end(), i.group_id()) == groups.end())
            groups.push_back(i.group_id());
        const std::string* pick = nullptr;
        bool pick_needs = true;
        for (const std::string& g : groups) {
          bool every = true, needs = false;
          for (gpu::DeviceClass c : kClasses) {
            bool on = false;
            for (const Implementation* m : registry.members(kind, g)) on |= m->runs_on(c);
            every &= on;
          }
          for (const Implementation* m : registry.members(kind, g)) needs |= !m->needs.empty();
          if (every && (!pick || (pick_needs && !needs))) {
            pick = &g;
            pick_needs = needs;
          }
        }
        if (!pick) continue;
        for (gpu::DeviceClass c : kClasses) {
          auto line = std::make_unique<schema::ClassPreferenceT>();
          line->node = kind;
          line->device_class = schema_class(c);
          line->implementations = {*pick};
          p.class_preferences.push_back(std::move(line));
        }
      }
    } else {
      const std::string tape(expr_group(schema::ExprEvaluator::Tape));
      for (const schema::ClassPreferenceT& line : registry.preferences()) {
        if (by_evaluator(line.node)) continue;
        auto own = std::make_unique<schema::ClassPreferenceT>(line);
        if (own->implementations == std::vector{tape}) own->implementations = {std::string(expr_group(b.evaluator))};
        p.class_preferences.push_back(std::move(own));
      }
      for (const std::string_view kind : {kExprSurface, kExprBend, kExprForms})
        for (gpu::DeviceClass c : kClasses) {
          if (std::ranges::none_of(registry.implementations(), [&](const auto& i) { return i->kind == kind && i->runs_on(c); }))
            continue;
          auto line = std::make_unique<schema::ClassPreferenceT>();
          line->node = kind;
          line->device_class = schema_class(c);
          line->implementations = {std::string(expr_group(b.evaluator))};
          p.class_preferences.push_back(std::move(line));
        }
    }
    p.tuning = std::make_unique<schema::TuningT>();
    p.tuning->frames_in_flight = 3;
    p.tuning->copy_queue = true;
    p.tuning->worker_threads = 0;
    return p;
  }
  return std::nullopt;
}

std::string_view ResolvedPreset::group(std::string_view kind) const {
  for (const auto& v : table.implementations)
    if (v->node == kind) return v->group;
  return {};
}

std::optional<std::uint64_t> ResolvedPreset::tuning(std::string_view name) const {
  if (table.tuning)
    for (const auto& e : table.tuning->entries)
      if (e->name == name) return e->value;
  return std::nullopt;
}

std::optional<ResolvedPreset> admit_class_preset(std::span<const std::uint8_t> buffer, std::string* error) {
  flatbuffers::Verifier verifier(buffer.data(), buffer.size(), ir::verifier_options());
  if (!verifier.VerifyBuffer<schema::ClassPreset>(nullptr)) return fail(error, "not a ClassPreset buffer");
  const schema::ClassPreset& root = *flatbuffers::GetRoot<schema::ClassPreset>(buffer.data());
  // Verification checks no enum's range: a value no member names (a tier0_mode of 9) is refused here, with its path.
  if (const std::string at = ir::first_invalid_enum_or_union(ir::object_of<schema::ClassPreset>(),
                                                             reinterpret_cast<const flatbuffers::Table&>(root));
      !at.empty())
    return fail(error, "class preset: " + at);
  ResolvedPreset out;
  root.UnPackTo(&out.table);
  const schema::ClassPresetT& t = out.table;
  const std::string name = "class preset '" + t.name + "'";
  if (!t.settings) return fail(error, name + " has no settings");
  if (!gpu_class(t.device_class)) return fail(error, name + ": " + class_name(t.device_class) + " is no device class");
  for (std::size_t k = 0; k < t.implementations.size(); ++k) {
    const schema::ResolvedImplementationT& i = *t.implementations[k];
    if (i.node.empty()) return fail(error, name + ": implementation " + std::to_string(k) + " has an empty node");
    if (i.group.empty()) return fail(error, name + ": kind '" + i.node + "' has an empty group");
    if (k > 0 && !(t.implementations[k - 1]->node < i.node))
      return fail(error, name + ": kind '" + i.node + "' " +
                             (t.implementations[k - 1]->node == i.node ? "is held twice"
                                                                        : "is out of order after '" +
                                                                              t.implementations[k - 1]->node + "'"));
    const std::string_view named = expr_group(t.settings->expr_evaluator);
    const bool evaluates = by_evaluator(i.node) || i.group == expr_group(schema::ExprEvaluator::Tape) || i.group == expr_group(schema::ExprEvaluator::Kernel);
    if (evaluates && i.group != named)
      return fail(error, name + ": kind '" + i.node + "' resolved to group '" + i.group + "', and the settings' expr_evaluator names '" +
                             std::string(named) + "': the two differ in bytes, and one preset draws one of them");
  }
  // One entry for each tuning key, as resolution gives (any other reading would depend on which one a reader takes).
  if (t.tuning) {
    std::set<std::string_view> keys;
    for (const auto& e : t.tuning->entries)
      if (!keys.insert(e->name).second) return fail(error, name + ": tuning '" + e->name + "' is given twice");
  }
  // On apple_tile one dispatch is kept short (design 4.6), as resolution holds it: a dispatch_ns that is given is more
  // than 0 and at most kDispatchNsCeiling; one that is absent is the class default (the instance falls back to it).
  if (*gpu_class(t.device_class) == gpu::DeviceClass::AppleTile)
    if (const std::optional<std::uint64_t> ns = out.tuning("dispatch_ns"); ns && (*ns == 0 || *ns > kDispatchNsCeiling))
      return fail(error, name + ": tuning 'dispatch_ns' of " + std::to_string(*ns) +
                             " ns on apple_tile: a bound of more than 0 and at most 25 ms (25000000 ns) is held there");
  // The table packed afresh, as resolution packs it, so that one key has one stored form (no trailing bytes or
  // another vtable layout carried from the input).
  flatbuffers::FlatBufferBuilder fbb;
  fbb.Finish(schema::ClassPreset::Pack(fbb, &out.table));
  out.buffer.assign(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
  out.key = ir::canonical_hash(*flatbuffers::GetRoot<schema::ClassPreset>(out.buffer.data()));
  return out;
}

std::optional<ResolvedPreset> resolve_preset(const schema::PresetT& preset, const RegistrySnapshot& registry,
                                             gpu::DeviceClass device_class, const gpu::DeviceFacts& facts,
                                             std::string* error) {
  const std::string name = "preset '" + preset.name + "'";
  if (!named_class(device_class))
    return fail(error, name + ": resolved for class " + std::to_string(std::uint32_t(device_class)) +
                           ", which is no device class");
  const schema::DeviceClass cls = schema_class(device_class);
  const std::string on = gpu::className(device_class);
  if (!preset.settings) return fail(error, name + " has no settings");

  // Every line names what the registry holds, once per (kind, class).
  std::map<std::string, const schema::ClassPreferenceT*> lines;  // this class's, by kind
  std::set<std::pair<std::string, schema::DeviceClass>> seen;
  for (const auto& line : preset.class_preferences) {
    if (!gpu_class(line->device_class))
      return fail(error, name + ": kind '" + line->node + "' has a line for " + class_name(line->device_class) +
                             ", which is no device class");
    if (!seen.insert({line->node, line->device_class}).second)
      return fail(error, name + ": kind '" + line->node + "' has two lines for " + class_name(line->device_class));
    if (!registry.kind(line->node)) return fail(error, name + ": a line for kind '" + line->node + "', which is not registered");
    for (const std::string& g : line->implementations)
      if (registry.members(line->node, g).empty())
        return fail(error, name + ": kind '" + line->node + "' has no implementation group '" + g + "'");
    if (line->device_class == cls) lines[line->node] = line.get();
  }

  ResolvedPreset out;
  out.table.name = preset.name;
  out.table.settings = std::make_unique<schema::PresetSettingsT>(*preset.settings);
  out.table.device_class = cls;
  for (const std::string& kind : registry.implemented_kinds()) {  // sorted
    bool implemented = false;
    for (const auto& i : registry.implementations()) implemented |= i->kind == kind && i->runs_on(device_class);
    if (!implemented) continue;
    auto it = lines.find(kind);
    if (it == lines.end()) return fail(error, name + " has no " + on + " line for kind '" + kind + "'");
    if (it->second->implementations.empty()) continue;  // left out: a graph that holds one has no implementation of it
    // The first group with a member on the class ("first within the class's guarantees"); its needs are then checked,
    // and a later entry is never taken.
    const std::string* chosen = nullptr;
    std::vector<const Implementation*> on_class;
    for (const std::string& g : it->second->implementations) {
      on_class.clear();
      for (const Implementation* m : registry.members(kind, g))
        if (m->runs_on(device_class)) on_class.push_back(m);
      if (!on_class.empty()) {
        chosen = &g;
        break;
      }
    }
    if (!chosen) return fail(error, name + ": no group of the " + on + " line of kind '" + kind + "' runs on " + on);
    std::vector<std::string> runnable;
    std::string unmet;
    for (const Implementation* m : on_class) {
      std::string missing;
      for (const Need& n : m->needs)
        if (!n.holds(facts)) missing += (missing.empty() ? "" : ", ") + n.name;
      if (missing.empty())
        runnable.push_back(m->id);
      else
        unmet += (unmet.empty() ? "" : "; ") + ("'" + m->id + "' needs " + missing);
    }
    if (runnable.empty())
      return fail(error, name + ": kind '" + kind + "', group '" + *chosen + "' on " + on +
                             ": no member's needs hold on this device (" + unmet + ")");
    auto v = std::make_unique<schema::ResolvedImplementationT>();
    v->node = kind;
    v->group = *chosen;
    out.table.implementations.push_back(std::move(v));
    out.runnable.emplace_back(kind, std::move(runnable));
  }

  // Tuning: the three fields of the present path as given; every registered field the preset's value, else the
  // default the device's facts give; a name with no registered sweep is refused.
  out.table.tuning = std::make_unique<schema::TuningT>();
  std::map<std::string, std::uint64_t> given;
  if (preset.tuning) {
    out.table.tuning->frames_in_flight = preset.tuning->frames_in_flight;
    out.table.tuning->copy_queue = preset.tuning->copy_queue;
    out.table.tuning->worker_threads = preset.tuning->worker_threads;
    for (const auto& e : preset.tuning->entries) {
      if (!registry.tuning(e->name))
        return fail(error, name + ": tuning '" + e->name + "' is no field the registry holds a sweep for");
      if (!given.emplace(e->name, e->value).second) return fail(error, name + ": tuning '" + e->name + "' is given twice");
    }
  }
  for (const TuningField* f : registry.tuning_fields()) {  // sorted by name
    auto e = std::make_unique<schema::TuningEntryT>();
    e->name = f->name;
    auto it = given.find(f->name);
    e->value = it != given.end() ? it->second : f->default_value(facts, device_class);
    // On apple_tile one dispatch is kept short (design 4.6): a bound is held, and it is at most kDispatchNsCeiling.
    if (f->name == "dispatch_ns" && device_class == gpu::DeviceClass::AppleTile &&
        (e->value == 0 || e->value > kDispatchNsCeiling))
      return fail(error, name + ": tuning 'dispatch_ns' of " + std::to_string(e->value) +
                             " ns on apple_tile: a bound of more than 0 and at most 25 ms (25000000 ns) is held there");
    out.table.tuning->entries.push_back(std::move(e));
  }

  flatbuffers::FlatBufferBuilder fbb;
  fbb.Finish(schema::ClassPreset::Pack(fbb, &out.table));
  out.buffer.assign(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
  out.key = ir::canonical_hash(*flatbuffers::GetRoot<schema::ClassPreset>(out.buffer.data()));
  // What resolution returns, admission takes: the packed table goes through the one check, so a value no member of
  // its enum names (a native preset's tier0_mode of 9, copied with the settings) is refused here, by admission's path,
  // and a resolved preset can always be loaded again.
  std::string refused;
  if (!admit_class_preset(out.buffer, &refused)) return fail(error, name + ": " + refused);
  return out;
}

}  // namespace palladion::graph
