#include "palladion/render/exprnodes/kind.h"

#include <stdexcept>

namespace palladion::render::exprnodes {

using namespace graph;

void register_kind(Registry& r) {
  NodeKind k;
  k.id = kKind;
  k.stage = Stage::Data;
  k.conversion = Conversion::None;
  k.scene_form = SceneForm::None;
  ParamDecl surfaces;
  surfaces.name = "surfaces";
  surfaces.type = ParamType::Hash;
  ParamDecl textured;
  textured.name = "textured";
  textured.type = ParamType::Bool;
  textured.shape = true;
  k.params = {surfaces, textured};
  PortDecl fields;
  fields.name = "fields";
  fields.list = true;
  k.inputs = {fields};
  k.output = fixed(ProductType{Domain::Data, Structure::Records, Coverage::None, {}});
  k.ids = false;
  k.reuse = Reuse::Shared;
  k.stochastic = false;
  k.frame_cache = false;
  NodeKind patches = k;
  patches.id = kPatchesKind, patches.params.resize(1), patches.inputs.clear();  // it reads no pictures
  NodeKind bend = k;
  bend.id = kBend;
  PortDecl points;
  points.name = "points";
  points.domain = Domain::Data, points.structure = Structure::Records;
  bend.inputs = {points};
  bend.params.resize(1);  // it reads no pictures
  bend.params[0].name = "shapes";
  NodeKind forms = bend;
  forms.id = kForms;
  points.name = "rows";
  forms.inputs.push_back(points);
  for (NodeKind* kind : {&k, &patches, &bend, &forms})
    if (std::string error; !r.add_kind(std::move(*kind), &error)) throw std::logic_error("exprnodes: " + error);
}

}  // namespace palladion::render::exprnodes
