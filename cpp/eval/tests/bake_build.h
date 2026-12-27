// Simulations (package.fbs Bake), built by hand: a small cloth between a pole and the wind, and smoke out of a mouth.
#pragma once
#include <array>
#include <memory>
#include <utility>
#include <vector>

#include "scene_build.h"

namespace palladion::eval::test {

/// A package whose properties are set anew, or go over.
struct Changing : Package {
  using Package::Package;
  void set(std::uint32_t node, S::PropertyId id, std::vector<double> v) {
    std::erase_if(pkg->composition->nodes[node]->properties, [&](const auto& p) { return p->id == id; });
    base(node, id, constant(std::move(v)));
  }
  /// The value goes over from one to another in frames [from, to), beside the rest of the scene.
  void turns(std::uint32_t node, S::PropertyId id, std::vector<double> a, std::vector<double> b, std::int64_t from, std::int64_t to) {
    const std::uint32_t whole = t().root, wait = frames(from), way = frames(to - from);
    t().root = par({whole, seq({wait, way})});
    set(node, id, a);
    tween(node, id, way, constant(a), constant(b));
  }
};

/// A cloth of nx by nz points, a metre wide and as high as they make it, whose left edge goes along with a pole; one step a
/// frame of 30 a second, for `length` frames and `settle` steps before them. Its first sample names `start_blob`.
struct Flag : Changing {
  std::uint32_t pole, wind, pin, cloth, bake, nx, nz;

  explicit Flag(std::array<std::uint8_t, 32> start_blob = {1}, std::uint64_t start_size = 64, std::int64_t length = 30, std::uint32_t settle = 6,
                std::uint32_t nx_ = 9, std::uint32_t nz_ = 6)
      : Changing(30), nx(nx_), nz(nz_) {
    camera();
    light();
    pole = group();
    base(pole, S::PropertyId::Translation, constant({-1, 0, 2}));
    S::NodeKindUnion k;
    k.Set(S::WindT{});
    wind = add(std::move(k), 0, "Wind");
    base(wind, S::PropertyId::Velocity, constant({6, 1, 0}));
    base(wind, S::PropertyId::Gusts, constant({0}));
    k = {};
    k.Set(S::PinT{});
    pin = add(std::move(k), 0, "Pin");
    base(pin, S::PropertyId::Strength, constant({1}));

    // The sheet, in x and z.
    const float gap = 1.f / float(nx - 1);
    std::vector<float> start, pattern;
    std::vector<std::uint32_t> faces, edge;
    for (std::uint32_t j = 0; j < nz; ++j)
      for (std::uint32_t i = 0; i < nx; ++i) {
        start.insert(start.end(), {gap * float(i), 0, gap * float(j)}), pattern.insert(pattern.end(), {gap * float(i), gap * float(j)});
        const std::uint32_t a = j * nx + i;
        if (i == 0) edge.push_back(a);
        if (i + 1 < nx && j + 1 < nz) faces.insert(faces.end(), {a, a + 1, a + nx + 1, a, a + nx + 1, a + nx});
      }
    {
      auto b = std::make_unique<S::BlobT>();
      b->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const std::uint8_t, 32>(start_blob));
      b->size = start_size, b->role = "shape";
      pkg->blobs.push_back(std::move(b));
      S::SampledMeshT m;
      flatbuffers::FlatBufferBuilder fbb;
      m.mesh = std::make_unique<S::ResourceRef>(ref(finish(fbb, S::CreateShapeMeshDirect(fbb, nx * nz, &faces))));
      m.sample_step = frame;
      S::ShapeSampleT at;
      at.points = std::uint32_t(pkg->blobs.size() - 1);
      at.low = std::make_unique<S::Vec3>(0, 0, 0), at.high = std::make_unique<S::Vec3>(1, 0, gap * float(nz - 1));
      m.samples.push_back(std::make_unique<S::ShapeSampleT>(at));
      S::SurfaceT s;
      s.source.Set(std::move(m));
      s.double_sided = true;
      k = {};
      k.Set(std::move(s));
      cloth = add(std::move(k), 0, "Cloth");
    }
    base(cloth, S::PropertyId::Translation, constant({-1, 0, 2}));
    along_time(cloth);

