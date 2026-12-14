#pragma once

#include <gtest/gtest.h>

#include <cstdint>
#include <iostream>
#include <set>

#include "palladion/graph/instance.h"

namespace palladion::render::view3d::testing {

// Inspect the physical bindings the resolve actually sees, not the number of
// logical declarations. Retrying can change the size of only some views.
inline void check_scratch(const graph::Instance& instance) {
  const auto& u = instance.units.front();
  std::set<std::uint32_t> heads, nodes, counters;
  std::set<std::uint64_t> head_sizes, node_sizes;
  std::size_t views = 0;
  for (std::size_t i = 0; i < u.passes.size(); ++i) {
    const auto& site = u.passes[i];
    if (site.kind != graph::PassSite::Kind::Work || site.chunk.index) continue;
    const auto& work = instance.works.at(site.work);
    const auto& pass = work.fragment->passes.at(site.tmpl);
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
  std::cout << "view scratch: views=" << views << " planes=" << heads.size()
            << " plane sizes=" << head_sizes.size() << " node pools=" << nodes.size()
            << " node sizes=" << node_sizes.size() << " counter slots=" << counters.size()
            << " scratch bytes=" << u.reservation.scratch << "\n";
  EXPECT_EQ(node_sizes.size(), 1u);  // equal node capacities in these fixtures, even on replay
  EXPECT_EQ(nodes.size(), node_sizes.size()) << "duplicate private node pools";
  EXPECT_EQ(counters.size(), views) << "bump headers must stay distinct across the recording";
}

}  // namespace palladion::render::view3d::testing
