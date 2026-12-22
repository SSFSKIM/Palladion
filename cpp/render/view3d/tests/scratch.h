#pragma once

#include <gtest/gtest.h>

#include <cstdint>
#include <iostream>
#include <set>

#include "palladion/graph/instance.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d::testing {

inline gpu::Admission serial_admit(gpu::Device& d, const gpu::Reservation& r) {
  // This untimed serial probe has no concurrent admissions or outstanding
  // frames. A different size class can leave incompatible idle chunks in
  // the pool. One pressure reclaim is enough here; never spin on Never.
  // The retry presents the refusal's lineage, so a device refusal it still
  // meets is judged as a retry's (Never once nothing left could make room),
  // not answered as an arrival's Wait.
  auto& budget = d.frameBudget();
  auto a = d.admit(budget, r);
  if (a.frame || a.refused.never() || budget.used() || !d.reclaim()) return a;
  auto retry = r;
  retry.retryOf = a.refused.lineage();
  return d.admit(budget, retry);
}

// Same binary, same allocator, same passes. Remove only the view's
// lifetime declarations in a fresh registry for the trace control.
inline void register_undeclared(graph::Registry& r) {
  graph::Registry source = r;
  register_view3d(source);
  for (const auto& item : source.implementations()) {
    if (item->kind != "engine.view3d" || item->id != item->group_id()) continue;
    auto copy = *item;
    copy.exec.plan = [make = item->exec.plan](auto nodes, const auto& pc) {
      auto f = make(nodes, pc);
      for (auto& s : f.slots) s.lifetime_local = false;
      return f;
    };
    std::string error;
    ASSERT_TRUE(r.add_implementation(copy, &error)) << error;
    for (auto cls : copy.classes) ASSERT_TRUE(r.prefer(copy.kind, cls, {copy.id}, &error)) << error;
  }
}

// Inspect the physical bindings the resolve actually sees, not the number of
// logical declarations. Retrying can change the size of only some views.
inline void check_scratch(const graph::Instance& instance, bool control, unsigned expected_sizes = 1) {
  const auto& u = instance.units.front();
  std::set<std::uint32_t> heads, nodes, counters;
  std::set<std::uint64_t> head_sizes, node_sizes;
  std::size_t views = 0;
  bool rewrites_nodes = false;
  for (std::size_t i = 0; i < u.passes.size(); ++i) {
    const auto& site = u.passes[i];
    if (site.kind != graph::PassSite::Kind::Work || site.chunk.index) continue;
    const auto& work = instance.works.at(site.work);
    const auto& pass = work.fragment->passes.at(site.tmpl);
    if (pass.name == "tail") rewrites_nodes |= pass.uses.at(3).access == gpu::Access::ReadWrite;
    if (pass.name != "resolve") continue;
    ++views;
    const auto physical = [&](std::size_t use) {
      return u.graph.uses.at(u.graph.passes.at(i).firstUse + site.uses.at(use).at(0)).slot;
    };
    const auto check = [&](std::size_t use, const char* role, auto& slots, auto& sizes) {
      const auto index = pass.uses.at(use).slot.index;
      ASSERT_EQ(work.fragment->slots.at(index).role, role);
      const auto bytes = work.sizes.slots.at(index);
      const auto s = physical(use);
      ASSERT_EQ(u.graph.slots.at(s).bytes, bytes);
      slots.insert(s);
      sizes.insert(bytes);
    };
    check(2, "heads", heads, head_sizes);
    check(3, "nodes", nodes, node_sizes);
    counters.insert(physical(4));
  }
  ASSERT_EQ(views, u.judged.size());
  ASSERT_GT(views, 0u);
  std::cout << (control ? "undeclared" : "declared") << " scratch: views=" << views << " planes=" << heads.size()
            << " plane sizes=" << head_sizes.size() << " node pools=" << nodes.size()
            << " node sizes=" << node_sizes.size() << " counter slots=" << counters.size()
            << " scratch bytes=" << u.reservation.scratch << "\n";
  EXPECT_EQ(node_sizes.size(), expected_sizes);
  EXPECT_EQ(heads.size(), control ? views : head_sizes.size()) << "private head/count/ticket planes";
  EXPECT_EQ(nodes.size(), control && rewrites_nodes ? views : node_sizes.size()) << "duplicate private node pools";
  EXPECT_EQ(counters.size(), views) << "bump headers must stay distinct across the recording";
}

}  // namespace palladion::render::view3d::testing
