// What the nodes of this directory share.
#pragma once
#include <algorithm>
#include <array>
#include <cstring>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/strands/frame.h"
#include "palladion/render/view3d/surfaces.h"

namespace palladion::render::strands {

inline const FrameStrands& strands_of(const void* frame) {
  const auto& s = regions::FrameContext::from(frame).producers.strands;
  if (!s) throw std::invalid_argument("the frame context holds no strands (strands::FrameStrands)");
  return *s;
}
inline graph::UseTemplate use(graph::SlotRef s, gpu::Access a, std::uint32_t stage = gpu::kStageCompute) { return {s, a, stage}; }
inline graph::SlotRef out(std::uint32_t component) { return graph::SlotRef::output(graph::Port::Main, component); }
/// A kind of data of one frame.
inline graph::NodeKind frame_kind(const char* id, std::vector<graph::PortDecl> ports, std::vector<std::pair<const char*, graph::ParamType>> params) {
  graph::NodeKind k;
  k.id = id, k.stage = graph::Stage::Data, k.inputs = std::move(ports), k.reuse = graph::Reuse::Frame;
  for (const auto& [name, type] : params) {
    graph::ParamDecl p;
    p.name = name, p.type = type;
    k.params.push_back(p);
  }
  return k;
}
/// Of who keeps a record of each of a view's other surfaces: room for them, and how the kernel says that it was too little: the most that a pixel names, and the room.
inline std::uint64_t rest_room(const graph::SizeContext& c) {
  const std::uint64_t pixels = std::uint64_t(c.width) * c.height;
  return std::min(3 * pixels, c.learned[0].value_or(view3d::first_rest(pixels)));
}
inline graph::Judgement judge_rest(std::uint32_t, std::span<const std::span<const std::byte>> words) {
  graph::Judgement j;
  std::uint32_t w[2]{};
  if (!words.empty() && words[0].size() >= sizeof w) std::memcpy(w, words[0].data(), sizeof w);
  w[0] > w[1] ? j.overflowed(0, w[0]) : j.needed(0, w[0]);
  return j;
}

/// How many records the buffer that a pass uses has room for; 0 where it names none.
inline std::uint32_t records_of(graph::RecordContext& c, graph::SlotRef s, std::uint32_t each) { return c.names(s) ? std::uint32_t(c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + c.use(s)].slot].bytes / each) : 0; }

/// engine.strands.open of a body's product; and its kind, form and maker (around.cpp).
graph::NodeRef add_open(graph::GraphBuilder&, graph::NodeRef body);
void register_open(graph::Registry&);

/// Of the picture with so many volumes of light (frame.h.slang's lightTexel).
inline constexpr std::uint32_t kVolumesDown = 16384 / abi::kVolumeHeight;
inline std::array<std::uint32_t, 2> light_extent(std::uint32_t volumes) { return {abi::kVolumeWidth * ((volumes + kVolumesDown - 1) / kVolumesDown), abi::kVolumeHeight * std::min(volumes, kVolumesDown)}; }

/// Of the picture with so many shades (shade.h.slang's shadeTexel).
inline std::array<std::uint32_t, 2> shade_extent(std::uint32_t shades) {
  return {abi::kShadeWidth * ((shades + abi::kShadesDown - 1) / abi::kShadesDown), abi::kShadeHeight * std::clamp(shades, 1u, abi::kShadesDown)};
}

/// Fills a pass's table with the frame's bodies, and in each the addresses of those of its parts that the pass names: `bodies`, the port of the products of
/// engine.strands.body; `rows`, that of the rows' products, or UINT32_MAX.
inline void put_bodies(graph::RecordContext& c, gpu::PassEncoder& e, const graph::TableRow& row, const FrameStrands& all, std::uint32_t bodies, std::uint32_t rows) {
  using graph::SlotRef;
  const auto address = [&](SlotRef s) { return c.names(s) ? c.address(e, s) : 0; };
  for (std::size_t k = 0; k < all.bodies.size(); ++k) {
    abi::StrandsBody b = all.bodies[k].body;
    const auto of = [&](std::uint32_t component) { return SlotRef::input(bodies, std::int32_t(k), component); };
    b.head = address(of(BodyHeadOf)), b.list = address(of(BodyList)), b.near = address(of(BodyNear)), b.answers = address(of(BodyAnswers)), b.look = address(of(BodyLook));
    b.cells = c.names(of(BodyCells)) ? c.handle(e, of(BodyCells)) : 0;
    if (rows != UINT32_MAX) {
      b.places = address(SlotRef::input(rows, std::int32_t(all.bodies[k].places)));
      if (all.bodies[k].looks != UINT32_MAX) b.looks = address(SlotRef::input(rows, std::int32_t(all.bodies[k].looks)));
    }
    std::memcpy(row.bytes.data() + k * sizeof b, &b, sizeof b);
  }
}

}  // namespace palladion::render::strands
