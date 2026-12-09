// Which texts of the layout a width can reach, and how each typeset item is set (C3 V8; the
// rule is stated in layout.cpp's header comment, "Texts a width can reach").
//
// A text stays the sized box the typeset stage set unless a member that can give it another
// width is stated: its own `width`, `grow`, `shrink` or `basis` (the last three only in a row,
// where they size the width; in a column they size the height, and a grid does not read them),
// or, on a container above it in its tree, a `width`, a grid's column tracks, or a member that
// gives that container a width as an item of its own parent (its grow, shrink or basis in a row).
// Nothing else is a trigger: a column's height, a stretch (a grid's default included) and a
// grid's count of auto columns cannot change the width a text is set at, and today's packages,
// which state none of the new members, bake as they did.
#pragma once
#include <cstdint>
#include <optional>
#include <string>

#include "layout_css.h"
#include "layout_items.h"

namespace palladion::daemon::jobs::layout {

/// The member that gives a text its width: the node that states it, and the member's name.
struct Giver {
  std::uint32_t node = 0;
  const char* member = "";
};

/// How a typeset item is set.
enum class Setting : std::uint8_t {
  Box,          // the typeset stage's setting, a sized box (as it always was)
  Leaf,         // a typeset leaf of the layout's request, set at its solved width at its own scale
  StatedWidth,  // turned, stretched or mirrored: set alone at its stated width along its own axis,
                // placed by the box of its transformed extent
};

struct TextSetting {
  Setting setting = Setting::Box;
  std::optional<Giver> by;  // what gives it its width, for a Leaf or a StatedWidth
};

/// The member of item `node` (members `m`) in container `in` that can give it another width: its
/// `width`; in a row also a nonzero `grow` or `shrink`, or a `basis`, which size its width there.
/// In a column they size its height, and a grid does not read them: they give nothing there.
std::optional<Giver> own_width(std::uint32_t node, const Member& m, const Container& in);

/// The member of container `c` that gives what is inside it a width: its `width`, else a grid's
/// stated column tracks (whatever they are). A height, an alignment and a grid's `columns` count
/// give none.
std::optional<Giver> container_width(const Container& c);

/// What gives the items of container `c` a width: its own member (container_width); else, where
/// `c` is an item in the flow of container `in` with members `as_item`, a member of it as an item
/// (own_width); else what reaches `in` (`parent`). Nothing for a root container (`in` and
/// `as_item` null) that states none.
std::optional<Giver> reach(const Container& c, const Member* as_item, const Container* in,
                           const std::optional<Giver>& parent);

/// How item `node` (extent `e`, members `m`) is set in container `in`, which `reached` reaches. An upright Text (its own positive uniform scale, so it has a baseline) is
/// a leaf where its own member or `reached` gives it a width; any other Text is set at its stated
/// `width` where it states one; everything else, every Equation included, is a box.
TextSetting text_setting(std::uint32_t node, const Extent& e, const Member& m, const Container& in,
                         const std::optional<Giver>& reached);

/// Why text item `node`, whose setting `s` is not a Box, is refused while setting a text at a
/// width is not built: what gives it the width (its own member, or the member and the node that
/// states it), and what its author can write today.
std::string unbuilt_setting(std::uint32_t node, const TextSetting& s);

}  // namespace palladion::daemon::jobs::layout
