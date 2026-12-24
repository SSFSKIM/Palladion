// pld-moments: what a frame's opaque solids are at every moment of its shutter, for a study off the engine (rays.cpp).
//
//   PLD_SOLIDS=1 pld-moments PACKAGE FRAME STEPS WIDTH HEIGHT OUT
//
// STEPS even: step j is j / STEPS of a shutter open for half the frame, so the odd ones are the middles of STEPS / 2 equal
// parts. File: 16 words (magic, version, width, height, steps, records, draws, meshes, look, lights, matrices, formulas),
// STEPS x StepUniforms, STEPS x SurfaceCamera, STEPS x the raster's depth (x + y / z, or x + y z), the first step's records,
// the draws (draw, mesh, flags, first matrix), the matrices (rows of 3 x 4, object to world; STEPS for a draw that moves,
// else one), then each mesh: vertices, indices, six floats a vertex, the indices.
//
// A surface given as a formula becomes a mesh: its grid evaluated here by the CPU's program (eval/expr_program.h), as
// render/expr/abi.h has its triangles. One whose own points change within the shutter has them STEPS times over (its count's
// high bit says so; the triangles are the middle's), and its draws the flag 8.
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>

#include "palladion/eval/expr_program.h"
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
  bool bends = false;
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
Mesh formula(const scene::Kernel& k, std::span<const std::uint8_t> bytes, U step) {
  const auto graph = eval::from_schema(flatbuffers::GetRoot<schema::ExprGraph>(bytes.data()));
  std::string error;
  const auto program = eval::Program::compile(graph, k.outputs, 2, error);
  if (!program) throw std::runtime_error("a formula: " + error);
  const float* leaves = k.params.data() + std::size_t(step) * k.leaf_count;
  double time = 0;
  std::vector<double> reads;
  U leaf = 0;
  for (const auto& n : graph.nodes) {
    if (n.op == eval::ExprOp::Time) time = leaves[leaf++];
    else if (n.op == eval::ExprOp::Read) {
      if (reads.size() <= n.index) reads.resize(n.index + 1);
      reads[n.index] = leaves[leaf++];
    }
  }
  const U w = k.u_samples, h = k.v_samples;
  Mesh out;
  std::vector<std::uint8_t> none(std::size_t(w) * h);
  std::vector<std::array<double, 3>> at(none.size()), normal(none.size());
  for (U y = 0; y < h; ++y)
    for (U x = 0; x < w; ++x) {
      const double uv[2] = {k.domain[0] + double(k.domain[1] - k.domain[0]) * x / (w - 1), k.domain[2] + double(k.domain[3] - k.domain[2]) * y / (h - 1)};
      eval::Dual v[3];
      program->evaluate(eval::Point{time, uv, reads}, std::span<eval::Dual>(v));
      const U i = y * w + x;
      for (int a = 0; a < 3; ++a) at[i][a] = v[a].v, none[i] |= !std::isfinite(v[a].v);
      normal[i] = {v[1].d[0] * v[2].d[1] - v[2].d[0] * v[1].d[1], v[2].d[0] * v[0].d[1] - v[0].d[0] * v[2].d[1], v[0].d[0] * v[1].d[1] - v[1].d[0] * v[0].d[1]};
    }
  const bool turned = (k.domain[1] < k.domain[0]) != (k.domain[3] < k.domain[2]);
  for (U i = 0; i < at.size(); ++i) {
    double len = std::hypot(normal[i][0], normal[i][1], normal[i][2]);
    if (!(len > 1e-20) || !std::isfinite(len)) {  // a pole: the mean of the ring about it
      const int px = int(i % w), py = int(i / w);
      static constexpr int ring[9][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}, {1, 0}};
      std::array<double, 3> sum{};
      for (int q = 0; q < 8; ++q) {
        const int ax = px + ring[q][0], ay = py + ring[q][1], bx = px + ring[q + 1][0], by = py + ring[q + 1][1];
        if (std::min({ax, ay, bx, by}) < 0 || std::max(ax, bx) >= int(w) || std::max(ay, by) >= int(h)) continue;
        const auto &a = at[U(ay) * w + U(ax)], &b = at[U(by) * w + U(bx)];
        double e[2][3];
        for (int c = 0; c < 3; ++c) e[0][c] = a[c] - at[i][c], e[1][c] = b[c] - at[i][c];
        sum[0] += e[0][1] * e[1][2] - e[0][2] * e[1][1], sum[1] += e[0][2] * e[1][0] - e[0][0] * e[1][2], sum[2] += e[0][0] * e[1][1] - e[0][1] * e[1][0];
      }
      normal[i] = sum;
      if (turned) for (double& c : normal[i]) c = -c;
      len = std::hypot(normal[i][0], normal[i][1], normal[i][2]);
    }
    for (int a = 0; a < 3; ++a) out.vertices.push_back(none[i] ? 0.f : float(at[i][a]));
    for (int a = 0; a < 3; ++a) out.vertices.push_back(len > 0 && std::isfinite(len) ? float(normal[i][a] / len) : 0.f);
  }
  for (U y = 0; y + 1 < h; ++y)
    for (U x = 0; x + 1 < w; ++x) {
      const U a = y * w + x, b = a + 1, c = a + w, d = c + 1;
      const std::array<U, 6> cell = turned ? std::array<U, 6>{a, d, b, a, c, d} : std::array<U, 6>{a, b, d, a, d, c};
      for (int t = 0; t < 2; ++t) {
        const U* q = cell.data() + 3 * t;
        if (none[q[0]] || none[q[1]] || none[q[2]]) out.indices.insert(out.indices.end(), {q[0], q[0], q[0]});
        else out.indices.insert(out.indices.end(), q, q + 3);
      }
    }
  return out;
}
}  // namespace

