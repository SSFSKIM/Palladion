// Glyph nodes: typeset items as nodes of their own (C3 V2, AD9).
// Owner: C3's V2. Stubs that refuse until V2 fills them.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "palladion/eval/scene.h"

namespace palladion::eval {

/// The validation stage: refuses each glyph member not evaluated yet.
bool check_glyph_nodes(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// A Glyph node's item: its outline, placed origin and linear part in its typeset
/// parent's frame. The node's world is parent world * T(origin) * local * L(linear).
struct GlyphPrep {
  std::uint32_t outline = 0;  // resource index of the item's outline (PathData)
  std::array<double, 2> origin{};
  std::array<double, 4> linear{1, 0, 0, 1};  // a b c d
};
/// The package's typeset results by node, built once per package.
class TypesetIndex {
 public:
  explicit TypesetIndex(const schema::ScenePackage& package);
  const schema::TypesetResult* of(std::uint32_t node) const;  // nullptr: none
 private:
  std::vector<const schema::TypesetResult*> by_node_;
};
bool prepare_glyph(const ir::Container& package, const TypesetIndex& typeset, std::uint32_t node, GlyphPrep& out,
                   const std::string& node_name, ir::Diagnostics& diagnostics);
/// Whether a Text or Equation declares Glyph children; then it draws nothing itself.
bool declares_glyphs(const TypesetIndex& typeset, std::uint32_t node);

}  // namespace palladion::eval
