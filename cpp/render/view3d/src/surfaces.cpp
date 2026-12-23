#include "palladion/render/view3d/surfaces.h"

#include <stdexcept>
#include <string>

#include "palladion/graph/graph.h"

namespace palladion::render::view3d {

void register_surfaces_kind(graph::Registry& r) {
  using namespace graph;
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_surfaces_kind: " + error); };
  const NodeKind* view = r.kind("engine.view3d");
  if (!view) throw std::logic_error("register_surfaces_kind: after the engine's kinds");
  const auto texture = [](const char* name, gpu::Format format, const char* defined_by) {
    return Component{name, gpu::SlotKind::Texture, format, gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc, 0, gpu::Memory::Scratch, defined_by};
  };
  require(r.add_form({kSurfacesForm,
                      {texture("k", gpu::Format::RG32Uint, ""), texture("s", gpu::Format::RG32Uint, "k"), texture("more", gpu::Format::R32Uint, "k"),
                       {"rest", gpu::SlotKind::Bytes, gpu::Format::Undefined, 0, 16, gpu::Memory::Scratch, "k"}},
                      "", false}, &error));
  NodeKind k;
  k.id = kSurfaces;
  k.stage = Stage::Sample;
  k.inputs = view->inputs;
  k.params = view->params;
  Raster raster;
  raster.grid = Grid::frame();
  k.output = fixed({Domain::Data, Structure::PerPixel, Coverage::None, raster});
  k.reuse = Reuse::Shared;
  require(r.add_kind(std::move(k), &error));
}

}  // namespace palladion::render::view3d
