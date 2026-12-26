// Trial only (c12/n3-depth-order): how often a unit's passes wait, in the order they have and in others.
// One line of JSON for each unit of each instance, on standard output.
//   levels      the longest chain of dependent passes, of the graph before scratch reuse: no order waits fewer times than one less
//   by_segment  the same with today's segments, each a sequence of its own
//   drains      those of the waits with work other than a copy or a fill between them and the wait before
//   waits       passes with a barrier of their own by the layer's own derivation (cpp/gpu/src/derive.h), but for those
//               that wait only on what an earlier graph wrote, which are `store`
// Orders, each of the graph before reuse: today; by_depth, as one segment; by_depth_seg, within today's segments;
// late, by depth with each copy and fill as late as what follows from it lets it be. wide: late, and of a depth
// the pass first whose barrier names most, which then serves the others. shared: wide's waits if a copy
// could share a barrier (it can't on Vulkan: #343). `reused` is today's graph as it is recorded.
// live_mb: the most scratch alive at once, by the bytes of the slots from their first use to their last.
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>
#include <map>
#include <mutex>
#include <numeric>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "derive.h"
#include "palladion/graph/instance.h"

namespace palladion::render::sky::test {
namespace depth {
using U = std::uint32_t;

struct Waits {
  U waits = 0, store = 0, encoders = 0, drains = 0;
  std::vector<std::uint8_t> at;  // per pass of the order
  std::string invalid;
};

inline Waits waits_of(const gpu::PassGraph& g, gpu::detail::Api api) {
  Waits out;
  const auto d = gpu::detail::derive(g, api);
  out.invalid = d->invalid;
  out.at.resize(g.passes.size());
  bool work = false;
  for (std::size_t p = 0; p < d->passes.size(); ++p) {
    const auto& ps = d->passes[p];
    const bool own = ps.dep[0].any() || ps.dep[1].any() || ps.dep[2].any();
    out.at[p] = own;
    out.drains += own && work;
    if (own) work = false;
    const auto kind = g.passes[p].kind;
    if (kind != gpu::PassKind::Copy && kind != gpu::PassKind::Fill && kind != gpu::PassKind::HandOff) work = true;
    out.waits += own, out.store += !own && ps.seedCount, out.encoders += ps.beginsEncoder;
  }
  return out;
}

/// `g` with its passes in another order: `order[k]` is the pass at place k, `segment[k]` its segment, ascending.
inline gpu::PassGraph ordered(const gpu::PassGraph& g, const std::vector<U>& order, const std::vector<U>& segment) {
  gpu::PassGraph o;
  o.slots = g.slots;
  if (segment.empty() || !segment.back())
    for (auto& s : o.slots) s.kept = s.kept && !s.carried ? false : s.kept;  // one segment: nothing is kept for a retry
  for (U k = 0; k < order.size(); ++k) {
    gpu::PassDecl p = g.passes[order[k]];
    const U first = p.firstUse;
    p.firstUse = U(o.uses.size());
    o.uses.insert(o.uses.end(), g.uses.begin() + first, g.uses.begin() + first + p.useCount);
    o.passes.push_back(p);
    if (!k || segment[k] != segment[k - 1]) o.segments.push_back({U(o.lists.size()), 1}), o.lists.push_back({k, 0});
    ++o.lists.back().passCount;
  }
  return o;
}

inline double live_mb(const gpu::PassGraph& g) {
  std::vector<std::int64_t> first(g.slots.size(), -1), last(g.slots.size(), -1);
  for (U p = 0; p < g.passes.size(); ++p)
    for (U i = g.passes[p].firstUse; i < g.passes[p].firstUse + g.passes[p].useCount; ++i) {
      const U s = g.uses[i].slot;
      if (first[s] < 0) first[s] = p;
      last[s] = p;
    }
  std::vector<double> d(g.passes.size() + 1);
  for (U s = 0; s < g.slots.size(); ++s) {
    const gpu::SlotDecl& x = g.slots[s];
    if (first[s] < 0 || x.own != gpu::Ownership::FrameLocal || (x.kind == gpu::SlotKind::Bytes && x.memory != gpu::Memory::Scratch)) continue;
    const double b = double(x.kind == gpu::SlotKind::Texture ? gpu::textureBytes(x.texture) : x.bytes) / 1e6;
    d[std::size_t(first[s])] += b, d[std::size_t(last[s]) + 1] -= b;
  }
  double now = 0, most = 0;
  for (double x : d) now += x, most = std::max(most, now);
  return most;
}
}  // namespace depth

inline void depth_count(std::int64_t frame, bool retry, const graph::Instance& in) {
  using namespace depth;
  using gpu::detail::Api;
  std::string out;
  char b[1024];
  for (U n = 0; n < in.units.size(); ++n) {
    const graph::Unit& u = in.units[n];
    if (!u.apart) continue;
    const gpu::PassGraph& g = *u.apart;
    const U np = U(g.passes.size());
    std::vector<U> seg(np);
    for (U s = 0; s < g.segments.size(); ++s)
      for (U l = g.segments[s].firstList; l < g.segments[s].firstList + g.segments[s].listCount; ++l)
        for (U p = g.lists[l].firstPass; p < g.lists[l].firstPass + g.lists[l].passCount; ++p) seg[p] = s;
    // The dependencies, as L4 makes them (instance.cpp, "L4's order").
    std::vector<std::vector<U>> preds(np), succ(np);
    {
      std::vector<std::int64_t> wrote(g.slots.size(), -1);
      std::vector<std::vector<U>> readers(g.slots.size());
      for (U p = 0; p < np; ++p) {
        std::set<U> on;
        const auto uses = std::span(g.uses).subspan(g.passes[p].firstUse, g.passes[p].useCount);
        for (const auto& x : uses) {
          if (wrote[x.slot] >= 0) on.insert(U(wrote[x.slot]));
          if (x.access != gpu::Access::Read) on.insert(readers[x.slot].begin(), readers[x.slot].end());
        }
        for (const auto& x : uses)
          if (x.access != gpu::Access::Read) wrote[x.slot] = p, readers[x.slot].clear();
          else readers[x.slot].push_back(p);
        on.erase(p);
        preds[p].assign(on.begin(), on.end());
        for (U q : on) succ[q].push_back(p);
      }
    }
    std::vector<U> level(np, 1), inside(np, 1);  // a hand-off waits on nothing of the queue's
    U levels = 0, by_segment = 0;
    std::vector<U> longest(g.segments.size());
    for (U p = 0; p < np; ++p) {
      const U own = g.passes[p].kind == gpu::PassKind::HandOff ? 0 : 1;
      for (U q : preds[p]) {
        level[p] = std::max(level[p], level[q] + own);
        if (seg[q] == seg[p]) inside[p] = std::max(inside[p], inside[q] + own);
      }
      levels = std::max(levels, level[p]), longest[seg[p]] = std::max(longest[seg[p]], inside[p]);
    }
    for (U x : longest) by_segment += x;
    std::vector<U> place(np), one(np, 0);
    std::iota(place.begin(), place.end(), 0u);
    const auto sorted = [&](auto key) {
      std::vector<U> o = place;
      std::ranges::stable_sort(o, {}, key);
      return o;
    };
    const auto copy = [&](U p) { return g.passes[p].kind == gpu::PassKind::Copy || g.passes[p].kind == gpu::PassKind::Fill; };
    const auto by_depth = sorted([&](U p) { return level[p]; });
    std::vector<std::pair<U, U>> latest(np);  // a copy stands before the first that waits on it
    for (U p = np; p-- > 0;) {
      latest[p] = {level[p], 1};
      if (!copy(p)) continue;
      latest[p] = {levels + 1, 0};
      for (U q : succ[p]) latest[p] = std::min(latest[p], copy(q) ? latest[q] : std::pair(level[q], 0u));
    }
    const auto packed = sorted([&](U p) { return latest[p]; });
    std::vector<U> names(np);  // the stages, and the kinds of access, that a pass's barrier names
    for (U p = 0; p < np; ++p) {
      U dst = 0, src = 0, acc = 0;
      const auto of = [&](U x, U slot) -> const gpu::UseDecl* {
        for (const auto& use : std::span(g.uses).subspan(g.passes[x].firstUse, g.passes[x].useCount))
          if (use.slot == slot) return &use;
        return nullptr;
      };
      for (const auto& use : std::span(g.uses).subspan(g.passes[p].firstUse, g.passes[p].useCount))
        for (U q : preds[p])
          if (const auto* before = of(q, use.slot)) {
            const bool st = g.slots[use.slot].kind == gpu::SlotKind::Structure;
            dst |= use.stages, src |= before->stages;
            acc |= gpu::detail::accessOf(use.stages, use.access != gpu::Access::Write, use.access != gpu::Access::Read, st);
          }
      names[p] = U(std::popcount(dst) + std::popcount(src) + std::popcount(acc));
    }
    const auto wide = sorted([&](U p) { return std::tuple(latest[p], ~names[p]); });
    const auto in_seg = sorted([&](U p) { return std::tuple(seg[p], level[p]); });
    // On Metal: a pass of the open encoder's kind goes first, then the least place or depth.
    const auto by_encoder = [&](const std::vector<U>& rank) {
      const auto own = [&](U p) { const auto k = g.passes[p].kind; return k == gpu::PassKind::Render || k == gpu::PassKind::Native; };
      std::vector<U> left(np), o;
      std::set<std::pair<U, U>> ready[2];
      for (U p = 0; p < np; ++p)
        if (left[p] = U(preds[p].size()); !left[p]) ready[own(p)].insert({rank[p], p});
      for (int at = 0; o.size() < np;) {
        if (ready[at].empty()) at = !at;
        const U p = ready[at].begin()->second;
        ready[at].erase(ready[at].begin());
        o.push_back(p);
        for (U q : succ[p])
          if (!--left[q]) ready[own(q)].insert({rank[q], q});
      }
      return o;
    };
    const auto metal_today = by_encoder(place), metal_depth = by_encoder(level);

    const auto kind_of = [&](U p) -> std::string {
      if (u.passes[p].kind != graph::PassSite::Kind::Work) return "hand-off";
      const graph::Work& w = in.works[u.passes[p].work];
      return (w.nodes.empty() ? std::string("?") : std::string(w.nodes.back()->kind->id)) + " " + w.implementation;
    };
    const Waits reused = waits_of(u.graph, Api::Vulkan), today = waits_of(g, Api::Vulkan);
    U judged_works = 0;
    {
      std::set<U> w;
      for (const auto& j : u.judged) w.insert(j.work);
      judged_works = U(w.size());
    }
    U copies = 0, kept = 0;
    double kept_mb = 0;
    for (U p = 0; p < np; ++p) copies += copy(p);
    for (const auto& s : g.slots)
      if (s.kept) ++kept, kept_mb += double(s.kind == gpu::SlotKind::Texture ? gpu::textureBytes(s.texture) : s.bytes) / 1e6;
    std::snprintf(b, sizeof b,
                  "{\"frame\":%lld,\"retry\":%d,\"unit\":%u,\"of\":%zu,\"kind\":\"%s\",\"hosts\":%zu,\"works\":%zu,\"passes\":%u,\"copies\":%u,"
                  "\"segments\":%zu,\"judged_works\":%u,\"kept\":%u,\"kept_mb\":%.0f,\"levels\":%u,\"by_segment\":%u,",
                  static_cast<long long>(frame), int(retry), n, in.units.size(), u.kind == graph::Unit::Kind::Frame ? "frame" : "producer",
                  u.products.size(), u.works.size(), np, copies, g.segments.size(), judged_works, kept, kept_mb, levels, by_segment);
    out += b;
    const auto line = [&](const char* name, const Waits& w, double mb, bool encoders) {
      std::snprintf(b, sizeof b, "\"%s\":{\"waits\":%u,\"drains\":%u,\"store\":%u,\"live_mb\":%.0f%s%s},", name, w.waits, w.drains, w.store, mb,
                    encoders ? (",\"encoders\":" + std::to_string(w.encoders)).c_str() : "",
                    w.invalid.empty() ? "" : (",\"invalid\":\"" + w.invalid.substr(0, 200) + "\"").c_str());
      out += b;
    };
    line("reused", reused, live_mb(u.graph), false), line("today", today, live_mb(g), false);
    Waits deep;
    std::vector<U> segs(np);
    for (U k = 0; k < np; ++k) segs[k] = seg[in_seg[k]];
    for (const auto& [name, o, s] : {std::tuple("by_depth", &by_depth, &one), {"late", &packed, &one}, {"wide", &wide, &one}, {"by_depth_seg", &in_seg, &segs}}) {
      const gpu::PassGraph x = ordered(g, *o, *s);
      const Waits w = waits_of(x, Api::Vulkan);
      if (o == &by_depth) deep = w;
      line(name, w, live_mb(x), false);
    }
    {
      gpu::PassGraph x = ordered(g, wide, one);
      for (auto& use : x.uses)
        if (use.stages & gpu::kStageCopy) use.stages = gpu::kStageCompute;
      for (auto& p : x.passes)
        if (p.kind == gpu::PassKind::Copy || p.kind == gpu::PassKind::Fill) p.kind = gpu::PassKind::Compute;
      const Waits w = waits_of(x, Api::Vulkan);
      line("shared", w, live_mb(x), false);
    }
    for (const auto& [name, o] : {std::pair("metal_today", &metal_today), {"metal_depth", &metal_depth}}) {
      const gpu::PassGraph x = ordered(g, *o, one);
      line(name, waits_of(x, Api::Metal), live_mb(x), true);
    }
    // By implementation: passes, waits today, waits by depth, and passes on the longest chain.
    std::map<std::string, std::array<U, 4>> by;
    for (U p = 0; p < np; ++p) {
      auto& r = by[kind_of(p)];
      ++r[0], r[1] += today.at[p];
    }
    for (U k = 0; k < np && k < deep.at.size(); ++k) by[kind_of(by_depth[k])][2] += deep.at[k];
    if (np) {
      U p = U(std::ranges::max_element(level) - level.begin());
      std::string chain;
      for (;;) {
        ++by[kind_of(p)][3];
        chain = u.labels.passes[p] + (chain.empty() ? "" : " > ") + chain;
        const auto q = std::ranges::find_if(preds[p], [&](U x) { return level[x] == level[p] - 1; });
        if (q == preds[p].end()) break;
        p = *q;
      }
      out += "\"chain\":\"" + chain + "\",";
    }
    out += "\"by\":{";
    bool begun = false;
    for (const auto& [name, r] : by) {
      std::snprintf(b, sizeof b, "%s\"%s\":[%u,%u,%u,%u]", begun ? "," : "", name.c_str(), r[0], r[1], r[2], r[3]);
      out += b, begun = true;
    }
    out += "}}\n";
  }
  static std::mutex m;
  const std::lock_guard l(m);
  std::fputs(out.c_str(), stdout);
  std::fflush(stdout);
}

}  // namespace palladion::render::sky::test
