// Which texts a width can reach: layout_text.h.
#include "layout_text.h"

namespace palladion::daemon::jobs::layout {

std::optional<Giver> own_width(std::uint32_t node, const Member& m, const Container& in) {
  if (m.width.present) return Giver{node, "LayoutItem.width"};
  if (in.grid || in.direction != schema::FlexDirection::Row) return std::nullopt;
  if (m.grow != 0) return Giver{node, "LayoutItem.grow"};
  if (m.shrink != 0) return Giver{node, "LayoutItem.shrink"};
  if (m.basis.present) return Giver{node, "LayoutItem.basis"};
  return std::nullopt;
}

std::optional<Giver> container_width(const Container& c) {
  if (c.width.present) return Giver{c.node, c.grid ? "GridContainer.width" : "FlexContainer.width"};
  if (c.grid && c.column_tracks && c.column_tracks->size()) return Giver{c.node, "GridContainer.column_tracks"};
  return std::nullopt;
}

std::optional<Giver> reach(const Container& c, const Member* as_item, const Container* in,
                           const std::optional<Giver>& parent) {
  if (std::optional<Giver> g = container_width(c)) return g;
  if (as_item && in)
    if (std::optional<Giver> g = own_width(c.node, *as_item, *in)) return g;
  return parent;
}

TextSetting text_setting(std::uint32_t node, const Extent& e, const Member& m, const Container& in,
                         const std::optional<Giver>& reached) {
  if (!e.text) return {};
  if (e.baseline) {
    if (std::optional<Giver> g = own_width(node, m, in)) return {Setting::Leaf, g};
    if (reached) return {Setting::Leaf, reached};
    return {};
  }
  if (m.width.present) return {Setting::StatedWidth, Giver{node, "LayoutItem.width"}};
  return {};
}

std::string unbuilt_setting(std::uint32_t node, const TextSetting& s) {
  const std::string by = s.by->node == node
                             ? std::string("its own ") + s.by->member
                             : std::string("the ") + s.by->member + " of node " + std::to_string(s.by->node);
  if (s.setting == Setting::StatedWidth)
    return "it is turned, stretched or mirrored and states " + by +
           ", the width it is to be wrapped at along its own axis, and setting a text at a width is not built yet "
           "(C3 V8): remove its LayoutItem.width, and it is placed by the box of its one-line setting under its "
           "transform; an Equation is unaffected";
  return "a width reaches this text through " + by +
         ", and setting a text at the width the layout solves for it is not built yet (C3 V8), so it would be laid "
         "out unwrapped: state none of the members that give it a width on the path to it (its own width, or its "
         "grow, shrink or basis in a row; a container's width or a grid's column tracks above it; a grow, shrink "
         "or basis of a nested container in a row above it); an Equation is unaffected";
}

}  // namespace palladion::daemon::jobs::layout
