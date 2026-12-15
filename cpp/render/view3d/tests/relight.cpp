#include "relight.h"

namespace palladion::render::view3d::relight {
using namespace graph;
void install(Registry& r) {
  std::string why;
  NodeKind capture;
  capture.id = form;
  capture.stage = Stage::Data;
  capture.params = {{"geometry", ParamType::Hash, 1, {}}};
  capture.output = fixed({Domain::Data, Structure::Records, Coverage::None, {}});
  capture.reuse = Reuse::Shared;
  if (!r.add_kind(capture, &why)) throw std::logic_error(why);
  auto shade = *r.kind("engine.view3d");
  shade.id = kind;
  PortDecl input;
  input.name = "hits";
  input.structure = Structure::Records;
  shade.inputs = {input};
  if (!r.add_kind(shade, &why)) throw std::logic_error(why);
}

// Match build_today on the one-pose mesh fixture. Both paths use the
// same production composite, output and current-description pick mapping.
BuildResult build(const scene::FrameDescription& f, const RegistrySnapshot& r, const TodayRoots& roots) {
  GraphBuilder b(r);
  const auto geometry = b.add(form, {Value::of(visibility(f))});
  const auto lit = b.add(kind, {Value::of(f.view->hash), Value::of(f.scene3->hash), Value::u32(0)},
                         {{Input::of(geometry)}});
  if (f.overlay.size() != 1 || !f.overlay.front()->draws.empty() || roots.cache_write)
    throw std::invalid_argument("expected the bare 3D control");
  const auto picture = b.add("engine.composite", {Value::f32s(f.view->background), Value::f32s(f.view->frame_size)},
                             {{Input::of(lit)}, {Input::absent()}});
  b.picture(picture);
  for (auto o : roots.outputs) b.root(RootKind::Output, b.add(output_kind_id(o), {}, {{Input::of(picture)}}));
  if (roots.ids) b.root(RootKind::Ids, picture);
  return b.build();
}
}  // namespace palladion::render::view3d::relight
