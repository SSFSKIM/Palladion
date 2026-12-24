// pld-moments: what a frame's opaque solids are at every moment of its shutter, for a study off the engine (rays.cpp).
//
//   PLD_SOLIDS=1 pld-moments PACKAGE FRAME STEPS WIDTH HEIGHT OUT
//
// STEPS even: step j is j / STEPS of a shutter open for half the frame, so the odd ones are the middles of STEPS / 2 equal
// parts. File: 16 words (magic, version, width, height, steps, records, draws, meshes, look, lights, matrices, formulas),
// STEPS x StepUniforms, STEPS x SurfaceCamera, STEPS x the raster's depth (x + y / z, or x + y z), the first step's records,
// the draws (draw, mesh, flags, first matrix), the matrices (rows of 3 x 4, object to world; STEPS for a draw that moves,
// else one), then each mesh: vertices, indices, six floats a vertex, the indices.
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>

#include "palladion/eval/scene.h"
#include "palladion/ir/schema.h"
#include "palladion/render/source/package.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/scene/frame_program.h"

using namespace palladion;
using namespace palladion::render;
using U = std::uint32_t;

namespace {
struct Mesh {
  std::vector<float> vertices;
  std::vector<U> indices;
};
// As view3d/src/mesh.cpp packs it: a mesh without normals has flat faces that share no corners.
Mesh packed(std::span<const std::uint8_t> bytes) {
  const auto& m = *flatbuffers::GetRoot<schema::MeshData>(bytes.data());
  const auto &p = *m.positions(), *n = m.normals();
  const auto& index = *m.indices();
  Mesh out;
  if (n && n->size()) {
    for (U i = 0; i < p.size() / 3; ++i)
      for (const double v : {p[3 * i], p[3 * i + 1], p[3 * i + 2], (*n)[3 * i], (*n)[3 * i + 1], (*n)[3 * i + 2]}) out.vertices.push_back(float(v));
    out.indices.assign(index.begin(), index.end());
    return out;
  }
  for (U i = 0; i < index.size(); i += 3) {
    double c[3][3], e[2][3];
    for (U k = 0; k < 3; ++k) for (U a = 0; a < 3; ++a) c[k][a] = p[3 * index[i + k] + a];
    for (U a = 0; a < 3; ++a) e[0][a] = c[1][a] - c[0][a], e[1][a] = c[2][a] - c[0][a];
    double f[3] = {e[0][1] * e[1][2] - e[0][2] * e[1][1], e[0][2] * e[1][0] - e[0][0] * e[1][2], e[0][0] * e[1][1] - e[0][1] * e[1][0]};
    const double len = std::hypot(f[0], f[1], f[2]);
    for (double& x : f) x = len > 0 ? x / len : 0;
    for (U k = 0; k < 3; ++k) {
      for (const double v : {c[k][0], c[k][1], c[k][2], f[0], f[1], f[2]}) out.vertices.push_back(float(v));
      out.indices.push_back(i + k);
    }
  }
  return out;
}
}  // namespace

