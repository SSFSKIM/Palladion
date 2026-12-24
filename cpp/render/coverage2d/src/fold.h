// What a tile's groups leave of its entries: the fold rules of groups.h, for
// the CPU executor. One pass over the entries with a stack of the groups open
// at each, and no allocation once its vectors have grown.
#pragma once
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/render/coverage2d/groups.h"
#include "palladion/render/coverage2d/paint.h"

namespace palladion::render::coverage2d::cpu {

struct Seg {
  int32_t x0, y0, x1, y1;
};
struct Entry {  // a tile entry with what its coverage reads, so a tile's work touches no per-draw state
  uint32_t draw, cnt;
  const Seg* seg;  // its in-list segments
  int32_t K0;      // the backdrop at the tile's corner
  uint8_t rule;
  bool opaque, edged;
};

class Fold {
 public:
  enum Kind : uint32_t { Begin = 0, Mask = 1, End = 2, Draw = 3 };  // the record's borders, and a draw
  struct Step {
    uint32_t kind;
    uint32_t at;                 // a draw's place among the tile's entries; else the group
    uint32_t taken = 0;          // how many groups handed themselves to a draw, or to the level of an end
    int32_t clip = -1;           // of `clips`: the innermost around a draw
  };
  struct Clip {
    uint32_t at;     // its place among the tile's entries
    int32_t parent;  // the next one out, or -1
  };

  // `all`: a tile's entries in paint order, none cut.
  void run(std::span<const Entry> all, const GroupTable& groups, std::span<const Paint> paints);

  std::vector<Step> steps;
  std::vector<Clip> clips;  // with an edge in the tile, and around a draw that is left; in paint order
  bool plain = true;        // draws alone, none with a clip
  uint32_t levels = 1;      // the most that are open at once

 private:
  // The items of a level so far, from step `first` on. An item is a draw, or a group that stays.
  struct Level {
    uint32_t first, items = 0;
    bool normal = true;                // every item blends normally
    bool solid = false, white = false;  // the first one is opaque over the whole tile; and white
    bool light = false;                // one adds light: unless solid, the level can have more colour than alpha
    bool lit() const { return light && !solid; }
  };
  struct Open {
    uint32_t group, last;
    int32_t clip;             // the innermost around its draws
    bool isolated, in_mask = false;
    uint32_t mask_at = 0;     // the step that turns to its mask
  };
  void close(const GroupTable& groups);
  void name_clips();

  std::vector<Open> open_;
  std::vector<int32_t> names_;
  std::vector<Level> levels_;  // the root's, then each isolated open group's, and its mask's once there
};

}  // namespace palladion::render::coverage2d::cpu
