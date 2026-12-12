#include "palladion/graph/registry.h"

#include "palladion/graph/preset.h"

#include <algorithm>
#include <set>

namespace palladion::graph {

namespace {

bool fail(std::string* error, std::string m) {
  if (error) *error = std::move(m);
  return false;
}

const char* class_name(gpu::DeviceClass c) { return gpu::className(c); }

}  // namespace

bool Implementation::runs_on(gpu::DeviceClass c) const {
  return std::find(classes.begin(), classes.end(), c) != classes.end();
}

bool Registry::add_kind(NodeKind k, std::string* error) {
  if (!well_formed(k, error)) return false;
  if (kinds_.count(k.id)) return fail(error, "kind '" + k.id + "' is registered already");
  std::string id = k.id;
  kinds_.emplace(std::move(id), std::move(k));
  return true;
}

bool Registry::add_implementation(Implementation i, std::string* error) {
  if (!kind(i.kind)) return fail(error, "implementation '" + i.id + "' of kind '" + i.kind + "', which is not registered");
  if (i.id.empty()) return fail(error, "an implementation of kind '" + i.kind + "' with an empty id");
  if (i.classes.empty()) return fail(error, "implementation '" + i.id + "' of kind '" + i.kind + "' runs on no class");
  for (gpu::DeviceClass c : i.classes)
    if (!named_class(c))
      return fail(error, "implementation '" + i.id + "' of kind '" + i.kind + "' runs on class " +
                             std::to_string(std::uint32_t(c)) + ", which is no device class");
  for (const Implementation& x : implementations_)
    if (x.kind == i.kind && x.id == i.id)
      return fail(error, "implementation '" + i.id + "' of kind '" + i.kind + "' is registered already");
  for (const Need& n : i.needs)
    if (n.name.empty() || !n.holds)
      return fail(error, "implementation '" + i.id + "' of kind '" + i.kind + "' has a need with no name or predicate");
  implementations_.push_back(std::move(i));
  return true;
}

bool Registry::prefer(std::string_view kind_id, gpu::DeviceClass c, std::initializer_list<std::string_view> groups,
                      std::string* error) {
  const std::string k(kind_id);
  if (!kind(k)) return fail(error, "a line for kind '" + k + "', which is not registered");
  if (!named_class(c))
    return fail(error, "a line for kind '" + k + "' on class " + std::to_string(std::uint32_t(c)) +
                           ", which is no device class");
  if (groups.size() == 0) return fail(error, "an empty line for kind '" + k + "' on " + class_name(c));
  for (const auto& line : preferences_)
    if (line.node == k && line.device_class == schema_class(c))
      return fail(error, "kind '" + k + "' has a line for " + class_name(c) + " already");
  schema::ClassPreferenceT line;
  line.node = k;
  line.device_class = schema_class(c);
  for (std::string_view g : groups) {
    bool on_class = false;
    for (const Implementation* m : members(k, g)) on_class |= m->runs_on(c);
    if (!on_class)
      return fail(error, "the line of kind '" + k + "' on " + class_name(c) + " names group '" + std::string(g) +
                             "', which has no member registered for the class");
    line.implementations.emplace_back(g);
  }
  preferences_.push_back(std::move(line));
  return true;
}

bool Registry::add_tuning(TuningField f, std::string* error) {
  if (f.name.empty()) return fail(error, "a tuning field with an empty name");
  if (tuning_.count(f.name)) return fail(error, "tuning field '" + f.name + "' is registered already");
  if (!f.default_value) return fail(error, "tuning field '" + f.name + "' has no default");
  if (f.sweep.empty()) return fail(error, "tuning field '" + f.name + "' has no sweep");
  std::string name = f.name;
  tuning_.emplace(std::move(name), std::move(f));
  return true;
}

const NodeKind* Registry::kind(std::string_view id) const {
  auto it = kinds_.find(id);
  return it == kinds_.end() ? nullptr : &it->second;
}

std::vector<const Implementation*> Registry::members(std::string_view kind_id, std::string_view group) const {
  std::vector<const Implementation*> out;
  for (const Implementation& i : implementations_)
    if (i.kind == kind_id && i.group_id() == group) out.push_back(&i);
  return out;
}

std::vector<std::string> Registry::implemented_kinds() const {
  std::set<std::string> s;
  for (const Implementation& i : implementations_) s.insert(i.kind);
  return {s.begin(), s.end()};
}

const TuningField* Registry::tuning(std::string_view name) const {
  auto it = tuning_.find(name);
  return it == tuning_.end() ? nullptr : &it->second;
}

std::vector<const TuningField*> Registry::tuning_fields() const {
  std::vector<const TuningField*> out;
  for (const auto& [name, f] : tuning_) out.push_back(&f);
  return out;
}

void register_graph_tuning(Registry& r) {
  const auto constant = [](std::uint64_t v) { return [v](const gpu::DeviceFacts&) { return v; }; };
  r.add_tuning({"unfused", constant(0), {0, 1}});
  r.add_tuning({"no_reuse", constant(0), {0, 1}});
  r.add_tuning({"timed", constant(0), {0, 1}});
  r.add_tuning({"lists_per_frame", constant(1), {1, 2, 3, 4}});
  r.add_tuning({"slot_bytes_limit", [](const gpu::DeviceFacts& f) { return f.limits.maxSlotBytes; },
                {std::uint64_t(1) << 16, std::uint64_t(1) << 20, std::uint64_t(1) << 24}});
  r.add_tuning({"dispatch_limit", [](const gpu::DeviceFacts& f) { return std::uint64_t(f.limits.maxDispatch[0]); },
                {64, 1024, 65535}});
  r.add_tuning({"target_memory", [](const gpu::DeviceFacts& f) { return std::uint64_t(f.unifiedMemory ? 1 : 0); },
                {0, 1}});
  r.add_tuning({"capacities", constant(1), {0, 1}});
}

}  // namespace palladion::graph
