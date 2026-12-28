#include "palladion/graph/exec.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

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

void hold(Fragment& f, const SlotRef& holder, const PassTemplate& filled) {
  Holding all{holder, {}};
  for (const UseTemplate& use : filled.uses) {
    if (use.slot == holder || (use.slot.space == SlotRef::Space::Own && f.slots.at(use.slot.index).memory == gpu::Memory::Stream)) continue;
    if (!std::ranges::contains(all.targets, use.slot)) all.targets.push_back(use.slot);
  }
  if (!all.targets.empty()) f.holds.push_back(std::move(all));
}

std::vector<PassTemplate::Through> through(const Fragment& f, std::span<const UseTemplate> uses, std::uint32_t stages) {
  std::vector<PassTemplate::Through> out;
  const auto covers = [](const SlotRef& holder, const SlotRef& read) {
    return holder.space == read.space && holder.index == read.index && holder.link == read.link &&
           (holder.component == read.component || holder.component == SlotRef::kAll || read.component == SlotRef::kAll);
  };
  // By every way that leads to a slot, since a frame may have none of the holder on one of them.
  const auto follow = [&](const SlotRef& read, std::uint32_t at, std::uint32_t by) {
    for (const Holding& h : f.holds) {
      if (!covers(h.holder, read)) continue;
      for (const SlotRef& target : h.targets) {
        bool passed = false;  // on the way here: holders that lead to one another
        for (std::uint32_t k = by; !passed; k = out[k - uses.size()].by) {
          passed = target == (k < uses.size() ? uses[k].slot : out[k - uses.size()].slot);
          if (k < uses.size()) break;
        }
        if (!passed) out.push_back({target, at, by});
      }
    }
  };
  for (std::uint32_t u = 0; u < uses.size(); ++u)
    if (uses[u].access != gpu::Access::Write && (uses[u].stages & stages) && (!uses[u].unfollowed || stages == ~0u)) follow(uses[u].slot, uses[u].stages & stages, u);
  for (std::size_t k = 0; k < out.size(); ++k) {
    const PassTemplate::Through t = out[k];
    follow(t.slot, t.stages, std::uint32_t(uses.size() + k));
  }
  return out;
}

std::string slot_ref_name(const Fragment& f, const SlotRef& r) {
  std::string s;
  switch (r.space) {
    case SlotRef::Space::Own:
      return "own slot " + std::to_string(r.index) + (r.index < f.slots.size() ? " '" + f.slots[r.index].role + "'" : "");
    case SlotRef::Space::Input:
      s = "input " + std::to_string(r.index);
      if (r.product == Port::Ids) s += "'s ids";
      if (r.element == SlotRef::kStep) s += " (its step's element)";
      else if (r.element > 0) s += " (element " + std::to_string(r.element) + ")";
      break;
    case SlotRef::Space::Output: s = r.index == std::uint32_t(Port::Ids) ? "its ids output" : "its main output"; break;
  }
  if (r.link) s = "link " + std::to_string(r.link) + "'s " + s;
  if (r.component != SlotRef::kAll) s += " (component " + std::to_string(r.component) + ")";
  return s;
}

bool RecordContext::names(const SlotRef& slot) const {
  return std::ranges::contains(tmpl.uses, slot, &UseTemplate::slot) || std::ranges::contains(tmpl.through, slot, &PassTemplate::Through::slot);
}

std::uint32_t RecordContext::use(const SlotRef& slot, SlotAsk ask) const {
  const std::uint32_t at = ask.part.value_or(0);
  bool named = false;
  std::size_t most = 0;
  const auto answer = [&](const SlotRef& of, std::span<const std::uint32_t> became) {
    if (!(of == slot)) return kNoUse;
    named = true;
    most = std::max(most, became.size());
    return at < became.size() && (ask.part || became.size() == 1) ? became[at] : kNoUse;
  };
  for (std::size_t u = 0; u < tmpl.uses.size(); ++u)
    if (const std::uint32_t found = answer(tmpl.uses[u].slot, uses[u]); found != kNoUse) return found;
  for (std::size_t u = 0; u < through.size(); ++u)
    if (const std::uint32_t found = answer(tmpl.through[u].slot, through[u]); found != kNoUse) return found;
  if ((named && !most && ask.may_be_missing) || !recording.refusal_.empty()) return kNoUse;
  recording.refusal_ = "it asks for " + slot_ref_name(fragment ? *fragment : Fragment{}, slot) + ", which " +
                       (!named  ? std::string("its pass template does not name, so nothing says that the pass uses it")
                        : !most ? std::string("this frame has none of, and does not say that it may be missing (SlotAsk)")
                                : "is in " + std::to_string(most) + " parts, " +
                                      (ask.part ? "and part " + std::to_string(at) + " is past them" : "and says not which (SlotAsk)"));
  return kNoUse;
}

std::uint64_t RecordContext::address(const gpu::PassEncoder& encoder, const SlotRef& slot, SlotAsk ask) const {
  const std::uint32_t u = use(slot, ask);
  return u == kNoUse ? 0 : encoder.address(u);
}

std::uint64_t RecordContext::handle(const gpu::PassEncoder& encoder, const SlotRef& slot, SlotAsk ask) const {
  const std::uint32_t u = use(slot, ask);
  return u == kNoUse ? 0 : encoder.handle(u);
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
  if (!tmpl.table || sizes.lacks(*tmpl.table)) return {};
  if (recording.pretends_) {  // memory of the context's own: an empty row would say that there is nothing to record
    const std::uint64_t bytes = sizes.slots[*tmpl.table];
    recording.row_.resize(bytes + kTableAlign);
    void* first = recording.row_.data();
    std::size_t room = recording.row_.size();
    return {{static_cast<std::byte*>(std::align(kTableAlign, bytes, first, room)), bytes}, 1u << 16};
  }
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

std::uint32_t parts_of(std::uint64_t bytes, std::uint32_t record_bytes, std::uint64_t limit) {
  const std::uint64_t record = record_bytes ? record_bytes : 1;
  bytes = std::max<std::uint64_t>(bytes, record);
  if (!limit || bytes <= limit) return 1;
  const std::uint64_t per = std::max<std::uint64_t>(limit / record, 1) * record;
  return std::uint32_t((bytes + per - 1) / per);
}

}  // namespace palladion::graph
