// What the nodes' members share.
#pragma once
#include "palladion/graph/graph.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/world2d/world.h"

namespace palladion::render::world2d::parts {

/// A pass's cost on a Mac, in the L4's: a guess, none of these has been timed there.
inline constexpr std::uint64_t kAppleGuess = 8;

const FrameWorld& world_of(const void* frame);
enum CopyPart : std::uint32_t { kCopyWords, kCopyCells };  // of a copy's form

/// The addresses of the pass's uses from `first` on in its table (graph::PassTemplate::table), and behind them the handles
/// of the cells of those that are copies; where that is.
struct Copies {
  std::size_t from = 0, count = 0;  // from `first` on
};
std::uint64_t write_products(const graph::RecordContext&, const gpu::PassEncoder&, std::size_t first, Copies = {});

}  // namespace palladion::render::world2d::parts
