// What frame.cpp and shade.cpp share.
#pragma once
#include <cstring>

#include "palladion/graph/exec.h"
#include "palladion/render/strands/frame.h"

namespace palladion::render::strands {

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
