// The light that wanders in a body, as nodes of a frame's graph.
//
//   engine.inside_shares  how much of the light at one place of a body comes out at another (places.h; shaders/inside/shares.slang): from the
//                         body at rest and what it is of alone, so it is found once and all films and frames read it.
//
// A frame that adds one hands its bodies over in its context (regions::Producers::inside).
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/graph/registry.h"
#include "palladion/ir/hash.h"
#include "palladion/render/inside/places.h"

namespace palladion::render::inside {

inline constexpr char kShares[] = "engine.inside_shares", kSharesForm[] = "inside.shares.v1";

/// What a body is of: by channel how far light goes in it before it meets something, in metres at rest, what a thick piece of it sends
/// back, and how much of the light goes on ahead where it meets something (0: every way alike).
struct Stuff {
  std::array<float, 3> way{}, color{};
  float forward = 0;
};

/// Shares are told by at most so many places and groups each. 96 made the dark side of a hand before a flame too bright.
inline constexpr std::uint32_t kEntries = 256;

/// A body with its places, as the shaders have it (shaders/inside/body.slang).
struct Body {
  struct Head {
    float way[4], color[4];
    std::uint32_t level[6];
    std::uint32_t places, triangles, mask, entries;
    std::uint32_t nodes, spots, first, members, cells, inside, points, corners, rows;
    std::uint32_t pad;
  };
  ir::Hash hash;                  // of its skin, its stuff and how its shares are found
  std::vector<std::byte> bytes;   // the head and all it points at but the rows, which come after
  std::uint32_t vertices = 0;
  const Head& head() const { return *reinterpret_cast<const Head*>(bytes.data()); }
  std::uint64_t whole() const { return bytes.size() + std::uint64_t(head().places) * kEntries * 8; }

  /// Null where nothing is there to keep light on. Some seconds of one processor for a body of the most places.
  static std::shared_ptr<const Body> of(const Skin&, const Stuff&, std::uint32_t most = Places::kMost);
};

struct FrameData {
  std::vector<std::shared_ptr<const Body>> bodies;
  /// Throws where there is none.
  const Body& body(const ir::Hash&) const;
};

graph::NodeRef add_shares(graph::GraphBuilder&, const Body&);
/// The node's kind, form and implementation; that of the builds for rays it has within itself.
void register_shares(graph::Registry&);

}  // namespace palladion::render::inside
