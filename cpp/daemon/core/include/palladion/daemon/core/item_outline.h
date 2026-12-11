// A typeset item's outline as a package resource (C3 AD9). The build's typeset stage (K9)
// writes it as the item's TypesetItem.outline, and the `measure` job (K3) hashes it as the
// item's shape signature, so both call this one function.
//
// The bytes are a PathData of the library's outline exactly as returned: its verbs, and its
// points in the outline's own units (em, y up). No item transform and no font size are
// applied, since size and placement belong to TypesetItem.transform. One outline therefore
// gives one byte string. At Y6 version 6 (PLD_TS_ABI_VERSION, palladion_typeset.h, Drawing)
// every outline the library returns is free of position: a glyph's in its own em, a shape's (a
// rule, PLD_TS_ITEM_RULE, a stroke, a frame) and a glyph assembly's in the frame the layout
// drew it in, at its own size, with its position in the item's transform; and equal outlines
// are one entry of the batch's table. So equal glyphs, and equal shapes, share one resource in
// a package.
#pragma once
#include <cstdint>
#include <span>
#include <vector>

#include "palladion_typeset.h"

namespace palladion::daemon {

/// The PathData bytes of `item`'s outline in `arena`, the arena of the call that returned the
/// item. Throws std::out_of_range when the item names no outline of the arena.
std::vector<std::uint8_t> item_outline(const PldTsResults& arena, const PldTsItem& item);

/// Whether `outline`, bytes item_outline wrote, is a plain rectangle (MeasuredItem.rectangle in
/// cpp/daemon/ipc/schema/measure.fbs): one closed contour of four straight segments, each
/// horizontal or vertical, of positive width and height. Decided from the bytes with exact
/// comparisons: MOVE and three LINEs closed by CLOSE (which draws the fourth side), or MOVE and
/// four LINEs, the last back to the MOVE's point exactly, closed by CLOSE (a zero-length closing
/// segment still counts as four segments); at any corner, in either winding. False for bytes
/// that are not a PathData. A rectangle written with more vertices than that (collinear extra
/// points, as on the block elements of Palladion Math's eighth-em grid) reads false: it is not
/// four segments. Should the library ever write a rule that way, the corpus half of
/// cpp/daemon/core/tests/py/test_tool_provider.py fails, since it holds every outline whose
/// region is a rectangle to be one this takes.
///
/// Such an outline is filled, and its fill is its box: every outline the library returns is a
/// fill under the non-zero rule, its strokes already expanded to the outlines of the areas they
/// cover (palladion_typeset.h, Drawing), and item_outline writes it as returned.
bool outline_is_rectangle(std::span<const std::uint8_t> outline);

}  // namespace palladion::daemon
