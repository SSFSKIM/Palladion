#pragma once
#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <iostream>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/graph/instance.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d::breakdown {
using U = std::uint32_t;
using A = std::uint64_t;
constexpr U views = 8;
enum Stage : U { Opaque, ClearInit, Build, Shallow, TailArgsAndSort, Report, Fold, End, OtherViews, EmptyBracket };
struct Boundary { U pass, step; Stage stage; };

struct Group {
  std::array<A, End> ns{};
  A sum() const { return std::accumulate(ns.begin(), ns.end(), A{}); }
};

struct Split {
  Group outer, middle;
  std::int64_t edges = 0;
  A other = 0, empty = 0;
  A span() const { return outer.sum() + middle.sum() + other + empty; }
  // Flag, don't discard, a submission with more than 1% unexplained:
  // about 2 ms in the original 190 ms frame, material to a 6 ms win.
  bool closed() const {
    const auto limit = std::int64_t(span() / 100);
    return edges >= -limit && edges <= limit;
  }
};

// Metal's commit feedback and heap ticks need not have a common origin.
// Compare durations only. Trace has a synthetic pass clock and no completion
// interval; a missing interval on a real device is not a zero-cost sample.
inline auto collect(std::span<const Boundary> sites, auto timestamp, std::optional<A> whole)
    -> std::optional<Split> {
  if (sites.size() < 2 || sites.back().stage != End || whole == 0) return {};
  Split result;
  A first = 0, last = 0;
  for (U i = 0; i < sites.size(); ++i) {
    const auto t = timestamp(sites[i].pass);
    if (!t || !*t || *t == gpu::kTimestampNotYet || *t < last) return {};
    if (!i) {
      first = *t;
    } else {
      const auto [pass, step, stage] = sites[i - 1];
      if (pass >= sites[i].pass || step >= views) return {};
      if (stage == OtherViews) result.other += *t - last;
      else if (stage == EmptyBracket) result.empty += *t - last;
      else {
        if (stage >= End) return {};
        auto& group = step == 0 || step == views - 1 ? result.outer : result.middle;
        group.ns[stage] += *t - last;
      }
    }
    last = *t;
  }
  if (first == last || result.span() != last - first) return {};
  if (whole) result.edges = std::int64_t(*whole) - std::int64_t(result.span());
  return result;
}

enum class Proxy { None, Pixel, Empty };
struct Workload {
  A opaque = 0, transparent = 0, raster = 0, resolve = 0, fold = 0;
  std::array<A, 7> demand{};
};
struct Meter {
  Proxy proxy = Proxy::None;
  std::optional<U> focus;
  graph::CapacityId source;
  std::vector<Boundary> sites;
  Split split;
  Workload outer, middle;
  Workload& work(U k) { return k == 0 || k == views - 1 ? outer : middle; }
};

inline void print_times(const Group& group) {
  const auto& n = group.ns;
  std::cout << " opaque_ns=" << n[Opaque] << " clear_init_ns=" << n[ClearInit]
            << " build_ns=" << n[Build] << " shallow_ns=" << n[Shallow]
            << " tail_with_args_ns=" << n[TailArgsAndSort] << " report_ns=" << n[Report]
            << " fold_ns=" << n[Fold] << " sum_ns=" << group.sum();
}

inline void print_group(const Group& group, const Workload& work) {
  print_times(group);
  std::cout << " opaque_triangles=" << work.opaque << " transparent_triangles=" << work.transparent
            << " raster_pixels=" << work.raster << " resolve_pixels=" << work.resolve
            << " fold_pixels=" << work.fold << " nodes=" << work.demand[0] << " edges=" << work.demand[1]
            << " tickets32=" << work.demand[2] << " tickets128=" << work.demand[3]
            << " tickets512=" << work.demand[4] << " tickets4096=" << work.demand[5] << " lists=" << work.demand[6] << "\n";
}

// Two private, deliberately different pictures. A 1x1 scissor submits
// all geometry but admits almost no fragments. Zero width suppresses
// draws entirely, still opening and clearing the same attachments.
inline std::string suffix(Proxy p) { return p == Proxy::Pixel ? ".pixel" : ".empty"; }

inline void register_proxy(graph::Registry& r, Proxy proxy) {
  ensure_surface_forms(r);
  coverage2d::ensure_layer_form(r);
  graph::Registry source = r;
  register_view3d(source, ViewStorage::Recyclable);
  for (const auto& item : source.implementations()) {
    if (item->kind != "engine.view3d" || item->id != item->group_id()) continue;
    auto copy = *item;
    copy.id += suffix(proxy);
    copy.exec.record = [record = item->exec.record, proxy](graph::RecordContext& c) {
      const auto saved = c.needed;
      if (c.tmpl.kind == gpu::PassKind::Render)
        c.needed = proxy == Proxy::Pixel ? graph::Region{0, 0, 1, 1} : graph::Region{};
      record(c);
      c.needed = saved;
    };
    std::string error;
    ASSERT_TRUE(r.add_implementation(copy, &error)) << error;
    for (auto cls : copy.classes) ASSERT_TRUE(r.prefer(copy.kind, cls, {copy.id}, &error)) << error;
  }
}

