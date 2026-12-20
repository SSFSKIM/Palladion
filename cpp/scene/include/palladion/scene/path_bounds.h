// Optional trial index, constructed once per verified open, not per frame.
// Only whole PathData resources; not bounds of a placed node or its subtree.
#pragma once

#include <cstddef>
#include <vector>

#include "palladion/scene/description.h"

namespace palladion::scene {

class OpenedScene;

class PathBounds {
 public:
  struct Box {
    Vec2 lo, hi;  // extrema of the same narrowed controls Tier 0 will place
  };
  explicit PathBounds(const OpenedScene&);
  const Box* find(const ir::Hash&) const;
  std::size_t size() const { return entries_.size(); }
  std::size_t storage_bytes() const { return sizeof(*this) + entries_.capacity() * sizeof(Entry); }

 private:
  struct Entry {
    ir::Hash key;
    Box box;
  };
  std::vector<Entry> entries_;
};

}  // namespace palladion::scene
