#include "palladion/graph/plan.h"

#include <algorithm>
#include <cstdio>
#include <exception>
#include <functional>
#include <map>
#include <set>
#include <tuple>

#include "palladion/graph/instance.h"
#include "palladion/scene/encoder.h"

namespace palladion::graph {

namespace {

// ---- Encoding -------------------------------------------------------------------------------------------------

void put_text(scene::Encoder& e, std::string_view s) { e.u64(s.size()).raw(s.data(), s.size()); }

void put_value(scene::Encoder& e, const Value& v) {
  e.u8(std::uint8_t(v.type));
  switch (v.type) {
    case ParamType::F32:
      e.u8(v.count);
      for (std::size_t k = 0; k < v.count; ++k) e.f32(v.f[k]);
      break;
    case ParamType::U32:
    case ParamType::Enum:
    case ParamType::Bool: e.u32(v.u); break;
    case ParamType::I32: e.u32(std::uint32_t(v.i)); break;
    case ParamType::Hash: e.hash(v.hash); break;
  }
}

void put_type(scene::Encoder& e, const ProductType& t) {
  e.u8(std::uint8_t(t.domain)).u8(std::uint8_t(t.structure)).u8(std::uint8_t(t.coverage));
  e.u32(t.raster.view).u8(std::uint8_t(t.raster.grid.kind)).u32(t.raster.grid.num).u32(t.raster.grid.den);
  e.u32(t.raster.grid.width).u32(t.raster.grid.height).present(t.raster.pattern.has_value());
  if (t.raster.pattern) e.u32(*t.raster.pattern);
}

std::vector<std::pair<std::string, Value>> shape_params(const Node& n) {
  std::vector<std::pair<std::string, Value>> out;
  for (std::size_t p = 0; p < n.params.size(); ++p)
    if (n.kind->params[p].shape) out.emplace_back(n.kind->params[p].name, n.params[p]);
  return out;
}

// ---- Printing -------------------------------------------------------------------------------------------------

std::string fmt_value(const Value& v) {
  char buf[64];
  switch (v.type) {
    case ParamType::F32: {
      std::string s = "[";
      for (std::size_t k = 0; k < v.count; ++k) {
        std::snprintf(buf, sizeof buf, "%s%a", k ? " " : "", double(v.f[k]));
        s += buf;
      }
      return s + "]";
    }
    case ParamType::U32:
    case ParamType::Enum:
    case ParamType::Bool: return std::to_string(v.u);
    case ParamType::I32: return std::to_string(v.i);
    case ParamType::Hash: return v.hash.hex().substr(0, 16);
  }
  return "?";
}

const char* access_name(gpu::Access a) {
  switch (a) {
    case gpu::Access::Read: return "R";
    case gpu::Access::Write: return "W";
    case gpu::Access::ReadWrite: return "RW";
  }
  return "?";
}

const char* pass_kind_name(gpu::PassKind k) {
  switch (k) {
    case gpu::PassKind::Compute: return "compute";
    case gpu::PassKind::Render: return "render";
    case gpu::PassKind::Copy: return "copy";
    case gpu::PassKind::Fill: return "fill";
    case gpu::PassKind::Native: return "native";
    case gpu::PassKind::HandOff: return "handoff";
    case gpu::PassKind::Timestamp: return "timestamp";
    case gpu::PassKind::BuildStructures: return "build";
  }
  return "?";
}

const char* axis_name(Axis a) {
  switch (a) {
    case Axis::None: return "-";
    case Axis::Step: return "step";
    case Axis::Band: return "band";
    case Axis::Tile: return "tile";
  }
  return "?";
}

const char* storage_name(Storage s) {
  switch (s) {
    case Storage::Local: return "local";
    case Storage::Shared: return "shared";
  }
  return "?";
}

const char* root_name(RootKind k) {
  switch (k) {
    case RootKind::Output: return "output";
    case RootKind::CacheWrite: return "cache";
    case RootKind::Ids: return "ids";
  }
  return "?";
}

std::string fmt_ref(const SlotRef& r) {
  std::string s;
  switch (r.space) {
    case SlotRef::Space::Own: return "own" + std::to_string(r.index);
    case SlotRef::Space::Input:
      s = "in" + std::to_string(r.index) + "[" + (r.element == SlotRef::kStep ? std::string("step") : std::to_string(r.element)) + "]";
      if (r.product == Port::Ids) s += ".ids";
      break;
    case SlotRef::Space::Output: s = r.index == std::uint32_t(Port::Ids) ? "out.ids" : "out"; break;
  }
  if (r.link) s = "link" + std::to_string(r.link) + "." + s;
  if (r.component != SlotRef::kAll) s += "." + std::to_string(r.component);
  return s;
}

void print_fragment(std::string& o, const Fragment& f, const std::string& indent) {
  for (std::size_t i = 0; i < f.slots.size(); ++i) {
    const SlotTemplate& t = f.slots[i];
    o += indent + "slot " + std::to_string(i) + " " + t.role + " " +
         (t.kind == gpu::SlotKind::Texture ? "texture fmt " + std::to_string(std::uint32_t(t.format)) + " usage " +
                                                  std::to_string(t.usage) + " samples " + std::to_string(t.samples)
          : t.kind == gpu::SlotKind::Structure ? std::string("structures")
                                               : std::string("bytes mem ") + std::to_string(std::uint32_t(t.memory))) +
         (t.lifetime_local ? " lifetime-local" : "") + (t.recorded ? " recorded" : "") + "\n";
  }
  for (std::size_t i = 0; i < f.passes.size(); ++i) {
    const PassTemplate& p = f.passes[i];
    o += indent + "pass " + std::to_string(i) + " " + p.name + " " + pass_kind_name(p.kind) + " flags " +
         std::to_string(p.flags) + " per " + axis_name(p.repeat) +
         (p.tile_width ? " tiles " + std::to_string(p.tile_width) + "x" + std::to_string(p.tile_height) : std::string()) + ":";
    for (const UseTemplate& u : p.uses) {
      o += " " + fmt_ref(u.slot) + ":" + access_name(u.access) + "@" + std::to_string(u.stages);
      if (u.parts == UseTemplate::kPerRepetition) o += "/part-per-rep";
      else if (u.parts) o += "/part" + std::to_string(u.part) + "of" + std::to_string(u.parts);
      if (u.accumulate) o += "/acc";
      if (u.unfollowed) o += "/unfollowed";
    }
    if (p.cost) {
      o += " cost fs " + std::to_string(p.cost->fixed.value()) + "+" + std::to_string(p.cost->unit.value()) + "/unit";
      for (const auto& [count, price] : p.cost->counts) o += "+" + std::to_string(price.value()) + "/" + count;
      if (p.cost->dispatches != 1) o += " x" + std::to_string(p.cost->dispatches) + " dispatches";  // only where not 1
      // A Calibrated Cost's swept ranges, its run range and its provisional figure (none on a Provisional one).
      for (const Cost::Range& r : p.cost->swept)
        o += " swept " + r.term + "[" + std::to_string(r.min) + "," + std::to_string(r.max) + "]";
      if (p.cost->swept_run)
        o += " swept run[" + std::to_string(p.cost->swept_run->min) + "," + std::to_string(p.cost->swept_run->max) + "]";
      if (p.cost->provisional) {
        o += " provisional fs " + std::to_string(p.cost->provisional->fixed.value()) + "+" +
             std::to_string(p.cost->provisional->unit.value()) + "/unit";
        for (const auto& [count, price] : p.cost->provisional->counts) o += "+" + std::to_string(price.value()) + "/" + count;
      }
    }
    if (p.cut) {
      o += " cut " + p.cut->extent + "/" + std::to_string(p.cut->finest);
      if (p.cut->combine) o += " combine " + std::to_string(*p.cut->combine);
    }
    if (p.table) o += " table own" + std::to_string(*p.table);
    o += "\n";
  }
  for (const JudgedPoint& j : f.judged) {
    o += indent + "judged " + j.name + ":";
    for (std::uint32_t r : j.readbacks) o += " own" + std::to_string(r);
    o += "\n";
  }
  for (const Complement& c : f.complements) {
    o += indent + "complement";
    for (std::uint32_t m : c.members) o += " " + std::to_string(m);
    o += " slots";
    for (const SlotRef& r : c.slots) o += " " + fmt_ref(r);
    if (c.disjoint) o += " disjoint";
    o += "\n";
  }
  for (const Holding& h : f.holds) {
    o += indent + "holds " + fmt_ref(h.holder) + ":";
    for (const SlotRef& r : h.targets) o += " " + fmt_ref(r);
    o += "\n";
  }
  if (!f.capacities.empty()) {
    o += indent + (f.node_capacities ? "capacities of the node:" : "capacities:");
    for (const std::string& c : f.capacities) o += " " + c;
    o += "\n";
  }
  if (f.cpu) o += indent + "cpu";
  if (f.late) {
    o += " late";
    for (const SlotRef& r : *f.late) o += " " + fmt_ref(r);
  }
  if (f.cpu || f.late) o += "\n";
  if (f.abreast) o += indent + "abreast\n";
  if (f.row_quantum != 1) o += indent + "row-quantum " + std::to_string(f.row_quantum) + "\n";  // only where not 1
}

// ---- Lowering helpers -----------------------------------------------------------------------------------------

/// Whether port `port` of link `link` (of `links`) is where a fused form reads a product it elides. A reduction's
/// producers are siblings, not a chain: only the last link reads an elided port, and every producer input is from
/// outside.
bool elided_port(const FusedForm& F, std::size_t links, std::uint32_t link, std::uint32_t port) {
  return F.reduction_steps ? link + 1 == links && port == F.chain[1].port : link > 0 && port == F.chain[link].port;
}

/// The present input from outside its chain that a fused form's fragment names no read of, or "". The form would compute
/// its output without that input and report nothing. A list's element counts as read through any element with the same
/// producer (InputShape::first_same). A use of the step's element (SlotRef::kStep) reads as many elements as its pass has
/// repetitions on the Step axis, and element 0 alone on any other: how many bands or tiles there are is the frame's, not
/// the list's. An input's ids alone, or a write of it, are no read of it.
std::string unread_input(const Fragment& f, std::span<const NodeShape> shapes, std::span<const NodeKind* const> kinds,
                         const FusedForm& F) {
  for (std::uint32_t l = 0; l < shapes.size(); ++l)
    for (std::uint32_t p = 0; p < shapes[l].inputs.size(); ++p) {
      if (elided_port(F, shapes.size(), l, p)) continue;
      const std::vector<InputShape>& port = shapes[l].inputs[p];
      for (std::uint32_t e = 0; e < port.size(); ++e) {
        if (!port[e].type || port[e].first_same != e) continue;
        const auto reads = [&](const PassTemplate& pt) {
          const std::uint32_t repetitions = pt.repeat == Axis::Step ? shapes.back().steps : 1;
          return std::any_of(pt.uses.begin(), pt.uses.end(), [&](const UseTemplate& u) {
            const SlotRef& r = u.slot;
            if (r.space != SlotRef::Space::Input || r.link != l || r.index != p || r.product != Port::Main ||
                u.access == gpu::Access::Write)
              return false;
            if (r.element == SlotRef::kStep) return e < repetitions;
            return std::size_t(r.element) < port.size() && port[std::size_t(r.element)].first_same == e;
          });
        };
        if (std::none_of(f.passes.begin(), f.passes.end(), reads))
          return "it names no read of element " + std::to_string(e) + " of port '" + kinds[l]->inputs[p].name + "' of link " +
                 std::to_string(l) + " (" + shapes[l].kind + "), a present input from outside the chain, so it would " +
                 "ignore it and report nothing: read it, or list the port in the link's `absent` (ChainLink)";
      }
    }
  return {};
}

/// The component of an input's main product that a pass reads without naming the one that says where it is defined
/// (Component::defined_by), or "". Named by its index, of the same element in the same repetition: a use of the step's
/// element is element r in repetition r, as it is bound (element 0 of a list of one), and elements with one producer are
/// one product (InputShape::first_same). How many bands or tiles there are is the frame's, so on those axes every
/// element counts. An accumulator writes in the first repetition and reads in each later one. A use of every component
/// reads both and names neither: a form written for another layout reads its input so. A copy hands the bytes on, defined
/// or not, and can name no third slot: who reads the slot that it fills reads what it copied, and names the other.
std::string undefined_read(const PassTemplate& pt, std::span<const PassTemplate> passes, std::span<const NodeShape> shapes,
                           std::span<const NodeKind* const> kinds, const RegistrySnapshot& reg) {
  if (pt.kind == gpu::PassKind::Copy) return {};
  const auto reads = [](const UseTemplate& u, std::uint32_t rep) {
    return u.slot.space == SlotRef::Space::Input && u.slot.product == Port::Main &&
           (u.accumulate ? rep > 0 : u.access != gpu::Access::Write);
  };
  // What the pass reads, and what was copied into that, over any number of copies.
  std::vector<UseTemplate> uses = pt.uses;
  for (const PassTemplate::Through& t : pt.through) uses.push_back({t.slot, gpu::Access::Read, t.stages});
  std::vector<std::uint8_t> followed(passes.size());
  for (std::size_t i = 0; i < uses.size(); ++i) {
    const UseTemplate u = uses[i];
    if (u.slot.space == SlotRef::Space::Input || u.access == gpu::Access::Write) continue;
    for (std::size_t p = 0; p < passes.size(); ++p) {
      const PassTemplate& copy = passes[p];
      const auto is = [&](const UseTemplate& c) { return c.slot == u.slot && c.access == gpu::Access::Write; };
      if (copy.kind != gpu::PassKind::Copy || followed[p] || std::ranges::none_of(copy.uses, is)) continue;
      followed[p] = 1;
      for (const UseTemplate& c : copy.uses)
        if (c.access != gpu::Access::Write) uses.push_back(c);
    }
  }
  for (const UseTemplate& u : uses) {
    if (u.slot.space != SlotRef::Space::Input) continue;
    const std::vector<InputShape>& port = shapes[u.slot.link].inputs[u.slot.index];
    const auto producer = [&](const SlotRef& r, std::uint32_t rep) {
      const std::size_t e = r.element == SlotRef::kStep ? (port.size() == 1 ? 0 : rep) : std::size_t(r.element);
      return e < port.size() ? port[e].first_same : ~0u;
    };
    const std::uint32_t repetitions = pt.repeat == Axis::None   ? 1
                                      : pt.repeat == Axis::Step ? shapes.back().steps
                                                                : std::max(std::uint32_t(port.size()), 2u);
    for (std::uint32_t rep = 0; rep < repetitions; ++rep) {
      if (!reads(u, rep)) continue;
      const std::uint32_t e = producer(u.slot, rep);
      const Form* form = e == ~0u ? nullptr : reg.form(port[e].form);
      if (!form) continue;
      for (std::size_t k = 0; k < form->components.size(); ++k) {
        const Component& c = form->components[k];
        if (c.defined_by.empty() || (u.slot.component != SlotRef::kAll && u.slot.component != k)) continue;
        const auto names = [&](const UseTemplate& v) {
          return reads(v, rep) && v.slot.link == u.slot.link && v.slot.index == u.slot.index && producer(v.slot, rep) == e &&
                 v.slot.component < form->components.size() && form->components[v.slot.component].name == c.defined_by;
        };
        if (std::ranges::none_of(pt.uses, names) &&
            std::ranges::none_of(pt.through, [&](const PassTemplate::Through& t) { return names({t.slot, gpu::Access::Read, t.stages}); }))
          return "reads component '" + c.name + "' of form '" + form->id + "' (element " + std::to_string(e) + " of port '" +
                 kinds[u.slot.link]->inputs[u.slot.index].name + "'" +
                 (shapes.size() > 1 ? " of link " + std::to_string(u.slot.link) : std::string()) + ") and does not name '" +
                 c.defined_by + "', which says where it is defined (Component::defined_by): elsewhere its content is undefined";
      }
    }
  }
  return {};
}

/// What a fragment's tables break of their declaration (exec.h, PassTemplate::table), or "": each is an own Stream slot,
/// read by the passes that name it, each with one use of it, and by no other pass.
std::string check_tables(const Fragment& f) {
  std::vector<std::uint8_t> table(f.slots.size());
  for (std::size_t p = 0; p < f.passes.size(); ++p) {
    const PassTemplate& pt = f.passes[p];
    if (!pt.table) continue;
    const std::string where = "pass " + std::to_string(p) + " '" + pt.name + "' names own slot " + std::to_string(*pt.table) +
                              " as its table";
    if (*pt.table >= f.slots.size()) return where + ", and the fragment has " + std::to_string(f.slots.size());
    const SlotTemplate& s = f.slots[*pt.table];
    if (s.kind != gpu::SlotKind::Bytes || s.memory != gpu::Memory::Stream) return where + ", which is no Stream slot";
    if (pt.kind == gpu::PassKind::Copy || pt.kind == gpu::PassKind::Fill)
      return where + ", and a " + pass_kind_name(pt.kind) + " pass has no kernel to read it";
    if (pt.flags & gpu::kPassNoAddress) return where + ", and the pass is handed no address (kPassNoAddress)";
    table[*pt.table] = 1;
  }
  for (std::size_t p = 0; p < f.passes.size(); ++p) {
    const PassTemplate& pt = f.passes[p];
    const std::string where = "pass " + std::to_string(p) + " '" + pt.name + "'";
    std::size_t reads = 0;
    for (const UseTemplate& u : pt.uses) {
      if (u.slot.space != SlotRef::Space::Own || u.slot.index >= table.size() || !table[u.slot.index]) continue;
      if (pt.table != u.slot.index)
        return where + " uses own slot " + std::to_string(u.slot.index) + ", a table it does not name as its own";
      if (u.access != gpu::Access::Read) return where + " writes its table, which only its record callback does";
      ++reads;
    }
    if (pt.table && reads != 1)
      return where + " has " + std::to_string(reads) + " uses of its table, own slot " + std::to_string(*pt.table) + ", not one Read";
  }
  return {};
}

/// The fragment, told the handles of its inputs that have levels where it has CPU work (exec.h, Component::levels).
Fragment told(Fragment f, std::span<const NodeShape> shapes, const RegistrySnapshot& reg) {
  if (!f.cpu || f.late) return f;
  std::vector<SlotRef> all;
  for (std::uint32_t l = 0; l < shapes.size(); ++l)
    for (std::uint32_t p = 0; p < shapes[l].inputs.size(); ++p)
      for (std::uint32_t e = 0; e < shapes[l].inputs[p].size(); ++e)
        if (const Form* form = shapes[l].inputs[p][e].form.empty() ? nullptr : reg.form(shapes[l].inputs[p][e].form))
          for (std::uint32_t c = 0; c < form->components.size(); ++c)
            if (form->components[c].levels) all.push_back(SlotRef::input(p, std::int32_t(e), c, Port::Main, l));
  if (!all.empty()) f.late = std::move(all);
  return f;
}

/// What late CPU work breaks of its declaration (exec.h, Fragment::late), or "".
std::string check_late(const Fragment& f, std::span<const NodeShape> shapes) {
  if (!f.late) return {};
  if (!f.cpu) return "its CPU work is late, and it has none (Fragment::cpu)";
  const auto kernel = [](const PassTemplate& p) {
    return p.kind == gpu::PassKind::Compute || p.kind == gpu::PassKind::Render || p.kind == gpu::PassKind::Native;
  };
  if (std::ranges::none_of(f.passes, kernel)) return "its CPU work is late, and no pass of it has a kernel, whose recording it could run at";
  for (const SlotRef& r : *f.late) {
    const std::string where = "its late CPU work asks for the handle of " + slot_ref_name(f, r);
    if (r.space != SlotRef::Space::Input || r.product != Port::Main || r.element < 0 || r.component == SlotRef::kAll)
      return where + ", which is no one component of an element of an input";
    if (r.link >= shapes.size() || r.index >= shapes[r.link].inputs.size() || std::size_t(r.element) >= shapes[r.link].inputs[r.index].size())
      return where + ", which it has not";
  }
  return {};
}

/// Whether a pass copies what a use names.
bool copies(const UseTemplate& u) { return u.access != gpu::Access::Write && (u.stages & gpu::kStageCopy) && !u.unfollowed; }
/// A slot that `pt`, a copy of a holder, writes and that isn't said to hold what `held` asks for, or none.
const SlotRef* copied_unsaid(const Fragment& f, const PassTemplate& pt, const std::function<bool(const Holding&)>& held) {
  for (const UseTemplate& u : pt.uses)
    if (u.access != gpu::Access::Read && (u.stages & gpu::kStageCopy) &&
        std::ranges::none_of(f.holds, [&](const Holding& h) {
          return h.holder.space == u.slot.space && h.holder.index == u.slot.index && h.holder.link == u.slot.link &&
                 (h.holder.component == u.slot.component || h.holder.component == SlotRef::kAll || u.slot.component == SlotRef::kAll) && held(h);
        }))
      return &u.slot;
  return nullptr;
}

/// What a fragment's holders break of their declaration (exec.h, Fragment::holds), or "". `unknown` says what is wrong with
/// a slot's name; `components` how many a named one has.
std::string check_holds(const Fragment& f, std::span<const NodeShape> shapes, const std::function<std::string(const SlotRef&)>& unknown,
                        const std::function<std::size_t(const SlotRef&)>& components) {
  const auto same_slot = [](const SlotRef& a, const SlotRef& b) {
    return a.space == b.space && a.index == b.index && a.link == b.link && (a.space != SlotRef::Space::Input || a.product == b.product);
  };
  const auto overlap = [](const SlotRef& a, const SlotRef& b) {
    return a.component == b.component || a.component == SlotRef::kAll || b.component == SlotRef::kAll;
  };
  // Whether a pass on `axis` that names `r` names component `c` of the target `t`: a use of its step's element names each.
  const auto names = [&](Axis axis, const SlotRef& r, const SlotRef& t, std::size_t c) {
    if (!same_slot(r, t) || (r.component != SlotRef::kAll && r.component != c)) return false;
    if (t.space != SlotRef::Space::Input) return true;
    const std::vector<InputShape>& port = shapes[t.link].inputs[t.index];
    if (r.element != SlotRef::kStep) return port[std::size_t(r.element)].first_same == port[std::size_t(t.element)].first_same;
    return port.size() == 1 || (axis == Axis::Step ? std::uint32_t(t.element) < shapes.back().steps : t.element == 0);
  };
  for (const Holding& h : f.holds) {
    if (h.holder.space == SlotRef::Space::Input)
      return "it says what " + slot_ref_name(f, h.holder) + " holds (Fragment::holds), which who makes it says";
    if (std::string e = unknown(h.holder); !e.empty()) return "a holder (Fragment::holds) " + e;
    const std::string holder = "holder " + slot_ref_name(f, h.holder) + " (Fragment::holds) ";
    std::vector<const PassTemplate*> writers;
    for (const PassTemplate& pt : f.passes)
      if (std::ranges::any_of(pt.uses, [&](const UseTemplate& u) { return u.access != gpu::Access::Read && same_slot(u.slot, h.holder) && overlap(u.slot, h.holder); }))
        writers.push_back(&pt);
    if (writers.empty()) return holder + "is written by no pass of the fragment";
    for (const SlotRef& t : h.targets) {
      if (std::string e = unknown(t); !e.empty()) return holder + e;
      const std::string target = slot_ref_name(f, t);
      if (t.space == SlotRef::Space::Input && t.element == SlotRef::kStep) return holder + "names the step's element of an input, " + target + ": each is named by its number";
      if (same_slot(t, h.holder) && overlap(t, h.holder)) return holder + "is its own target";
      for (std::size_t c = t.component == SlotRef::kAll ? 0 : t.component, end = t.component == SlotRef::kAll ? components(t) : c + 1; c < end; ++c)
        if (std::ranges::none_of(writers, [&](const PassTemplate* pt) {
              return std::ranges::any_of(pt->uses, [&](const UseTemplate& u) { return names(pt->repeat, u.slot, t, c); }) ||
                     std::ranges::any_of(through(f, pt->uses, ~0u), [&](const PassTemplate::Through& x) { return names(pt->repeat, x.slot, t, c); });
            }))
          return holder + "has the target " + target + ", which no pass that writes it names ('" + writers.front()->name +
                 "' does not), so none could have its address";
    }
    // A copy of it holds the same, which is said of that slot too: the targets, or the copied one, which leads there.
    for (const PassTemplate& pt : f.passes) {
      if (std::ranges::none_of(pt.uses, [&](const UseTemplate& u) { return copies(u) && same_slot(u.slot, h.holder) && overlap(u.slot, h.holder); })) continue;
      for (const SlotRef& t : h.targets)
        if (const SlotRef* to = copied_unsaid(f, pt, [&](const Holding& to) { return std::ranges::contains(to.targets, t) || std::ranges::contains(to.targets, h.holder); }))
          return holder + "is copied by pass '" + pt.name + "' to " + slot_ref_name(f, *to) + ", which isn't said to hold " + slot_ref_name(f, t) + " too";
    }
  }
  return {};
}

/// What a fragment names that it has not, or, of a fused form's, a present input it does not read; or "". What its passes
/// read through its holders is written into it (PassTemplate::through).
std::string check_fragment(Fragment& f, std::span<const NodeShape> shapes, std::span<const NodeKind* const> kinds,
                           std::span<const PortForms* const> forms, const RegistrySnapshot& reg, const FusedForm* fusion) {
  const auto comps = [&](const std::string& form) -> std::size_t {
    const Form* x = reg.form(form);
    return x ? x->components.size() : 0;
  };
  // What is wrong with the name of a slot, or "".
  const auto unknown = [&](const SlotRef& r) -> std::string {
    if (r.link >= shapes.size()) return "names link " + std::to_string(r.link);
    const NodeShape& sh = shapes[r.link];
    switch (r.space) {
      case SlotRef::Space::Own:
        if (r.index >= f.slots.size()) return "names own slot " + std::to_string(r.index);
        break;
      case SlotRef::Space::Input: {
        if (r.index >= sh.inputs.size()) return "names input port " + std::to_string(r.index);
        if (fusion && elided_port(*fusion, shapes.size(), r.link, r.index))
          return "reads the product the fused form elides (link " + std::to_string(r.link) + ", port " +
                 std::to_string(r.index) + ")";
        const auto& port = sh.inputs[r.index];
        if (r.element != SlotRef::kStep && (r.element < 0 || std::size_t(r.element) >= port.size()))
          return "names element " + std::to_string(r.element) + " of port " + std::to_string(r.index);
        if (r.product == Port::Ids && r.element != SlotRef::kStep && !port[std::size_t(r.element)].ids_read)
          return "reads the ids of element " + std::to_string(r.element) + " of port '" +
                 kinds[r.link]->inputs[r.index].name + "', which kind '" + sh.kind + "' does not declare it reads";
        if (r.component != SlotRef::kAll && r.product == Port::Main)
          for (const InputShape& in : port)
            if (!in.form.empty() && r.component >= comps(in.form))
              return "names component " + std::to_string(r.component) + " of form '" + in.form + "'";
        break;
      }
      case SlotRef::Space::Output: {
        if (r.index > std::uint32_t(Port::Ids)) return "names output port " + std::to_string(r.index);
        const bool ids = r.index == std::uint32_t(Port::Ids);
        if (ids && !kinds[r.link]->ids) return "writes ids, and kind '" + sh.kind + "' has no ids port";
        if (!ids && fusion && r.link + 1 != shapes.size())
          return "writes link " + std::to_string(r.link) + "'s main product, which the fused form elides";
        const std::string& form = ids ? forms[r.link]->ids : forms[r.link]->main;
        if (r.component != SlotRef::kAll && r.component >= comps(form))
          return "names component " + std::to_string(r.component) + " of form '" + form + "'";
        break;
      }
    }
    return {};
  };
  for (std::size_t s = 0; s < f.slots.size(); ++s) {
    const SlotTemplate& t = f.slots[s];
    if (t.kind == gpu::SlotKind::Texture && t.format == gpu::Format::Undefined)
      return "own slot " + std::to_string(s) + " '" + t.role + "' is a texture with no format";
    if (t.recorded && (t.kind != gpu::SlotKind::Bytes || t.memory != gpu::Memory::Stream))
      return "own slot " + std::to_string(s) + " '" + t.role + "' is written as it is recorded, which only a Stream slot is";
    if (t.kind == gpu::SlotKind::Structure && t.memory != gpu::Memory::Scratch)
      return "own slot " + std::to_string(s) + " '" + t.role + "' holds structures in other memory than Scratch";
  }
  for (std::size_t p = 0; p < f.passes.size(); ++p) {
    const PassTemplate& pt = f.passes[p];
    const std::string where = "pass " + std::to_string(p) + " '" + pt.name + "'";
    if (pt.kind == gpu::PassKind::HandOff || pt.kind == gpu::PassKind::Timestamp)
      return where + " is a hand-off or a timestamp, which the lowering places";
    for (const UseTemplate& u : pt.uses) {
      if (std::string e = unknown(u.slot); !e.empty()) return where + " " + e;
      if (u.parts != 0 && u.parts != UseTemplate::kPerRepetition && u.part >= u.parts)
        return where + " writes part " + std::to_string(u.part) + " of " + std::to_string(u.parts);
      if ((u.parts != 0 || u.accumulate) && u.access == gpu::Access::Read)
        return where + " declares a read as a part or an accumulator";
    }
  }
  if (!f.holds.empty()) {
    const auto components = [&](const SlotRef& r) -> std::size_t {
      if (r.space == SlotRef::Space::Own) return 1;
      if (r.space == SlotRef::Space::Output) return comps(r.index == std::uint32_t(Port::Ids) ? forms[r.link]->ids : forms[r.link]->main);
      return r.product == Port::Main ? comps(shapes[r.link].inputs[r.index][std::size_t(r.element)].form) : 1;
    };
    if (std::string e = check_holds(f, shapes, unknown, components); !e.empty()) return e;
    for (PassTemplate& pt : f.passes) pt.through = through(f, pt.uses, kFollows);
  }
  // Of what every pass names, which is held to be there by now: what one reads another may have copied.
  for (std::size_t p = 0; p < f.passes.size(); ++p)
    if (std::string e = undefined_read(f.passes[p], f.passes, shapes, kinds, reg); !e.empty())
      return "pass " + std::to_string(p) + " '" + f.passes[p].name + "' " + e;
  if (std::string e = check_tables(f); !e.empty()) return e;
  if (std::string e = check_late(f, shapes); !e.empty()) return e;
  for (const JudgedPoint& j : f.judged) {
    if (j.readbacks.empty()) return "judged point '" + j.name + "' reads no readback slot";
    if (j.readbacks.size() > kMaxReadbacksPerPoint)
      return "judged point '" + j.name + "' reads " + std::to_string(j.readbacks.size()) + " readback slots, past the " +
             std::to_string(kMaxReadbacksPerPoint) + " its judge can be handed without allocating";
    for (std::uint32_t r : j.readbacks)
      if (r >= f.slots.size() || f.slots[r].kind != gpu::SlotKind::Bytes || f.slots[r].memory != gpu::Memory::Readback)
        return "judged point '" + j.name + "' names own slot " + std::to_string(r) + ", which is no Readback slot";
  }
  std::set<std::string> caps(f.capacities.begin(), f.capacities.end());
  if (caps.size() != f.capacities.size()) return "a capacity is named twice";
  if (f.capacities.size() > kMaxCapacitiesPerFragment)
    return "it names " + std::to_string(f.capacities.size()) + " capacities, past the " +
           std::to_string(kMaxCapacitiesPerFragment) +
           " a judgement holds without allocating";
  // Here, over the fragment made for this match: which inputs are present is the graph's, and which a form reads is its
  // fragment's for that shape, so the registry can see neither.
  return fusion ? unread_input(f, shapes, kinds, *fusion) : std::string();
}

/// Whether a pass of a fragment is a compute dispatch for the bound on one dispatch: a Compute pass, or a Native one with
/// no rasterised use (gpu::nativeIsRender's rule, on the template's stages).
bool dispatches(const PassTemplate& pt) {
  if (pt.kind == gpu::PassKind::Compute) return true;
  if (pt.kind != gpu::PassKind::Native) return false;
  for (const UseTemplate& u : pt.uses)
    if (u.stages & (gpu::kStageVertex | gpu::kStageFragment | gpu::kStageColorTarget | gpu::kStageDepthTarget |
                    gpu::kStageTile))
      return false;
  return true;
}

/// What a Cost's swept ranges and provisional figure break (exec.h, Cost::swept), or "": a Calibrated Cost carries
/// ranges, a run range and a provisional figure, each range names a term the Cost has (fixed, unit or one of its
/// counts) once with min <= max, every term it charges (fixed, and unit and each count whose coefficient is not 0) has
/// one, and the provisional figure names the Cost's counts, each once, and no other (its figures are the row's own:
/// nothing ties them to another form's); a Provisional Cost carries none of the three.
std::string check_swept(const Cost& c) {
  if (c.provenance == Cost::Provenance::Provisional) {
    if (!c.swept.empty()) return " is Provisional and carries swept ranges (Cost::swept): only a Calibrated row has them";
    if (c.swept_run) return " is Provisional and carries a swept run range (Cost::swept_run): only a Calibrated row has it";
    if (c.provisional)
      return " is Provisional and carries a provisional figure (Cost::provisional): only a Calibrated row has one";
    return {};
  }
  if (c.swept.empty()) return " is Calibrated with no swept ranges (Cost::swept)";
  if (!c.swept_run) return " is Calibrated with no swept run range (Cost::swept_run)";
  if (c.swept_run->min > c.swept_run->max) return " has a swept run range whose minimum is above its maximum";
  if (!c.provisional) return " is Calibrated with no provisional figure (Cost::provisional)";
  std::set<std::string> terms{"fixed", "unit"};
  for (const auto& [count, price] : c.counts) terms.insert(count);
  std::set<std::string> ranged;
  for (const Cost::Range& r : c.swept) {
    if (!terms.count(r.term)) return " has a swept range for term '" + r.term + "', which its Cost does not have";
    if (!ranged.insert(r.term).second) return " has two swept ranges for term '" + r.term + "'";
    if (r.min > r.max) return " has a swept range for term '" + r.term + "' whose minimum is above its maximum";
  }
  if (!ranged.count("fixed")) return " is Calibrated and charges term 'fixed', which has no swept range";
  if (c.unit.value() && !ranged.count("unit")) return " is Calibrated and charges term 'unit', which has no swept range";
  for (const auto& [count, price] : c.counts)
    if (price.value() && !ranged.count(count))
      return " is Calibrated and charges term '" + count + "', which has no swept range";
  // The provisional figure is the row's own bound for its class (plain data: nothing ties it to another form's figures);
  // only its terms are checked, against the Cost's: the same counts, each once.
  std::set<std::string> named;
  for (const auto& [count, price] : c.provisional->counts) {
    if (count.empty() || !named.insert(count).second)
      return " names work count '" + count + "' in its provisional figure twice or empty";
    if (!terms.count(count) || count == "fixed" || count == "unit")
      return " names work count '" + count + "' in its provisional figure, which its Cost does not count";
  }
  for (const auto& [count, price] : c.counts)
    if (!named.count(count)) return " leaves work count '" + count + "' out of its provisional figure";
  return {};
}

/// What a fragment's estimates and cut axes break (exec.h, Cost and CutAxis), or "": an own axis names its count and a
/// finest chunk of at least 1, is declared by no pass of a regional fragment (whose passes are cut by rows) and by no
/// Copy or Fill pass, and its combine is a later template with no axis of its own that no other pass names; a cost names
/// no count twice; its row quantum is at least 1, and other than 1 only where it is regional. On
/// apple_tile, where a bound is always held, a compute pass with no estimate is refused (design 4.6).
std::string check_cost(const Fragment& f, bool regional, gpu::DeviceClass cls) {
  // A row quantum (Fragment::row_quantum) divides the rows the time rule and a run cut, so it is a regional one's.
  if (f.row_quantum == 0) return "it declares a row quantum of 0 (Fragment::row_quantum): a rectangle holds at least one row";
  if (f.row_quantum != 1 && !regional)
    return "it declares a row quantum of " + std::to_string(f.row_quantum) +
           " (Fragment::row_quantum), and its implementation is not regional: only rows a run or the time rule cuts "
           "take one";
  std::map<std::uint32_t, std::size_t> combined_by;  // a combine template -> the one pass whose partials it combines
  for (std::size_t p = 0; p < f.passes.size(); ++p) {
    const PassTemplate& pt = f.passes[p];
    const std::string where = "pass " + std::to_string(p) + " '" + pt.name + "'";
    if (pt.cost) {
      std::set<std::string> named;
      for (const auto& [count, price] : pt.cost->counts)
        if (count.empty() || !named.insert(count).second)
          return where + " names work count '" + count + "' in its estimate twice or empty";
      if (pt.cost->dispatches == 0)
        return where + " declares 0 dispatches in its estimate (Cost::dispatches): a record call makes at least one";
      if (std::string e = check_swept(*pt.cost); !e.empty()) return where + e;
    }
    if (cls == gpu::DeviceClass::AppleTile && dispatches(pt) && !pt.cost)
      return where + " is a compute dispatch with no estimate (Cost): apple_tile holds every dispatch to dispatch_ns";
    if (!pt.cut) continue;
    if (regional)
      return where + " declares a cut axis of its own, and its implementation is regional: its passes are cut by rows";
    if (pt.kind == gpu::PassKind::Copy || pt.kind == gpu::PassKind::Fill)
      return where + " is a " + pass_kind_name(pt.kind) + " pass, which no cut axis divides";
    if (pt.cut->extent.empty()) return where + "'s cut axis names no work count as its extent";
    if (pt.cut->extent == kTexels) return where + "'s cut axis names the lowering's own count '" + pt.cut->extent + "'";
    if (pt.cut->finest == 0) return where + "'s cut axis declares a finest chunk of 0";
    if (pt.cut->combine) {
      const std::uint32_t c = *pt.cut->combine;
      if (c <= p || c >= f.passes.size())
        return where + "'s combine is template " + std::to_string(c) + ", not a later template of the fragment";
      if (f.passes[c].cut) return where + "'s combine, template " + std::to_string(c) + ", is cut on an axis of its own";
      if (f.passes[c].repeat != pt.repeat)
        return where + "'s combine, template " + std::to_string(c) + ", repeats on another axis";
      // A combine is handed one pass's extent and chunk count: a second pass naming it would silently replace the first.
      if (const auto [it, fresh] = combined_by.emplace(c, p); !fresh)
        return where + "'s combine, template " + std::to_string(c) + " '" + f.passes[c].name + "', is also the combine of " +
               "pass " + std::to_string(it->second) + " '" + f.passes[it->second].name + "': a combine combines one pass";
    }
  }
  // Complementary sets (Fragment::complements): the lowering takes each as one writer of its slots.
  std::map<std::uint32_t, std::size_t> in_set;  // a member -> its set
  for (std::size_t k = 0; k < f.complements.size(); ++k) {
    const Complement& c = f.complements[k];
    const std::string where = "complementary set " + std::to_string(k);
    if (c.members.size() < 2) return where + " has " + std::to_string(c.members.size()) + " member(s): a set has two or more";
    if (c.slots.empty()) return where + " names no slot";
    for (std::uint32_t m : c.members)
      if (m >= f.passes.size()) return where + " names member " + std::to_string(m) + ", no template of the fragment";
    for (std::uint32_t m : c.members) {
      const PassTemplate& pt = f.passes[m];
      const std::string who = where + "'s member " + std::to_string(m) + " '" + pt.name + "'";
      if (std::count(c.members.begin(), c.members.end(), m) > 1) return where + " names member " + std::to_string(m) + " twice";
      if (const auto [it, fresh] = in_set.emplace(m, k); !fresh)
        return who + " is also a member of complementary set " + std::to_string(it->second) + ": a template is in two sets";
      if (combined_by.count(m)) return who + " is a combine, which is handed a count, not cut";
      if (!pt.cut) return who + " is not cut on an axis of its own";
      if (pt.repeat != f.passes[c.members.front()].repeat) return who + " repeats on another axis than the set's first";
      for (const SlotRef& r : c.slots) {
        const bool writes = std::any_of(pt.uses.begin(), pt.uses.end(), [&](const UseTemplate& u) {
          return u.slot == r && u.access == gpu::Access::Write && !u.parts && !u.accumulate;
        });
        if (!writes) return who + " declares no Write of " + fmt_ref(r) + ", one of the set's slots";
      }
      // A member may be the set's first with chunks, its Write the slot's first: it reads no slot of the set (nor any
      // component of one), which it may have to initialize, or lowering would coalesce the two into a ReadWrite.
      for (const UseTemplate& u : pt.uses) {
        if (u.access == gpu::Access::Write) continue;
        for (const SlotRef& r : c.slots) {
          const bool same = u.slot.space == r.space && u.slot.index == r.index && u.slot.link == r.link &&
                            (u.slot.component == SlotRef::kAll || r.component == SlotRef::kAll || u.slot.component == r.component);
          if (same) return who + " reads " + fmt_ref(u.slot) + ", a slot of the set it may have to initialize";
        }
      }
    }
  }
  return {};
}

/// What a fragment of an implementation declared regional breaks of the declaration (exec.h, Executable::regional), or
/// "": its passes compute a rectangle, so each is a Compute pass on no axis, writing no part and no accumulator, and it
/// has no judged point. CPU work is allowed: it runs once per instance before any pass.
std::string check_regional(const Fragment& f) {
  if (!f.judged.empty()) return "it is declared regional and has judged point '" + f.judged[0].name + "'";
  // One writer per product component: a run writes each row of a product once, so a second pass writing a component
  // (an in-place ReadWrite after the Write, say) would write its rectangle's rows again. Own slots may be written by
  // several passes (written, then read, by the rectangle's rows).
  std::vector<std::pair<std::size_t, const SlotRef*>> writers;
  for (std::size_t p = 0; p < f.passes.size(); ++p) {
    const PassTemplate& pt = f.passes[p];
    const std::string where = "it is declared regional and pass " + std::to_string(p) + " '" + pt.name + "'";
    if (pt.kind != gpu::PassKind::Compute) return where + " is a " + pass_kind_name(pt.kind) + " pass, not a compute pass";
    if (pt.repeat != Axis::None) return where + " repeats per " + axis_name(pt.repeat);
    for (const UseTemplate& u : pt.uses) {
      if (u.parts != 0 || u.accumulate) return where + " declares a use as a part or an accumulator";
      if (u.slot.space != SlotRef::Space::Output || u.access == gpu::Access::Read) continue;
      for (const auto& [q, r] : writers) {
        const bool same = q != p && r->link == u.slot.link && r->index == u.slot.index &&
                          (r->component == u.slot.component || r->component == SlotRef::kAll ||
                           u.slot.component == SlotRef::kAll);
        if (same)
          return "it is declared regional and passes " + std::to_string(q) + " '" + f.passes[q].name + "' and " +
                 std::to_string(p) + " '" + pt.name + "' both write " + fmt_ref(u.slot) +
                 ": a regional fragment has one writer per product component";
      }
      writers.emplace_back(p, &u.slot);
    }
  }
  return {};
}

}  // namespace

// ---- The shape ------------------------------------------------------------------------------------------------

Canonical canonical(const Graph& g) {
  const std::vector<Node>& nodes = g.nodes();
  const std::uint32_t n = std::uint32_t(nodes.size());
  const auto producer = [](const Input& in) -> std::optional<std::uint32_t> {
    if (in.from == Input::From::Node || (in.from == Input::From::OtherFrame && in.present)) return in.node.index;
    return std::nullopt;
  };

  // Nodes reached through a port with an offset: another frame of the job wants each, and none is elided.
  std::vector<std::uint8_t> offset_read(n, 0);
  for (const Node& x : nodes)
    for (const auto& port : x.inputs)
      for (const Input& in : port)
        if (in.from == Input::From::OtherFrame && in.present) offset_read[in.node.index] = 1;

  // The shape of what each node reaches, bottom-up (nodes are in a topological order): roots of one kind are ordered by
  // it, so that they are ordered by shape and not by the order they were added. Taken only when such an order is
  // needed.
  bool need_reach = false;
  for (std::size_t a = 0; a < g.roots().size() && !need_reach; ++a)
    for (std::size_t b = a + 1; b < g.roots().size(); ++b)
      if (g.roots()[a].kind == g.roots()[b].kind) need_reach = true;
  std::vector<ir::Hash> reach(need_reach ? n : 0);
  for (std::uint32_t i = 0; need_reach && i < n; ++i) {
    const Node& x = nodes[i];
    scene::Encoder e("palladion.graph.shape-reach.v1");
    put_text(e, x.kind->id);
    for (std::size_t p = 0; p < x.params.size(); ++p)
      if (x.kind->params[p].shape) put_value(e, x.params[p]);
    put_type(e, x.type);
    e.u64(x.inputs.size());
    for (const auto& port : x.inputs) {
      e.u64(port.size());
      for (const Input& in : port) {
        e.u8(std::uint8_t(in.from));
        if (in.from == Input::From::OtherFrame) e.u32(std::uint32_t(in.offset)).u8(in.present);
        if (const auto from = producer(in)) e.hash(reach[*from]);
      }
    }
    e.u32(std::uint32_t(x.frame)).u8(offset_read[i]).u8(x.place_read);
    if (x.context) e.u32(x.context);
    reach[i] = e.done();
  }

  // Ids: an ids root's node and every node with an ids port it reaches through ports of its own frame, at each node
  // through only the elements whose ids its kind reads (PortDecl::ids_reads): the entity buffer is composited by the
  // nodes that composite the picture, from the elements they declare. A node an ids root names is demanded wherever it
  // sits; a node on several elements, once, if any of them is followed. What is live (what the picture and the roots
  // reach, other frames' nodes included) is what the canonical walk below visits.
  std::vector<std::uint8_t> ids(n, 0);
  for (const Root& r : g.roots())
    if (r.kind == RootKind::Ids) {
      ids[r.node] = 1;
      std::vector<std::uint8_t> seen(n, 0);
      std::vector<std::uint32_t> stack{r.node};
      while (!stack.empty()) {
        const std::uint32_t v = stack.back();
        stack.pop_back();
        if (seen[v]) continue;
        seen[v] = 1;
        if (nodes[v].kind->ids) ids[v] = 1;
        for (std::size_t p = 0; p < nodes[v].inputs.size(); ++p) {
          const std::vector<Input>& port = nodes[v].inputs[p];
          for (std::uint32_t e = 0; e < port.size(); ++e)
            if (port[e].from == Input::From::Node && reads_ids(nodes[v].kind->inputs[p], e))
              stack.push_back(port[e].node.index);
        }
      }
    }

  // The canonical order: post-order over inputs, port by port, element by element.
  std::vector<std::int64_t> canon(n, -1);
  std::vector<std::uint32_t> order;
  order.reserve(n);
  std::vector<std::uint8_t> pushed(n, 0);
  struct Frame {
    std::uint32_t v, port, element;
  };
  std::vector<Frame> stack;
  const auto visit = [&](std::uint32_t start) {
    if (pushed[start]) return;
    pushed[start] = 1;
    stack.push_back({start, 0, 0});
    while (!stack.empty()) {
      Frame& f = stack.back();
      const auto& ins = nodes[f.v].inputs;
      std::optional<std::uint32_t> next;
      while (!next && f.port < ins.size()) {
        if (f.element >= ins[f.port].size()) {
          ++f.port;
          f.element = 0;
          continue;
        }
        const Input& in = ins[f.port][f.element++];
        if (const auto from = producer(in); from && !pushed[*from]) next = *from;
      }
      if (next) {
        pushed[*next] = 1;
        stack.push_back({*next, 0, 0});
        continue;
      }
      canon[f.v] = std::int64_t(order.size());
      order.push_back(f.v);
      stack.pop_back();
    }
  };
  visit(g.picture_index());
  std::vector<std::tuple<std::uint8_t, ir::Hash, std::uint32_t>> starts;
  for (const Root& r : g.roots()) starts.emplace_back(std::uint8_t(r.kind), need_reach ? reach[r.node] : ir::Hash{}, r.node);
  std::sort(starts.begin(), starts.end());
  for (const auto& [k, h, v] : starts) visit(v);

  Canonical c;
  GraphShape& s = c.shape;
  c.graph_node = order;
  s.nodes.reserve(order.size());
  for (std::uint32_t v : order) {
    const Node& x = nodes[v];
    ShapeNode sn;
    sn.kind = x.kind->id;
    sn.shape = shape_params(x);
    sn.type = x.type;
    sn.ids = ids[v] && x.kind->ids;
    sn.frame = x.frame;
    sn.context = x.context;
    sn.offset_read = offset_read[v];
    sn.place_read = x.place_read;
    for (const auto& port : x.inputs) {
      std::vector<ShapeInput> elems;
      for (const Input& in : port) {
        ShapeInput si;
        si.from = in.from == Input::From::Absent  ? InputShape::From::Absent
                  : in.from == Input::From::Node ? InputShape::From::Node
                                                 : InputShape::From::OtherFrame;
        if (const auto from = producer(in)) si.node = std::uint32_t(canon[*from]);
        if (in.from == Input::From::OtherFrame) {
          si.offset = in.offset;
          si.present = in.present;
        }
        elems.push_back(si);
      }
      sn.inputs.push_back(std::move(elems));
    }
    s.nodes.push_back(std::move(sn));
  }
  for (const Root& r : g.roots()) s.roots.push_back({r.kind, std::uint32_t(canon[r.node])});
  std::sort(s.roots.begin(), s.roots.end(), [](const Root& a, const Root& b) {
    return std::tie(a.kind, a.node) < std::tie(b.kind, b.node);
  });
  s.picture = std::uint32_t(canon[g.picture_index()]);

  scene::Encoder e("palladion.graph.shape.v1");
  e.u64(s.nodes.size());
  for (const ShapeNode& sn : s.nodes) {
    put_text(e, sn.kind);
    e.u64(sn.shape.size());
    for (const auto& [name, v] : sn.shape) {
      put_text(e, name);
      put_value(e, v);
    }
    put_type(e, sn.type);
    e.u8(sn.ids).u32(std::uint32_t(sn.frame)).u8(sn.offset_read).u8(sn.place_read).u64(sn.inputs.size());
    for (const auto& port : sn.inputs) {
      e.u64(port.size());
      for (const ShapeInput& in : port) e.u8(std::uint8_t(in.from)).u32(in.node).u32(std::uint32_t(in.offset)).u8(in.present);
    }
  }
  e.u64(s.roots.size());
  for (const Root& r : s.roots) e.u8(std::uint8_t(r.kind)).u32(r.node);
  e.u32(s.picture);
  // Only where there are any, so that every other shape has the hash it had.
  if (const auto others = std::ranges::count_if(s.nodes, [](const ShapeNode& x) { return x.context != 0; })) {
    e.u64(std::uint64_t(others));
    for (std::uint32_t i = 0; i < s.nodes.size(); ++i)
      if (s.nodes[i].context) e.u32(i).u32(s.nodes[i].context);
  }
  s.hash = e.done();
  return c;
}

// ---- The plan -------------------------------------------------------------------------------------------------

std::optional<std::uint32_t> Plan::product(std::uint32_t node, Port port) const {
  const PlanNode& n = nodes[node];
  return port == Port::Main ? n.main : n.ids;
}

namespace {
ir::Hash hash_of(const std::string& s) { return ir::blake3({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()}); }

// Plan::print, or with a hash in the place of each node's fragments.
std::string written(const Plan& plan, bool hashed) {
  const auto& [context, nodes, products, chains, runs, roots, picture] = plan;
  std::string o = std::string("plan ") + gpu::className(context.device_class) + " samples " +
                  std::to_string(context.samples) + " steps " + std::to_string(context.shutter_steps) + " tuning";
  for (const auto& [k, v] : context.tuning) o += " " + k + "=" + std::to_string(v);
  o += "\n";
  std::vector<std::pair<std::size_t, std::size_t>> said(nodes.size());  // where each node's fragments stand in `o`, and how long they are
  for (std::size_t i = 0; i < nodes.size(); ++i) {
    const PlanNode& n = nodes[i];
    o += "node " + std::to_string(i) + " " + n.shape.kind + " group " + n.group + " steps " +
         std::to_string(n.shape.steps) + (n.shape.ids ? " ids" : "") +
         (n.frame ? " frame " + std::to_string(n.frame) : std::string()) +
         (n.context ? " context " + std::to_string(n.context) : std::string()) + " type " + to_string(n.shape.type);
    for (const auto& [k, v] : n.shape.shape) o += " " + k + "=" + fmt_value(v);
    o += " inputs";
    for (std::size_t p = 0; p < n.wiring.size(); ++p) {
      o += " [";
      for (std::size_t e = 0; e < n.wiring[p].size(); ++e) {
        const ShapeInput& in = n.wiring[p][e];
        const InputShape& is = n.shape.inputs[p][e];
        o += e ? " " : "";
        switch (in.from) {
          case InputShape::From::Absent: o += "-"; break;
          case InputShape::From::Node: o += std::to_string(in.node); break;
          case InputShape::From::OtherFrame:
            o += "f" + std::string(in.offset > 0 ? "+" : "") + std::to_string(in.offset);
            o += in.present ? "@" + std::to_string(in.node) : std::string("(absent)");
            break;
        }
        if (!is.form.empty()) o += ":" + is.form;
        if (n.shape.ids && !is.ids_read) o += "/ids-unread";  // only where the node's ids are demanded is it read
      }
      o += "]";
    }
    if (!n.outside_runs.empty()) o += " regional, outside runs: " + n.outside_runs;
    o += "\n";
    if (hashed) {
      const auto of = [](const auto& list) {
        std::string f;
        for (const auto& one : list) {
          if constexpr (requires { one.has_value(); }) {
            f += one ? "published\n" : "none\n";
            if (one) print_fragment(f, *one, "");
          } else {
            print_fragment(f, one, "");
          }
        }
        return hash_of(f);
      };
      o += "  members";
      for (const std::string& m : n.members) o += " " + m;
      o += " do " + n.fragments.hash(of).hex() + " " + n.ids_fragments.hash(of).hex() + " " + n.published_fragments.hash(of).hex() + "\n";
      continue;
    }
    if (n.like) {
      said[i] = said[*n.like], o.append(std::string(o, said[i].first, said[i].second));
      continue;
    }
    said[i].first = o.size();
    for (std::size_t m = 0; m < n.fragments.size(); ++m) {
      o += "  member " + n.members[m] + "\n";
      print_fragment(o, n.fragments[m], "    ");
      if (m < n.ids_fragments.size()) {
        o += "  member " + n.members[m] + " with ids\n";
        print_fragment(o, n.ids_fragments[m], "    ");
      }
      if (m < n.published_fragments.size() && n.published_fragments[m]) {
        o += "  member " + n.members[m] + " published\n";
        print_fragment(o, *n.published_fragments[m], "    ");
      }
    }
    said[i].second = o.size() - said[i].first;
  }
  for (std::size_t i = 0; i < products.size(); ++i) {
    const PlanProduct& p = products[i];
    o += "product " + std::to_string(i) + " node " + std::to_string(p.node) + (p.port == Port::Ids ? " ids" : " main") +
         " form " + p.form + " " + storage_name(p.storage) + " reads " + std::to_string(p.reads) +
         (p.root ? " root" : "") + (p.offset_read ? " offset-read" : "") + (p.place_read ? " place-read" : "") +
         (p.context_read ? " context-read" : "") + (p.recyclable ? " recyclable" : "") + "\n";
  }
  for (std::size_t i = 0; i < chains.size(); ++i) {
    o += "chain " + std::to_string(i) + " " + chains[i].id + " nodes";
    for (std::uint32_t v : chains[i].nodes) o += " " + std::to_string(v);
    o += " elides";
    for (std::uint32_t q : chains[i].elides) o += " " + std::to_string(q);
    o += " shared";
    for (std::uint32_t q : chains[i].shared) o += " " + std::to_string(q);
    o += "\n";
    print_fragment(o, chains[i].fragment, "    ");
    if (chains[i].with_ids) {
      o += "  with ids\n";
      print_fragment(o, chains[i].ids_fragment, "    ");
    }
  }
  for (std::size_t i = 0; i < runs.size(); ++i) {
    o += "run " + std::to_string(i) + " nodes";
    for (std::uint32_t v : runs[i].nodes) o += " " + std::to_string(v);
    o += " order";
    for (std::uint32_t q : runs[i].order) o += " " + std::to_string(q);
    o += " shared";
    for (std::uint32_t q : runs[i].shared) o += " " + std::to_string(q);
    o += "\n";
  }
  o += "roots";
  for (const Root& r : roots) o += std::string(" ") + root_name(r.kind) + ":" + std::to_string(r.node);
  o += " picture " + std::to_string(picture) + "\n";
  return o;
}

}  // namespace

std::string Plan::print() const { return written(*this, false); }
ir::Hash Plan::hash() const {
  return hash_of(written(*this, std::ranges::any_of(nodes, [](const PlanNode& n) { return n.like.has_value(); })));
}

ir::Hash tuning_hash(const ResolvedPreset& preset) {
  scene::Encoder e("palladion.graph.tuning.v1");
  if (preset.table.tuning) {
    e.u64(preset.table.tuning->entries.size());
    for (const auto& t : preset.table.tuning->entries) {
      put_text(e, t->name);
      e.u64(t->value);
    }
  }
  return e.done();
}

PlanKey plan_key(const GraphShape& shape, const ResolvedPreset& preset, const RegistrySnapshot& registry) {
  return {shape.hash, preset.key, tuning_hash(preset), registry.content_hash()};
}

namespace {

/// The plan's runs of regional nodes (plan.h, Runs), from the shape alone.
void runs(Plan& P, const GraphShape& s, const std::vector<const NodeKind*>& kinds,
          const std::vector<std::vector<const Implementation*>>& impls,
          const std::vector<std::vector<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>>>& readers,
          const RegistrySnapshot& reg) {
  const std::uint32_t N = std::uint32_t(s.nodes.size());
  const auto producer = [](const ShapeInput& in) -> std::optional<std::uint32_t> {
    if (in.from == InputShape::From::Node || (in.from == InputShape::From::OtherFrame && in.present)) return in.node;
    return std::nullopt;
  };
  std::vector<std::uint8_t> regional(N, 0);
  for (std::uint32_t i = 0; i < N; ++i) {
    bool all = !impls[i].empty();
    for (const Implementation* impl : impls[i]) all &= impl->exec.regional;
    const Form* form = reg.form(P.products[*P.nodes[i].main].form);
    regional[i] = all && form && !form->surface && s.nodes[i].type.structure != Structure::Records;
  }
  // b continues a run at a: it reads a's main product through a single port of its own frame, not resampled, at a's
  // raster.
  const auto links = [&](std::uint32_t a, std::uint32_t b, std::uint32_t p, std::uint32_t e) {
    const PortDecl& port = kinds[b]->inputs[p];
    return regional[a] && regional[b] && s.nodes[b].inputs[p][e].from == InputShape::From::Node && !port.list &&
           !port.resampled && !port.other_frames && s.nodes[a].type.raster == s.nodes[b].type.raster;
  };
  // Whether `from`'s inputs reach, through nodes outside `stages`, a node of `stages` (canonical order: nothing below
  // the run's first node can).
  const auto reenters = [&](std::uint32_t from, const std::vector<std::uint32_t>& stages) {
    const std::uint32_t floor = stages.front();
    std::vector<std::uint8_t> seen(N, 0);
    std::vector<std::uint32_t> stack;
    const auto push_inputs = [&](std::uint32_t v) {
      for (const auto& port : s.nodes[v].inputs)
        for (const ShapeInput& in : port)
          if (const std::optional<std::uint32_t> u = producer(in); u && *u >= floor && !seen[*u]) {
            seen[*u] = 1;
            stack.push_back(*u);
          }
    };
    // Its direct inputs that are stages are read by rows; every other input is walked.
    for (const auto& port : s.nodes[from].inputs)
      for (const ShapeInput& in : port)
        if (const std::optional<std::uint32_t> u = producer(in); u && *u >= floor && !seen[*u] &&
                                                               std::find(stages.begin(), stages.end(), *u) == stages.end()) {
          seen[*u] = 1;
          stack.push_back(*u);
        }
    while (!stack.empty()) {
      const std::uint32_t v = stack.back();
      stack.pop_back();
      if (std::find(stages.begin(), stages.end(), v) != stages.end()) return true;
      push_inputs(v);
    }
    return false;
  };
  std::vector<std::uint8_t> claimed(N, 0);
  const auto keep = [&](std::vector<std::uint32_t> nodes) {
    if (nodes.size() < 2) return;
    PlanRun run;
    for (std::size_t k = 0; k + 1 < nodes.size(); ++k) {
      const std::uint32_t q = *P.nodes[nodes[k]].main;
      const PlanProduct& pp = P.products[q];
      if (pp.reads != 1 || pp.root || pp.offset_read || pp.context_read) continue;
      run.order.push_back(q);
      if (pp.storage == Storage::Shared) run.shared.push_back(q);
    }
    run.nodes = std::move(nodes);
    P.runs.push_back(std::move(run));
  };
  for (std::uint32_t a = 0; a < N; ++a) {
    if (claimed[a] || !regional[a]) continue;
    claimed[a] = 1;
    std::vector<std::uint32_t> stages{a};
    for (std::uint32_t cur = a;;) {
      std::optional<std::uint32_t> next;
      for (const auto& [b, p, e] : readers[cur])
        if (!claimed[b] && links(cur, b, p, e)) {
          next = b;
          break;
        }
      if (!next) break;
      claimed[*next] = 1;
      if (reenters(*next, stages)) {  // cut before it: it starts the next run
        keep(std::move(stages));
        stages = {*next};
      } else {
        stages.push_back(*next);
      }
      cur = *next;
    }
    keep(std::move(stages));
  }
  std::sort(P.runs.begin(), P.runs.end(), [](const PlanRun& x, const PlanRun& y) { return x.nodes.front() < y.nodes.front(); });
}

}  // namespace

std::vector<std::string> check_declared_costs(const RegistrySnapshot& registry, gpu::DeviceClass cls) {
  std::vector<std::string> out;
  // A shape of `kind` read by an implementation whose input forms are `forms`: every port present, one element of its
  // declared type (none on a port of `absent`), each parameter at its first value.
  const auto shape_of = [&](const NodeKind& kind, const std::vector<std::vector<std::string>>& forms,
                            const std::vector<std::uint32_t>& absent = {}) {
    NodeShape s;
    s.kind = kind.id;
    Params params;
    for (const ParamDecl& d : kind.params) {
      Value v;
      v.type = d.type;
      if (d.type == ParamType::F32) v.count = d.count;
      if (d.type == ParamType::Enum && !d.values.empty()) v.u = d.values.front();
      params.push_back(v);
      if (d.shape) s.shape.push_back({d.name, v});
    }
    std::vector<std::vector<std::optional<ProductType>>> types;
    for (std::size_t p = 0; p < kind.inputs.size(); ++p) {
      const PortDecl& d = kind.inputs[p];
      if (std::find(absent.begin(), absent.end(), p) != absent.end()) {
        s.inputs.push_back({InputShape{}});
        types.push_back({std::nullopt});
        continue;
      }
      ProductType t;
      t.domain = d.domain;
      t.structure = d.structure;
      t.coverage = d.coverage;
      if (d.raster) t.raster = *d.raster;
      InputShape in;
      in.from = InputShape::From::Node;
      in.type = t;
      if (p < forms.size() && !forms[p].empty()) in.form = forms[p].front();
      s.inputs.push_back({in});
      types.push_back({t});
    }
    if (kind.output) s.type = kind.output(TypeArgs{&kind, types, params});
    return s;
  };
  const PlanContext ctx{cls, 1, 1, {}};
  const auto check = [&](const std::string& who, const Executable& exec, const std::vector<NodeShape>& shapes,
                         const std::vector<const NodeKind*>& kinds, const FusedForm* fusion) {
    if (!exec.plan) return;
    try {
      const Fragment f = told(exec.plan(shapes, ctx), shapes, registry);
      if (std::string e = check_cost(f, exec.regional, cls); !e.empty()) out.push_back(who + ": " + e);
      if (fusion)
        if (std::string e = unread_input(f, shapes, kinds, *fusion); !e.empty()) out.push_back(who + ": " + e);
    } catch (const std::exception& x) {
      out.push_back(who + ": its fragment callback threw on the synthesized shape: " + x.what());
    } catch (...) {
      out.push_back(who + ": its fragment callback threw on the synthesized shape");
    }
  };
  for (const auto& impl : registry.implementations()) {
    if (!impl->runs_on(cls)) continue;
    const NodeKind* kind = registry.kind(impl->kind);
    if (!kind) continue;
    check("implementation '" + impl->id + "' of '" + impl->kind + "'", impl->exec,
          {shape_of(*kind, impl->forms.inputs)}, {kind}, nullptr);
  }
  for (const FusedForm* f : registry.fused_forms()) {
    if (!f->runs_on(cls)) continue;
    std::vector<NodeShape> shapes;
    std::vector<const NodeKind*> kinds;
    bool known = true;
    for (std::size_t l = 0; l < f->chain.size(); ++l) {
      const NodeKind* kind = registry.kind(f->chain[l].kind);
      if (!kind) {
        known = false;
        break;
      }
      // A reduction's producer link stands for each of its producers.
      const std::size_t times = f->reduction_steps && l + 1 < f->chain.size() ? f->reduction_steps : 1;
      for (std::size_t k = 0; k < times; ++k) {
        shapes.push_back(shape_of(*kind, {}, f->chain[l].absent));
        kinds.push_back(kind);
      }
    }
    if (known) check("fused form '" + f->id + "'", f->exec, shapes, kinds, f);
  }
  return out;
}

std::vector<ProvisionalCost> Plan::provisional_costs() const {
  std::vector<ProvisionalCost> out;
  // The classes that hold the bound: apple_tile always (dispatch_ns resolves to its default there), any other where
  // dispatch_ns is set.
  if (context.device_class != gpu::DeviceClass::AppleTile && context.tuning_value("dispatch_ns") == 0) return out;
  const auto add = [&out](std::uint32_t node, const std::string& implementation, bool ids, const Fragment& f) {
    for (std::size_t t = 0; t < f.passes.size(); ++t) {
      const PassTemplate& pt = f.passes[t];
      // A Copy or a Fill is no dispatch: instantiation never reads its Cost.
      if (pt.kind == gpu::PassKind::Copy || pt.kind == gpu::PassKind::Fill) continue;
      if (pt.cost ? pt.cost->provenance == Cost::Provenance::Provisional : dispatches(pt))
        out.push_back({node, implementation, ids, std::uint32_t(t), pt.name, !pt.cost});
    }
  };
  for (std::uint32_t v = 0; v < nodes.size(); ++v) {
    const PlanNode& n = nodes[v];
    for (std::size_t m = 0; m < n.fragments.size(); ++m) add(v, n.members[m], false, n.fragments[m]);
    for (std::size_t m = 0; m < n.ids_fragments.size(); ++m) add(v, n.members[m], true, n.ids_fragments[m]);
    for (std::size_t m = 0; m < n.published_fragments.size(); ++m)
      if (n.published_fragments[m]) add(v, n.members[m], false, *n.published_fragments[m]);
  }
  for (const PlanChain& c : chains) {
    add(c.nodes.back(), c.id, false, c.fragment);
    if (c.with_ids) add(c.nodes.back(), c.id, true, c.ids_fragment);
  }
  return out;
}

std::vector<ProvisionalCost> Plan::provisional_costs(const Instance& instance) const {
  // The declarations' list keeps its bound gate; a site priced outside its swept ranges is listed on every class, since
  // its figure is provisional whether or not a bound holds it.
  std::vector<ProvisionalCost> out = provisional_costs();
  std::set<std::tuple<std::uint32_t, std::string, bool, std::uint32_t>> seen;
  for (const Unit& u : instance.units)
    for (const PassSite& s : u.passes) {
      if (s.kind != PassSite::Kind::Work || !s.estimated || s.work >= instance.works.size()) continue;
      const Work& w = instance.works[s.work];
      if (!w.fragment || s.tmpl >= w.fragment->passes.size()) continue;
      const PassTemplate& pt = w.fragment->passes[s.tmpl];
      if (!pt.cost || pt.cost->provenance != Cost::Provenance::Calibrated || s.provenance != Cost::Provenance::Provisional)
        continue;
      if (!seen.insert({w.node, w.implementation, w.ids, s.tmpl}).second) continue;
      ProvisionalCost c{w.node, w.implementation, w.ids, s.tmpl, pt.name};
      c.outside = s.cost_note;
      out.push_back(std::move(c));
    }
  return out;
}

Lowered lower(const GraphShape& s, const ResolvedPreset& preset, const RegistrySnapshot& reg, const Plan* near) {
  // Every refusal of the lowering is a Defect (plan.h, Refusal), with its node where one is known.
  const auto fail = [](std::string m, std::uint32_t node = Refusal::kUnknown) {
    return Lowered{nullptr, std::move(m), Refusal{Refusal::Kind::Defect, node}};
  };
  const std::optional<gpu::DeviceClass> on = gpu_class(preset.table.device_class);
  if (!on)
    return fail("the preset's device class " + std::to_string(std::uint32_t(preset.table.device_class)) +
                " names no class of the layer");
  const gpu::DeviceClass cls = *on;
  auto plan = std::make_shared<Plan>();
  Plan& P = *plan;
  P.context.device_class = cls;
  if (preset.table.settings) {
    P.context.samples = preset.table.settings->samples_3d;
    P.context.shutter_steps = preset.table.settings->shutter_steps;
  }
  // Each key once, its value read as every other reader reads it (ResolvedPreset::tuning), so a table holding a key
  // twice (which admission refuses) cannot lower one value and be read as another.
  if (preset.table.tuning)
    for (const auto& t : preset.table.tuning->entries)
      if (std::none_of(P.context.tuning.begin(), P.context.tuning.end(), [&](const auto& x) { return x.first == t->name; }))
        P.context.tuning.emplace_back(t->name, *preset.tuning(t->name));
  std::sort(P.context.tuning.begin(), P.context.tuning.end());
  const std::uint32_t N = std::uint32_t(s.nodes.size());
  const auto who = [&](std::uint32_t i) { return "node " + std::to_string(i) + " (" + s.nodes[i].kind + ")"; };

  // Each node's resolved group and its members registered for the class, whatever the device's facts (the chooser
  // picks among those whose needs hold, at instantiation), and their forms.
  std::vector<std::vector<const Implementation*>> impls(N);
  std::vector<const NodeKind*> kinds(N);
  P.nodes.resize(N);
  for (std::uint32_t i = 0; i < N; ++i) {
    const ShapeNode& sn = s.nodes[i];
    PlanNode& pn = P.nodes[i];
    kinds[i] = reg.kind(sn.kind);
    if (!kinds[i]) return fail(who(i) + ": the kind is not registered", i);
    pn.group = std::string(preset.group(sn.kind));
    pn.frame = sn.frame;
    pn.context = sn.context;
    if (pn.group.empty())
      return fail(who(i) + ": the preset resolved no implementation of the kind on " + gpu::className(cls), i);
    for (const Implementation* impl : reg.members(sn.kind, pn.group)) {
      if (!impl->runs_on(cls)) continue;
      if (!impl->exec.plan) return fail(who(i) + ": implementation '" + impl->id + "' has no plan fragment", i);
      pn.members.push_back(impl->id);
      impls[i].push_back(impl);
    }
    if (impls[i].empty()) return fail(who(i) + ": group '" + pn.group + "' has no member on " + gpu::className(cls), i);
    if (impls[i][0]->forms.main.empty())
      return fail(who(i) + ": implementation '" + impls[i][0]->id + "' names no form for its main product", i);
    if (sn.ids && impls[i][0]->forms.ids.empty())
      return fail(who(i) + ": its ids are demanded and implementation '" + impls[i][0]->id + "' names no ids form", i);
    if (sn.type.structure == Structure::Records)
      if (const Form* f = reg.form(impls[i][0]->forms.main); !f || !read_whole(*f))
        return fail(who(i) + ": it writes Records, and implementation '" + impls[i][0]->id + "' stores it in form '" +
                    impls[i][0]->forms.main + "': a table is stored in bytes, or in a texture with levels", i);
  }
  const auto main_form = [&](std::uint32_t i) -> const std::string& { return impls[i][0]->forms.main; };

  // Each node's shape as a fragment sees it; the forms its inputs arrive in, checked against what it reads.
  for (std::uint32_t i = 0; i < N; ++i) {
    const ShapeNode& sn = s.nodes[i];
    PlanNode& pn = P.nodes[i];
    pn.shape.kind = sn.kind;
    pn.shape.shape = sn.shape;
    pn.shape.type = sn.type;
    pn.shape.ids = sn.ids;
    pn.wiring = sn.inputs;
    // FD6 collapses a held shutter to one input. Broadcast it over the original
    // exposure: recomputing the sum from one term alone can change the last bits.
    if (kinds[i]->conversion == Conversion::Composite) pn.shape.steps = P.context.shutter_steps;
    const PortForms& reads = impls[i][0]->forms;
    for (std::size_t p = 0; p < sn.inputs.size(); ++p) {
      std::vector<InputShape> elems;
      if (kinds[i]->inputs[p].list) pn.shape.steps = std::max<std::uint32_t>(pn.shape.steps, std::uint32_t(sn.inputs[p].size()));
      const std::vector<std::string>* accepted = p < reads.inputs.size() && !reads.inputs[p].empty() ? &reads.inputs[p] : nullptr;
      for (const ShapeInput& in : sn.inputs[p]) {
        InputShape is;
        is.from = in.from;
        is.offset = in.offset;
        is.ids_read = reads_ids(kinds[i]->inputs[p], std::uint32_t(elems.size()));
        is.first_same = std::uint32_t(elems.size());
        if (in.from == InputShape::From::Node)
          for (std::uint32_t e = 0; e < is.first_same; ++e)
            if (sn.inputs[p][e].from == InputShape::From::Node && sn.inputs[p][e].node == in.node) {
              is.first_same = e;
              break;
            }
        if (in.from == InputShape::From::Node || (in.from == InputShape::From::OtherFrame && in.present)) {
          is.type = s.nodes[in.node].type;
          is.form = main_form(in.node);
        }
        if (!is.form.empty() && accepted && std::find(accepted->begin(), accepted->end(), is.form) == accepted->end()) {
          std::string list;
          for (const std::string& f : *accepted) list += (list.empty() ? "" : ", ") + f;
          return fail(who(i) + ", port '" + kinds[i]->inputs[p].name + "': it arrives in form '" + is.form +
                      "', and group '" + pn.group + "' reads only " + list, i);
        }
        elems.push_back(std::move(is));
      }
      pn.shape.inputs.push_back(std::move(elems));
    }
  }

  // Products, their reads (through every port, with an offset or not), roots and storage.
  std::vector<std::vector<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>>> readers(N);  // of main products
  for (std::uint32_t i = 0; i < N; ++i)
    for (std::uint32_t p = 0; p < s.nodes[i].inputs.size(); ++p)
      for (std::uint32_t e = 0; e < s.nodes[i].inputs[p].size(); ++e) {
        const ShapeInput& in = s.nodes[i].inputs[p][e];
        if (in.from == InputShape::From::Node || (in.from == InputShape::From::OtherFrame && in.present))
          readers[in.node].emplace_back(i, p, e);
      }
  for (std::uint32_t i = 0; i < N; ++i) {
    const ShapeNode& sn = s.nodes[i];
    PlanNode& pn = P.nodes[i];
    PlanProduct m;
    m.node = i;
    m.port = Port::Main;
    m.form = main_form(i);
    m.reads = std::uint32_t(readers[i].size());
    m.offset_read = sn.offset_read;
    m.place_read = sn.place_read;
    for (const auto& [r, p, e] : readers[i]) m.context_read |= kinds[r]->inputs[p].other_contexts;
    const bool shared = kinds[i]->reuse == Reuse::Shared || sn.offset_read || sn.place_read || m.context_read;
    m.storage = shared ? Storage::Shared : Storage::Local;
    const Form* const form = reg.form(m.form);
    if (form && form->surface) m.storage = Storage::Local;
    if (form && form->lies_as_inputs && m.storage == Storage::Shared)
      return fail(who(i) + ": " + (m.context_read ? "another context" : "another frame") + " reads its product, which would be stored for it, " +
                      "and form '" + m.form + "' is read by the places of the node's inputs, which may be made again and lie otherwise " +
                      "(Form::lies_as_inputs)", i);
    if (form && form->names_inputs)
      for (const auto& port : sn.inputs)
        for (const ShapeInput& in : port) {
          if (in.from != InputShape::From::Node && (in.from != InputShape::From::OtherFrame || !in.present)) continue;
          const PlanProduct::Held held{SlotRef::kAll, P.nodes[in.node].main, SlotRef::kAll};
          const Form* const of = reg.form(P.products[*held.product].form);
          if (of && std::ranges::any_of(of->components, [](const Component& c) { return c.kind == gpu::SlotKind::Structure; }) && !std::ranges::contains(m.holds, held))
            m.holds.push_back(held);
        }
    pn.main = std::uint32_t(P.products.size());
    P.products.push_back(m);
    if (sn.ids) {
      PlanProduct d;
      d.node = i;
      d.port = Port::Ids;
      d.form = impls[i][0]->forms.ids;
      pn.ids = std::uint32_t(P.products.size());
      P.products.push_back(d);
    }
  }
  for (const Root& r : s.roots) {
    const PlanNode& pn = P.nodes[r.node];
    if (r.kind == RootKind::Ids) {
      if (pn.ids) P.products[*pn.ids].root = true;
    } else {
      P.products[*pn.main].root = true;
    }
  }

  // Fusion: every match, by the shape's conditions, each with the products of `shared` storage it elides. Which
  // matches an instance takes follows from the resolver's answers for those (L3), in this order.
  if (P.context.tuning_value("unfused") == 0) {
    const auto elide = [&](PlanChain& c, std::uint32_t node) {
      const auto q = *P.nodes[node].main;
      const auto& product = P.products[q];
      const Form* form = reg.form(product.form);
      if (product.reads != 1 || product.root || product.offset_read || product.context_read || !form || form->surface ||
          form->rounding.empty())
        return false;
      c.elides.push_back(q);
      if (product.storage == Storage::Shared) c.shared.push_back(q);
      return true;
    };
    for (const FusedForm* F : reg.fused_forms()) {
      if (!F->runs_on(cls)) continue;
      // A link holds a node of its kind and group; written for a step count (ChainLink::steps), one of exactly that
      // count, its own shape's; with ports it needs absent (ChainLink::absent), one with no product on any of them; of
      // a form without ids (FusedForm::without_ids), one whose ids nothing demands.
      const auto holds = [&](const ChainLink& link, std::uint32_t node) {
        const PlanNode& n = P.nodes[node];
        return n.shape.kind == link.kind && n.group == link.group && (link.steps == 0 || n.shape.steps == link.steps) &&
               !(F->without_ids && n.shape.ids) &&
               std::all_of(link.absent.begin(), link.absent.end(), [&](std::uint32_t p) {
                 return std::none_of(n.shape.inputs[p].begin(), n.shape.inputs[p].end(),
                                     [](const InputShape& in) { return in.type.has_value(); });
               });
      };
      if (F->reduction_steps) {
        const auto& source = F->chain[0];
        const auto& sink = F->chain[1];
        for (std::uint32_t r = 0; r < N; ++r) {
          if (P.nodes[r].shape.steps != F->reduction_steps || !holds(sink, r)) continue;
          const auto& list = s.nodes[r].inputs[sink.port];
          if (list.size() != F->reduction_steps) continue;
          PlanChain c;
          c.id = F->id;
          for (const auto& input : list) {
            if (input.from != InputShape::From::Node || !holds(source, input.node) || !elide(c, input.node)) break;
            c.nodes.push_back(input.node);
          }
          if (c.nodes.size() != list.size()) continue;
          c.nodes.push_back(r);
          P.chains.push_back(std::move(c));
        }
        continue;
      }
      for (std::uint32_t n0 = 0; n0 < N; ++n0) {
        if (!holds(F->chain[0], n0)) continue;
        PlanChain c;
        c.id = F->id;
        c.nodes = {n0};
        bool ok = true;
        for (std::size_t l = 1; l < F->chain.size() && ok; ++l) {
          const std::uint32_t prev = c.nodes.back();
          ok = elide(c, prev);
          if (!ok) break;
          const auto& [r, port, element] = readers[prev][0];
          ok = s.nodes[r].inputs[port][element].from == InputShape::From::Node && port == F->chain[l].port &&
               holds(F->chain[l], r);
          // A list link elides the whole port. Even one distinct reader per view cannot turn
          // a reduction into a chain. The reader above witnesses presence; steps counts the
          // longest list or the composite's full exposure, even for a held input.
          if (kinds[r]->inputs[port].list && P.nodes[r].shape.steps != 1) ok = false;
          if (!ok) break;
          c.nodes.push_back(r);
        }
        if (ok) P.chains.push_back(std::move(c));
      }
    }
    std::stable_sort(P.chains.begin(), P.chains.end(), [](const PlanChain& a, const PlanChain& b) {
      if (a.nodes.size() != b.nodes.size()) return a.nodes.size() > b.nodes.size();
      if (a.id != b.id) return a.id < b.id;
      return a.nodes.front() < b.nodes.front();
    });
  }

  // Fragments: each member's for every node, without its ids and, where they are demanded, with them; each match's
  // fused form's, likewise.
  std::map<const NodeKind*, std::vector<std::uint32_t>> firsts;  // of each kind, the nodes that none before is like
  const auto alone_in = [](const Plan& of, const PlanNode& n) { return of.products[*n.main].storage == Storage::Shared && !n.shape.ids; };  // published with nothing but its main product
  const auto alone = [&](std::uint32_t i) { return alone_in(P, P.nodes[i]); };
  if (near && near->context != P.context) near = nullptr;
  const auto takes = [](PlanNode& pn, const PlanNode& same) {
    pn.fragments = same.fragments, pn.ids_fragments = same.ids_fragments, pn.published_fragments = same.published_fragments;
  };
  for (std::uint32_t i = 0; i < N; ++i) {
    PlanNode& pn = P.nodes[i];
    const NodeKind* k = kinds[i];
    auto& before = firsts[k];
    if (const auto j = std::ranges::find_if(before, [&](std::uint32_t j) { return impls[j] == impls[i] && alone(j) == alone(i) && P.nodes[j].shape == pn.shape; }); j != before.end()) {
      pn.like = *j, takes(pn, P.nodes[*j]);
      continue;
    }
    before.push_back(i);
    if (near)
      if (const auto n = std::ranges::find_if(near->nodes, [&](const PlanNode& n) { return n.members == pn.members && alone_in(*near, n) == alone(i) && n.shape == pn.shape; }); n != near->nodes.end()) {
        takes(pn, *n);
        continue;
      }
    for (int with_ids = 0; with_ids < (pn.shape.ids ? 2 : 1); ++with_ids) {
      NodeShape shape = pn.shape;
      shape.ids = with_ids;
      for (const Implementation* impl : impls[i]) {
        Fragment f = told(impl->exec.plan({&shape, 1}, P.context), {&shape, 1}, reg);
        const PortForms* forms = &impl->forms;
        if (std::string e = check_fragment(f, {&shape, 1}, {&k, 1}, {&forms, 1}, reg, nullptr); !e.empty())
          return fail(who(i) + ", implementation '" + impl->id + "'" + (with_ids ? " with ids" : "") + ": " + e, i);
        if (std::string e = check_cost(f, impl->exec.regional, cls); !e.empty())
          return fail(who(i) + ", implementation '" + impl->id + "'" + (with_ids ? " with ids" : "") + ": " + e, i);
        (with_ids ? pn.ids_fragments : pn.fragments).edit().push_back(std::move(f));
      }
    }
    // Where the node may be published, and with nothing but its main product (Executable::plan_published).
    if (!alone(i)) continue;
    for (std::size_t m = 0; m < impls[i].size(); ++m) {
      const Implementation* impl = impls[i][m];
      if (!impl->exec.plan_published) continue;
      Fragment f = told(impl->exec.plan_published({&pn.shape, 1}, P.context), {&pn.shape, 1}, reg);
      const PortForms* forms = &impl->forms;
      std::string e = check_fragment(f, {&pn.shape, 1}, {&k, 1}, {&forms, 1}, reg, nullptr);
      if (e.empty()) e = check_cost(f, impl->exec.regional, cls);
      if (e.empty() && (impl->exec.regional || f.recyclable))
        e = "a published product's own fragment is of no regional implementation, and it recycles nothing";
      if (!e.empty()) return fail(who(i) + ", implementation '" + impl->id + "' published: " + e, i);
      auto& published = pn.published_fragments.edit();
      published.resize(impls[i].size()), published[m] = std::move(f);
    }
  }
  // A main product a member declares recyclable is marked (Fragment::recyclable), with or without its ids.
  for (std::uint32_t i = 0; i < N; ++i) {
    const PlanNode& pn = P.nodes[i];
    bool any = false;
    for (const Fragment& f : pn.fragments) any |= f.recyclable;
    for (const Fragment& f : pn.ids_fragments) any |= f.recyclable;
    if (any) P.products[*pn.main].recyclable = true;
  }
  for (PlanChain& c : P.chains) {
    const FusedForm* F = nullptr;
    for (const FusedForm* x : reg.fused_forms())
      if (x->id == c.id) F = x;
    std::vector<NodeShape> shapes;
    std::vector<const NodeKind*> ks;
    std::vector<const PortForms*> forms;
    bool any_ids = false;
    for (std::uint32_t v : c.nodes) {
      shapes.push_back(P.nodes[v].shape);
      any_ids |= shapes.back().ids;
      shapes.back().ids = false;
      ks.push_back(kinds[v]);
      forms.push_back(&impls[v][0]->forms);
    }
    c.fragment = told(F->exec.plan(shapes, P.context), shapes, reg);
    if (std::string e = check_fragment(c.fragment, shapes, ks, forms, reg, F); !e.empty())
      return fail("fused form '" + c.id + "' over node " + std::to_string(c.nodes.front()) + ": " + e, c.nodes.back());
    if (std::string e = check_cost(c.fragment, F->exec.regional, cls); !e.empty())
      return fail("fused form '" + c.id + "' over node " + std::to_string(c.nodes.front()) + ": " + e, c.nodes.back());
    if (F->ids && any_ids) {
      for (std::size_t l = 0; l < c.nodes.size(); ++l) shapes[l].ids = P.nodes[c.nodes[l]].shape.ids;
      c.with_ids = true;
      c.ids_fragment = told(F->exec.plan(shapes, P.context), shapes, reg);
      if (std::string e = check_fragment(c.ids_fragment, shapes, ks, forms, reg, F); !e.empty())
        return fail("fused form '" + c.id + "' over node " + std::to_string(c.nodes.front()) + " with ids: " + e,
                    c.nodes.back());
      if (std::string e = check_cost(c.ids_fragment, F->exec.regional, cls); !e.empty())
        return fail("fused form '" + c.id + "' over node " + std::to_string(c.nodes.front()) + " with ids: " + e,
                    c.nodes.back());
    }
  }
  // What the products hold (PlanProduct::holds), of every fragment that may make one.
  bool held_outside = false;  // one does, by what a fragment says
  const auto held_by = [&](const Fragment& f, std::span<const std::uint32_t> nodes) -> std::string {
    for (const Holding& h : f.holds) {
      if (h.holder.space != SlotRef::Space::Output) continue;
      const bool ids = h.holder.index == std::uint32_t(Port::Ids);
      const std::optional<std::uint32_t> made = P.product(nodes[h.holder.link], ids ? Port::Ids : Port::Main);
      if (!made) continue;
      PlanProduct& pp = P.products[*made];
      const UseTemplate read{h.holder, gpu::Access::Read, gpu::kStageCompute};
      for (const PassTemplate::Through& t : through(f, {&read, 1}, gpu::kStageCompute)) {
        PlanProduct::Held held{h.holder.component, {}, t.slot.component};
        if (t.slot.space != SlotRef::Space::Own) {
          std::uint32_t node = nodes[t.slot.link];
          Port port = Port(t.slot.index);
          if (t.slot.space == SlotRef::Space::Input) {
            const ShapeInput& in = s.nodes[node].inputs[t.slot.index][std::size_t(t.slot.element)];
            if (in.from != InputShape::From::Node && (in.from != InputShape::From::OtherFrame || !in.present)) continue;
            node = in.node, port = t.slot.product;
          }
          held.product = P.product(node, port);
          if (!held.product) continue;
        }
        if (pp.storage == Storage::Shared && (!held.product || P.products[*held.product].port == Port::Ids))
          return slot_ref_name(f, h.holder) + " is stored for others to read, and it holds where " + slot_ref_name(f, t.slot) +
                 " lies (Fragment::holds), which " + (held.product ? "nobody stores" : "is gone with the unit that makes it");
        if (!std::ranges::contains(pp.holds, held)) pp.holds.push_back(held);
        held_outside = true;
      }
    }
    return {};
  };
  for (std::uint32_t i = 0; i < N; ++i) {
    const PlanNode& pn = P.nodes[i];
    const auto of = [&](std::size_t m, const Fragment& f) {
      std::string e = f.holds.empty() ? std::string() : held_by(f, {&i, 1});
      return e.empty() ? e : who(i) + ", implementation '" + pn.members[m] + "': " + e;
    };
    for (std::size_t m = 0; m < pn.members.size(); ++m) {
      if (std::string e = of(m, pn.fragments[m]); !e.empty()) return fail(e, i);
      if (m < pn.ids_fragments.size())
        if (std::string e = of(m, pn.ids_fragments[m]); !e.empty()) return fail(e, i);
      if (m < pn.published_fragments.size() && pn.published_fragments[m])
        if (std::string e = of(m, *pn.published_fragments[m]); !e.empty()) return fail(e, i);
    }
  }
  for (const PlanChain& c : P.chains)
    for (const Fragment* f : {&c.fragment, &c.ids_fragment})
      if (!f->holds.empty())
        if (std::string e = held_by(*f, c.nodes); !e.empty())
          return fail("fused form '" + c.id + "' over node " + std::to_string(c.nodes.front()) + ": " + e, c.nodes.back());
  // Nor is a copy of such a product left unsaid (check_holds has the same of a fragment's own holders).
  const auto copied = [&](const Fragment& f, std::span<const std::uint32_t> nodes) -> std::string {
    for (const PassTemplate& pt : f.passes)
      for (const UseTemplate& u : pt.uses) {
        if (!copies(u) || u.slot.space != SlotRef::Space::Input) continue;
        const std::vector<ShapeInput>& port = s.nodes[nodes[u.slot.link]].inputs[u.slot.index];
        for (std::size_t k = 0; k < port.size(); ++k) {
          if ((u.slot.element != SlotRef::kStep && std::size_t(u.slot.element) != k) || (port[k].from != InputShape::From::Node && !(port[k].from == InputShape::From::OtherFrame && port[k].present))) continue;
          const std::optional<std::uint32_t> q = P.product(port[k].node, u.slot.product);
          if (!q || std::ranges::none_of(P.products[*q].holds, [&](const PlanProduct::Held& h) { return h.component == u.slot.component || h.component == SlotRef::kAll || u.slot.component == SlotRef::kAll; })) continue;
          const SlotRef* const to = copied_unsaid(f, pt, [&](const Holding& h) {
            return std::ranges::any_of(h.targets, [&](const SlotRef& t) { return t.space == u.slot.space && t.index == u.slot.index && t.link == u.slot.link && t.product == u.slot.product && std::size_t(t.element) == k; });
          });
          if (to) return "pass '" + pt.name + "' copies " + slot_ref_name(f, u.slot) + ", which holds where others lie (Fragment::holds), to " + slot_ref_name(f, *to) + ", which isn't said to hold it";
        }
      }
    return {};
  };
  if (held_outside) {
    for (std::uint32_t i = 0; i < N; ++i) {
      for (const SharedList<Fragment>* made : {&P.nodes[i].fragments, &P.nodes[i].ids_fragments})
        for (const Fragment& f : *made)
          if (std::string e = copied(f, {&i, 1}); !e.empty()) return fail(who(i) + ": " + e, i);
      for (const auto& f : P.nodes[i].published_fragments)
        if (std::string e = f ? copied(*f, {&i, 1}) : std::string(); !e.empty()) return fail(who(i) + ": " + e, i);
    }
    for (const PlanChain& c : P.chains)
      for (const Fragment* f : {&c.fragment, &c.ids_fragment})
        if (std::string e = copied(*f, c.nodes); !e.empty()) return fail("fused form '" + c.id + "': " + e, c.nodes.back());
  }
  // A regional declaration that cannot take effect is named beside its node: a node that writes Records has no rows,
  // whichever member of its group declares itself regional.
  for (std::uint32_t i = 0; i < N; ++i) {
    bool any = false;
    for (const Implementation* impl : impls[i]) any |= impl->exec.regional;
    if (any && s.nodes[i].type.structure == Structure::Records) P.nodes[i].outside_runs = "writes Records";
  }
  // A regional declaration holds of every fragment it covers, whatever the tuning (refused by name otherwise).
  for (std::uint32_t i = 0; i < N; ++i) {
    const PlanNode& pn = P.nodes[i];
    for (std::size_t m = 0; m < impls[i].size(); ++m) {
      if (!impls[i][m]->exec.regional) continue;
      for (const Fragment* f : {&pn.fragments[m], m < pn.ids_fragments.size() ? &pn.ids_fragments[m] : nullptr})
        if (f)
          if (std::string e = check_regional(*f); !e.empty())
            return fail(who(i) + ", implementation '" + impls[i][m]->id + "': " + e, i);
    }
  }
  for (const PlanChain& c : P.chains) {
    const FusedForm* F = nullptr;
    for (const FusedForm* x : reg.fused_forms())
      if (x->id == c.id) F = x;
    if (!F->exec.regional) continue;
    for (const Fragment* f : {&c.fragment, c.with_ids ? &c.ids_fragment : nullptr})
      if (f)
        if (std::string e = check_regional(*f); !e.empty())
          return fail("fused form '" + c.id + "' over node " + std::to_string(c.nodes.front()) + ": " + e,
                      c.nodes.back());
  }
  // A row quantum (Fragment::row_quantum) on a node that writes Records would take no effect: a table has no rows, so it
  // is never cut by rows (instance.cpp, by_rows), and the quantum could only refuse an odd height. Refused by name, of
  // an implementation's fragments and a fused form's alike.
  const auto records_quantum = [](const Fragment& f) {
    return "it declares a row quantum of " + std::to_string(f.row_quantum) +
           " (Fragment::row_quantum), and it writes Records: a table has no rows for a quantum to divide";
  };
  for (std::uint32_t i = 0; i < N; ++i) {
    if (s.nodes[i].type.structure != Structure::Records) continue;
    const PlanNode& pn = P.nodes[i];
    for (std::size_t m = 0; m < impls[i].size(); ++m)
      for (const Fragment* f : {&pn.fragments[m], m < pn.ids_fragments.size() ? &pn.ids_fragments[m] : nullptr})
        if (f && f->row_quantum != 1)
          return fail(who(i) + ", implementation '" + impls[i][m]->id + "': " + records_quantum(*f), i);
  }
  for (const PlanChain& c : P.chains) {
    if (s.nodes[c.nodes.back()].type.structure != Structure::Records) continue;
    for (const Fragment* f : {&c.fragment, c.with_ids ? &c.ids_fragment : nullptr})
      if (f && f->row_quantum != 1)
        return fail("fused form '" + c.id + "' over node " + std::to_string(c.nodes.front()) + ": " + records_quantum(*f),
                    c.nodes.back());
  }
  if (P.context.tuning_value("band_bytes") != 0) runs(P, s, kinds, impls, readers, reg);
  P.roots = s.roots;
  P.picture = s.picture;
  return {plan, {}, std::nullopt};
}

void PlanMemo::asked(const Plan* plan) {
  if (most_) asked_[plan] = ++now_;
}
void PlanMemo::let_go() {
  while (most_ && nodes_ > most_ && plans_.size() > 1) {
    const auto it = std::ranges::min_element(plans_, {}, [&](const auto& p) { return asked_.at(p.second.get()); });
    const Plan* gone = it->second.get();
    nodes_ -= gone->nodes.size(), asked_.erase(gone);
    std::erase_if(ordered_, [&](const auto& o) { return o.second.plan.get() == gone; });
    plans_.erase(it);
  }
}

Lowered PlanMemo::get(const GraphShape& shape, const ResolvedPreset& preset, const RegistrySnapshot& registry) {
  const PlanKey key = plan_key(shape, preset, registry);
  std::shared_ptr<const Plan> near;
  {
    std::lock_guard<std::mutex> l(m_);
    if (auto it = plans_.find(key); it != plans_.end()) {
      ++hits_, asked(it->second.get());
      return {it->second, {}, std::nullopt};
    }
    PlanKey as = last_.first;
    if (as.shape = key.shape; as == key) near = last_.second;
  }
  Lowered out = lower(shape, preset, registry, near.get());
  std::lock_guard<std::mutex> l(m_);
  ++misses_;
  if (!out.plan) return out;
  last_ = {key, out.plan};
  const auto [it, fresh] = plans_.emplace(key, out.plan);
  if (fresh) nodes_ += out.plan->nodes.size();
  asked(it->second.get()), let_go();
  return out;
}

ShapedPlan PlanMemo::get(const Graph& graph, const ResolvedPreset& preset, const RegistrySnapshot& registry) {
  const PlanKey key{graph.order_key(), preset.key, tuning_hash(preset), registry.content_hash()};
  {
    std::lock_guard<std::mutex> l(m_);
    if (auto it = ordered_.find(key); it != ordered_.end()) {
      ++order_hits_, asked(it->second.plan.get());
      return it->second;
    }
  }
  auto c = std::make_shared<const Canonical>(canonical(graph));
  Lowered l = get(c->shape, preset, registry);
  ShapedPlan out{std::move(c), std::move(l.plan), std::move(l.error), l.refusal};
  if (out.plan) {
    std::lock_guard<std::mutex> lock(m_);
    if (!most_ || asked_.contains(out.plan.get())) ordered_.emplace(key, out);  // not of one that others have pushed out meanwhile
  }
  return out;
}

std::size_t PlanMemo::size() const {
  std::lock_guard<std::mutex> l(m_);
  return plans_.size();
}

}  // namespace palladion::graph