// N3's paired brackets omit fills and copies and exceed Vulkan's budget
// here. Share a boundary between adjacent runs in the final lowered order.
// No recutting, rematching or rescheduling: lists keep all their work,
// segments keep their lists, and uses (including all parts) never move.
inline void bracket(graph::Instance& inst, const gpu::Device& d, Meter& meter) {
  using namespace graph;
  ASSERT_TRUE(d.facts().timestamps);
  ASSERT_TRUE(meter.sites.empty());
  auto& u = inst.units.at(0);
  auto& g = u.graph;
  ASSERT_EQ(u.passes.size(), g.passes.size());
  ASSERT_EQ(u.labels.passes.size(), g.passes.size());
  const auto decls = std::move(g.passes);
  auto sites = std::move(u.passes);
  auto labels = std::move(u.labels.passes);
  g.passes.clear();
  u.passes.clear();
  u.labels.passes.clear();
  auto stamp = [&](U first, U work, U step, Stage stage) {
    meter.sites.push_back({U(g.passes.size()), step, stage});
    g.passes.push_back({gpu::PassKind::Timestamp, first, 0});
    PassSite t;
    t.kind = PassSite::Kind::Timestamp;
    t.work = work;
    u.passes.push_back(std::move(t));
    u.labels.passes.emplace_back("breakdown");
  };
  // Metal StampGaps: fixed commits from #13 onward can cost ~100 us.
  // The sparse control times one step, collapses everything else into
  // unassigned spans and includes one back-to-back timestamp interval.
  std::array<std::array<U, End>, views> counts{};
  for (auto& list : g.lists) {
    const U first = list.firstPass;
    list.firstPass = U(g.passes.size());
    if (meter.focus && !first) stamp(0, sites.front().work, 0, EmptyBracket);
    for (U p = first; p < first + list.passCount; ++p) {
      auto& site = sites.at(p);
      ASSERT_EQ(site.kind, PassSite::Kind::Work);
      const auto& w = inst.works.at(site.work);
      const auto& node = *w.nodes.front();
      const auto& name = w.fragment->passes.at(site.tmpl).name;
      U step;
      Stage stage;
      if (node.kind->id == "engine.composite") {
        step = site.tmpl;
        ASSERT_EQ(name, "compose." + std::to_string(step));
        stage = Fold;
      } else {
        ASSERT_EQ(node.kind->id, "engine.view3d");
        step = node.params[2].u;
        if (name == "clear light" || name == "addresses") stage = Opaque;  // a view's first pass, and what its shading reads
        else if (name == "opaque") {
          stage = Opaque;
          auto& work = meter.work(step);
          if (meter.proxy != Proxy::Empty) {
            work.raster += meter.proxy == Proxy::Pixel ? 1 : A(site.needed.width) * site.needed.height;
            for (const auto& c : w.sizes.counts) {
              if (c.name == "opaque") work.opaque += c.total;
              if (c.name == "transparent") work.transparent += c.total;
            }
          }
        } else if (name == "clear heads" || name == "initialize pools") stage = ClearInit;
        else if (name == "build" || name == "films") stage = Build;
        else if (name == "resolve") {
          stage = Shallow;
          // Proxies restrict the raster only. A cut resolve is one site per chunk.
          const auto& n = site.needed;
          const U y0 = std::max(n.y, U(site.chunk.begin)), y1 = std::min(n.y + n.height, U(site.chunk.end));
          if (y1 > y0) meter.work(step).resolve += A((n.x + n.width + 7) / 8 - n.x / 8) * 8 * (y1 - y0);
        }
        else if (name == "tail args" || name == "tail") stage = TailArgsAndSort;
        else if (name == "report") stage = Report;
        else FAIL() << name;
      }
      ASSERT_LT(step, views);
      ++counts[step][stage];
      if (meter.focus && step != *meter.focus) {
        step = 0;
        stage = OtherViews;
      }
      if (meter.sites.empty() || meter.sites.back().step != step || meter.sites.back().stage != stage)
        stamp(decls.at(p).firstUse, site.work, step, stage);
      g.passes.push_back(decls.at(p));
      u.passes.push_back(std::move(site));
      u.labels.passes.push_back(std::move(labels.at(p)));
    }
    list.passCount = U(g.passes.size()) - list.firstPass;
  }
  for (const auto& row : counts) {
    for (U n : row) ASSERT_GT(n, 0u);
    ASSERT_EQ(row[ClearInit], 2u);
    ASSERT_GE(row[TailArgsAndSort], 2u);
  }
  stamp(U(g.uses.size()), u.passes.back().work, 0, End);
  ++g.lists.back().passCount;
  // No trailing work after the end stamp, so one commit per stamp.
  ASSERT_LE(meter.sites.size(), meter.focus ? 12u : 64u + views);  // a view's clearing of its tiles' light may stand by itself
  ASSERT_LE(meter.sites.size(), d.facts().limits.timestampsPerSubmission);
  ASSERT_EQ(check_unit(u, d.deviceClass()), "");
}

}  // namespace palladion::render::view3d::breakdown
