// The expression nodes' prepared state for one frame (C12 N4's 2D nodes, D18): the shared frame context's
// `expressions` producer slot (regions::Producers::expressions). The loop's factory makes it with the context
// (FrameData::make), from the frame's description and the opened scene's Package.
//
// It holds, per node of the frame (one per distinct kernel draw with a non-empty grid), the node's parameters and its
// job record, and each node's leaf block by its content hash (the node's `leaves` parameter). The CPU work reads
// exactly that block by that hash, checks the hash of what it packs, and refuses a mismatch by name, so every byte the
// evaluation reads is named by a parameter. The package-level lowering is the Package's, reached through `package()`.
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <vector>

#include "palladion/graph/kind.h"
#include "palladion/ir/hash.h"
#include "palladion/render/expr/abi.h"
#include "palladion/render/exprnodes/kind.h"
#include "palladion/render/exprnodes/layout.h"
#include "palladion/render/exprnodes/package.h"
#include "palladion/scene/description.h"

namespace palladion::render::exprnodes {

/// abi.h's job record for a node's values: a grid surface, the regions at layout.h's offsets, the derivative stream
/// off, the seam's words where there are cells (always, for a surface's grid).
std::array<std::uint32_t, expr::abi::kJobWords> job_record(const Values& v);

struct FrameData {
  struct Node {
    graph::Params params;
    std::array<std::uint32_t, expr::abi::kJobWords> job{};
  };

  /// One node per distinct kernel draw of `d` with a non-empty grid, in draw order, and each leaf block by its hash.
  static std::shared_ptr<const FrameData> make(const scene::FrameDescription& d, std::shared_ptr<const Package> package);

  const Package* package() const { return package_.get(); }
  const std::vector<Node>& nodes() const { return nodes_; }
  /// The leaf block whose hash is `leaves`, or null.
  const std::vector<float>* leaves(const ir::Hash& leaves) const;

 private:
  std::shared_ptr<const Package> package_;
  std::vector<Node> nodes_;
  std::map<ir::Hash, std::vector<float>> leaves_;
};

}  // namespace palladion::render::exprnodes
