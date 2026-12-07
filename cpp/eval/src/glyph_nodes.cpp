#include "palladion/eval/glyph_nodes.h"

#include "palladion/eval/validate.h"

namespace palladion::eval {

bool check_glyph_nodes(const schema::ScenePackage& package, ir::Diagnostics& diagnostics) {
  return refuse_glyph_members(package, diagnostics);
}
TypesetIndex::TypesetIndex(const schema::ScenePackage& package) {
  const auto* nodes = package.composition() ? package.composition()->nodes() : nullptr;
  by_node_.assign(nodes ? nodes->size() : 0, nullptr);
  if (package.baked() && package.baked()->typeset())
    for (const schema::TypesetResult* r : *package.baked()->typeset())
      if (r->node() < by_node_.size()) by_node_[r->node()] = r;  // the last, as the scan before it took
}
const schema::TypesetResult* TypesetIndex::of(std::uint32_t node) const {
  return node < by_node_.size() ? by_node_[node] : nullptr;
}
bool prepare_glyph(const ir::Container&, const TypesetIndex&, std::uint32_t, GlyphPrep&, const std::string& node_name,
                   ir::Diagnostics& diagnostics) {
  return unimplemented(diagnostics, node_name + ": a glyph node is not evaluated yet");
}
bool declares_glyphs(const TypesetIndex&, std::uint32_t) { return false; }

}  // namespace palladion::eval
