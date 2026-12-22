// Diagnostic rows only. Whole-frame rows never insert timestamps.
#pragma once
#include <gtest/gtest.h>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include "palladion/graph/instance.h"

namespace palladion::render::view3d::tail_control {
struct Meter {
  // A readback root can put seven views in one list. Take four views
  // per diagnostic run, below Vulkan's 64-query limit even in one list.
  static constexpr std::uint32_t views = 4;
  std::uint32_t first_step = 0, stamps = 0;
  std::map<std::string, std::uint64_t> ns;

  // The graph brackets a template's full set of dispatches (every row
  // chunk or every indirect page). Never time a single page and scale it.
  void collect(const graph::Instance& inst, const gpu::Recording& rec) {
    const auto& sites = inst.units.front().passes;
    // Vulkan has 64 timestamp queries per command list; Trace has more.
    for (const auto& list : inst.units.front().graph.lists) {
      std::uint32_t queries = 0;
      for (auto p = list.firstPass; p < list.firstPass + list.passCount; ++p)
        queries += sites.at(p).kind == graph::PassSite::Kind::Timestamp;
      ASSERT_LE(queries, 64u) << "Vulkan timestamp pool per list";
    }
    std::optional<std::uint64_t> first;
    std::string pass;
    for (std::uint32_t p = 0; p < sites.size(); ++p) {
      const auto& site = sites[p];
      if (site.kind == graph::PassSite::Kind::Timestamp) {
        ++stamps;
        const auto t = rec.timestamp(p);
        ASSERT_TRUE(t && *t != gpu::kTimestampNotYet);
        if (!first) {
          first = *t;
          pass.clear();
        } else {
          ASSERT_GE(*t, *first);
          ASSERT_FALSE(pass.empty());
          ns[pass] += *t - *first;
          first.reset();
        }
      } else if (first) {
        ASSERT_EQ(site.kind, graph::PassSite::Kind::Work);
        const auto& name = inst.works.at(site.work).fragment->passes.at(site.tmpl).name;
        ASSERT_TRUE(pass.empty() || pass == name);
        pass = name;
      }
    }
    ASSERT_FALSE(first);
  }
};
}  // namespace palladion::render::view3d::tail_control
