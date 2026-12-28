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
//    1 - m (1 - prod) opacity. The entity of the last draw in it over any
//    of them stands, but where m is 0 at all; a mask's own never does. (So
//    where both edges cross one pixel, it may be of a draw that the mask
//    lets through at none.)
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
//    its level blends normally and is one entry or adds no light, or where its
//    level begins with an opaque solid. Light has more colour than alpha, and
//    what lies below would saturate under a part of it before the rest is there.
//  * An unmasked group whose level is one entry, of normal blending, hands it
//    its opacity and its blend mode: the entry then has another paint, or
//    another end, that has taken them in (GroupTable). Beside the same group as
//    a level this differs by the rounding of a product in 2^-24.
//  * Any other isolated group stays.
#pragma once
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/render/coverage2d/paint.h"

namespace palladion::render::coverage2d {

using scene::MaskKind;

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
  // Whether its result lies on what is below as its draws would: an opaque one of them hides that too.
  bool plain() const { return opacity == 1 && blend == BLEND_NORMAL && mask == MaskKind::None; }
  bool weighs() const { return opacity < 1 || blend != BLEND_NORMAL; }  // else it can only vanish or stay
  uint32_t content_first() const { return first + clipped; }
  uint32_t content_last() const { return mask == MaskKind::None ? last : mask_first; }
};

constexpr uint32_t kNoGroup = UINT32_MAX;

// How a level meets the one below.
struct LevelEnd {
  uint32_t fixed;  // the opacity in 2^-24
  float opacity;
  uint32_t blend;
  MaskKind mask;  // how its mask is read, where it has one in the tile
  bool above;     // Paints::above
};

// A step's groups with what folding and the walk need of them. Groups come in
// paint order, an outer one before those inside it. Throws
// std::invalid_argument unless they nest, none crosses the border of a mask,
// and values are in range.
//
// What a draw paints with once groups have handed themselves to it is known
// from the groups alone: the first to do so is the innermost around it that
// weighs, then the next one out, up to the first that blends. So each draw has
// one more paint for each of these, after the paints of all draws; and a group
// likewise more ends after its own.
struct GroupTable {
  std::vector<Group> groups;
  std::vector<uint32_t> parent;   // by group: the innermost around it
  std::vector<uint32_t> up;       // by group: the innermost isolated one around it
  std::vector<uint32_t> of_draw;  // by draw: the innermost it lies in, a clip in its own
  std::vector<uint32_t> paint;    // by draw: the first of its further paints
  uint32_t paints = 0;            // of all draws, the further ones included
  std::vector<LevelEnd> ends;
  std::vector<uint32_t> end;      // by group: its own of `ends`

  uint32_t group_of(uint32_t draw) const { return groups.empty() ? kNoGroup : of_draw[draw]; }
  bool is_clip(uint32_t draw) const {
    const uint32_t g = group_of(draw);
    return g != kNoGroup && groups[g].clipped && groups[g].first == draw;
  }
  // The paint of a draw that `taken` groups handed themselves to, and the end of such a level.
  uint32_t paint_of(uint32_t draw, uint32_t taken) const { return taken ? paint[draw] + taken - 1 : draw; }
  uint32_t end_of(uint32_t group, uint32_t taken) const { return end[group] + taken; }
};
GroupTable group_table(std::span<const Group> groups, uint32_t draws, bool above = false);
// Adds the further paints to those of the draws.
void add_paints(const GroupTable& table, std::vector<Paint>& paints);

}  // namespace palladion::render::coverage2d
