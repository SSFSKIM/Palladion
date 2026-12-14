#include "palladion/graph/exec.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <type_traits>

#include "palladion/graph/registry.h"

namespace palladion::graph {

const Value* NodeShape::param(std::string_view name) const {
  for (const auto& [n, v] : shape)
    if (n == name) return &v;
  return nullptr;
}

std::uint64_t PlanContext::tuning_value(std::string_view name, std::uint64_t fallback) const {
  for (const auto& [n, v] : tuning)
    if (n == name) return v;
  return fallback;
}

SlotRef SlotRef::own(std::uint32_t slot) {
  SlotRef r;
  r.space = Space::Own;
  r.index = slot;
  return r;
}

SlotRef SlotRef::input(std::uint32_t port, std::int32_t element, std::uint32_t component, Port product,
                       std::uint32_t link) {
  SlotRef r;
  r.space = Space::Input;
  r.index = port;
  r.element = element;
  r.component = component;
  r.product = product;
  r.link = link;
  return r;
}

SlotRef SlotRef::output(Port port, std::uint32_t component, std::uint32_t link) {
  SlotRef r;
  r.space = Space::Output;
  r.index = std::uint32_t(port);
  r.component = component;
  r.link = link;
  return r;
}

bool FusedForm::runs_on(gpu::DeviceClass c) const {
  return std::find(classes.begin(), classes.end(), c) != classes.end();
}

namespace {

/// The layer's encoder for the context's pass, opened as declared.
gpu::PassEncoder* open_as_declared(const RecordContext& c) {
  const gpu::PassDecl& p = c.graph.passes[c.pass];
  switch (p.kind) {
    case gpu::PassKind::Compute: return c.list.compute(c.pass);
    case gpu::PassKind::Native: return c.list.native(c.pass);
    case gpu::PassKind::Render: {
      // In fixed storage: recording runs on many threads at once, and a pass has at most one attachment per use.
      std::array<gpu::Attachment, 16> fixed;
      std::vector<gpu::Attachment> more;  // only past 16 target uses
      std::size_t n = 0;
      for (std::uint32_t i = 0; i < p.useCount; ++i) {
        const gpu::UseDecl& u = c.graph.uses[p.firstUse + i];
        if (!(u.stages & (gpu::kStageColorTarget | gpu::kStageDepthTarget))) continue;
        gpu::Attachment a;
        a.use = i;
        a.load = u.access != gpu::Access::Write;
        a.store = u.access != gpu::Access::Read;
        if (n < fixed.size()) fixed[n] = a;
        else {
          if (more.empty()) more.assign(fixed.begin(), fixed.end());
          more.push_back(a);
        }
        ++n;
      }
      if (!more.empty()) return c.list.render(c.pass, more);
      return c.list.render(c.pass, std::span<const gpu::Attachment>(fixed.data(), n));
    }
    default: return nullptr;
  }
}

}  // namespace

gpu::PassEncoder* RecordContext::open() const {
  gpu::PassEncoder* e = open_as_declared(*this);
  return e && checked ? detail::open_checked(*checked, *e, *this) : e;
}

std::shared_ptr<const Pipelines> Pipelines::warm(const RegistrySnapshot& registry, gpu::Device& device, const Pipelines* base,
                                                 std::string* error) {
  const auto fail = [&](std::string m) -> std::shared_ptr<const Pipelines> {
    if (error) *error = std::move(m);
    return nullptr;
  };
  if (base && base->device_ != &device) return fail("the base set was warmed on another device");
  auto out = std::make_shared<Pipelines>();
  out->device_ = &device;
  const gpu::DeviceClass cls = device.deviceClass();
  // What `base` made is shared only for the same registered item: an implementation or fused form is immutable once
  // registered and shared by pointer between every snapshot made from the builder that registered it, so the item is
  // the executable's identity (its modules, entries, render state and pipeline order included). A set holds its items,
  // so an item's address is never another's while a set that names it lives.
  const auto make = [&](std::shared_ptr<const void> item, const Executable& e, std::string kind, std::string id,
                        const std::string& who) {
    Entry entry;
    entry.item = std::move(item);
    const Entry* old = nullptr;
    if (base)
      if (auto it = base->entries_.find(std::pair(kind, id)); it != base->entries_.end() && it->second.item == entry.item)
        old = &it->second;
    if (old) {
      entry.made = old->made;
    } else {
      for (std::size_t k = 0; k < e.pipelines.size(); ++k) {
        std::shared_ptr<gpu::Pipeline> p = std::visit(
            [&](const auto& d) -> std::shared_ptr<gpu::Pipeline> {
              if constexpr (std::is_same_v<std::decay_t<decltype(d)>, gpu::ComputePipelineDesc>) return device.computePipeline(d);
              else return device.renderPipeline(d);
            },
            e.pipelines[k]);
        if (!p) return who + ": its pipeline " + std::to_string(k) + " was refused by the device";
        entry.made.push_back(std::move(p));
        ++out->created_;
      }
    }
    for (const auto& p : entry.made) entry.raw.push_back(p.get());
    out->held_ += entry.made.size();
    out->entries_.emplace(std::pair(std::move(kind), std::move(id)), std::move(entry));
    return std::string();
  };
  for (const auto& ip : registry.implementations()) {
    const Implementation& i = *ip;
    if (!i.runs_on(cls)) continue;
    if (!std::all_of(i.needs.begin(), i.needs.end(), [&](const Need& n) { return n.holds(device.facts()); })) continue;
    if (std::string e = make(ip, i.exec, i.kind, i.id, "implementation '" + i.id + "' of kind '" + i.kind + "'"); !e.empty())
      return fail(e);
  }
  for (const auto& [fid, f] : registry.fused_)
    if (f->runs_on(cls))
      if (std::string e = make(f, f->exec, "", f->id, "fused form '" + f->id + "'"); !e.empty()) return fail(e);
  return out;
}

const std::vector<gpu::Pipeline*>* Pipelines::of(std::string_view kind, std::string_view id) const {
  auto it = entries_.find(std::pair(std::string(kind), std::string(id)));
  return it == entries_.end() ? nullptr : &it->second.raw;
}

const std::vector<gpu::Pipeline*>* Pipelines::of(const Implementation& i) const {
  auto it = entries_.find(std::pair(i.kind, i.id));
  return it == entries_.end() || it->second.item.get() != &i ? nullptr : &it->second.raw;
}

const std::vector<gpu::Pipeline*>* Pipelines::of(const FusedForm& f) const {
  auto it = entries_.find(std::pair(std::string(), f.id));
  return it == entries_.end() || it->second.item.get() != &f ? nullptr : &it->second.raw;
}

std::uint32_t parts_of(std::uint64_t bytes, std::uint32_t record_bytes, std::uint64_t limit) {
  const std::uint64_t record = record_bytes ? record_bytes : 1;
  bytes = std::max<std::uint64_t>(bytes, record);
  if (!limit || bytes <= limit) return 1;
  const std::uint64_t per = std::max<std::uint64_t>(limit / record, 1) * record;
  return std::uint32_t((bytes + per - 1) / per);
}

}  // namespace palladion::graph
