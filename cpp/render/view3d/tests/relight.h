// Private single-pose, translucent-mesh trial. The preset key supplies the
// extent, pattern and shader identity. No temporal or secondary transport.
#pragma once
#include <stdexcept>
#include "palladion/scene/encoder.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d::relight {
inline ir::Hash visibility(const scene::FrameDescription& f) {
  if (!f.view || !f.scene3 || f.view->steps.size() != 1 || !f.scene3->cards.empty() || f.scene3->draws.empty())
    throw std::invalid_argument("capture requires one camera and only meshes");
  // Canonical fixed-width values in draw order. Includes material, even
  // though today's mesh coverage doesn't read it. No lights or entity IDs.
  std::vector<std::uint8_t> bytes;
  auto put = [&](const ir::Hash& h) { bytes.insert(bytes.end(), h.bytes.begin(), h.bytes.end()); };
  put(f.view->hash);
  for (const auto& d : f.scene3->draws) {
    if (!d.translucent || d.kind != scene::Draw3::Kind::Mesh || d.model.size() != 1)
      throw std::invalid_argument("capture requires held translucent meshes");
    put(d.leaf);
  }
  return ir::blake3(bytes);
}
}  // namespace palladion::render::view3d::relight

#include "palladion/graph/today.h"
#include "palladion/graph/instance.h"

namespace palladion::render::view3d::relight {
constexpr char form[] = "trial.mesh_links";
enum class Basis { Geometry, FixedLight };
constexpr const char* layout(Basis basis) {
  return basis == Basis::FixedLight ? "trial.mesh_factors" : form;
}
constexpr std::uint32_t stride(Basis basis) { return basis == Basis::FixedLight ? 9 : 11; }
inline ir::Hash capture_key(const scene::FrameDescription& f, Basis basis) {
  const auto geometry = visibility(f);
  if (basis == Basis::Geometry) return geometry;
  if (f.scene3->lights.size() != 1)
    throw std::invalid_argument("factor replay requires one directional light");
  return scene::Encoder("trial.mesh_factors.v1").hash(geometry).f32s(f.scene3->lights.front().direction).done();
}
constexpr char kind[] = "trial.replay_links";
constexpr std::uint32_t hits = 320 * 180 * 8;
void install(graph::Registry&, Basis = Basis::Geometry);
graph::BuildResult build(const scene::FrameDescription&, const graph::RegistrySnapshot&, const graph::TodayRoots&,
                         Basis = Basis::Geometry);
}  // namespace palladion::render::view3d::relight
