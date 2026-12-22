// C12 N5, C2 G: groups of a step's draws. An unfiltered group has no picture
// of its own: the walk over a tile's entries keeps a set of fragments per
// level.
//
// A group is a run of the paint order. Its first draw may be its clip, a
// filled path that paints nothing, and its last draws may be its mask. What is
// written here holds for every executor:
//
//  * ISOLATED is the group's own property: opacity under 1, a blend mode, a
//    mask or the flag. A clip alone doesn't isolate, and such a group is no
//    level at all.
//  * A CLIP narrows the samples of every draw inside, whichever group between
//    isolates; a clip in a clip narrows once more. Where the group isolates that
//    is the same as narrowing its result. In a tile whose edges of the clip all
//    run along pixel borders it takes or leaves whole pixels, and touches none.
//  * A draw TOUCHES a pixel where its own edge or one of its clips' does, and
//    neither it nor any of its clips is uniformly absent there. One touch and
//    one touching draw keep the analytic area. Where two of them meet in one
//    draw its samples are the common ones of both.
//  * A MASK is read as one number m in 2^-24: its alpha, or its luminance, the
//    sum of its premultiplied encoded channels times 0.2126, 0.7152, 0.0722.
//  * The END of a level applies its fragments, in their order, to the set
//    below, each on its own samples: colour x m x opacity, by the blend mode;
//    a colour of zero is left out. At a 3D position the group lets through
//    1 - m (1 - prod) opacity. The entity of the last draw in it over the
//    first position stands, but where m is 0 there; a mask's own never does.
//  * SAMPLED tiles: a pixel is complex from one touching draw on, not two,
//    where the folded list holds a luminance mask or a blend that is not
//    linear in the colours it takes (linear_blend). A mean of what lies below
//    or in a group is wrong for those: darken of a mean is no mean of darkens.
//  * A level's result, like what lies on added light, may have a colour greater
//    than its alpha; every channel saturates at one.
//
// Folding, in a tile, from the innermost group out:
//  * a clip that misses the tile drops its group; one that covers it does
//    nothing. A group of opacity 0, without content, or whose mask has none is
//    dropped. A mask that is one opaque solid there, white for luminance, is
//    taken off.
//  * In each level the last opaque solid drops all before it.
//  * An unmasked group of opacity 1 and normal blending vanishes where all of
//    its level blends normally, or where its level begins with an opaque solid.
//  * An unmasked group whose level is one entry, of normal blending, hands it
//    its opacity and its blend mode.
//  * Any other isolated group stays.
#pragma once
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/render/coverage2d/paint.h"

namespace palladion::render::coverage2d {

enum class MaskKind : uint8_t { None = 0, Alpha = 1, Luminance = 2 };

struct Group {
  uint32_t first = 0, last = 0;  // draws [first, last) of the step
  uint32_t mask_first = 0;       // with a mask: its draws are [mask_first, last)
  MaskKind mask = MaskKind::None;
  bool clipped = false;  // draw `first` is the clip
  bool isolate = false;
  uint32_t blend = BLEND_NORMAL;
  float opacity = 1;

  bool isolated() const {
    return isolate || opacity < 1 || blend != BLEND_NORMAL || mask != MaskKind::None;
  }
  uint32_t content_first() const { return first + clipped; }
  uint32_t content_last() const { return mask == MaskKind::None ? last : mask_first; }
};

constexpr uint32_t kNoGroup = UINT32_MAX;

// A step's groups with what the walk needs of them. Groups come in paint order,
// an outer one before those inside it. Throws std::invalid_argument unless they
// nest, none crosses the border of a mask, and values are in range.
struct GroupTable {
  std::vector<Group> groups;
  std::vector<uint32_t> parent;    // by group: the innermost around it
  std::vector<uint32_t> up;        // by group: the innermost isolated one around it
  std::vector<uint32_t> of_draw;   // by draw: the innermost it lies in, a clip in its own
  std::vector<uint32_t> level;     // by draw: the innermost isolated one
  std::vector<uint32_t> fixed;     // by group: the opacity in 2^-24

  uint32_t group_of(uint32_t draw) const { return groups.empty() ? kNoGroup : of_draw[draw]; }
  uint32_t level_of(uint32_t draw) const { return groups.empty() ? kNoGroup : level[draw]; }
  bool is_clip(uint32_t draw) const {
    const uint32_t g = group_of(draw);
    return g != kNoGroup && groups[g].clipped && groups[g].first == draw;
  }
};
GroupTable group_table(std::span<const Group> groups, uint32_t draws);

}  // namespace palladion::render::coverage2d
