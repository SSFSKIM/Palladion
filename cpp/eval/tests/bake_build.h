// Simulations (package.fbs Bake), built by hand: a small cloth between a pole and the wind, smoke out of a mouth, what a box holds, and blocks over a floor.
#pragma once
#include <array>
#include <memory>
#include <tuple>
#include <utility>
#include <vector>

#include "scene_build.h"

namespace palladion::eval::test {

/// A package whose properties are set anew, or go over.
struct Changing : Package {
  using Package::Package;
  /// A read of a node, for an expression of the package.
  E read(std::uint32_t node, S::ReadChannel channel, std::uint32_t component, S::PropertyId property = S::PropertyId::Translation, bool captured = false) {
    auto r = std::make_unique<S::ReadT>();
    r->node = node, r->channel = channel, r->component = component, r->property = property, r->captured = captured;
    pkg->composition->reads.push_back(std::move(r));
    return b.read(std::uint32_t(pkg->composition->reads.size() - 1));
  }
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
  std::uint32_t cube(std::array<double, 3> at, std::array<double, 3> size) {
    std::vector<double> points;
    for (int k = 0; k < 8; ++k)
      for (int a = 0; a < 3; ++a) points.push_back(k >> a & 1 ? .5 : -.5);
    S::MeshResourceT m;
    m.data = std::make_unique<S::ResourceRef>(ref(mesh_data(points, {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5})));
    S::SurfaceT s;
    s.source.Set(std::move(m));
    S::NodeKindUnion k;
    k.Set(std::move(s));
    const std::uint32_t node = add(std::move(k), 0, "Box");
    base(node, S::PropertyId::Translation, constant({at[0], at[1], at[2]})), base(node, S::PropertyId::Scale, constant({size[0], size[1], size[2]}));
    return node;
  }
  void along_time(std::uint32_t surface) { base(surface, S::PropertyId::SampleTime, expr({b.time().id})); }
  /// A cloth of nx by nz points in x and z, a metre wide and as high as they make it, and what its run says of it. Its one sample names a blob.
  std::pair<std::uint32_t, std::unique_ptr<S::ClothPartT>> sheet(std::array<std::uint8_t, 32> start_blob, std::uint64_t size, std::uint32_t nx, std::uint32_t nz) {
    const float gap = 1.f / float(nx - 1);
    std::vector<float> start, pattern;
    std::vector<std::uint32_t> faces;
    for (std::uint32_t j = 0; j < nz; ++j)
      for (std::uint32_t i = 0; i < nx; ++i) {
        start.insert(start.end(), {gap * float(i), 0, gap * float(j)}), pattern.insert(pattern.end(), {gap * float(i), gap * float(j)});
        const std::uint32_t a = j * nx + i;
        if (i + 1 < nx && j + 1 < nz) faces.insert(faces.end(), {a, a + 1, a + nx + 1, a, a + nx + 1, a + nx});
      }
    auto file = std::make_unique<S::BlobT>();
    file->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const std::uint8_t, 32>(start_blob));
    file->size = size, file->role = "shape";
    pkg->blobs.push_back(std::move(file));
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
    S::NodeKindUnion k;
    k.Set(std::move(s));
    auto part = std::make_unique<S::ClothPartT>();
    part->pattern = std::make_unique<S::ResourceRef>(ref(column_data(pattern))), part->start = std::make_unique<S::ResourceRef>(ref(column_data(start)));
    part->fabric = std::make_unique<S::FabricT>();
    S::FabricT& f = *part->fabric;
    f.weight = .12, f.stretch_warp = 200, f.stretch_weft = 200, f.shear = 20, f.bend_warp = f.bend_weft = 2e-5, f.friction = .35, f.loss = .003;
    return {add(std::move(k), 0, "Cloth"), std::move(part)};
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

    std::unique_ptr<S::ClothPartT> part;
    std::vector<std::uint32_t> edge;
    for (std::uint32_t j = 0; j < nz; ++j) edge.push_back(j * nx);
    std::tie(cloth, part) = sheet(start_blob, start_size, nx, nz);
    base(cloth, S::PropertyId::Translation, constant({-1, 0, 2}));
    along_time(cloth);

