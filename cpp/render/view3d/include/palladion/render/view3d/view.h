#pragma once
#include "palladion/render/regions/composite.h"
#include "palladion/render/view3d/mesh.h"
#include "palladion/render/view3d/prepare.h"

namespace palladion::render::view3d {

// Swept changes only composition, never which geometry is submitted.
enum class Fold { Whole, Swept };

// One immutable context for the view and composite. Construct before instantiation;
// no recording address outlives a call to the record callbacks.
class ViewFrame final : public regions::CompositeFrame {
 public:
  ViewFrame(const scene::FrameDescription&, const schema::PresetSettingsT&, const ResourceFn&, MeshCache&, ShapeCache&,
            Fold = Fold::Whole);
  const regions::CompositeFrame* context() const { return this; }
  const scene::FrameDescription description;
  const PreparedView view3d;
  const ResidentMesh& mesh(std::size_t i) const { return *meshes_.at(i); }

 private:
  struct Inputs;
  ViewFrame(const scene::FrameDescription&, const schema::PresetSettingsT&, Inputs&&, Fold);
  std::vector<std::shared_ptr<const ResidentMesh>> meshes_;
};

void register_view3d(graph::Registry&);

}  // namespace palladion::render::view3d
