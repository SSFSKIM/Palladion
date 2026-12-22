// Which texts a width can reach: layout_text.h.
#include "layout_text.h"

#include <bit>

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
  if (e.scale > 0) {
    if (std::optional<Giver> g = own_width(node, m, in)) return {Setting::Leaf, g};
    if (reached) return {Setting::Leaf, reached};
    return {};
  }
  if (m.width.present) return {Setting::StatedWidth, Giver{node, "LayoutItem.width"}};
  return {};
}

std::string named(std::uint32_t node, const Giver& by) {
  return by.node == node ? std::string("its own ") + by.member
                         : std::string("the ") + by.member + " of node " + std::to_string(by.node);
}

bool same_setting(const PldTsContent& a, const PldTsContent& b) {
  auto bits = [](float v) { return std::bit_cast<std::uint32_t>(v); };
  auto floats = [&](const float* x, const float* y, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i)
      if (bits(x[i]) != bits(y[i])) return false;
    return true;
  };
  if (bits(a.width) != bits(b.width) || bits(a.height) != bits(b.height) || bits(a.depth) != bits(b.depth) ||
      !floats(a.ink, b.ink, 4) || a.item_count != b.item_count)
    return false;
  for (std::size_t i = 0; i < a.item_count; ++i) {
    const PldTsItem &x = a.items[i], &y = b.items[i];
    if (x.outline != y.outline || x.flags != y.flags || !floats(x.transform, y.transform, 6) || x.rgba != y.rgba ||
        x.node != y.node || x.source_start != y.source_start || x.source_end != y.source_end)
      return false;
  }
  return true;
}

}  // namespace palladion::daemon::jobs::layout