    S::BakeT run;
    S::ClothSolverT solver;
    auto part = std::make_unique<S::ClothPartT>();
    part->pattern = std::make_unique<S::ResourceRef>(ref(column_data(pattern)));
    part->start = std::make_unique<S::ResourceRef>(ref(column_data(start)));
    part->fabric = std::make_unique<S::FabricT>();
    S::FabricT& f = *part->fabric;
    f.weight = .12, f.stretch_warp = 200, f.stretch_weft = 200, f.shear = 20, f.bend_warp = f.bend_weft = 2e-5, f.friction = .35, f.loss = .003;
    solver.parts.push_back(std::move(part));
    run.solver.Set(std::move(solver));
    run.space = cloth, run.gives = {cloth};
    run.gravity = std::make_unique<S::Vec3>(0, 0, -9.81);
    run.step = frame, run.settle = settle;
    S::BakeWindT blows;
    blows.node = wind;
    for (int i = 0; i < 2; ++i) run.reads.push_back(std::make_unique<S::BakeReadT>()), run.reads.back()->to = 0;
    run.reads[0]->what.Set(std::move(blows));
    S::BakePinT holds;
    holds.node = pin, holds.with = pole;
    flatbuffers::FlatBufferBuilder fbb;
    holds.points = std::make_unique<S::ResourceRef>(ref(finish(fbb, S::CreateRowListDirect(fbb, &edge))));
    run.reads[1]->what.Set(std::move(holds));
    k = {};
    k.Set(std::move(run));
    bake = add(std::move(k), 0, "Cloth");
    t().root = frames(length);
  }
  void along_time(std::uint32_t surface) { base(surface, S::PropertyId::SampleTime, expr({b.time().id})); }
  S::BakeT& run() { return *pkg->composition->nodes[bake]->kind.AsBake(); }
  S::ClothPartT& part() { return *run().solver.AsClothSolver()->parts[0]; }
  S::SampledMeshT& shape() { return *pkg->composition->nodes[cloth]->kind.AsSurface()->source.AsSampledMesh(); }
  S::BakePinT& held() { return *run().reads[1]->what.AsBakePin(); }
};

/// Smoke out of a round mouth, half a metre wide, at (0, 0, 1), in a wind; one step a frame of 30 a second.
struct Plume : Changing {
  std::uint32_t wind, smoke, vent, bake;

  explicit Plume(std::array<std::uint8_t, 32> nothing = {1}, std::int64_t length = 30, std::uint32_t settle = 6) : Changing(30) {
    camera();
    light();
    S::NodeKindUnion k;
    k.Set(S::WindT{});
    wind = add(std::move(k), 0, "Wind");
    base(wind, S::PropertyId::Velocity, constant({2, 0, 0}));
    auto b = std::make_unique<S::BlobT>();
    b->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const std::uint8_t, 32>(nothing));
    b->size = 512, b->role = "field";
    pkg->blobs.push_back(std::move(b));
    S::DensityT d;
    d.kind = S::DensityKind::Gas, d.covers = true;
    d.gas = std::make_unique<S::GasOfT>();
    d.gas->sample_step = frame, d.gas->samples.push_back(std::make_unique<S::GasMomentT>());
    k = {};
    k.Set(std::move(d));
    smoke = add(std::move(k), 0, "Smoke");
    base(smoke, S::PropertyId::Translation, constant({0, 0, 1}));
    S::VentT v;
    v.form = S::VentForm::Disc, v.size = std::make_unique<S::Vec3>(.25, .07, 0);
    k = {};
    k.Set(std::move(v));
    vent = add(std::move(k), std::int32_t(smoke), "Vent");
    base(vent, S::PropertyId::Velocity, constant({0, 0, 1})), base(vent, S::PropertyId::Strength, constant({1})), base(vent, S::PropertyId::Heat, constant({70}));
    S::BakeT run;
    S::GasSolverT solver;
    solver.cell = .1;
    run.solver.Set(std::move(solver));
    run.gives = {smoke}, run.gravity = std::make_unique<S::Vec3>(0, 0, -9.81), run.step = frame, run.settle = settle;
    for (int i = 0; i < 2; ++i) run.reads.push_back(std::make_unique<S::BakeReadT>()), run.reads.back()->to = 0;
    S::BakeWindT blows;
    blows.node = wind;
    run.reads[0]->what.Set(std::move(blows));
    S::BakeVentT out;
    out.node = vent;
    run.reads[1]->what.Set(std::move(out));
    k = {};
    k.Set(std::move(run));
    bake = add(std::move(k), 0, "Smoke");
    t().root = frames(length);
  }
  S::BakeT& run() { return *pkg->composition->nodes[bake]->kind.AsBake(); }
  S::GasSolverT& solver() { return *run().solver.AsGasSolver(); }
  S::BakeVentT& out() { return *run().reads[1]->what.AsBakeVent(); }
  S::VentT& mouth() { return *pkg->composition->nodes[vent]->kind.AsVent(); }
  S::GasOfT& gas() { return *pkg->composition->nodes[smoke]->kind.AsDensity()->gas; }
};

}  // namespace palladion::eval::test
