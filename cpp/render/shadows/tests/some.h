// A view's shares as engine.light_kept says them, made from the whole of them, where some places are said to be left: what
// engine.lamp_shares finds of those is beside the rest as it was.
#pragma once
#include <algorithm>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/render/kept/kept.h"
#include "palladion/render/rays/parts.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_shadows_check_shaders.h"

namespace palladion::render::shadows::test {

inline constexpr char kSomeKept[] = "check.lamps_kept";

/// Who is left to be asked: four words a tile that has any, column | row << 16, the lamps by their places in the frame's list, a bit
/// each, and 64 of its places (bit x + 8 y, the low word first). Or, with `every`, one in so many squares of `side` pixels, scattered.
struct Left {
  std::vector<std::uint32_t> tiles;
  std::uint32_t every = 0, side = 8;
  bool any() const { return every || !tiles.empty(); }
  bool asked(std::uint32_t x, std::uint32_t y) const {
    std::uint32_t h = x / side * 0x9e3779b1u ^ y / side * 0x85ebca77u;
    h ^= h >> 15, h *= 0x2c1b3c6du, h ^= h >> 13;
    return every && h % every == 0;
  }
  /// A node's section of `asked`.
  std::vector<std::uint32_t> section(const std::vector<std::uint32_t>& lamps, std::uint32_t width, std::uint32_t height) const {
    using namespace kept;
    const std::uint32_t across = (width + 7) / 8, down = (height + 7) / 8;
    std::vector<std::uint32_t> w(asked_bytes(width, height, kBitsOfLamps) / 4);
    const auto set = [&](std::uint32_t tx, std::uint32_t ty, std::uint32_t of, std::uint32_t low, std::uint32_t high) {
      std::uint32_t* to = &w[kAskedHead + kBitsOfLamps * (std::size_t(ty) * across + tx)];
      for (std::size_t j = 0; j < lamps.size(); ++j)
        if (of >> lamps[j] & 1) to[2 * j] |= low, to[2 * j + 1] |= high;
    };
    for (std::size_t i = 0; i + 3 < tiles.size(); i += 4)
      if (const std::uint32_t x = tiles[i] & 0xffff, y = tiles[i] >> 16; x < across && y < down) set(x, y, tiles[i + 1], tiles[i + 2], tiles[i + 3]);
    if (every)
      for (std::uint32_t y = 0; y < height; ++y)
        for (std::uint32_t x = 0; x < width; ++x)
          if (const std::uint32_t bit = x % 8 + 8 * (y % 8); asked(x, y)) set(x / 8, y / 8, ~0u, bit < 32 ? 1u << bit : 0, bit < 32 ? 0 : 1u << (bit - 32));
    std::uint32_t many = 0;
    std::uint32_t* list = &w[kAskedHead + std::size_t(kBitsOfLamps) * across * down];
    for (std::uint32_t t = 0; t < across * down; ++t)
      if (const std::uint32_t* b = &w[kAskedHead + kBitsOfLamps * t]; b[0] | b[1] | b[2] | b[3] | b[4] | b[5]) list[many++] = t % across | t / across << 16;
    w[0] = (many + 63) / 64, w[1] = w[2] = 1, w[4] = many, w[5] = w[6] = 1, w[kAskedCount] = many;
    return w;
  }
};

struct SomePush {  // shaders/shadows/check_kept.slang
  std::uint32_t width, height, others, pad;
  std::uint64_t asked, shares, rest, from_rest, from, k, more;
};
static_assert(sizeof(SomePush) == check::push::check_kept::g::size);

/// The kind: its inputs are the surfaces and all of the shares' nodes, in their order.
inline void register_some_kept(graph::Registry& r, std::shared_ptr<const Left> left) {
  using namespace graph;
  using U = std::uint32_t;
  using A = std::uint64_t;
  using enum gpu::Access;
  std::string why;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_some_kept: " + why); };
  NodeKind k;
  k.id = kSomeKept, k.stage = Stage::Data, k.reuse = Reuse::Frame;
  PortDecl surfaces, shares;
  surfaces.name = "surfaces", shares.name = "shares", shares.list = true;
  k.inputs = {surfaces, shares};
  k.output = as_port(0);
  require(r.add_kind(std::move(k), &why));
  Implementation i;
  i.kind = kSomeKept, i.id = "of the whole";
  i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  i.forms = {kept::kLightKeptForm, "", {{view3d::kSurfacesForm}, {view3d::kLampSharesForm}}};
  auto& x = i.exec;
  x.modules = {check::check_kept()};
  for (const char* entry : {"csOthers", "csPixels"}) x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[0], entry, std::string(kSomeKept) + "." + entry});
  static const auto out = [](U c) { return SlotRef::output(Port::Main, c); };
  x.plan = [](std::span<const NodeShape> n, const PlanContext& pc) {
    Fragment f;
    f.cpu = true;
    f.slots = {{"left", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
    PassTemplate give;
    give.name = "left", give.kind = gpu::PassKind::Copy;
    give.uses = {{SlotRef::own(0), Read, gpu::kStageCopy}, {out(kept::KeptAsked), Write, gpu::kStageCopy}};
    f.passes.push_back(std::move(give));
    const U nodes = U(n[0].inputs[1].size());
    for (const bool pixels : {false, true}) {
      PassTemplate t;
      t.name = pixels ? "pixels" : "others";
      const auto use = [&](SlotRef s, gpu::Access a) { t.uses.push_back({s, a, gpu::kStageCompute}); };
      use(out(kept::KeptSharesRest), pixels ? ReadWrite : Write);
      for (U node = 0; node < nodes; ++node) use(SlotRef::input(1, std::int32_t(node), pixels ? view3d::LampSharesLight : view3d::LampSharesRest), Read);
      if (!pixels) for (U node = 0; node < nodes; ++node) use(SlotRef::input(1, std::int32_t(node), view3d::LampSharesLight), Read);  // it says where the rest is defined
      if (pixels) use(out(kept::KeptAsked), Read), use(out(kept::KeptShares), Write), use(SlotRef::input(0, 0, view3d::SurfacesK), Read), use(SlotRef::input(0, 0, view3d::SurfacesMore), Read);
      if (rays::parts::held(pc.device_class)) t.cost = Cost{Cost::Fs::fs(20'000'000'000), {}, {}, 4096};  // not what it takes
      f.passes.push_back(std::move(t));
    }
    return f;
  };
  static const auto nodes_of = [](const auto& c) { return view3d::share_nodes(*regions::FrameContext::from(c.frame).description->scene3); };
  static const auto room = [](const auto& c) { return A(c.width) * c.height; };  // records a node: no test's frame has more
  x.outputs = [](const SizeContext& c) {
    const U nodes = U(nodes_of(c).size());
    std::vector<A> bytes(kept::kKeptComponents, 16);
    bytes[kept::KeptAsked] = kept::asked_of_round(c.width, c.height, nodes);
    bytes[kept::KeptShares] = kept::shares_of_node(c.width, c.height, nodes), bytes[kept::KeptSharesRest] = 4 * room(c) * nodes;
    return std::vector<std::vector<A>>{bytes};
  };
  x.sizes = [](const SizeContext& c) {
    Sizes s;
    s.slots = {kept::asked_of_round(c.width, c.height, U(nodes_of(c).size()))};
    return s;
  };
  x.cpu = [left](const CpuContext& c) {
    const auto& context = regions::FrameContext::from(c.frame);
    const auto nodes = view3d::share_nodes(*context.description->scene3);
    std::byte* to = c.stream[0].data();
    for (U n = 0; n < nodes.size(); ++n) {
      const auto w = left->section(nodes[n], c.width, c.height);
      std::memcpy(to + kept::asked_of_lamps(c.width, c.height, n), w.data(), 4 * w.size());
    }
  };
  x.record = [](RecordContext& c) {
    const auto bytes = [&](U use) { return A(c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + use].slot].bytes); };
    if (!c.template_index) return void(c.list.copy(c.pass, 0, 0, bytes(0)));
    gpu::PassEncoder* e = c.open();
    if (!e) return;
    const bool pixels = c.template_index == 2;
    const U nodes = U(c.nodes[0]->inputs[1].size()), after = 1 + nodes;
    SomePush p{};
    p.width = c.width, p.height = c.height;
    for (U node = 0; node < nodes; ++node) {
      p.rest = e->address(c.uses[0][0]) + 4 * room(c) * node;
      if (!pixels) {
        p.others = U(std::min(room(c), bytes(1 + node) / 4)), p.from_rest = e->address(c.uses[1 + node][0]);
        if (p.others) e->dispatch(c.pipelines[0], &p, sizeof p, (p.others + 63) / 64, 1);
        continue;
      }
      p.others = U(room(c)), p.from = e->handle(c.uses[1 + node][0]);
      p.asked = e->address(c.uses[after][0]) + kept::asked_of_lamps(c.width, c.height, node), p.shares = e->address(c.uses[after + 1][0]) + kept::shares_of_node(c.width, c.height, node);
      p.k = e->handle(c.uses[after + 2][0]), p.more = e->handle(c.uses[after + 3][0]);
      e->dispatch(c.pipelines[1], &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
    }
    e->end();
  };
  require(r.add_implementation(std::move(i), &why));
  for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) require(r.prefer(kSomeKept, cls, {"of the whole"}, &why));
}

}  // namespace palladion::render::shadows::test