int main(int argc, char** argv) try {
  if (argc != 7) throw std::invalid_argument("usage: pld-moments PACKAGE FRAME STEPS WIDTH HEIGHT OUT");
  const auto number = [&](int i) { return U(std::stoul(argv[i])); };
  const U frame = number(2), steps = number(3), width = number(4), height = number(5);
  ir::Diagnostics diagnostics;
  const auto scene = scene::OpenedScene::open_file(argv[1], diagnostics);
  if (!scene || diagnostics.has_errors()) {
    for (const auto& i : diagnostics.items()) std::cerr << i.to_json() << '\n';
    throw std::runtime_error("the package does not open");
  }
  source::SceneWorkers workers(scene);
  const auto d = workers.describe(frame, {eval::Shutter{steps, 180}, false}, diagnostics);
  if (!d || !d->scene3) throw std::runtime_error("no 3D in that frame");
  const auto resources = [&](const ir::Hash& id) { return scene->evaluator().resource(id).value_or(std::span<const std::uint8_t>{}); };
  schema::PresetSettingsT settings;
  settings.output_width = width, settings.output_height = height, settings.shutter_steps = steps, settings.shutter_angle = 180;
  const auto v = view3d::prepare_view(*d, settings, resources);
  const auto at = [&](U step) { return v.steps3d == 1 ? 0u : step; };

  std::vector<view3d::StepUniforms> uniforms;
  std::vector<view3d::SurfaceCamera> cameras;
  std::vector<std::array<float, 2>> depths;
  for (U s = 0; s < steps; ++s) {
    uniforms.push_back(v.steps.at(at(s)));
    uniforms.back().band[1] = v.lights;
    const auto& c = d->view->steps.at(d->view->steps.size() == 1 ? 0 : s);
    cameras.push_back(view3d::surface_camera(c, width, height));
    depths.push_back(view3d::raster_depth(c));
  }
  std::vector<std::array<U, 4>> draws;
  std::vector<std::array<float, 12>> matrices;
  std::vector<Mesh> meshes;
  std::map<ir::Hash, U> of;
  U formulas = 0, images = 0, moving = 0;
  std::uint64_t triangles = 0;
  for (const auto* list : {&v.opaque, &v.translucent})
    for (const U draw : *list) {
      const auto& x = d->scene3->draws[draw];
      if (x.kind == scene::Draw3::Kind::Kernel) { ++formulas; continue; }
      images += !x.maps.empty();
      const auto [m, fresh] = of.try_emplace(x.mesh, U(meshes.size()));
      if (fresh) meshes.push_back(packed(resources(x.mesh)));
      triangles += meshes[m->second].indices.size() / 3;
      const auto matrix = [&](U step) {
        const auto& r = v.records.at(std::size_t(at(step)) * v.record_count + draw).model;
        return std::array<float, 12>{r[0], r[4], r[8], r[12], r[1], r[5], r[9], r[13], r[2], r[6], r[10], r[14]};
      };
      std::vector<std::array<float, 12>> all;
      bool moves = false;
      for (U s = 0; s < steps; ++s) all.push_back(matrix(s)), moves |= all.back() != all.front();
      if (!moves) all.resize(1);
      moving += moves;
      draws.push_back({draw, m->second, (x.translucent ? 1u : 0u) | (v.double_sided[draw] ? 2u : 0u) | (moves ? 4u : 0u), U(matrices.size())});
      matrices.insert(matrices.end(), all.begin(), all.end());
    }
  const U head[16] = {0x4d444c50, 1, width, height, steps, v.record_count, U(draws.size()), U(meshes.size()), U(d->view->look), v.lights, U(matrices.size()), formulas};
  std::ofstream out(argv[6], std::ios::binary);
  const auto put = [&](const void* p, std::size_t n) { out.write(static_cast<const char*>(p), std::streamsize(n)); };
  put(head, sizeof head), put(uniforms.data(), uniforms.size() * sizeof uniforms[0]), put(cameras.data(), cameras.size() * sizeof cameras[0]);
  put(depths.data(), depths.size() * 8), put(v.records.data(), std::size_t(v.record_count) * sizeof(view3d::DrawRecord));
  put(draws.data(), draws.size() * 16), put(matrices.data(), matrices.size() * 48);
  for (const Mesh& m : meshes) {
    const U n[2] = {U(m.vertices.size() / 6), U(m.indices.size())};
    put(n, 8), put(m.vertices.data(), m.vertices.size() * 4), put(m.indices.data(), m.indices.size() * 4);
  }
  if (!out.good()) throw std::runtime_error("not written");
  std::cout << "{\"frame\":" << frame << ",\"draws\":" << draws.size() << ",\"moving\":" << moving << ",\"meshes\":" << meshes.size() << ",\"triangles\":" << triangles
            << ",\"formulas\":" << formulas << ",\"images\":" << images << ",\"cards\":" << d->scene3->cards.size() << ",\"glass\":" << v.translucent.size()
            << ",\"lamps\":" << v.lights << ",\"look\":" << U(d->view->look) << ",\"steps3d\":" << v.steps3d << ",\"cameras\":" << d->view->steps.size()
            << ",\"perspective\":" << cameras[0].perspective << "}" << std::endl;
  return 0;
} catch (const std::exception& e) {
  std::cerr << "pld-moments: " << e.what() << '\n';
  return 1;
}