int main(int argc, char** argv) try {
  if (argc != 7) throw std::invalid_argument("usage: pld-moments PACKAGE FRAME STEPS WIDTH HEIGHT OUT");
  const auto number = [&](int i) { return U(std::stoul(argv[i])); };
  const U frame = number(2), steps = number(3), width = number(4), height = number(5);
  const U angle = std::getenv("ANGLE") ? U(std::stoul(std::getenv("ANGLE"))) : 180;  // more than 360: the frame's things as if they went faster
  ir::Diagnostics diagnostics;
  const auto scene = scene::OpenedScene::open_file(argv[1], diagnostics);
  if (!scene || diagnostics.has_errors()) {
    for (const auto& i : diagnostics.items()) std::cerr << i.to_json() << '\n';
    throw std::runtime_error("the package does not open");
  }
  source::SceneWorkers workers(scene);
  const auto d = workers.describe(frame, {eval::Shutter{steps, angle}, false}, diagnostics);
  if (!d || !d->scene3) throw std::runtime_error("no 3D in that frame");
  const auto resources = [&](const ir::Hash& id) { return scene->evaluator().resource(id).value_or(std::span<const std::uint8_t>{}); };
  schema::PresetSettingsT settings;
  settings.output_width = width, settings.output_height = height, settings.shutter_steps = steps, settings.shutter_angle = angle;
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
  U formulas = 0, images = 0, moving = 0, changing = 0, moving_formulas = 0;
  std::map<std::string, U> of_formula;
  std::uint64_t triangles = 0;
  for (const auto* list : {&v.opaque, &v.translucent})
    for (const U draw : *list) {
      const auto& x = d->scene3->draws[draw];
      images += !x.maps.empty();
      U mesh = 0;
      if (x.kind == scene::Draw3::Kind::Kernel) {
        const auto& k = x.kernel;
        if (!k.u_samples || !k.v_samples) continue;
        ++formulas;
        const U own = k.leaf_count ? U(k.params.size() / k.leaf_count) : 1;
        bool changes = false;
        for (std::size_t i = k.leaf_count; i < k.params.size(); ++i) changes |= k.params[i] != k.params[i - k.leaf_count];
        changing += changes;
        std::string key(reinterpret_cast<const char*>(&k.kernel), sizeof k.kernel);
        const auto add = [&](const void* p, std::size_t n) { key.append(static_cast<const char*>(p), n); };
        add(k.outputs.data(), k.outputs.size() * 4), add(k.params.data(), (changes ? k.params.size() : k.leaf_count) * 4), add(&k.domain, sizeof k.domain), add(&k.u_samples, 4), add(&k.v_samples, 4);
        const auto [m, fresh] = of_formula.try_emplace(key, U(meshes.size()));
        if (fresh) {
          meshes.push_back(formula(k, resources(k.kernel), changes ? own / 2 : 0));
          if (changes) {
            Mesh& bent = meshes.back();
            bent.vertices.clear(), bent.bends = true;
            for (U s = 0; s < steps; ++s) { const Mesh one = formula(k, resources(k.kernel), std::min(s, own - 1)); bent.vertices.insert(bent.vertices.end(), one.vertices.begin(), one.vertices.end()); }
          }
        }
        mesh = m->second;
      } else {
        const auto [m, fresh] = of.try_emplace(x.mesh, U(meshes.size()));
        if (fresh) meshes.push_back(packed(resources(x.mesh)));
        mesh = m->second;
      }
      triangles += meshes[mesh].indices.size() / 3;
      const auto matrix = [&](U step) {
        const auto& r = v.records.at(std::size_t(at(step)) * v.record_count + draw).model;
        return std::array<float, 12>{r[0], r[4], r[8], r[12], r[1], r[5], r[9], r[13], r[2], r[6], r[10], r[14]};
      };
      std::vector<std::array<float, 12>> all;
      bool moves = false;
      for (U s = 0; s < steps; ++s) all.push_back(matrix(s)), moves |= all.back() != all.front();
      if (!moves) all.resize(1);
      moving += moves, moving_formulas += moves && x.kind == scene::Draw3::Kind::Kernel;
      draws.push_back({draw, mesh, (x.translucent ? 1u : 0u) | (v.double_sided[draw] ? 2u : 0u) | (moves ? 4u : 0u) | (meshes[mesh].bends ? 8u : 0u), U(matrices.size())});
      matrices.insert(matrices.end(), all.begin(), all.end());
    }
  const U head[16] = {0x4d444c50, 1, width, height, steps, v.record_count, U(draws.size()), U(meshes.size()), U(d->view->look), v.lights, U(matrices.size()), formulas};
  std::ofstream out(argv[6], std::ios::binary);
  const auto put = [&](const void* p, std::size_t n) { out.write(static_cast<const char*>(p), std::streamsize(n)); };
  put(head, sizeof head), put(uniforms.data(), uniforms.size() * sizeof uniforms[0]), put(cameras.data(), cameras.size() * sizeof cameras[0]);
  put(depths.data(), depths.size() * 8), put(v.records.data(), std::size_t(v.record_count) * sizeof(view3d::DrawRecord));
  put(draws.data(), draws.size() * 16), put(matrices.data(), matrices.size() * 48);
  for (const Mesh& m : meshes) {
    const U n[2] = {m.bends ? U(m.vertices.size() / 6 / steps) | 0x80000000u : U(m.vertices.size() / 6), U(m.indices.size())};
    put(n, 8), put(m.vertices.data(), m.vertices.size() * 4), put(m.indices.data(), m.indices.size() * 4);
  }
  if (!out.good()) throw std::runtime_error("not written");
  std::cout << "{\"frame\":" << frame << ",\"draws\":" << draws.size() << ",\"moving\":" << moving << ",\"meshes\":" << meshes.size() << ",\"triangles\":" << triangles
            << ",\"formulas\":" << formulas << ",\"formulas_moving\":" << moving_formulas << ",\"formulas_changing\":" << changing << ",\"images\":" << images << ",\"cards\":" << d->scene3->cards.size() << ",\"glass\":" << v.translucent.size()
            << ",\"lamps\":" << v.lights << ",\"look\":" << U(d->view->look) << ",\"steps3d\":" << v.steps3d << ",\"cameras\":" << d->view->steps.size()
            << ",\"perspective\":" << cameras[0].perspective << "}" << std::endl;
  return 0;
} catch (const std::exception& e) {
  std::cerr << "pld-moments: " << e.what() << '\n';
  return 1;
}
