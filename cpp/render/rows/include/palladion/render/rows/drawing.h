// A maker of rows: the posed groups it reads are explicit graph inputs, in groups order below.
// The product is rows.v1, one column after another, each step after step and row after row.
#pragma once
#include "palladion/render/rows/rows.h"
#include "palladion/render/package/rows.h"
#include "palladion/render/shapes/layout.h"
#include "palladion/scene/made_rows.h"

namespace palladion::render::rows {

inline constexpr char kDrawing[] = "engine.made_rows";

struct Drawing {
  struct Source {
    std::uint32_t group = 0;       // index in groups and input port 0
    std::uint64_t offset = 0;      // bytes to the first step, within its group
    shapes::PosedLayout layout;    // 1 step for a pose held through the shutter
    ir::Hash order;                // mesh hash for the resident inverse numbering; zero for identity
  };
  ir::Hash hash;
  std::shared_ptr<const scene::MadeRows> made;   // steps.size() is 1 or layout.steps
  std::vector<ir::Hash> groups;
  std::vector<Source> sources;                  // by Points field
  std::vector<scene::RowEye> eyes;              // none, one, or layout.steps
  Layout layout;                               // kept indexed by output; UINT64_MAX for unrequested
  std::uint32_t place = 0;                     // a missing write here breaks the line, even without a presence column
};

struct Drawings {
  std::vector<Drawing> work;
  std::vector<std::uint32_t> of_line;  // index in work by line; UINT32_MAX for an ordinary line
  std::shared_ptr<const package::Package> shaders;   // frame's own package, not the registry's join
  std::shared_ptr<const loop::ResidentSet> set;
  std::map<ir::Hash, std::uint32_t> orders;          // by mesh hash, set->place for the inverse numbering
  const Drawing& find(const ir::Hash& hash) const;
};

/// Inputs of a line and its maker, including the projection in the actual view if used.
Drawing drawing_of(const scene::FrameDescription& frame, const scene::Lines& line);

void register_drawing_kind(graph::Registry& r);
void add_drawings(graph::Registry& r, std::shared_ptr<const package::Package> shaders);

}  // namespace palladion::render::rows
