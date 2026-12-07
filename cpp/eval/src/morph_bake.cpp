#include "palladion/eval/morph_bake.h"

#include "palladion/eval/validate.h"

namespace palladion::eval {

bool check_morphs(const schema::ScenePackage& package, ir::Diagnostics& diagnostics) {
  return refuse_morph_members(package, diagnostics);
}
bool prepare_morph(const ir::Container&, std::uint32_t, const schema::Morph&, MorphPrep&,
                   const std::string& node_name, ir::Diagnostics& diagnostics) {
  return unimplemented(diagnostics, node_name + ": a morph is not evaluated yet");
}
std::shared_ptr<const EvaluatedPath> morph_at(const MorphPrep&, EvaluatedNode&) { return nullptr; }

}  // namespace palladion::eval
