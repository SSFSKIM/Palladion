// Glyph nodes: typeset items as nodes of their own (C3 V2, composite AD9). Owner: C3's V2.
//
// A Text or Equation may declare a Glyph child per typeset item, for all of its items or none.
// A glyph's key binds its declaration to an item of the same typesetting request: the item's
// source byte range in the typeset node's source, and its ordinal among the items that share
// that range, in the typesetter's order (an unknown range is (kNoRange, kNoRange)). It is not an
// identity across edits: a selection is, resolved again on every build.
//
// pld_eval never includes the typesetting library (C1's condition): the build's typeset stage
// converts the library's items to the plain data below and calls bind_glyphs.
#pragma once
#include <array>
#include <compare>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/eval/scene.h"

namespace palladion::eval {

inline constexpr std::uint32_t kNoRange = 0xFFFFFFFFu;
inline constexpr std::uint32_t kNoItem = 0xFFFFFFFFu;

struct GlyphKey {
  std::uint32_t start = kNoRange, end = kNoRange, ordinal = 0;
  friend auto operator<=>(const GlyphKey&, const GlyphKey&) = default;
};

/// The keys of items given by their source ranges, in the typesetter's order: each range's
/// ordinal counts the earlier items with the same range.
std::vector<GlyphKey> item_keys(std::span<const std::array<std::uint32_t, 2>> ranges);

/// Whether the items come from the request the builder declared from, or from the build's
/// re-wrap of text at a solved width (AD9: mathematics never re-wraps).
enum class GlyphBinding : std::uint8_t { Declared, Rewrapped };

/// A Glyph's declaration (C3 AD9): its own key, choice 0, and its alternates' keys, alternates[i]
/// choice i + 1.
struct GlyphDecl {
  GlyphKey key;
  std::vector<GlyphKey> alternates;
};

/// Binds each declared glyph, in declaration order, to the items of its keys: the result holds,
/// per declaration, an item index per choice (its own key's first, then its alternates' in
/// order). The keys are taken flat, each declaration's own key then its alternates, in
/// declaration order: every item must be named by exactly one key and every key name an item;
/// otherwise GLYPH_STRUCTURE_STALE, or GLYPH_REFLOW for a re-wrap, naming the first item (or
/// key) without a partner. `typeset_name` names the typeset node in the message.
std::optional<std::vector<std::vector<std::uint32_t>>> bind_glyphs(std::span<const GlyphDecl> declared,
                                                                   std::span<const GlyphKey> items,
                                                                   GlyphBinding binding,
                                                                   const std::string& typeset_name,
                                                                   ir::Diagnostics& diagnostics);

/// The validation stage: a Glyph's parent is a Text or Equation; where the parent's typeset
/// result holds items, every Glyph names one of them by `item` and one by each alternate's, each
/// item named once over the parent's glyphs, and each the item of the key that names it.
bool check_glyph_nodes(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// One of a Glyph node's items: its outline, placed origin and linear part in its typeset
/// parent's frame. The node's world is parent world * T(origin) * local * L(linear).
struct GlyphPrep {
  std::uint32_t outline = 0;  // resource index of the item's outline (PathData)
  std::array<double, 2> origin{};
  std::array<double, 4> linear{1, 0, 0, 1};  // a b c d
};
/// The choice a value of a Glyph's Choice selects among its `choices` items (1 + its
/// alternates): k when the value is finite and equal to an integer with 0 <= k < choices;
/// nothing at the empty choice (any other value, NaN included).
inline std::optional<std::uint32_t> glyph_choice(double value, std::size_t choices) {
  if (!(value >= 0 && value < double(choices)) || value != double(std::uint32_t(value))) return std::nullopt;
  return std::uint32_t(value);
}
/// The package's typeset results by node, built once per package.
class TypesetIndex {
 public:
  explicit TypesetIndex(const schema::ScenePackage& package);
  const schema::TypesetResult* of(std::uint32_t node) const;  // nullptr: none
 private:
  std::vector<const schema::TypesetResult*> by_node_;
};
/// A Glyph node's choices: out[k] is choice k (0 its own item, k > 0 alternates[k - 1]'s), each
/// checked: an item of its parent's typeset result whose outline is a PathData resource of the
/// package. `out` is resized to 1 + the number of alternates.
bool prepare_glyph(const ir::Container& package, const TypesetIndex& typeset, std::uint32_t node,
                   std::vector<GlyphPrep>& out, const std::string& node_name, ir::Diagnostics& diagnostics);
/// Whether a Text or Equation declares Glyph children (its typeset result holds items); then
/// it draws nothing itself.
bool declares_glyphs(const TypesetIndex& typeset, std::uint32_t node);

}  // namespace palladion::eval
