// Shared by the CPU sizing controls and the dispatch timing fixture.
// A 112 x 112 patch of distinct transparent layers, one shutter step.
// Use (64,1) or (1,64) at 4K for timing. The 512-layer case tests a
// pre-dispatch refusal at the row limit; it is not a device workload.
#pragma once
#include <flatbuffers/flatbuffers.h>

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "palladion/scene/bridge.h"

namespace palladion::render::view3d::testing {

struct PressureShot {
  std::shared_ptr<const scene::FrameDescription> frame;
  std::vector<std::uint8_t> mesh;
};

inline PressureShot pressure(std::uint32_t width, std::uint32_t height, std::uint32_t draws, std::uint32_t sheets,
                             bool sparse = false) {
  using U = std::uint32_t;
  constexpr scene::Mat4 identity{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
  scene::View view;
  view.frame_size = {float(width), float(height)};
  auto& cam = view.steps.emplace_back();
  cam.view_from_world = identity;
  cam.view_from_world[14] = -5;
  cam.projection = schema::Projection::Orthographic;
  cam.ortho_height = float(height);
  cam.near = 1;
  cam.far = 9;
  std::vector<double> positions;
  std::vector<U> indices;
  for (U i = 0; i < sheets; ++i) {
    const double z = i / 1024.;
    positions.insert(positions.end(), {-56,-56,z, 56,-56,z, 56,56,z, -56,56,z});
    for (U k : {0,1,2,0,2,3}) indices.push_back(4 * i + k);
  }
  if (sparse) {
    // Same visible stack and camera. One *indexed* offscreen triangle
    // belongs to this mesh too, so the overall bounds are much larger.
    positions.insert(positions.end(), {4096,4096,0, 4097,4096,0, 4096,4097,0});
    for (U k : {0,1,2}) indices.push_back(4 * sheets + k);
  }
  flatbuffers::FlatBufferBuilder fb;
  fb.Finish(schema::CreateMeshDataDirect(fb, &positions, nullptr, nullptr, &indices));
  const std::span<const std::uint8_t> bytes(fb.GetBufferPointer(), fb.GetSize());
  scene::DescriptionBuilder b;
  b.view(view);
  scene::Draw3 draw;
  draw.mesh = ir::blake3(bytes);
  draw.model = {identity};
  draw.translucent = draw.double_sided = true;
  draw.material.base_color = {1,0,0,.25f};
  for (U i = 0; i < draws; ++i) {
    draw.entity = i + 1;
    draw.model[0][14] = i * sheets / 1024.f;
    b.draw3(draw);
  }
  b.overlay_step({});
  return {b.finish(), {bytes.begin(), bytes.end()}};
}

}  // namespace palladion::render::view3d::testing
