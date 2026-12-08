// A typeset item's outline as a package resource (C3 AD9). The build's typeset stage (K9)
// writes it as the item's TypesetItem.outline, and the `measure` job (K3) hashes it as the
// item's shape signature, so both call this one function.
//
// The bytes are a PathData of the library's outline exactly as returned: its verbs, and its
// points in the outline's own units (em, y up). No item transform and no font size are
// applied, since size and placement belong to TypesetItem.transform. One outline therefore
// gives one byte string, so equal glyphs share one resource in a package. The library shares
// a glyph's outline across a batch and keeps it free of position. A rule (PLD_TS_ITEM_RULE)
// gets an outline of its own, which Y6 version 5 emits already placed in its content, with
// an identity transform; gate K3.h makes the library emit a shape in its own frame.
#pragma once
#include <cstdint>
#include <vector>

#include "palladion_typeset.h"

namespace palladion::daemon {

/// The PathData bytes of `item`'s outline in `arena`, the arena of the call that returned the
/// item. Throws std::out_of_range when the item names no outline of the arena.
std::vector<std::uint8_t> item_outline(const PldTsResults& arena, const PldTsItem& item);

}  // namespace palladion::daemon
