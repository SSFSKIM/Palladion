// Test-only taps after the last tail correction. Capture the list counts
// on small shots only: tail4096 borrows the count plane, so reject that
// class before interpreting a count. Never add these copies to a timed graph.
#pragma once
#include <array>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/graph/instance.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d::tail_control {
using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;

enum class Trial { Off, Serial, Parallel };
struct Pick final : Chooser {
  std::string member;
  U choose(std::string_view kind, std::string_view, std::span<const std::string> members) override {
    if (kind != "engine.view3d") return 0;
    const auto it = std::ranges::find(members, member);
    return U(it - members.begin());  // no silent fallback
  }
};

enum Plane : U { Ow, S, Edge, Store, Counts, Planes };
constexpr U bytes[] = {8, 8, 4, 64, 4};
inline A size_of(U plane, U width, U height) { return (A(width) * height + (plane == Store ? light_records(width, height) : 0)) * bytes[plane]; }
constexpr std::string_view prefix = "tail.check.";
using Capture = std::array<std::vector<U>, Planes>;

// Only for the pre-sized, non-recycled comparisons. There is exactly one
// 64-byte store slot per pixel, after the tiles' light. The actual opening ID is read by the fold.
inline void register_capture(Registry& r, CountLinks counts) {
  ensure_surface_forms(r);
  coverage2d::ensure_layer_form(r);
  Registry source = r;
  register_view3d(source, ViewStorage::Stored, counts);
  for (auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) {
    auto impl = *source.implementation("engine.view3d", view_implementation(cls, counts));
    auto& x = impl.exec;
    x.plan = [plan = x.plan](auto nodes, const auto& pc) {
      auto f = plan(nodes, pc);
      const auto heads = std::ranges::find(f.slots, "heads", &SlotTemplate::role);
      if (heads == f.slots.end()) throw std::logic_error("no heads");
      const auto count = SlotRef::own(U(heads - f.slots.begin()));
      for (U p = 0; p < Planes; ++p) {
        const std::string name = std::string(prefix) + std::to_string(p);
        const auto dst = SlotRef::own(U(f.slots.size()));
        f.slots.push_back({name, gpu::SlotKind::Bytes, gpu::Memory::Readback});
        const auto src = p == Counts ? count : SlotRef::output(Port::Main, p);
        f.passes.push_back({name, gpu::PassKind::Copy, 0, Axis::None,
                            {{src, gpu::Access::Read, gpu::kStageCopy},
                             {dst, gpu::Access::Write, gpu::kStageCopy}}, {}, {}});
      }
      return f;
    };
    x.sizes = [measure = x.sizes](const SizeContext& c) {
      auto s = measure(c);
      for (U p = 0; p < Planes; ++p) s.slots.push_back(size_of(p, c.width, c.height));
      return s;
    };
    x.record = [record = x.record](RecordContext& c) {
      if (!c.tmpl.name.starts_with(prefix)) return record(c);
      const U p = U(c.tmpl.uses.at(1).slot.index + Planes - c.sizes.slots.size());
      const A pixels = A(c.width) * c.height, size = size_of(p, c.width, c.height);
      if (p == Store && c.sizes.output_bytes.at(0).at(Store) != size)
        throw std::logic_error("unexpected Y10 store size");
      c.list.copy(c.pass, p == Counts ? pixels * 4 : 0, 0, size);
    };
    std::string error;
    const auto id = impl.id;
    if (!r.add_implementation(std::move(impl), &error) || !r.prefer("engine.view3d", cls, {id}, &error))
      throw std::logic_error(error);
  }
}

// Preallocate outside the completion hook. A missing copy must fail, not
// compare two zero-filled images. The test inspects only accepted views.
struct Audit {
  struct Tap { U slot, step, plane, segment; bool copied = false; };
  std::vector<Tap> taps;
  std::vector<Capture> views;
  bool intact = true;
  void prepare(const Instance& inst) {
    const auto& u = inst.units.at(0);
    views.resize(u.judged.size());
    for (U i = 0; i < u.slots.size(); ++i) {
      const auto& s = u.slots[i];
      if (s.role != SlotSite::Role::Own) continue;
      const auto& work = inst.works.at(s.index);
      const auto& slots = work.fragment->slots;
      if (!slots.at(s.component).role.starts_with(prefix)) continue;
      const U step = work.nodes.front()->params[2].u;
      const U plane = U(s.component + Planes - slots.size());
      views.at(step).at(plane).resize(u.graph.slots[i].bytes / 4);
      taps.push_back({i, step, plane, U(s.last_segment)});
    }
  }
  void take(U segment, const gpu::Recording& rec) noexcept {
    for (auto& t : taps) if (t.segment == segment) {
      auto& dst = views[t.step][t.plane];
      const auto b = rec.readback(t.slot);
      if (!b.empty() && b.size() == dst.size() * 4) {
        std::memcpy(dst.data(), b.data(), b.size());
        t.copied = true;
      }
    }
  }
  bool complete() const {
    return !views.empty() && taps.size() == views.size() * Planes &&
           std::ranges::all_of(taps, &Tap::copied);
  }
};
}  // namespace palladion::render::view3d::tail_control
