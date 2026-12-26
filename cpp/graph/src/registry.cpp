#include "palladion/graph/registry.h"

#include "palladion/graph/preset.h"

#include <algorithm>
#include <optional>
#include <set>
#include <variant>

#include "palladion/scene/encoder.h"

namespace palladion::graph {

namespace {

bool fail(std::string* error, std::string m) {
  if (error) *error = std::move(m);
  return false;
}

/// A pipeline an executable declares whose module is not one of its modules, by index, or none: the modules are what
/// the noContract check reads, so a pipeline from another module would make a kernel the check never saw.
std::optional<std::size_t> stray_pipeline(const Executable& e) {
  for (std::size_t k = 0; k < e.pipelines.size(); ++k) {
    const auto& m = std::visit([](const auto& d) -> const std::shared_ptr<const gpu::ShaderModule>& { return d.module; },
                               e.pipelines[k]);
    if (!m || std::find(e.modules.begin(), e.modules.end(), m) == e.modules.end()) return k;
  }
  return std::nullopt;
}

/// Whether two modules hold the same code, on both targets, whatever they are called. One with no code is only itself.
bool same_code(const std::shared_ptr<const gpu::ShaderModule>& a, const std::shared_ptr<const gpu::ShaderModule>& b) {
  if (a == b) return true;
  return a && b && !(a->spirv.empty() && a->msl.empty()) && a->spirv == b->spirv && a->msl == b->msl;
}

/// Whether all that `a` runs of its module `m` runs in `b` too: the same code, from the same entry points, by the same constants.
bool runs_too(const Executable& a, const std::shared_ptr<const gpu::ShaderModule>& m, const Executable& b) {
  if (std::none_of(b.modules.begin(), b.modules.end(), [&](const auto& x) { return same_code(m, x); })) return false;
  const auto module = [](const auto& p) { return std::visit([](const auto& d) { return d.module; }, p); };
  const auto constants = [](const auto& p) {
    auto c = std::visit([](const auto& d) { return d.constants; }, p);
    std::ranges::sort(c, {}, &gpu::ConstantValue::name);
    return c;
  };
  const auto entries = [](const auto& p) -> std::pair<std::string, std::string> {
    if (const auto* c = std::get_if<gpu::ComputePipelineDesc>(&p)) return {c->entry, {}};
    if (const auto* t = std::get_if<gpu::TilePipelineDesc>(&p)) return {t->entry, {}};
    const auto& r = std::get<gpu::RenderPipelineDesc>(p);
    return {r.vertex, r.fragment};
  };
  return std::all_of(a.pipelines.begin(), a.pipelines.end(), [&](const auto& p) {
    return module(p) != m || std::any_of(b.pipelines.begin(), b.pipelines.end(), [&](const auto& q) {
      return p.index() == q.index() && entries(p) == entries(q) && constants(p) == constants(q) && same_code(m, module(q));
    });
  });
}

/// Whether a pipeline of `e` runs an entry of `m` in Metal's relaxed math, whose divisions round as each kernel's compile has it.
bool relaxed(const Executable& e, const gpu::ShaderModule& m) {
  const auto marked = [&](const std::string& entry) {
    return std::any_of(m.entries.begin(), m.entries.end(), [&](const auto& x) { return x.relaxedMath && x.name == entry; });
  };
  return std::any_of(e.pipelines.begin(), e.pipelines.end(), [&](const auto& p) {
    if (std::visit([](const auto& d) { return d.module.get(); }, p) != &m) return false;
    if (const auto* c = std::get_if<gpu::ComputePipelineDesc>(&p)) return marked(c->entry);
    if (const auto* t = std::get_if<gpu::TilePipelineDesc>(&p)) return marked(t->entry);
    const auto& r = std::get<gpu::RenderPipelineDesc>(p);
    return marked(r.vertex) || marked(r.fragment);
  });
}

/// A module of `e` that `shared` does not excuse and that lacks the noContract mark or, where `metal`, runs in relaxed math,
/// by name and with which it is, or "".
template <class Shared>
std::string unmarked(const Executable& e, bool metal, const Shared& shared) {
  for (const auto& m : e.modules) {
    if (!m) return "'(null)' lacks the noContract mark";
    if (shared(m)) continue;
    if (!m->noContract) return "'" + m->id + "' lacks the noContract mark";
    if (metal && relaxed(e, *m)) return "'" + m->id + "' has a relaxed entry ([RelaxedMath])";
  }
  return {};
}

bool on_metal(const std::vector<gpu::DeviceClass>& classes) {
  return std::find(classes.begin(), classes.end(), gpu::DeviceClass::AppleTile) != classes.end();
}

const char* class_name(gpu::DeviceClass c) { return gpu::className(c); }

/// The bytes one registered item adds to the registry's content hash.
class Item {
 public:
  explicit Item(std::uint8_t tag) { u8(tag); }
  Item& u8(std::uint8_t v) {
    b.push_back(v);
    return *this;
  }
  Item& u32(std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back(std::uint8_t(v >> (8 * i)));
    return *this;
  }
  Item& text(std::string_view s) {
    u32(std::uint32_t(s.size()));
    b.insert(b.end(), s.begin(), s.end());
    return *this;
  }
  Item& form(const Form& f) {
    text(f.id).text(f.rounding).u8(f.surface).u32(std::uint32_t(f.components.size()));
    for (const Component& c : f.components)
      text(c.name).u8(std::uint8_t(c.kind)).u32(std::uint32_t(c.format)).u32(c.usage).u32(c.record_bytes).u8(std::uint8_t(c.memory));
    // What defines a component, only where one does, after everything else, so that a form with none keeps its item.
    for (std::size_t k = 0; k < f.components.size(); ++k)
      if (const std::string& by = f.components[k].defined_by; !by.empty()) u32(std::uint32_t(k)).text(by);
    for (std::size_t k = 0; k < f.components.size(); ++k)
      if (f.components[k].samples != 1) u32(~0u).text("samples").u32(std::uint32_t(k)).u32(f.components[k].samples);
    for (std::size_t k = 0; k < f.components.size(); ++k)
      if (f.components[k].levels) u32(~0u).text("levels").u32(std::uint32_t(k));
    if (f.names_inputs) u32(~0u).text("names inputs");
    if (f.lies_as_inputs) u32(~0u).text("lies as inputs");
    return *this;
  }
  Item& raster(const Raster& r) {
    u32(r.view).u8(std::uint8_t(r.grid.kind)).u32(r.grid.num).u32(r.grid.den).u32(r.grid.width).u32(r.grid.height);
    u8(r.pattern.has_value()).u32(r.pattern.value_or(0));
    return *this;
  }
  /// Everything a kind declares that is data (what the lowering, canonical() and the type rules read); of its functions
  /// (output, identity, reach), only whether each is there, since they are code of the engine build. Each port's
  /// ids_reads is data and enters by its value, so the plan memo, keyed by this hash, tells declarations apart.
  Item& kind(const NodeKind& k) {
    text(k.id).u8(std::uint8_t(k.stage)).u8(std::uint8_t(k.conversion)).u8(std::uint8_t(k.scene_form));
    u32(std::uint32_t(k.inputs.size()));
    for (const PortDecl& p : k.inputs) {
      text(p.name).u8(std::uint8_t(p.domain)).u8(std::uint8_t(p.structure)).u8(std::uint8_t(p.coverage));
      u8(p.raster.has_value());
      if (p.raster) raster(*p.raster);
      u8(p.list).u8(p.optional).u8(p.resampled).u8(p.other_frames).u8(std::uint8_t(p.ids_reads));
    }
    u32(std::uint32_t(k.params.size()));
    for (const ParamDecl& d : k.params) {
      text(d.name).u8(std::uint8_t(d.type)).u8(d.count).u8(d.shape).u32(std::uint32_t(d.values.size()));
      for (std::uint32_t v : d.values) u32(v);
      if (d.derived) u8(1);  // only when declared, as frame_cache below
    }
    u8(bool(k.output)).u8(k.ids).u8(k.identity.has_value()).u32(k.identity ? std::uint32_t(k.identity->input) : 0);
    u8(bool(k.reach)).u8(k.entity.has_value()).u8(k.entity ? std::uint8_t(*k.entity) : 0);
    u8(std::uint8_t(k.reuse)).u8(k.stochastic);
    if (k.frame_cache) u8(1);  // only when declared, so no other kind's item moves
    for (std::size_t p = 0; p < k.inputs.size(); ++p)
      if (k.inputs[p].other_contexts) u8(2).u32(std::uint32_t(p));  // likewise
    for (std::size_t p = 0; p < k.inputs.size(); ++p)
      if (k.inputs[p].tables) u8(3).u32(std::uint32_t(p));
    for (std::size_t p = 0; p < k.inputs.size(); ++p)
      if (k.inputs[p].derived) u8(4).u32(std::uint32_t(p));
    return *this;
  }
  Item& exec(const Executable& e) {
    u32(std::uint32_t(e.modules.size()));
    for (const auto& m : e.modules) text(m ? m->id : "").u8(m && m->noContract).u8(m && m->mutationSafe);
    for (const auto& m : e.modules)
      if (m && relaxed(e, *m)) text("relaxed math").text(m->id);  // only where there is one, so no other item moves
    u8(e.pointwise.has_value());
    if (e.pointwise) text(e.pointwise->function).text(e.pointwise->rounding);
    u8(e.regional);  // a plan's runs follow it (L8)
    if (e.plan_published) text("plan published");
    return *this;
  }
  std::vector<std::uint8_t> b;
};

bool form_known(const RegistryContent& r, const std::string& id) { return id.empty() || r.form(id); }

}  // namespace

void Registry::extend(const std::vector<std::uint8_t>& item) {
  content_ = scene::Encoder("palladion.graph.registry.v1").hash(content_).u64(item.size()).raw(item.data(), item.size()).done();
}

bool Implementation::runs_on(gpu::DeviceClass c) const {
  return std::find(classes.begin(), classes.end(), c) != classes.end();
}

bool Registry::add_kind(NodeKind k, std::string* error) {
  if (!well_formed(k, error)) return false;
  if (kinds_.count(k.id)) return fail(error, "kind '" + k.id + "' is registered already");
  std::string id = k.id;
  extend(Item(1).kind(k).b);
  kinds_.emplace(std::move(id), std::make_shared<const NodeKind>(std::move(k)));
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
  for (const auto& xp : implementations_)
    if (const Implementation& x = *xp; x.kind == i.kind && x.id == i.id)
      return fail(error, "implementation '" + i.id + "' of kind '" + i.kind + "' is registered already");
  for (const Need& n : i.needs)
    if (n.name.empty() || !n.holds)
      return fail(error, "implementation '" + i.id + "' of kind '" + i.kind + "' has a need with no name or predicate");
  const NodeKind& k = *kind(i.kind);
  const std::string who = "implementation '" + i.id + "' of kind '" + i.kind + "'";
  if (auto k2 = stray_pipeline(i.exec))
    return fail(error, who + " declares pipeline " + std::to_string(*k2) + " from a module that is not one of its modules");
  if (!form_known(*this, i.forms.main) || !form_known(*this, i.forms.ids))
    return fail(error, who + " writes a form that is not registered");
  if (const Form* main = form(i.forms.main); main && main->lies_as_inputs && k.reuse != Reuse::Frame)
    return fail(error, who + " writes form '" + main->id + "', which is read by the places of the kind's inputs, and the kind is kept from frame to " +
                           "frame (Reuse::Shared): its inputs may be made again and lie otherwise");
  if (!i.forms.ids.empty() && !k.ids) return fail(error, who + " names an ids form, and the kind has no ids port");
  if (const Form* ids = form(i.forms.ids))
    for (const Component& c : ids->components)
      if (!c.defined_by.empty())
        return fail(error, who + " writes its ids in form '" + ids->id + "', whose component '" + c.name +
                               "' is defined only where '" + c.defined_by +
                               "' says so (Component::defined_by): the lowering checks no reader of ids for that");
  if (!i.forms.inputs.empty() && i.forms.inputs.size() != k.inputs.size())
    return fail(error, who + " names forms for " + std::to_string(i.forms.inputs.size()) + " input ports of " +
                           std::to_string(k.inputs.size()));
  for (const auto& port : i.forms.inputs)
    for (const std::string& f : port)
      if (!form(f)) return fail(error, who + " reads form '" + f + "', which is not registered");
  for (std::size_t p = 0; p < i.forms.inputs.size(); ++p)
    if (k.inputs[p].structure == Structure::Records)
      for (const std::string& f : i.forms.inputs[p])
        if (!read_whole(*form(f)))
          return fail(error, who + " reads form '" + f + "' on port '" + k.inputs[p].name +
                                 "', which reads Records: a table is stored in bytes, or in a texture with levels");
  for (const auto& xp : implementations_)
    if (const Implementation& x = *xp; x.kind == i.kind && x.group_id() == i.group_id() && !(x.forms == i.forms))
      return fail(error, who + " declares other forms than '" + x.id + "', a member of its identity group '" +
                             i.group_id() + "': what one member stores another must read");
  for (const auto& [fid, f] : fused_)
    for (const ChainLink& link : f->chain)
      if (link.kind == i.kind && link.group == i.group_id() && (link.member.empty() || link.member == i.id) && i.exec.fits &&
          !f->exec.fits)
        return fail(error, who + " joins group '" + link.group + "' with a fit check (Executable::fits), and fused form '" +
                               fid + "', which replaces the group, has none: it would count as always fitting");
  for (const auto& [fid, f] : fused_)
    for (const ChainLink& link : f->chain)
      if (link.kind == i.kind && link.group == i.group_id() && (link.member.empty() || link.member == i.id))
        if (const std::string m = unmarked(i.exec, on_metal(i.classes) && on_metal(f->classes), [&](const auto& x) { return !link.member.empty() && runs_too(i.exec, x, f->exec); });
            !m.empty())
          return fail(error, who + " joins group '" + link.group + "', which fused form '" + fid +
                                 "' replaces, and its module " + m);
  Item item(2);
  item.text(i.kind).text(i.id).text(i.group_id()).u32(std::uint32_t(i.classes.size()));
  for (gpu::DeviceClass c : i.classes) item.u32(std::uint32_t(c));
  item.u32(std::uint32_t(i.needs.size()));
  for (const Need& n : i.needs) item.text(n.name);
  item.text(i.forms.main).text(i.forms.ids).u32(std::uint32_t(i.forms.inputs.size()));
  for (const auto& port : i.forms.inputs) {
    item.u32(std::uint32_t(port.size()));
    for (const std::string& f : port) item.text(f);
  }
  item.exec(i.exec);
  extend(item.b);
  implementations_.push_back(std::make_shared<const Implementation>(std::move(i)));
  return true;
}

bool Registry::replace_modules(std::string_view kind_id, std::string_view id,
                               const std::function<std::shared_ptr<const gpu::ShaderModule>(const std::shared_ptr<const gpu::ShaderModule>&)>& by,
                               std::string* error) {
  const auto at = std::ranges::find_if(implementations_, [&](const auto& x) { return x->kind == kind_id && x->id == id; });
  if (at == implementations_.end()) return fail(error, "no implementation '" + std::string(id) + "' of kind '" + std::string(kind_id) + "' to change");
  Implementation changed = **at;
  for (auto& m : changed.exec.modules) m = by(m);
  for (auto& p : changed.exec.pipelines) std::visit([&](auto& d) { d.module = by(d.module); }, p);
  if (auto stray = stray_pipeline(changed.exec)) return fail(error, "implementation '" + std::string(id) + "' declares pipeline " + std::to_string(*stray) + " from a module that is not one of its modules");
  Item item(6);
  item.text(changed.kind).text(changed.id).exec(changed.exec);
  extend(item.b);
  *at = std::make_shared<const Implementation>(std::move(changed));  // in its place: which comes first is a choice
  return true;
}

bool Registry::prefer(std::string_view kind_id, gpu::DeviceClass c, std::initializer_list<std::string_view> groups,
                      std::string* error) {
  if (groups.size() == 0) return fail(error, "an empty line for kind '" + std::string(kind_id) + "' on " + class_name(c));
  if (!leave_out(kind_id, c, error)) return false;
  schema::ClassPreferenceT line = std::move(preferences_.back());
  preferences_.pop_back();
  for (std::string_view g : groups) {
    bool on_class = false;
    for (const Implementation* m : members(line.node, g)) on_class |= m->runs_on(c);
    if (!on_class)
      return fail(error, "the line of kind '" + line.node + "' on " + class_name(c) + " names group '" + std::string(g) +
                             "', which has no member registered for the class");
    line.implementations.emplace_back(g);
  }
  preferences_.push_back(std::move(line));
  return true;
}

bool Registry::leave_out(std::string_view kind_id, gpu::DeviceClass c, std::string* error) {
  const std::string k(kind_id);
  if (!kind(k)) return fail(error, "a line for kind '" + k + "', which is not registered");
  if (!named_class(c))
    return fail(error, "a line for kind '" + k + "' on class " + std::to_string(std::uint32_t(c)) +
                           ", which is no device class");
  for (const auto& line : preferences_)
    if (line.node == k && line.device_class == schema_class(c))
      return fail(error, "kind '" + k + "' has a line for " + class_name(c) + " already");
  schema::ClassPreferenceT line;
  line.node = k;
  line.device_class = schema_class(c);
  preferences_.push_back(std::move(line));
  return true;
}

bool Registry::add_tuning(TuningField f, std::string* error) {
  if (f.name.empty()) return fail(error, "a tuning field with an empty name");
  if (tuning_.count(f.name)) return fail(error, "tuning field '" + f.name + "' is registered already");
  if (!f.default_value) return fail(error, "tuning field '" + f.name + "' has no default");
  if (f.sweep.empty()) return fail(error, "tuning field '" + f.name + "' has no sweep");
  std::string name = f.name;
  extend(Item(3).text(name).b);
  tuning_.emplace(std::move(name), std::make_shared<const TuningField>(std::move(f)));
  return true;
}

bool Registry::add_form(Form f, std::string* error) {
  if (f.id.empty()) return fail(error, "a form with an empty id");
  if (forms_.count(f.id)) return fail(error, "form '" + f.id + "' is registered already");
  if (f.components.empty()) return fail(error, "form '" + f.id + "' has no component");
  for (const Component& c : f.components) {
    if (c.kind == gpu::SlotKind::Structure && (f.surface || c.record_bytes || c.memory != gpu::Memory::Scratch))
      return fail(error, "form '" + f.id + "': structure component '" + c.name +
                             "' in a surface, with a record size or in other memory than Scratch");
    if (f.names_inputs && c.kind != gpu::SlotKind::Structure)
      return fail(error, "form '" + f.id + "' says its structures name its inputs' (Form::names_inputs), and its component '" +
                             c.name + "' is no structure");
    if (c.samples != 1 && (!c.samples || c.kind != gpu::SlotKind::Texture || f.surface))
      return fail(error, "form '" + f.id + "': component '" + c.name + "' with " + std::to_string(c.samples) +
                             " samples: only a texture that is no surface's plane has several, and none has 0");
    if (c.levels && (c.kind != gpu::SlotKind::Texture || c.samples != 1 || f.surface))
      return fail(error, "form '" + f.id + "': component '" + c.name + "' has levels, which only a texture of one sample that is no surface's plane has");
    if (c.kind == gpu::SlotKind::Texture && c.format == gpu::Format::Undefined)
      return fail(error, "form '" + f.id + "': texture component '" + c.name + "' has no format");
    if (c.kind == gpu::SlotKind::Bytes && c.record_bytes == 0)
      return fail(error, "form '" + f.id + "': byte component '" + c.name + "' has no record size");
    if (c.kind == gpu::SlotKind::Bytes && c.memory == gpu::Memory::Stream)
      return fail(error, "form '" + f.id + "': byte component '" + c.name + "' in stream memory, which only the CPU writes");
    if (c.defined_by.empty()) continue;
    const std::string where = "form '" + f.id + "': component '" + c.name + "' is defined by '" + c.defined_by + "', ";
    const auto named = [&](const Component& x) { return x.name == c.defined_by; };
    const auto by = std::find_if(f.components.begin(), f.components.end(), named);
    if (by == f.components.end()) return fail(error, where + "which is no component of the form");
    if (std::count_if(f.components.begin(), f.components.end(), named) > 1)
      return fail(error, where + "a name several components of the form have");
    if (&*by == &c) return fail(error, where + "itself");
    if (!by->defined_by.empty())
      return fail(error, where + "which is itself defined by '" + by->defined_by + "': what defines another is written whole");
    if (f.surface) return fail(error, where + "and an encoder reads a surface whole");
    if (c.memory == gpu::Memory::Readback)
      return fail(error, where + "and the CPU reads Readback memory whole");
  }
  extend(Item(4).form(f).b);
  std::string id = f.id;
  forms_.emplace(std::move(id), std::make_shared<const Form>(std::move(f)));
  return true;
}

bool Registry::add_fused(FusedForm f, std::string* error) {
  if (f.id.empty()) return fail(error, "a fused form with an empty id");
  const std::string who = "fused form '" + f.id + "'";
  if (fused_.count(f.id)) return fail(error, who + " is registered already");
  if (f.ids && f.without_ids) return fail(error, who + " writes ids (ids) and matches only where none are demanded (without_ids)");
  if (f.chain.size() < 2) return fail(error, who + " has a chain of fewer than two links");
  if (f.reduction_steps && (f.reduction_steps < 2 || f.chain.size() != 2))
    return fail(error, who + ": a reduction needs a producer, a consumer and at least two steps");
  if (f.classes.empty()) return fail(error, who + " runs on no class");
  if (!f.exec.plan) return fail(error, who + " has no plan fragment");
  const auto named_runs = [&](const std::shared_ptr<const gpu::ShaderModule>& m) {
    return std::any_of(f.chain.begin(), f.chain.end(), [&](const ChainLink& link) {
      const Implementation* named = link.member.empty() ? nullptr : implementation(link.kind, link.member);
      return named && runs_too(f.exec, m, named->exec);
    });
  };
  if (auto k = stray_pipeline(f.exec))
    return fail(error, who + " declares pipeline " + std::to_string(*k) + " from a module that is not one of its modules");
  if (std::string m = unmarked(f.exec, on_metal(f.classes), named_runs); !m.empty())
    return fail(error, who + ": its module " + m + " and is not one that a member its links "
                                 "name runs too, so equal bits with the chain unfused are not claimed");
  for (std::size_t l = 0; l < f.chain.size(); ++l) {
    const ChainLink& link = f.chain[l];
    const NodeKind* k = kind(link.kind);
    if (!k) return fail(error, who + ": link " + std::to_string(l) + " names kind '" + link.kind + "', which is not registered");
    const auto ms = members(link.kind, link.group);
    if (ms.empty() && link.member.empty())  // a member named may be the group's first, and come later (freeze)
      return fail(error, who + ": link " + std::to_string(l) + " names group '" + link.group + "' of kind '" + link.kind +
                             "', which has no member");
    if (l > 0 && (link.port >= k->inputs.size() || k->inputs[link.port].other_frames))
      return fail(error, who + ": link " + std::to_string(l) + " reads the previous link on port " +
                             std::to_string(link.port) + ", which kind '" + link.kind + "' has not as a same-frame port");
    for (std::uint32_t p : link.absent) {
      const std::string needs = who + ": link " + std::to_string(l) + " needs port " + std::to_string(p) + " of kind '" + link.kind + "' absent, ";
      if (p >= k->inputs.size()) return fail(error, needs + "which the kind has not");
      if (l > 0 && p == link.port)
        return fail(error, needs + "'" + k->inputs[p].name + "', the port it reads the previous link on");
      if (!k->inputs[p].optional) return fail(error, needs + "'" + k->inputs[p].name + "', which cannot be absent (not optional)");
    }
    if (l == 1 && f.reduction_steps && !k->inputs[link.port].list)
      return fail(error, who + ": a reduction must consume a list");
    // A kind with no list port and no composite exposure has one step, always.
    const bool one_step = k->conversion != Conversion::Composite &&
                          std::none_of(k->inputs.begin(), k->inputs.end(), [](const PortDecl& p) { return p.list; });
    if (link.steps > 1 && one_step)
      return fail(error, who + ": link " + std::to_string(l) + " is written for " + std::to_string(link.steps) +
                             " steps, and kind '" + link.kind + "' has one step always (no list port, no composite "
                             "exposure)");
    for (const Implementation* m : ms)
      if (!link.member.empty() && link.member != m->id) continue;
      else if (std::string u = unmarked(m->exec, on_metal(m->classes) && on_metal(f.classes), [&](const auto& x) { return !link.member.empty() && runs_too(m->exec, x, f.exec); });
               !u.empty())
        return fail(error, who + ": member '" + m->id + "' of group '" + link.group + "' it replaces: its module " + u);
    for (const Implementation* m : ms)
      if ((link.member.empty() || link.member == m->id) && m->exec.fits && !f.exec.fits)
        return fail(error, who + " has no fit check (Executable::fits), and member '" + m->id + "' of group '" + link.group +
                               "' it replaces has one: it would count as always fitting");
  }
  Item item(5);
  item.text(f.id).u8(f.ids).u32(f.reduction_steps).u32(std::uint32_t(f.chain.size()));
  for (const ChainLink& l : f.chain) item.text(l.kind).text(l.group).u32(l.port);
  item.u32(std::uint32_t(f.classes.size()));
  for (gpu::DeviceClass c : f.classes) item.u32(std::uint32_t(c));
  item.exec(f.exec);
  // A link's steps, only where not 0, after everything else, so that a form with none keeps its item.
  for (std::size_t l = 0; l < f.chain.size(); ++l)
    if (f.chain[l].steps) item.u32(std::uint32_t(l)).u32(f.chain[l].steps);
  // The ports a link needs absent, only where it lists some, each after a word that is no link index of the above.
  for (std::size_t l = 0; l < f.chain.size(); ++l)
    if (const auto& ports = f.chain[l].absent; !ports.empty()) {
      item.u32(~0u).u32(std::uint32_t(l)).u32(std::uint32_t(ports.size()));
      for (std::uint32_t p : ports) item.u32(p);
    }
  // The member a link names, only where it names one, after a word that is neither of those above.
  for (std::size_t l = 0; l < f.chain.size(); ++l)
    if (const std::string& m = f.chain[l].member; !m.empty()) item.u32(~1u).u32(std::uint32_t(l)).text(m);
  if (f.without_ids) item.u32(~2u);  // only where it is set, a word that is none of those above
  extend(item.b);
  std::string id = f.id;
  fused_.emplace(std::move(id), std::make_shared<const FusedForm>(std::move(f)));
  return true;
}

std::shared_ptr<const RegistrySnapshot> Registry::freeze(std::string* error) const {
  for (const auto& [id, f] : fused_)
    for (std::size_t l = 0; l < f->chain.size(); ++l) {
      const ChainLink& link = f->chain[l];
      const Implementation* m = link.member.empty() ? nullptr : implementation(link.kind, link.member);
      if (link.member.empty() || (m && m->group_id() == link.group)) continue;
      fail(error, "fused form '" + id + "': link " + std::to_string(l) + " names member '" + link.member + "', which group '" +
                      link.group + "' of kind '" + link.kind + "' has not");
      return nullptr;
    }
  std::shared_ptr<RegistrySnapshot> s(new RegistrySnapshot());
  static_cast<RegistryContent&>(*s) = *this;  // the items' pointers: shared, never copied
  return s;
}

const Form* RegistryContent::form(std::string_view id) const {
  auto it = forms_.find(id);
  return it == forms_.end() ? nullptr : it->second.get();
}

std::vector<const FusedForm*> RegistryContent::fused_forms() const {
  std::vector<const FusedForm*> out;
  for (const auto& [id, f] : fused_) out.push_back(f.get());
  return out;
}

const Implementation* RegistryContent::implementation(std::string_view kind_id, std::string_view id) const {
  for (const auto& i : implementations_)
    if (i->kind == kind_id && i->id == id) return i.get();
  return nullptr;
}

const NodeKind* RegistryContent::kind(std::string_view id) const {
  auto it = kinds_.find(id);
  return it == kinds_.end() ? nullptr : it->second.get();
}

std::vector<const Implementation*> RegistryContent::members(std::string_view kind_id, std::string_view group) const {
  std::vector<const Implementation*> out;
  for (const auto& i : implementations_)
    if (i->kind == kind_id && i->group_id() == group) out.push_back(i.get());
  return out;
}

std::vector<std::string> RegistryContent::implemented_kinds() const {
  std::set<std::string> s;
  for (const auto& i : implementations_) s.insert(i->kind);
  return {s.begin(), s.end()};
}

const TuningField* RegistryContent::tuning(std::string_view name) const {
  auto it = tuning_.find(name);
  return it == tuning_.end() ? nullptr : it->second.get();
}

std::vector<const TuningField*> RegistryContent::tuning_fields() const {
  std::vector<const TuningField*> out;
  for (const auto& [name, f] : tuning_) out.push_back(f.get());
  return out;
}

std::uint64_t hard_dispatch_ns(gpu::DeviceClass c, const gpu::DeviceFacts& facts, std::span<const MeasuredCeiling> measured) {
  if (c == gpu::DeviceClass::VulkanCore)
    for (const MeasuredCeiling& m : measured)
      if (m.adapter == facts.adapter) return m.ns;
  return hard_dispatch_ns(c);
}

void register_graph_tuning(Registry& r) {
  const auto constant = [](std::uint64_t v) { return [v](const gpu::DeviceFacts&, gpu::DeviceClass) { return v; }; };
  r.add_tuning({"unfused", constant(0), {0, 1}});
  r.add_tuning({"no_reuse", constant(0), {0, 1}});
  r.add_tuning({"stream_steps", constant(0), {0, 1}});
  r.add_tuning({"timed", constant(0), {0, 1}});
  // L4: the scratch that works ordered abreast (Fragment::abreast) may hold together; 0 orders none so. Of a step of 2D
  // drawing it is 1 to 10 MB, and where it is much more the waits that are saved are little beside the work.
  r.add_tuning({"abreast_bytes", constant(std::uint64_t(64) << 20), {0, std::uint64_t(1) << 20, std::uint64_t(64) << 20}});
  r.add_tuning({"lists_per_frame", constant(1), {1, 2, 3, 4}});
  r.add_tuning({"slot_bytes_limit", [](const gpu::DeviceFacts& f, gpu::DeviceClass) { return f.limits.maxSlotBytes; },
                {std::uint64_t(1) << 16, std::uint64_t(1) << 20, std::uint64_t(1) << 24}});
  r.add_tuning({"dispatch_limit", [](const gpu::DeviceFacts& f, gpu::DeviceClass) { return std::uint64_t(f.limits.maxDispatch[0]); },
                {64, 1024, 65535}});
  r.add_tuning({"target_memory", [](const gpu::DeviceFacts& f, gpu::DeviceClass) { return std::uint64_t(f.unifiedMemory ? 1 : 0); },
                {0, 1}});
  r.add_tuning({"capacities", constant(1), {0, 1}});
  // L8: the bytes one row band touches across a run's products; 0 lowers every run whole-extent (its oracle), 1 makes
  // one-row bands. Provisional per-class defaults until graph-cost measures them against each class's cache: apple_tile
  // 4 MiB (the GPU's last-level cache is shared and small), vulkan_core 16 MiB (the L4's L2 holds 48 MB).
  r.add_tuning({"band_bytes",
                [](const gpu::DeviceFacts&, gpu::DeviceClass c) {
                  return std::uint64_t(c == gpu::DeviceClass::AppleTile ? 4 : 16) << 20;
                },
                {0, 1, std::uint64_t(1) << 16, std::uint64_t(1) << 20, std::uint64_t(1) << 24}});
  // The bound on one dispatch's estimated GPU time (Cost, CutAxis), in nanoseconds; 0 holds none. apple_tile: 8 ms, from
  // the mini's measured cost of one added dispatch (3.8 to 6.5 us a pass: L8's graph-cost run at 5ee34d39c, one-row
  // bands against the whole frame), under the ceiling of 25 ms (kDispatchNsCeiling, provisional), which resolution
  // enforces.
  // vulkan_core: none until the L4's probe has run. The sweep stays inside apple_tile's range: every value is one a
  // device of either class may run.
  r.add_tuning({"dispatch_ns",
                [](const gpu::DeviceFacts&, gpu::DeviceClass c) {
                  return c == gpu::DeviceClass::AppleTile ? kAppleTileDispatchNs : 0;
                },
                {100'000, 1'000'000, kAppleTileDispatchNs, kDispatchNsCeiling}});
}

}  // namespace palladion::graph
