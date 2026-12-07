#include "palladion/eval/glyph_nodes.h"

#include "palladion/eval/validate.h"

namespace palladion::eval {

bool check_glyph_nodes(const schema::ScenePackage& package, ir::Diagnostics& diagnostics) {
  return refuse_glyph_members(package, diagnostics);
}
bool prepare_glyph(const ir::Container&, std::uint32_t, GlyphPrep&, const std::string& node_name,
                   ir::Diagnostics& diagnostics) {
  return unimplemented(diagnostics, node_name + ": a glyph node is not evaluated yet");
}
bool declares_glyphs(const schema::ScenePackage&, std::uint32_t) { return false; }

}  // namespace palladion::eval
