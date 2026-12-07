// Morph paths: the baked aligned endpoints and their evaluation (C3 V2, AD8).
// Owner: C3's V2. Stubs that refuse until V2 fills them.
#pragma once
#include <cstdint>
#include <memory>
#include <string>

#include "palladion/eval/scene.h"

namespace palladion::eval {

/// The validation stage: refuses each morph member not evaluated yet.
bool check_morphs(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

struct MorphPrep {};
bool prepare_morph(const ir::Container& package, std::uint32_t node, const schema::Morph& morph, MorphPrep& out,
                   const std::string& node_name, ir::Diagnostics& diagnostics);
/// The geometry at the node's MorphProgress; writes the interpolated style into `node`.
std::shared_ptr<const EvaluatedPath> morph_at(const MorphPrep& prep, EvaluatedNode& node);

}  // namespace palladion::eval