    S::BakeT run;
    S::ClothSolverT solver;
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
  S::BakeT& run() { return *pkg->composition->nodes[bake]->kind.AsBake(); }
  S::ClothPartT& part() { return *run().solver.AsClothSolver()->parts[0]; }
  S::SampledMeshT& shape() { return *pkg->composition->nodes[cloth]->kind.AsSurface()->source.AsSampledMesh(); }
  S::BakePinT& held() { return *run().reads[1]->what.AsBakePin(); }
};

/// Half of what a box a metre wide holds, over a floor that it touches; one step a frame of 30 a second.
struct Poured : Changing {
  std::uint32_t vessel, floor, water, bake;

  explicit Poured(std::array<std::uint8_t, 32> points = {1}, std::uint64_t points_size = 64, std::array<std::uint8_t, 32> faces = {2}, std::uint64_t faces_size = 64, std::int64_t length = 30, std::uint32_t settle = 6)
      : Changing(30) {
    camera();
    light();
    vessel = cube({0, 0, 1}, {1, 1, 1}), floor = cube({0, 0, -.5}, {40, 40, 1});
    S::SampledMeshT m;
    m.sample_step = frame, m.between = S::ShapeBetween::Mixed;
    for (int i = 0; i < 2; ++i) {
      auto b = std::make_unique<S::BlobT>();
      b->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const std::uint8_t, 32>(i ? faces : points));
      b->size = i ? faces_size : points_size, b->role = i ? "faces" : "shape";
      pkg->blobs.push_back(std::move(b));
    }
    if (faces < points) std::swap(pkg->blobs[0], pkg->blobs[1]);
    auto first = std::make_unique<S::ShapeSampleT>();
    first->points = faces < points, first->mesh = !(faces < points), first->count = 3, first->triangles = 1;
    first->low = std::make_unique<S::Vec3>(0, 0, 0), first->high = std::make_unique<S::Vec3>(0, 0, 0);
    m.samples.push_back(std::move(first));
    S::SurfaceT s;
    s.source.Set(std::move(m)), s.double_sided = true, s.closed = true;
    S::NodeKindUnion k;
    k.Set(std::move(s));
    water = add(std::move(k), 0, "Liquid");
    along_time(water);
    S::BakeT run;
    S::LiquidSolverT solver;
    solver.cell = .05, solver.weight = 1000;
    solver.fills.push_back(std::make_unique<S::LiquidFillT>());
    solver.fills[0]->of = {vessel}, solver.fills[0]->level = .5;
    run.solver.Set(std::move(solver));
    run.gives = {water}, run.gravity = std::make_unique<S::Vec3>(0, 0, -9.81), run.step = frame, run.settle = settle;
    S::BakeBodyT touches;
    touches.node = floor;
    run.reads.push_back(std::make_unique<S::BakeReadT>()), run.reads[0]->to = 0, run.reads[0]->what.Set(std::move(touches));
    k = {};
    k.Set(std::move(run));
    bake = add(std::move(k), 0, "Liquid");
    t().root = frames(length);
  }
  S::BakeT& run() { return *pkg->composition->nodes[bake]->kind.AsBake(); }
  S::LiquidSolverT& solver() { return *run().solver.AsLiquidSolver(); }
  S::SampledMeshT& shape() { return *pkg->composition->nodes[water]->kind.AsSurface()->source.AsSampledMesh(); }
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

/// Blocks a fifth of a metre wide, one above another over a floor, all but the first held by a pin until frame `until`; one step a frame of 30 a second.
struct Blocks : Changing {
  std::uint32_t floor, pin, table, bake;
  std::vector<std::uint32_t> blocks, leads;

