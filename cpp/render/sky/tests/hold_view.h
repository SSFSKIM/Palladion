// Study 18, serial probe only. A view built for a mirror record at t+d may serve at t+d.
// Leave the graph, hashes and kernels alone. The private plan asks about storing just those
// products. In particular it must not make materials independently reusable: their extra
// surfaces lie in allocation order, not in any order named by the hash.
#pragma once
#include "world.h"

namespace palladion::render::sky::test {
struct HoldView final : Resolver {
  LocalResolver& store;
  explicit HoldView(LocalResolver& r) : store(r) {}
  Plan plan;
  std::map<U, U> parent;
  std::map<U, std::shared_ptr<gpu::Product>> answered;
  std::map<ir::Hash, std::int64_t> until;
  std::int64_t frame = -1;
  bool trace = false;

  void start(InstanceContext& ctx, std::int64_t at, bool names, bool log) {
    answered.clear();
    std::erase_if(until, [&](const auto& x) {
      if (at == frame + 1 && x.second >= at) return false;
      store.forget(x.first);
      return true;
    });
    frame = at, trace = log;
    plan = *ctx.plan;
    parent.clear();
    for (U i = 0; i < plan.nodes.size(); ++i) {
      const auto& n = plan.nodes[i];
      if (!n.main) continue;
      const auto& id = n.shape.kind;
      const bool wide = id == view3d::kWideSurfaces || id == view3d::kWideDrawnSurfaces;
      const bool plain = id == view3d::kSurfaces || id == view3d::kDrawnSurfaces;
      if (plain || (wide && n.wiring.at(1).empty())) {
        parent[i] = i;  // not the sparse second or hidden view
      } else if (id == view3d::kMaterials || id == view3d::kWideMaterials) {
        const auto& seen = n.wiring.at(1).at(0);
        if (seen.from != InputShape::From::Node || !parent.contains(seen.node)) continue;
        parent[i] = seen.node;
      } else {
        continue;
      }
      if (names) {
        const auto& node = ctx.graph->nodes().at(ctx.canonical->graph_node.at(i));
        std::fprintf(stderr, "view %lld %d %u %u %s %s\n", (long long)at, n.frame, i, parent.at(i), id.c_str(), node.hash.hex().c_str());
      }
      for (const auto& c : plan.chains)
        if (std::ranges::find(c.elides, *n.main) != c.elides.end()) throw std::logic_error("hold: view elided by a chain");
      plan.products.at(*n.main).storage = Storage::Shared;
    }
    ctx.plan = &plan, ctx.resolver = this;
  }

  Resolution resolve(const ProductRequest& request) override {
    const U i = U(std::stoul(request.label.substr(request.label.rfind('@') + 1)));
    if (!parent.contains(i)) return store.resolve(request);
    const U seen = parent.at(i);
    auto r = request;
    if (i != seen) {
      // No exact surface beside this array (including an unasked input) => make it locally.
      if (!answered.contains(seen) || !answered.at(seen)) return {};
      r.names.push_back(answered.at(seen));
    }
    // Don't build a history: keep only what the future needs, through the frame that uses it.
    if (r.frame <= 0 && !store.find(r.key)) return {};
    auto result = store.resolve(r);
    answered[i] = result.product;
    if (result.product) {
      until[r.key] = std::max(until[r.key], frame + r.frame);
      if (trace) {
        std::uint64_t bytes = 0, raster = 0;
        const auto& p = *result.product;
        for (std::size_t j = 0; j < p.components(); ++j) {
          const auto& c = p.component(j);
          const auto& t = c.texture;
          if (c.kind == gpu::SlotKind::Bytes) bytes += c.bytes;
          else if (t.samples == 4) raster += std::uint64_t(t.width) * t.height * 16;
          else bytes += std::uint64_t(t.width) * t.height * (i != seen ? 16 : t.format == gpu::Format::RG32Uint ? 8 : 4);
        }
        std::fprintf(stderr, "held %lld %d %u %u %s %llu %llu %s\n", (long long)frame, r.frame, i, seen,
            result.answer == Answer::Read ? "read" : "give", (unsigned long long)bytes, (unsigned long long)raster, r.key.hex().c_str());
      }
    }
    return result;
  }
};
}  // namespace palladion::render::sky::test
