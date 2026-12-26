// Some places of a view, as sky.h's kFreshForm says them: PLD_FRESH=N, one tile in so many, wherever they lie, or PLD_FRESH=@DIR,
// DIR/FRAME-vVIEW.sky.tiles4 (a count, then four words a tile: column | row << 16, any, 64 bits of places). For what the light of
// the rest is not asked for, and what a frame's light then costs.
#pragma once
#include <bit>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/graph/registry.h"
#include "palladion/render/loop/fused_outputs.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/sky/sky.h"
#include "palladion/render/view3d/raster_outputs.h"
#include "palladion/render/view3d/surfaces.h"

namespace palladion::render::sky::test {

inline constexpr char kSomeTilesKind[] = "check.fresh";
/// Whether tile (x, y) is one of them; of 1 all are. A pattern of no even spacing, so that each has others beside it now and then.
inline bool is_fresh(std::uint32_t x, std::uint32_t y, std::uint32_t each) { return ((x * 2654435761u ^ (y + 7) * 2246822519u) * 3266489917u >> 16) % each == 0; }

inline void register_fresh(graph::Registry& r) {
  using namespace graph;
  using U = std::uint32_t;
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_fresh: " + error); };
  NodeKind k;
  k.id = kSomeTilesKind, k.stage = Stage::Data;
  PortDecl of;
  of.name = "surfaces";
  k.inputs = {of};
  ParamDecl each;
  each.name = "each", each.type = ParamType::U32;
  ParamDecl view;
  view.name = "view", view.type = ParamType::U32;
  k.params = {each, view};
  k.output = as_port(0);
  require(r.add_kind(std::move(k), &error));
  Implementation i;
  i.kind = kSomeTilesKind, i.id = "pattern", i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  i.forms = {kFreshForm, "", {{view3d::kSurfacesForm, view3d::kDrawnForm}}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.cpu = true;
    f.slots = {{"words", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
    PassTemplate p;
    p.name = "check.fresh", p.kind = gpu::PassKind::Copy;
    p.uses = {{SlotRef::own(0), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::output(), gpu::Access::Write, gpu::kStageCopy}};
    f.passes.push_back(std::move(p));
    return f;
  };
  static constexpr auto bytes = [](U width, U height) { return 4 * fresh_words(std::uint64_t((width + 7) / 8) * ((height + 7) / 8)); };
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<std::uint64_t>>{{bytes(c.width, c.height)}}; };
  i.exec.sizes = [](const SizeContext& c) {
    Sizes s;
    s.slots = {bytes(c.width, c.height)};
    return s;
  };
  i.exec.cpu = [](const CpuContext& c) {
    const U across = (c.width + 7) / 8, down = (c.height + 7) / 8, tiles = across * down;
    std::vector<U> words(fresh_words(tiles)), of;  // four words a tile
    if (const U each = c.nodes[0]->params[0].u) {
      for (U t = 0; t < tiles; ++t)
        if (is_fresh(t % across, t / across, each)) of.insert(of.end(), {t % across | t / across << 16, 1, ~0u, ~0u});
    } else {
      const std::string path = std::string(std::getenv("PLD_FRESH") + 1) + "/" + std::getenv("PLD_FRESH_AT") + "-v" + std::to_string(c.nodes[0]->params[1].u) + ".sky.tiles4";
      std::ifstream in(path, std::ios::binary);
      U n = 0;
      in.read(reinterpret_cast<char*>(&n), 4), of.resize(4 * std::size_t(n));
      if (!in.read(reinterpret_cast<char*>(of.data()), std::streamsize(16) * n)) throw std::runtime_error("fresh: cannot read " + path);
    }
    U n = 0, m = 0;
    for (std::size_t k = 0; k < of.size(); k += 4) {
      const U x = of[k] & 0xffff, y = of[k] >> 16;
      U some = 0;
      for (U b = 0; b < 64; ++b) {
        const U px = 8 * x + b % 8, py = 8 * y + b / 8;
        if (!(of[k + 2 + b / 32] >> b % 32 & 1) || px >= c.width || py >= c.height) continue;
        words[8 + 2 * (y * across + x) + b / 32] |= 1u << b % 32, words[8 + 3 * tiles + m++] = px | py << 16, ++some;
      }
      if (some) words[8 + 2 * tiles + n++] = of[k];
    }
    words[0] = (m + 63) / 64, words[3] = m, words[4] = words[7] = n, words[1] = words[2] = words[5] = words[6] = 1;
    std::memcpy(c.stream[0].data(), words.data(), 4 * words.size());
  };
  i.exec.record = [](RecordContext& c) { c.list.copy(c.pass, 0, 0, bytes(c.width, c.height)); };
  require(r.add_implementation(std::move(i), &error));
  for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) require(r.prefer(kSomeTilesKind, cls, {"pattern"}, &error));
}
/// source::Parts::outputs, with them.
inline std::function<void(graph::Registry&)> with_fresh() {
  return [](graph::Registry& r) { loop::register_output_kinds(r), loop::register_fused_outputs(r), view3d::register_raster_outputs(r), register_fresh(r); };
}

}  // namespace palladion::render::sky::test