  /// A table of where `count` things are, how they are turned and how fast both go.
  std::uint32_t rows(std::uint32_t count) {
    S::TableT t;
    t.rows = count, t.sample_step = frame;
    const char* const names[4]{"place", "turn", "speed", "spin"};
    std::vector<float> zero(3 * count, 0.f), whole;
    for (std::uint32_t i = 0; i < count; ++i) whole.insert(whole.end(), {0, 0, 0, 1});
    t.samples.push_back(std::make_unique<S::TableSamplesT>());
    for (int c = 0; c < 4; ++c) {
      auto x = std::make_unique<S::ColumnT>();
      x->name = names[c], x->kind = c == 0 ? S::ColumnKind::Place : c == 1 ? S::ColumnKind::Turn : S::ColumnKind::Number;
      x->width = c == 1 ? 4 : 3, x->source = S::ColumnSource::Sampled;
      if (c < 2) x->rate = std::uint32_t(c + 2);
      t.columns.push_back(std::move(x));
      t.samples[0]->values.push_back(ref(column_data(c == 1 ? whole : zero)));
    }
    S::NodeKindUnion k;
    k.Set(std::move(t));
    const std::uint32_t node = add(std::move(k), 0, "Loose");
    along_time(node);
    return node;
  }
  /// More of them, as copies of one block of .1 across, each so many times as large, beside each other along x; and their table.
  std::pair<std::uint32_t, std::uint32_t> more(std::vector<float> sizes, float high) {
    const std::uint32_t its = rows(std::uint32_t(sizes.size()));
    S::CopiesT c;
    c.table = its, c.place = 0, c.turn = 1;
    S::NodeKindUnion k;
    k.Set(std::move(c));
    const std::uint32_t copies = add(std::move(k), 0, "Copies"), block = cube({0, 0, 0}, {.1, .1, .1});
    pkg->composition->nodes[block]->parent = std::int32_t(copies);
    auto many = std::make_unique<S::StiffThingT>();
    many->of = {block}, many->within = copies, many->to = std::uint32_t(run().gives.size()), many->density = 500;
    std::vector<float> starts;
    for (std::uint32_t i = 0; i < sizes.size(); ++i) many->rows.push_back(i), starts.insert(starts.end(), {.5f + .5f * float(i), 1, high, 0, 0, 0, 1});
    many->starts = std::make_unique<S::ResourceRef>(ref(column_data(starts))), many->sizes = std::make_unique<S::ResourceRef>(ref(column_data(sizes)));
    run().gives.push_back(its);
    run().solver.AsStiffSolver()->things.push_back(std::move(many));
    return {copies, its};
  }
  explicit Blocks(std::uint32_t count = 2, std::int64_t length = 30, std::int64_t until = 0) : Changing(30) {
    camera();
    light();
    floor = cube({0, 0, -.05}, {4, 4, .1});
    S::NodeKindUnion k;
    k.Set(S::PinT{});
    pin = add(std::move(k), 0, "Hold");
    base(pin, S::PropertyId::Strength, constant({until ? 1. : 0.}));
    table = rows(count);

    S::BakeT run;
    S::StiffSolverT solver;
    for (std::uint32_t i = 0; i < count; ++i) {
      const std::uint32_t lead = group(), block = cube({0, 0, 0}, {.2, .2, .2});
      base(lead, S::PropertyId::Translation, constant({0, 0, .1 + .3 * i}));
      std::erase_if(pkg->composition->nodes[block]->properties, [](const auto& p) { return p->id == S::PropertyId::Translation; });
      std::vector<E> place, turn;
      for (std::uint32_t j = 0; j < 7; ++j) {
        S::ColumnReadT r;
        r.table = table, r.column = j >= 3, r.component = j < 3 ? j : j - 3;
        pkg->composition->column_reads.push_back(std::make_unique<S::ColumnReadT>(r));
        (j < 3 ? place : turn).push_back(b.column(std::uint32_t(pkg->composition->column_reads.size() - 1), b.constant(i)));
      }
      base(block, S::PropertyId::Translation, expr({place[0].id, place[1].id, place[2].id}));
      base(block, S::PropertyId::Rotation, expr({turn[0].id, turn[1].id, turn[2].id, turn[3].id}));
      auto one = std::make_unique<S::StiffThingT>();
      one->of = {block}, one->within = block, one->rows = {i}, one->lead = lead, one->density = 500;
      solver.things.push_back(std::move(one));
      blocks.push_back(block), leads.push_back(lead);
    }
    run.solver.Set(std::move(solver));
    run.gives = {table}, run.space = 0, run.gravity = std::make_unique<S::Vec3>(0, 0, -9.81), run.step = frame;
    run.reads.push_back(std::make_unique<S::BakeReadT>()), run.reads[0]->to = 0;
    S::BakeBodyT on;
    on.node = floor;
    run.reads[0]->what.Set(std::move(on));
    k = {};
    k.Set(std::move(run));
    bake = add(std::move(k), 0, "Loose");
    std::vector<std::uint32_t> held;
    for (std::uint32_t i = 1; i < count; ++i) held.push_back(i);
    hold(0, std::move(held));
    this->t().root = frames(length);
    if (until) turns(pin, S::PropertyId::Strength, {1}, {0}, until, until);
  }
  /// Where one is by its row alone, a value of column 0 of the table.
  E row(std::uint32_t i, std::uint32_t component, std::uint32_t of = 0xFFFFFFFFu) {
    S::ColumnReadT r;
    r.table = of == 0xFFFFFFFFu ? table : of, r.column = 0, r.component = component;
    pkg->composition->column_reads.push_back(std::make_unique<S::ColumnReadT>(r));
    return b.column(std::uint32_t(pkg->composition->column_reads.size() - 1), b.constant(i));
  }
  /// As the SDK says it: while the pin holds, block i is where its lead is.
  void led(std::uint32_t i) {
    std::vector<std::uint32_t> at;
    for (std::uint32_t k = 0; k < 3; ++k)
      at.push_back(b.op(ExprOp::Select, b.op(ExprOp::Lt, b.constant(0), read(pin, S::ReadChannel::Property, 0, S::PropertyId::Strength)), read(leads[i], S::ReadChannel::Property, k), row(i, k)).id);
    std::erase_if(pkg->composition->nodes[blocks[i]]->properties, [](const auto& p) { return p->id == S::PropertyId::Translation; });
    base(blocks[i], S::PropertyId::Translation, expr(at));
  }
  /// One more part of block i, on top of it.
  std::uint32_t part(std::uint32_t i) {
    const std::uint32_t on = cube({0, 0, .75}, {.5, .5, .5});
    pkg->composition->nodes[on]->parent = std::int32_t(blocks[i]);
    thing(i).of.push_back(on);
    return on;
  }
  S::BakeT& run() { return *pkg->composition->nodes[bake]->kind.AsBake(); }
  S::StiffThingT& thing(std::size_t i) { return *run().solver.AsStiffSolver()->things[i]; }
  /// Has the pin hold the things of table `to` of those that the run gives: these rows.
  void hold(std::uint32_t to, std::vector<std::uint32_t> held) {
    S::BakePinT holds;
    holds.node = pin;
    flatbuffers::FlatBufferBuilder fbb;
    holds.points = std::make_unique<S::ResourceRef>(ref(finish(fbb, S::CreateRowListDirect(fbb, &held))));
    run().reads.push_back(std::make_unique<S::BakeReadT>());
    run().reads.back()->to = to, run().reads.back()->what.Set(std::move(holds));
  }
  /// A cloth a metre square that lies level, `high` over the floor and about its middle, and meets the things of these surfaces in one run with them; its Bake.
  std::uint32_t covered(std::vector<std::uint32_t> of, double high, std::array<std::uint8_t, 32> start_blob = {1}, std::uint64_t size = 64, std::uint32_t across = 9) {
    auto [node, part] = sheet(start_blob, size, across, across);
    cloth = node;
    base(cloth, S::PropertyId::Translation, constant({-.5, -.5, high})), base(cloth, S::PropertyId::Rotation, constant({-.7071067811865476, 0, 0, .7071067811865476}));
    along_time(cloth);
    S::BakeT its;
    S::ClothSolverT solver;
    solver.parts.push_back(std::move(part));
    its.solver.Set(std::move(solver));
    its.space = cloth, its.gives = {cloth}, its.with = bake, its.gravity = std::make_unique<S::Vec3>(0, 0, -9.81), its.step = frame;
    of.push_back(floor);
    for (const std::uint32_t n : of) {
      S::BakeBodyT q;
      q.node = n;
      its.reads.push_back(std::make_unique<S::BakeReadT>()), its.reads.back()->to = 0, its.reads.back()->what.Set(std::move(q));
    }
    S::NodeKindUnion k;
    k.Set(std::move(its));
    return add(std::move(k), 0, "Cloth");
  }
  /// Has a pin of its own tie these points of the cloth of Bake `its` to a node.
  S::BakePinT& tied(std::uint32_t its, std::vector<std::uint32_t> points, std::uint32_t to) {
    S::NodeKindUnion k;
    k.Set(S::PinT{});
    S::BakePinT ties;
    ties.node = add(std::move(k), 0, "Pin"), ties.with = to;
    base(ties.node, S::PropertyId::Strength, constant({1}));
    flatbuffers::FlatBufferBuilder fbb;
    ties.points = std::make_unique<S::ResourceRef>(ref(finish(fbb, S::CreateRowListDirect(fbb, &points))));
    auto& reads = pkg->composition->nodes[its]->kind.AsBake()->reads;
    reads.push_back(std::make_unique<S::BakeReadT>());
    reads.back()->to = 0, reads.back()->what.Set(std::move(ties));
    return *reads.back()->what.AsBakePin();
  }
  std::uint32_t cloth = 0;
  S::BakePinT& held() { return *run().reads[1]->what.AsBakePin(); }
  S::BakeBodyT& on() { return *run().reads[0]->what.AsBakeBody(); }
};

}  // namespace palladion::eval::test
