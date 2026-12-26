#include "palladion/render/exprnodes/kind.h"

#include <stdexcept>

namespace palladion::render::exprnodes {

using namespace graph;

void register_kind(Registry& r) {
  for (const char* id : {kKind, kPatchesKind}) {
    NodeKind k;
    k.id = id;
    k.stage = Stage::Data;
    k.conversion = Conversion::None;
    k.scene_form = SceneForm::None;
    ParamDecl surfaces;
    surfaces.name = "surfaces";
    surfaces.type = ParamType::Hash;
    k.params = {surfaces};
    k.output = fixed(ProductType{Domain::Data, Structure::Records, Coverage::None, {}});
    k.ids = false;
    k.reuse = Reuse::Shared;
    k.stochastic = false;
    k.frame_cache = false;
    std::string error;
    if (!r.add_kind(std::move(k), &error)) throw std::logic_error("exprnodes: " + error);
  }
}

}  // namespace palladion::render::exprnodes
