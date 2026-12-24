#include "palladion/graph/exec.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <exception>
#include <system_error>
#include <thread>
#include <type_traits>

#include "palladion/graph/preset.h"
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

std::shared_ptr<gpu::Pipeline> make_pipeline(gpu::Device& device, const PipelineDesc& desc) {
  if (const auto* c = std::get_if<gpu::ComputePipelineDesc>(&desc)) return device.computePipeline(*c);
  if (const auto* r = std::get_if<gpu::RenderPipelineDesc>(&desc)) return device.renderPipeline(*r);
  return device.tilePipeline(std::get<gpu::TilePipelineDesc>(desc));
}

gpu::PassEncoder* RecordContext::open() const {
  const gpu::PassDecl& p = graph.passes[pass];
  switch (p.kind) {
    case gpu::PassKind::Compute: return list.compute(pass);
    case gpu::PassKind::Native: return list.native(pass);
    case gpu::PassKind::BuildStructures: return list.build(pass);
    case gpu::PassKind::Render: {
      // In fixed storage: recording runs on many threads at once, and a pass has at most one attachment per use.
      std::array<gpu::Attachment, 16> fixed;
      std::vector<gpu::Attachment> more;  // only past 16 target uses
      std::size_t n = 0;
      for (std::uint32_t i = 0; i < p.useCount; ++i) {
        const gpu::UseDecl& u = graph.uses[p.firstUse + i];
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
      if (!more.empty()) return list.render(pass, more);
      return list.render(pass, std::span<const gpu::Attachment>(fixed.data(), n));
    }
    default: return nullptr;
  }
}

TableRow RecordContext::table(const gpu::PassEncoder& encoder) const {
  if (!tmpl.table) return {};
  for (std::size_t u = 0; u < tmpl.uses.size(); ++u) {
    const SlotRef& s = tmpl.uses[u].slot;
    if (s.space != SlotRef::Space::Own || s.index != *tmpl.table || uses[u].empty()) continue;
    const std::span<std::byte> rows = encoder.stream(uses[u][0]);
    const std::uint64_t bytes = sizes.slots[s.index], at = row * table_stride(bytes);
    if (rows.size() < at + bytes) return {};  // a stopped recording's: empty
    return {rows.subspan(at, bytes), encoder.address(uses[u][0]) + at};
  }
  return {};
}

std::shared_ptr<const Pipelines> Pipelines::warm(const RegistrySnapshot& registry, gpu::Device& device, const Pipelines* base,
                                                 std::string* error, std::uint32_t threads, const ResolvedPreset* preset) {
  const auto fail = [&](std::string m) -> std::shared_ptr<const Pipelines> {
    if (error) *error = std::move(m);
    return nullptr;
  };
  if (base && base->device_ != &device) return fail("the base set was warmed on another device");
  const gpu::DeviceClass cls = device.deviceClass();
  if (preset && gpu_class(preset->table.device_class) != cls)
    return fail("preset '" + preset->table.name + "' was resolved for another device class than " + gpu::className(cls));
  auto out = std::make_shared<Pipelines>();
  out->device_ = &device;
  struct Item {
    std::pair<std::string, std::string> name;
    const Executable* exec;
    Entry entry;
  };
  struct Creation {
    std::size_t item, pipeline;
    std::exception_ptr threw;
  };
  std::vector<Item> items;
  std::vector<Creation> todo;
  std::vector<std::pair<Creation, std::size_t>> again;  // what an earlier item declares too, and where in `todo` that is
  // What `base` made is shared only for the same registered item: an implementation or fused form is immutable once
  // registered and shared by pointer between every snapshot made from the builder that registered it, so the item is
  // the executable's identity (its modules, entries, render state and pipeline order included). A set holds its items,
  // so an item's address is never another's while a set that names it lives.
  const auto add = [&](std::shared_ptr<const void> item, const Executable& e, std::string kind, std::string id) {
    Item i{{std::move(kind), std::move(id)}, &e, {std::move(item), {}, {}}};
    if (base)
      if (auto it = base->entries_.find(i.name); it != base->entries_.end() && it->second.item == i.entry.item) {
        i.entry.made = it->second.made;
        items.push_back(std::move(i));
        return;
      }
    i.entry.made.resize(e.pipelines.size());
    for (std::size_t k = 0; k < e.pipelines.size(); ++k) {
      const auto same = std::ranges::find_if(todo, [&](const Creation& c) {
        return (c.item < items.size() ? items[c.item].exec : &e)->pipelines[c.pipeline] == e.pipelines[k];
      });
      if (same == todo.end()) todo.push_back({items.size(), k, nullptr});
      else again.push_back({{items.size(), k, nullptr}, std::size_t(same - todo.begin())});
    }
    items.push_back(std::move(i));
  };
  const auto chosen = [&](std::string_view kind, std::string_view group) { return !preset || preset->group(kind) == group; };
  for (const auto& ip : registry.implementations()) {
    const Implementation& i = *ip;
    if (!i.runs_on(cls) || !chosen(i.kind, i.group_id())) continue;
    if (!std::all_of(i.needs.begin(), i.needs.end(), [&](const Need& n) { return n.holds(device.facts()); })) continue;
    add(ip, i.exec, i.kind, i.id);
  }
  for (const auto& [fid, f] : registry.fused_)
    if (f->runs_on(cls) && std::ranges::all_of(f->chain, [&](const ChainLink& l) { return chosen(l.kind, l.group); }))
      add(f, f->exec, "", f->id);

  // Threads take the next one in order, so when one is refused every earlier one has been taken, and is finished.
  std::atomic<std::size_t> next{0};
  std::atomic<bool> stop{false};
  const auto create = [&]() noexcept {
    while (!stop) {
      const std::size_t at = next.fetch_add(1);
      if (at >= todo.size()) return;
      Creation& c = todo[at];
      std::shared_ptr<gpu::Pipeline>& made = items[c.item].entry.made[c.pipeline];
      try {
        made = make_pipeline(device, items[c.item].exec->pipelines[c.pipeline]);
      } catch (...) {
        c.threw = std::current_exception();
      }
      if (!made) stop = true;
    }
  };
  {
    std::vector<std::jthread> beside;
    try {
      while (beside.size() + 1 < std::min<std::size_t>(threads, todo.size())) beside.emplace_back(create);
    } catch (const std::system_error&) {  // no more threads to be had: those there are make them all
    }
    create();
  }
  for (std::size_t at = 0; at < std::min(next.load(), todo.size()); ++at) {
    const Item& i = items[todo[at].item];
    if (i.entry.made[todo[at].pipeline]) continue;
    if (todo[at].threw) std::rethrow_exception(todo[at].threw);
    const auto& [kind, id] = i.name;
    return fail((kind.empty() ? "fused form '" + id + "'" : "implementation '" + id + "' of kind '" + kind + "'") +
                ": its pipeline " + std::to_string(todo[at].pipeline) + " was refused by the device");
  }
  for (const auto& [to, from] : again)
    items[to.item].entry.made[to.pipeline] = items[todo[from].item].entry.made[todo[from].pipeline];
  out->created_ = todo.size();
  for (Item& i : items) {
    for (const auto& p : i.entry.made) i.entry.raw.push_back(p.get());
    out->held_ += i.entry.made.size();
    out->entries_.emplace(std::move(i.name), std::move(i.entry));
  }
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
