// The simulations of a package without a card (src/bakes.h): what the checks refuse, what a run's names hang on and what they
// don't, and what the build puts into the package of what the store has.
#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <numeric>

#include "bake_build.h"
#include "bakes.h"
#include "palladion/ir/shape_block.h"
#include "palladion/sim/cloth.h"
#include "rig_build.h"

namespace {

namespace fs = std::filesystem;
namespace j = palladion::daemon::jobs;
namespace S = palladion::schema;
namespace ir = palladion::ir;
namespace sim = palladion::sim;
using palladion::eval::test::axis;
using palladion::eval::test::constant;
using palladion::eval::test::expr;
using palladion::eval::test::Blocks;
using palladion::eval::test::Flag;
using palladion::eval::test::Package;
using palladion::eval::test::Plume;
using palladion::eval::test::Poured;
using palladion::eval::test::messages;
using P = S::PropertyId;
using E = palladion::eval::Builder::E;

struct Folder {
  static inline int count = 0;
  fs::path at = fs::temp_directory_path() / ("pld-bakes-" + std::to_string(::getpid()) + "-" + std::to_string(count++));
  sim::Store store{at};
  Folder() { fs::remove_all(at), fs::create_directories(at); }
  ~Folder() { fs::remove_all(at); }
  sim::Digest put(std::uint8_t what, std::size_t size = 64) { return store.put(std::vector<std::uint8_t>(size, what)); }
};

struct Built {
  std::vector<std::uint8_t> file;
  std::optional<ir::Container> container;
  std::vector<j::BakeState> states;
  const S::Bake& bake(const Flag& f) const { return *container->package()->composition()->nodes()->Get(f.bake)->kind_as_Bake(); }
  const S::GasOf& gas(const Plume& f) const { return *container->package()->composition()->nodes()->Get(f.smoke)->kind_as_Density()->gas(); }
  const S::Table& table(const Blocks& f) const { return *container->package()->composition()->nodes()->Get(f.table)->kind_as_Table(); }
  const S::SampledMesh& shape(const Flag& f) const { return *container->package()->composition()->nodes()->Get(f.cloth)->kind_as_Surface()->source_as_SampledMesh(); }
  sim::Digest blob(std::uint32_t i) const {
    sim::Digest out{};
    std::ranges::copy(*container->package()->blobs()->Get(i)->digest()->bytes(), out.begin());
    return out;
  }
};
// A store with the start that a flag of no other start names.
Folder& starts() {
  static Folder f;
  return f;
}
const sim::Digest kStart = starts().put(1), kNothing = starts().put(201, 512);
Built packed(Package& f, const fs::path& store = starts().at) {
  ir::Diagnostics d;
  Built out;
  j::BuildOptions o;
  o.blob_root = store, o.bakes = &out.states;
  auto built = j::build_package(f.wire(), d, o);
  if (!built) throw std::runtime_error("it does not build: " + messages(d));
  out.file = std::move(built->file);
  out.container = ir::parse_container(out.file, ir::Verify::Full, d);
  return out;
}
std::string refused(Package& f) {
  ir::Diagnostics d;
  j::BuildOptions o;
  o.blob_root = starts().at;
  return j::build_package(f.wire(), d, o) ? "" : messages(d);
}
std::vector<ir::Hash> names(const Built& b) {
  ir::Diagnostics d;
  const auto evaluator = palladion::eval::SceneEvaluator::create(*b.container, d);
  std::vector<j::detail::BakeRun> runs;
  if (!evaluator || !j::detail::bake_runs(*b.container->package(), *b.container, *evaluator, *j::blobs_at(starts().at), d, runs)) throw std::runtime_error(messages(d));
  return runs.at(0).names->names;
}
std::vector<ir::Hash> names(Flag f) { return names(packed(f)); }
std::vector<ir::Hash> names_with(const std::function<void(Flag&)>& change) {
  Flag f(kStart);
  change(f);
  return names(std::move(f));
}
std::size_t shared(const std::vector<ir::Hash>& a, const std::vector<ir::Hash>& b) { return std::size_t(std::ranges::mismatch(a, b).in1 - a.begin()); }

TEST(Bakes, ARunThatCannotBeIsRefusedByWhatIsWrongWithIt) {
  Flag good(kStart);
  EXPECT_EQ(refused(good), "");
  const std::vector<std::pair<std::function<void(Flag&)>, std::string>> cases = {
      {[](Flag& f) { f.run().step = 0; }, "has steps of 0 flicks"},
      {[](Flag& f) { f.run().step *= 2; }, "samples"},
      {[](Flag& f) { f.run().settle = 20'000'000; }, "steps"},
      {[](Flag& f) { f.run().moments = 0; }, "at no moment"},
      {[](Flag& f) { f.run().carry = 2; }, "share of its space's motion"},
      {[](Flag& f) { f.run().space = 99; }, "in the space of node 99, which there is not"},
      {[](Flag& f) { f.run().gives = {}; }, "gives nothing"},
      {[](Flag& f) { f.run().gives = {f.pole}; }, "which is no mesh whose points are given over time"},
      {[](Flag& f) { f.run().solver.Reset(); }, "has no solver"},
      {[](Flag& f) { f.part().fabric->weight = 0; }, "is of no fabric there is"},
      {[](Flag& f) { f.part().fabric->bend_warp = std::nan(""); }, "is of no fabric there is"},
      {[](Flag& f) { f.part().pattern = std::make_unique<S::ResourceRef>(f.ref(palladion::eval::test::column_data(std::vector<float>{1, 2, 3}))); }, "has 3 numbers as the pattern"},
      {[](Flag& f) { f.run().reads[0]->what.AsBakeWind()->node = f.pole; }, "as a wind"},
      {[](Flag& f) { f.held().node = f.wind; }, "as a pin"},
      {[](Flag& f) { f.held().with = f.cloth; f.run().space = f.pole; }, "which goes where the run itself goes"},
      {[](Flag& f) { f.run().reads[1]->to = 4; }, "something for a thing that it doesn't give"},
      {[](Flag& f) { f.pkg->composition->nodes[f.pole]->parent = std::int32_t(f.pin), std::swap(f.pkg->composition->nodes[f.pole]->parent, f.pkg->composition->nodes[f.cloth]->parent), f.held().with = f.wind; }, "which holds nothing"},
      {[](Flag& f) { f.pkg->composition->nodes[f.wind]->kind.AsWind()->lumps = 0; }, "lumps of no size"},
      // And what no solver does yet, with the way beside it.
      {[](Flag& f) { f.run().moments = 4; }, "BAKE_NOT_DONE_YET"},
      {[](Flag& f) { f.set(f.cloth, P::Scale, {2, 1, 1}); }, "say its size by width= and height="},
      {[](Flag& f) { f.set(f.cloth, P::Scale, {-1, 1, 1}); }, "stretched, skewed or mirrored"},
      {[](Flag& f) { f.turns(f.cloth, P::Scale, {1, 1, 1}, {2, 2, 2}, 10, 20); }, "grows or shrinks at"},
      {[](Flag& f) { f.turns(f.pin, P::Strength, {0}, {1}, 10, 20); }, "takes hold again at"},
  };
  for (const auto& [change, why] : cases) {
    Flag f(kStart);
    change(f);
    const std::string said = refused(f);
    EXPECT_NE(said.find(why), std::string::npos) << why << "\n  said: " << said;
  }
  Flag twice(kStart);
  S::NodeKindUnion k;
  k.Set(S::BakeT(twice.run()));
  twice.add(std::move(k), 0, "Again");
  EXPECT_NE(refused(twice).find("and so does"), std::string::npos);
}

TEST(Bakes, AStepsNameHangsOnAllThatActsOnTheStepAndOnWhatCameBefore) {
  const auto plain = names(Flag(kStart));
  ASSERT_EQ(plain.size(), 37u);  // the start, 6 steps to settle, 30 of the scene
  EXPECT_EQ(plain, names(Flag(kStart)));
  const auto same_until = [&](const std::function<void(Flag&)>& change) { return shared(plain, names_with(change)); };
  // Moment 6 + k is frame k. What changes between frames 15 and 20 leaves the moments up to frame 15 as they were.
  EXPECT_EQ(same_until([](Flag& f) { f.turns(f.wind, P::Velocity, {6, 1, 0}, {0, 6, 0}, 15, 20); }), 6u + 16);
  EXPECT_EQ(same_until([](Flag& f) { f.turns(f.pole, P::Translation, {-1, 0, 2}, {-1, 0, 3}, 15, 20); }), 6u + 16);
  EXPECT_EQ(same_until([](Flag& f) { f.turns(f.wind, P::Gusts, {0}, {1}, 15, 20); }), 6u + 16);
  // A pin lets go at once, at the frame where it is told to.
  const std::size_t gone = same_until([](Flag& f) { f.turns(f.pin, P::Strength, {1}, {0}, 15, 16); });
  EXPECT_GE(gone, 6u + 16); EXPECT_LE(gone, 6u + 18);
  EXPECT_EQ(same_until([](Flag& f) { f.turns(f.pin, P::Slack, {0}, {.2}, 15, 20); }), 6u + 16);
  EXPECT_EQ(same_until([](Flag& f) { f.turns(f.wind, P::Opacity, {1}, {0}, 15, 20); }), 6u + 16);  // a wind that dies down
  EXPECT_EQ(same_until([](Flag& f) { f.set(f.wind, P::Visible, {0}); }), 1u);
  // The scene gets longer: what there is stays.
  const auto longer = names(Flag(kStart, 64, 50));
  EXPECT_EQ(longer.size(), 57u); EXPECT_EQ(shared(plain, longer), plain.size());
  // What the whole run is made of.
  EXPECT_EQ(same_until([](Flag& f) { f.part().fabric->bend_warp *= 1.01; }), 0u);
  EXPECT_EQ(same_until([](Flag& f) { f.run().solver.AsClothSolver()->calm = .1; }), 0u);
  EXPECT_EQ(same_until([](Flag& f) { f.set(f.wind, P::Velocity, {6, 1.01, 0}); }), 1u);
  EXPECT_EQ(same_until([](Flag& f) { f.run().gravity = std::make_unique<S::Vec3>(0, 0, -1.6); }), 1u);
}

TEST(Bakes, WhatDoesNotActOnAClothCostsNothing) {
  const auto plain = names(Flag(kStart));
  const auto whole = [&](const std::function<void(Flag&)>& change) { return names_with(change) == plain; };
  EXPECT_TRUE(whole([](Flag& f) { f.set(f.cloth, P::FillColor, {1, 0, 0}); }));
  EXPECT_TRUE(whole([](Flag& f) { f.base(f.group(), P::Translation, constant({5, 5, 5})); }));
  // The flag and its pole stand elsewhere, in a wind that is the same everywhere.
  const auto elsewhere = [](Flag& f) { f.set(f.pole, P::Translation, {30.1, 7, .3}), f.set(f.cloth, P::Translation, {30.1, 7, .3}); };
  EXPECT_TRUE(whole(elsewhere));
  const auto gusty = [](Flag& f) { f.set(f.wind, P::Gusts, {.5}); };
  const auto in_gusts = names_with(gusty);
  EXPECT_EQ(shared(plain, in_gusts), 1u);
  EXPECT_EQ(shared(in_gusts, names_with([&](Flag& f) { gusty(f), elsewhere(f); })), 1u);  // there blow other gusts
}

// What it touches: a box, its corners given once for each side, or a sheet, which is open.
template <class F>
std::uint32_t body(F& f, bool open, bool inside_out = false, double x = 0, std::uint32_t under = 0) {
  std::vector<double> at;
  std::vector<std::uint32_t> faces;
  for (int axis = 0; axis < (open ? 1 : 3); ++axis)
    for (int side = 0; side < (open ? 1 : 2); ++side) {
      const std::uint32_t first = std::uint32_t(at.size() / 3);
      for (int k = 0; k < 4; ++k) {
        double p[3];
        p[axis] = side ? .5 : -.5, p[(axis + 1) % 3] = k & 1 ? .5 : -.5, p[(axis + 2) % 3] = k & 2 ? .5 : -.5;
        at.insert(at.end(), p, p + 3);
      }
      const bool out = (side == 1) != inside_out;
      for (const std::uint32_t k : out ? std::array{0u, 1u, 3u, 0u, 3u, 2u} : std::array{0u, 3u, 1u, 0u, 2u, 3u}) faces.push_back(first + k);
    }
  flatbuffers::FlatBufferBuilder fbb;
  S::MeshResourceT m;
  m.data = std::make_unique<S::ResourceRef>(f.ref(palladion::eval::test::finish(fbb, S::CreateMeshDataDirect(fbb, &at, nullptr, nullptr, &faces))));
  S::SurfaceT s;
  s.source.Set(std::move(m));
  S::NodeKindUnion k;
  k.Set(std::move(s));
  const std::uint32_t node = f.add(std::move(k), under, "Box");
  f.base(node, P::Translation, constant({x, 0, 0}));
  S::BakeBodyT q;
  q.node = node;
  f.run().reads.push_back(std::make_unique<S::BakeReadT>()), f.run().reads.back()->to = 0, f.run().reads.back()->what.Set(std::move(q));
  return node;
}

TEST(Bakes, WhatItTouchesActsOnItAsItMovesAndByItsShapeAlone) {
  const auto plain = names_with([](Flag& f) { body(f, false); });
  EXPECT_EQ(plain, names_with([](Flag& f) { body(f, false, true); }));  // which way its triangles turn is found out
  EXPECT_EQ(shared(plain, names_with([](Flag& f) { body(f, true); })), 0u);
  EXPECT_EQ(shared(plain, names_with([](Flag& f) { body(f, false, false, .1); })), 0u);
  EXPECT_EQ(shared(plain, names_with([](Flag& f) { const std::uint32_t b = body(f, false); f.turns(b, P::Translation, {0, 0, 0}, {0, 0, 1}, 15, 20); })), 6u + 16);
  EXPECT_EQ(plain, names_with([](Flag& f) { f.set(body(f, false), P::Visible, {0}); }));
  // All of it stands elsewhere.
  EXPECT_EQ(plain, names_with([](Flag& f) { f.set(body(f, false), P::Translation, {8, 4, 2}), f.set(f.pole, P::Translation, {7, 4, 4}), f.set(f.cloth, P::Translation, {7, 4, 4}); }));
  const auto refused_with = [](const std::function<void(Flag&)>& change) { Flag f(kStart); change(f); return refused(f); };
  EXPECT_NE(refused_with([](Flag& f) { f.set(body(f, false), P::Translation, {-.4, 0, 2.2}); }).find("% of it inside Box"), std::string::npos);
  EXPECT_NE(refused_with([](Flag& f) { f.set(body(f, false), P::Scale, {0, 0, 0}); }).find("has no size when it begins"), std::string::npos);
  EXPECT_NE(refused_with([](Flag& f) { body(f, false), f.run().reads[2]->what.AsBakeBody()->node = f.pole; }).find("which is no surface"), std::string::npos);
  EXPECT_NE(refused_with([](Flag& f) { body(f, false), f.run().reads[2]->what.AsBakeBody()->node = f.cloth; }).find("which goes where the run itself goes"), std::string::npos);
}

// A copy that is mirrored has its inside where the others have theirs.
TEST(Bakes, AMirroredCopyIsNotInsideOut) {
  const auto begins_in = [](float side) {
    Flag f(kStart);
    S::TableT t;
    t.rows = 2;
    for (const auto& [name, kind, at] : {std::tuple{"place", S::ColumnKind::Place, std::vector<float>{8, 0, 0, -.5f, 0, 2.2f}}, std::tuple{"size", S::ColumnKind::Number, std::vector<float>{1, 1, 1, side, 1, 1}}}) {
      auto c = std::make_unique<S::ColumnT>();
      c->name = name, c->kind = kind, c->width = 3, c->source = S::ColumnSource::Constant, c->data = std::make_unique<S::ResourceRef>(f.ref(palladion::eval::test::column_data(at)));
      t.columns.push_back(std::move(c));
    }
    S::NodeKindUnion k;
    k.Set(std::move(t));
    S::CopiesT c;
    c.table = f.add(std::move(k), 0, "Table"), c.place = 0, c.size = 1;
    k = {};
    k.Set(std::move(c));
    body(f, false, false, 0, f.add(std::move(k), 0, "Copies"));
    return refused(f);
  };
  for (const float side : {1.f, -1.f}) EXPECT_NE(begins_in(side).find("% of it inside Box"), std::string::npos) << begins_in(side);
}

// Surfaces whose points move by themselves: a formula, z = x + the time where it is told to, and a mesh by its samples.
void touch(Flag& f, std::uint32_t node) {
  f.base(node, P::Translation, constant({0, 0, 0}));
  S::BakeBodyT q;
  q.node = node;
  f.run().reads.push_back(std::make_unique<S::BakeReadT>()), f.run().reads.back()->to = 0, f.run().reads.back()->what.Set(std::move(q));
}
std::uint32_t hill(Flag& f, bool rises) {
  const auto u = f.b.param(0), v = f.b.param(1);
  const std::uint32_t node = f.surface(0, u, v, rises ? u + f.b.time() * f.b.constant(.1) : u);
  touch(f, node);
  return node;
}
// Four points of a sheet, a sample every other frame, that go up by .1 a sample from the third on.
std::uint32_t sheet(Flag& f, std::uint32_t many, std::uint32_t still = 2) {
  S::SampledMeshT m;
  flatbuffers::FlatBufferBuilder fbb;
  const std::vector<std::uint32_t> faces{0, 1, 2, 1, 3, 2};
  m.mesh = std::make_unique<S::ResourceRef>(f.ref(palladion::eval::test::finish(fbb, S::CreateShapeMeshDirect(fbb, 4, &faces))));
  m.sample_step = 2 * f.frame, m.between = S::ShapeBetween::Mixed;
  for (std::uint32_t k = 0; k < many; ++k) {
    ir::ShapeHead h{};
    std::memcpy(h.magic, ir::kShapeMagic, sizeof h.magic);
    const float z = .1f * float(k > still ? k - still : 0);
    h.points = 4, h.places = ir::PlaceForm::Floats, h.places_at = 256, h.bytes = 256 + 48, h.high[0] = h.high[1] = 1, h.low[2] = h.high[2] = z;
    std::vector<std::uint8_t> bytes(h.bytes);
    const float at[12] = {0, 0, z, 1, 0, z, 0, 1, z, 1, 1, z};
    std::memcpy(bytes.data(), &h, sizeof h), std::memcpy(bytes.data() + 256, at, sizeof at);
    const sim::Digest digest = starts().store.put(bytes);
    std::uint32_t blob = 0;
    const auto id = [](const auto& b) { sim::Digest d{}; std::ranges::copy(*b->digest->bytes(), d.begin()); return d; };
    while (blob < f.pkg->blobs.size() && id(f.pkg->blobs[blob]) != digest) ++blob;
    if (blob == f.pkg->blobs.size()) {
      auto b = std::make_unique<S::BlobT>();
      b->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const std::uint8_t, 32>(digest));
      b->size = bytes.size(), b->role = "shape";
      f.pkg->blobs.push_back(std::move(b));
    }
    S::ShapeSampleT s;
    s.points = blob, s.low = std::make_unique<S::Vec3>(0, 0, z), s.high = std::make_unique<S::Vec3>(1, 1, z);
    m.samples.push_back(std::make_unique<S::ShapeSampleT>(s));
  }
  // The package's table is in the order of its digests.
  std::vector<std::uint32_t> order(f.pkg->blobs.size()), place(order.size());
  std::iota(order.begin(), order.end(), 0u);
  std::ranges::sort(order, {}, [&](std::uint32_t i) { return std::vector(f.pkg->blobs[i]->digest->bytes()->begin(), f.pkg->blobs[i]->digest->bytes()->end()); });
  std::vector<std::unique_ptr<S::BlobT>> sorted;
  for (std::uint32_t k = 0; k < order.size(); ++k) place[order[k]] = k, sorted.push_back(std::move(f.pkg->blobs[order[k]]));
  f.pkg->blobs = std::move(sorted);
  for (auto& s : m.samples) s->points = place[s->points];
  for (auto& s : f.shape().samples) s->points = place[s->points];
  S::SurfaceT s;
  s.source.Set(std::move(m));
  S::NodeKindUnion k;
  k.Set(std::move(s));
  const std::uint32_t node = f.add(std::move(k), 0, "Sheet");
  f.along_time(node), touch(f, node);
  return node;
}

TEST(Bakes, WhatBendsActsOnItByWhereItsPointsAre) {
  const auto still = names_with([](Flag& f) { hill(f, false); }), rises = names_with([](Flag& f) { hill(f, true); });
  EXPECT_EQ(rises, names_with([](Flag& f) { hill(f, true); }));
  EXPECT_EQ(shared(still, rises), 0u);  // one of them has points that may move
  // Samples: 2 frames each, the last holds. What only a later one says leaves the steps before it.
  const auto plain = names_with([](Flag& f) { sheet(f, 8); });
  EXPECT_EQ(plain.size(), 37u);
  EXPECT_EQ(shared(plain, names_with([](Flag& f) { sheet(f, 9); })), 6u + 15);
  EXPECT_EQ(shared(plain, names_with([](Flag& f) { sheet(f, 8, 3); })), 6u + 5);
  EXPECT_EQ(plain, names_with([](Flag& f) { f.set(sheet(f, 8), P::Visible, {0}); }));
  // One that another run gives.
  Flag f(kStart);
  const std::uint32_t node = sheet(f, 1);
  S::BakeT other(f.run());
  other.reads.pop_back(), other.gives = {node}, other.step = 2 * f.frame;
  f.pkg->composition->nodes[node]->kind.AsSurface()->source.AsSampledMesh()->between = S::ShapeBetween::Carried;
  S::NodeKindUnion k;
  k.Set(std::move(other));
  f.add(std::move(k), 0, "Other");
  EXPECT_NE(refused(f).find("which is worked out itself"), std::string::npos) << refused(f);
}

TEST(Bakes, WhereWhatBendsIsIsReadAsTheSceneHasIt) {
  for (const bool samples : {false, true}) {
    Flag f(kStart);
    if (samples) sheet(f, 8, 0);
    else hill(f, true);
    const Built b = packed(f);
    ir::Diagnostics d;
    const auto evaluator = palladion::eval::SceneEvaluator::create(*b.container, d);
    const auto blobs = j::blobs_at(starts().at);
    std::vector<j::detail::BakeRun> runs;
    ASSERT_TRUE(evaluator && j::detail::bake_runs(*b.container->package(), *b.container, *evaluator, *blobs, d, runs)) << messages(d);
    // Moment 6 + k is frame k of 30 a second. In the flag's space, which stands at (-1, 0, 2).
    for (const std::uint32_t k : {1u, 4u, 9u}) {
      const auto bends = sim::cloth_bends(*runs[0].plan, 6 + k);
      ASSERT_EQ(bends.size(), 1u);
      const auto& [begins, ends] = bends[0];
      const float t0 = float(k - 1) / 30, t1 = float(k) / 30, rate = samples ? 1.5f : .1f;
      for (const auto& [at, t] : {std::pair{&begins, t0}, std::pair{&ends, t1}}) {
        ASSERT_EQ(at->at.size(), samples ? 4u : 64u);
        for (std::size_t v = 0; v < at->at.size(); ++v) {
          const float x = at->at[v][0] - 1, z = at->at[v][2] + 2;
          EXPECT_NEAR(z, (samples ? 0 : x) + rate * t, 1e-5) << k << " " << v;
          EXPECT_NEAR(at->speed[v][2], rate, 1e-3) << k << " " << v;
          EXPECT_NEAR(at->speed[v][0], 0, 1e-3);
        }
      }
    }
  }
}

TEST(Bakes, WhatLiesInAShipFeelsAsMuchOfItsWayAsItIsTold) {
  const auto ship = [](double carry, bool sails) {
    return names_with([=](Flag& f) {
      f.pkg->composition->nodes[f.cloth]->parent = std::int32_t(f.pole);  // which is the ship
      f.set(f.pole, P::Translation, {0, 0, 0});
      f.run().carry = carry;
      if (sails) f.turns(f.pole, P::Translation, {0, 0, 0}, {4, 0, 0}, 10, 20);
    });
  };
  EXPECT_EQ(ship(0, false), ship(0, true));  // it may be moved without a new run
  EXPECT_EQ(shared(ship(1, false), ship(1, true)), 6u + 11);
  EXPECT_EQ(shared(ship(.5, false), ship(.5, true)), 6u + 11);
  EXPECT_EQ(shared(ship(.5, true), ship(1, true)), 6u + 11);
  EXPECT_EQ(ship(0, false), ship(1, false));
}

// What a run gives stands in the package in the order of its moments, whatever else the table of blobs holds, and all that names
// a blob by its place in the table still names the same one.
TEST(Bakes, TheBuildPutsInWhatTheStoreHasAndEveryBlobKeepsItsReaders) {
  Folder f;
  Flag flag(f.put(200), 64);
  std::vector<sim::Digest> sound;
  for (int k = 0; k < 6; ++k) sound.push_back(f.put(std::uint8_t(220 + k)));
  std::ranges::sort(sound);
  const sim::Digest begins = f.put(200);
  std::erase_if(sound, [&](const sim::Digest& d) { return d < begins; });  // the script's table is in order too
  ASSERT_GE(sound.size(), 2u);
  for (std::size_t k = 0; k < sound.size(); ++k) {
    auto b = std::make_unique<S::BlobT>();
    b->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const std::uint8_t, 32>(sound[k]));
    b->size = 64, b->role = "narration";
    flag.pkg->blobs.push_back(std::move(b));
    auto c = std::make_unique<S::NarrationClipT>();
    c->blob = std::uint32_t(flag.pkg->blobs.size() - 1), c->duration = 5 * flag.frame, c->key = "voice" + std::to_string(k);
    c->interval = flag.fixed(5 * flag.frame);
    flag.pkg->composition->narrations.push_back(std::move(c));
  }
  std::vector<std::uint32_t> said;
  for (const auto& c : flag.pkg->composition->narrations) said.push_back(c->interval);
  const std::uint32_t whole = flag.t().root;
  flag.t().root = flag.par({whole, flag.seq(said)});

  const Built none = packed(flag, f.at);
  ASSERT_EQ(none.states.size(), 1u);
  EXPECT_EQ(none.states[0].done, 0u); EXPECT_EQ(none.states[0].of, 31u); EXPECT_EQ(none.states[0].called, "Cloth");
  EXPECT_EQ(none.bake(flag).steps(), 30u); EXPECT_EQ(none.bake(flag).done(), 0u);
  EXPECT_EQ(none.shape(flag).samples()->size(), 1u);
  const auto all = names(none);
  EXPECT_EQ(std::vector(none.bake(flag).run()->bytes()->begin(), none.bake(flag).run()->bytes()->end()), std::vector(all[0].bytes.begin(), all[0].bytes.end()));

  // Seven moments of the settling and the first 20 samples; two of them are one blob.
  std::vector<sim::Digest> drawn;
  {
    sim::List list(f.at, all[0]);
    for (std::uint32_t n = 0; n < 26; ++n) {
      sim::Entry e;
      e.moment = n, e.name = all[n], e.machine = "here";
      if (n >= 6) {
        drawn.push_back(f.put(std::uint8_t(n == 13 ? 12 : n), 64));
        e.samples.push_back({drawn.back(), 64, {float(n), 0, 0}, {float(n) + 1, 1, 1}, {2, 2, 2}});
      }
      list.add(e);
    }
  }
  const Built some = packed(flag, f.at);
  EXPECT_EQ(some.bake(flag).done(), 20u); EXPECT_EQ(some.states[0].done, 20u);
  ASSERT_EQ(some.shape(flag).samples()->size(), 20u);
  for (std::uint32_t k = 0; k < 20; ++k) {
    EXPECT_EQ(some.blob(some.shape(flag).samples()->Get(k)->points()), drawn[k]) << k;
    EXPECT_EQ(some.shape(flag).samples()->Get(k)->low()->x(), float(k + 6));
  }
  for (std::uint32_t k = 0; k < sound.size(); ++k) EXPECT_EQ(some.blob(some.container->package()->composition()->narrations()->Get(k)->blob()), sound[k]) << k;
  for (std::uint32_t k = 1; k < some.container->package()->blobs()->size(); ++k) EXPECT_LT(some.blob(k - 1), some.blob(k));
  EXPECT_EQ(names(some), all);  // so the next build finds it again
  EXPECT_EQ(packed(flag, f.at).file, some.file);

  // A film that got shorter shows the part of the run that it has room for.
  Flag shorter(f.put(200), 64, 10);
  const Built less = packed(shorter, f.at);
  EXPECT_EQ(less.bake(shorter).done(), 11u); EXPECT_EQ(less.bake(shorter).steps(), 10u);
}

TEST(Bakes, InALayerThatGoesSlowlyItMovesSlowly) {
  const auto slowed = [](double by) {
    return [by](Flag& f) {
      auto e = std::make_unique<S::ExprRefT>();
      e->outputs = {(f.b.time() * f.b.constant(by)).id};
      f.pkg->composition->nodes[f.cloth]->own_time = std::move(e);
    };
  };
  const auto plain = names(Flag(kStart)), half = names_with(slowed(.5));
  EXPECT_EQ(half.size(), 22u);  // 6 steps to settle, and of its own time half as many as the scene has
  EXPECT_EQ(shared(plain, half), half.size());  // it is worked out as ever, and played slowly
  EXPECT_EQ(names_with(slowed(1)), plain);
}

// A surface by a formula beside the flag, there from the start: x, y and z of u, v and the time.
std::vector<ir::Hash> beside(const std::function<std::array<E, 3>(Flag&, E, E, E)>& points, const std::function<void(Flag&, std::uint32_t)>& more = {}) {
  return names_with([&](Flag& f) {
    f.run().settle = 0;
    const auto [x, y, z] = points(f, f.b.param(0), f.b.param(1), f.b.time());
    const std::uint32_t node = f.surface(0, x, y, z);
    touch(f, node);
    if (more) more(f, node);
  });
}

TEST(Bakes, WhichNumbersOfAFormulaAreItsPlaceIsInTheNameAndItsColourIsNot) {
  // The same sums, the same place at the start; what is its height afterwards differs.
  const auto one = beside([](Flag&, E u, E v, E t) { return std::array{u + t * t, v, t}; }), two = beside([](Flag&, E u, E v, E t) { return std::array{u + t * t, v, t * t}; });
  EXPECT_LE(shared(one, two), 1u);
  const auto coloured = [&](double by) {
    return beside([](Flag&, E u, E v, E t) { return std::array{u + t * t, v, t}; }, [by](Flag& f, std::uint32_t node) {
      auto c = std::make_unique<S::ColorByT>();
      c->value = S::SurfaceValue::Formula, c->formula = (f.b.param(0) * f.b.constant(by) + f.b.time()).id, c->low = 0, c->high = 1;
      c->palette = {S::PaletteStop(0, S::Vec3(0, 0, 0)), S::PaletteStop(1, S::Vec3(1, 1, 1))};
      f.pkg->composition->nodes[node]->kind.AsSurface()->color_by = std::move(c);
    });
  };
  EXPECT_EQ(coloured(1), one); EXPECT_EQ(coloured(2), one);
}

TEST(Bakes, InALayerThatGoesSlowlyWhatBendsIsThereAtTheLayersTime) {
  Flag f(kStart);
  const auto below = [&](std::uint32_t node, std::vector<double> at) { f.pkg->composition->nodes[node]->parent = std::int32_t(f.pole), f.set(node, P::Translation, std::move(at)); };
  below(f.cloth, {0, 0, 0}), below(hill(f, true), {1, 0, -2});
  auto e = std::make_unique<S::ExprRefT>();
  e->outputs = {(f.b.time() * f.b.constant(.5)).id};
  f.pkg->composition->nodes[f.pole]->own_time = std::move(e);
  const Built b = packed(f);
  EXPECT_TRUE(b.states.at(0).own_time);
  ir::Diagnostics d;
  const auto evaluator = palladion::eval::SceneEvaluator::create(*b.container, d);
  const auto blobs = j::blobs_at(starts().at);
  std::vector<j::detail::BakeRun> runs;
  ASSERT_TRUE(evaluator && j::detail::bake_runs(*b.container->package(), *b.container, *evaluator, *blobs, d, runs)) << messages(d);
  const auto ends = sim::cloth_bends(*runs[0].plan, 6 + 12)[0][1];
  for (std::size_t v = 0; v < ends.at.size(); ++v) {
    EXPECT_NEAR(ends.at[v][2] + 2, ends.at[v][0] - 1 + .1 * 12 / 30, 1e-5) << v;
    EXPECT_NEAR(ends.speed[v][2], .1, 1e-3) << v;
  }
}

TEST(Bakes, WhatIsBackAtEachEndOfAStepGoesAllTheSame) {
  const auto pole = [](double far) {
    return names_with([far](Flag& f) {
      f.run().settle = 0;
      f.pkg->composition->nodes[f.pole]->properties.clear();
      const E t = f.b.time(), z = f.b.constant(2) + f.b.constant(far) * sin(t * f.b.constant(2 * 3.14159265358979323846 * 30));
      f.base(f.pole, P::Translation, expr({f.b.constant(-1).id, f.b.constant(0).id, z.id}));
    });
  };
  EXPECT_LE(shared(pole(0), pole(.01)), 1u);
}

TEST(Bakes, ARunOfItsFirstMomentAloneCanBeSaid) {
  for (const bool samples : {false, true}) {
    Flag f(kStart);
    f.run().settle = 0;
    if (samples) sheet(f, 8);
    else hill(f, true);
    auto e = std::make_unique<S::ExprRefT>();
    e->outputs = {f.b.constant(0).id};
    f.pkg->composition->nodes[f.cloth]->own_time = std::move(e);
    EXPECT_EQ(names(packed(f)).size(), 1u);
  }
}

/// A read of the box of a node, its number `component`, for an expression of the package.
E box_of(Flag& f, std::uint32_t node, std::uint32_t component) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node, r->channel = S::ReadChannel::PointsBox, r->component = component;
  f.pkg->composition->reads.push_back(std::move(r));
  return f.b.read(std::uint32_t(f.pkg->composition->reads.size() - 1));
}

/// Has its left edge sewn to a surface: each of its points to the first of that surface's.
void led_by(Flag& f, std::uint32_t node) {
  std::vector<std::uint32_t> among(3 * f.nz, 0);
  std::vector<float> shares;
  for (std::uint32_t k = 0; k < f.nz; ++k) shares.insert(shares.end(), {1, 0, 0});
  flatbuffers::FlatBufferBuilder fbb;
  f.held().with = node;
  f.held().among = std::make_unique<S::ResourceRef>(f.ref(palladion::eval::test::finish(fbb, S::CreateRowListDirect(fbb, &among))));
  f.held().shares = std::make_unique<S::ResourceRef>(f.ref(palladion::eval::test::column_data(shares)));
}

TEST(Bakes, ItMayBeSewnToWhatItLiesIn) {
  Flag f(kStart);
  const std::uint32_t node = f.surface(0, f.b.param(0), f.b.param(1), f.b.time() * f.b.constant(.1) + f.b.constant(2));
  f.base(node, P::Translation, constant({3, 0, 0}));
  led_by(f, node), f.run().space = node;
  const Built b = packed(f);
  ir::Diagnostics d;
  const auto evaluator = palladion::eval::SceneEvaluator::create(*b.container, d);
  const auto blobs = j::blobs_at(starts().at);
  std::vector<j::detail::BakeRun> runs;
  ASSERT_TRUE(evaluator && j::detail::bake_runs(*b.container->package(), *b.container, *evaluator, *blobs, d, runs)) << messages(d);
  const auto bends = sim::cloth_bends(*runs[0].plan, 6 + 9);
  ASSERT_EQ(bends.size(), 1u);
  EXPECT_NEAR(bends[0][1].at.at(0)[0], 0, 1e-6);  // in the space itself, wherever that stands
  EXPECT_NEAR(bends[0][1].at.at(0)[2], 2 + .1 * 9 / 30, 1e-5);
}

TEST(Bakes, WhatGoesWithAFiguresBonesComesFromItsRestWithThem) {
  const auto box = [](double told, bool from_rest) {
    return names_with([&](Flag& f) {
      const std::uint32_t rig = palladion::eval::test::add_bent(f, f.b.constant(told)).first, hand = body(f, false);
      f.pkg->composition->nodes[rig]->kind.AsRig()->rest = 0;
      std::erase_if(f.pkg->composition->nodes[hand]->properties, [](const auto& p) { return p->id == P::Translation; });
      f.base(hand, P::Translation, expr({(palladion::eval::test::rig_number(f, rig, 1) * f.b.constant(.2)).id, f.b.constant(0).id, f.b.constant(0).id}));
      f.run().from_rest = from_rest;
    });
  };
  const auto stands = box(0, true), comes = box(1, true);
  EXPECT_GE(shared(stands, comes), 1u);  // they begin alike
  EXPECT_LT(shared(stands, comes), 6u);
  EXPECT_EQ(shared(box(0, false), box(1, false)), 0u);
}

TEST(Bakes, NothingThatActsOnItMayGoByWhereItsPointsAre) {
  {
    Flag f(kStart);
    const E z = box_of(f, f.cloth, 5);
    f.pkg->composition->nodes[f.wind]->properties.clear();
    f.base(f.wind, P::Velocity, expr({z.id, f.b.constant(0).id, f.b.constant(0).id})), f.base(f.wind, P::Gusts, constant({0}));
    const std::string said = refused(f);
    EXPECT_NE(said.find("is worked out from the Velocity of Wind"), std::string::npos) << said;
    EXPECT_NE(said.find("the two would wait for each other"), std::string::npos) << said;
  }
  {  // what its pole hangs on, by way of another thing
    Flag f(kStart);
    const std::uint32_t between = f.group();
    f.base(between, P::Translation, expr({box_of(f, f.cloth, 0).id, f.b.constant(0).id, f.b.constant(2).id}));
    f.held().with = between;
    EXPECT_NE(refused(f).find("is worked out from where Group"), std::string::npos) << refused(f);
  }
  const auto lies_on = [](Flag& f, std::uint32_t node) { led_by(f, node); };
  {  // the points that it is sewn to
    Flag f(kStart);
    lies_on(f, f.surface(0, f.b.param(0), f.b.param(1), box_of(f, f.cloth, 5)));
    EXPECT_NE(refused(f).find("is worked out from the shape of Surface"), std::string::npos) << refused(f);
  }
  for (const bool sewn : {false, true}) {  // and what a rig is told that bends what it is sewn to, or touches
    Flag f(kStart);
    const std::uint32_t mesh = palladion::eval::test::add_bent(f, box_of(f, f.cloth, 5)).second;
    sewn ? lies_on(f, mesh) : touch(f, mesh);
    EXPECT_NE(refused(f).find("is worked out from the shape of Mesh"), std::string::npos) << refused(f);
  }
  {  // whoever only goes by where it is hung, or is drawn by its box, is no matter
    Flag f(kStart);
    const std::uint32_t label = f.group();
    f.base(label, P::Translation, expr({box_of(f, f.cloth, 3).id, f.b.constant(0).id, f.b.constant(0).id}));
    EXPECT_EQ(refused(f), "");
  }
}

TEST(Bakes, WhatIsWorkedOutComesFromTheStoreAloneAndNotFromTheScript) {
  {
    Flag f(kStart);
    f.run().run = std::make_unique<S::Hash256>();
    EXPECT_NE(refused(f).find("has a simulation worked out"), std::string::npos);
  }
  Flag f(kStart);
  f.run().steps = 1, f.run().done = 2;
  f.shape().samples.push_back(std::make_unique<S::ShapeSampleT>(*f.shape().samples[0]));
  EXPECT_NE(refused(f).find("has a simulation worked out"), std::string::npos);
}

TEST(Bakes, SamplesThatAreDamagedAreNotTakenForWhatTheyAreCalled) {
  Flag f(kStart);
  const std::uint32_t node = sheet(f, 9);
  EXPECT_EQ(refused(f), "");
  sim::Digest id{};
  std::ranges::copy(*f.pkg->blobs[f.pkg->composition->nodes[node]->kind.AsSurface()->source.AsSampledMesh()->samples.back()->points]->digest->bytes(), id.begin());
  const fs::path path = starts().store.path(id);
  const auto change = [&] {  // the last byte, and again
    std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary);
    file.seekg(-1, std::ios::end);
    const char c = char(file.get() ^ 1);
    file.seekp(-1, std::ios::end), file.put(c);
  };
  change();
  const std::string said = refused(f);
  change();
  EXPECT_NE(said.find("not to its id"), std::string::npos) << said;
  EXPECT_EQ(refused(f), "");
}

// ---- Smoke ---------------------------------------------------------------------------------------------------------------

std::vector<ir::Hash> smoke_with(const std::function<void(Plume&)>& change) {
  Plume f(kNothing);
  change(f);
  return names(packed(f));
}

TEST(Smoke, ARunThatCannotBeIsRefusedByWhatIsWrongWithIt) {
  Plume good(kNothing);
  EXPECT_EQ(refused(good), "");
  const std::vector<std::pair<std::function<void(Plume&)>, std::string>> cases = {
      {[](Plume& f) { f.solver().cell = 0; }, "is of no smoke there is"},
      {[](Plume& f) { f.solver().cools = 1.5; }, "is of no smoke there is"},
      {[](Plume& f) { f.run().space = f.smoke; }, "smoke lies in the scene"},
      {[](Plume& f) { f.run().reads.pop_back(); }, "comes out of nothing"},
      {[](Plume& f) { f.out().node = f.wind; }, "as a vent"},
      {[](Plume& f) { f.out().of = {f.smoke}; }, "which is no surface"},
      {[](Plume& f) { f.mouth().size = std::make_unique<S::Vec3>(0, .1, 0); }, "has no size"},
      {[](Plume& f) { f.run().gives = {f.vent}; }, "which is no Gas"},
      {[](Plume& f) { f.gas().sample_step *= 2; }, "samples"},
      {[](Plume& f) { f.gas().samples.clear(); }, "is a Gas of no moment"},
      {[](Plume& f) { f.pkg->blobs[0]->role = "shape"; }, "another role than \"field\""},
      {[](Plume& f) { f.set(f.wind, P::Heat, {3}); }, "is a Vent's"},
      {[](Plume& f) { f.set(f.smoke, P::Scale, {2, 1, 1}); }, "is stretched, skewed or mirrored"},
  };
  for (const auto& [change, why] : cases) {
    Plume f(kNothing);
    change(f);
    const std::string said = refused(f);
    EXPECT_NE(said.find(why), std::string::npos) << why << "\n  said: " << said;
  }
}

TEST(Smoke, AStepsNameHangsOnAllThatActsOnTheStepAndOnWhatCameBefore) {
  const auto plain = smoke_with([](Plume&) {});
  ASSERT_EQ(plain.size(), 37u);
  const auto same_until = [&](const std::function<void(Plume&)>& change) { return shared(plain, smoke_with(change)); };
  EXPECT_EQ(same_until([](Plume& f) { f.turns(f.wind, P::Velocity, {2, 0, 0}, {0, 6, 0}, 15, 20); }), 6u + 16);
  EXPECT_EQ(same_until([](Plume& f) { f.turns(f.vent, P::Strength, {1}, {0}, 15, 20); }), 6u + 16);
  EXPECT_EQ(same_until([](Plume& f) { f.turns(f.vent, P::Heat, {70}, {0}, 15, 20); }), 6u + 16);
  EXPECT_EQ(same_until([](Plume& f) { f.turns(f.vent, P::Outward, {0}, {1}, 15, 20); }), 6u + 16);
  EXPECT_EQ(same_until([](Plume& f) { f.turns(f.smoke, P::Translation, {0, 0, 1}, {3, 0, 1}, 15, 20); }), 6u + 16);  // the mouth goes, and what is there stays
  EXPECT_EQ(same_until([](Plume& f) { f.solver().dark = 6; }), 0u);
  EXPECT_EQ(same_until([](Plume& f) { f.set(f.wind, P::Velocity, {3, 0, 0}); }), 1u);
  // How it is drawn costs nothing.
  EXPECT_EQ(plain, smoke_with([](Plume& f) { f.base(f.smoke, P::LightColor, constant({1, 0, 0})), f.base(f.smoke, P::Strength, constant({.3})); }));
}

TEST(Smoke, HowFaintItIsDrawnIsNoMatterToWhatComesOut) {
  const auto plain = smoke_with([](Plume&) {});
  EXPECT_EQ(plain, smoke_with([](Plume& f) { f.turns(f.smoke, P::Opacity, {1}, {0}, 5, 10); }));
  EXPECT_EQ(plain, smoke_with([](Plume& f) { f.set(f.smoke, P::Opacity, {0}); }));
  EXPECT_NE(plain, smoke_with([](Plume& f) { f.set(f.smoke, P::Visible, {0}); }));
}

TEST(Smoke, ItComesOutWithoutABreakFromAsLongBeforeItIsSeenAsItIsTold) {
  // Seen from frame 20 to 22, and coming out for 10 frames before: as one that is seen from frame 10 to 22, and no longer.
  const auto seen = [](std::int64_t from, double ahead, bool again = false) {
    return smoke_with([=](Plume& f) {
      f.run().settle = 0, f.out().ahead = ahead / 30;
      const E frame = f.b.time() * 30. + .5, one = f.b.constant(1), none = f.b.constant(0);
      const E late = again ? select(lt(frame, f.b.constant(26)), none, one) : none;
      const E on = select(lt(frame, f.b.constant(double(from))), none, select(lt(frame, f.b.constant(22)), one, late));
      f.base(f.vent, P::Visible, expr({on.id}));
    });
  };
  EXPECT_EQ(shared(seen(20, 10), seen(10, 0)), 31u);
  EXPECT_EQ(shared(seen(20, 10), seen(9, 0)), 9u);
  EXPECT_EQ(shared(seen(20, 10), seen(20, 10, true)), 26u);  // that it is seen a second time changes nothing before
}

TEST(Smoke, ItGoesRoundWhatItIsToldAndAFloorCostsNothing) {
  const auto plain = smoke_with([](Plume&) {});
  const auto with = [](double x, double z, std::vector<double> size) {
    return [=](Plume& f) { const std::uint32_t b = body(f, false); f.set(b, P::Translation, {x, 0, z}), f.base(b, P::Scale, constant(size)); };
  };
  const auto boxed = smoke_with(with(3, 0, {1, 1, 1}));
  EXPECT_NE(boxed[0], plain[0]); EXPECT_NE(boxed[0], smoke_with(with(3, .5, {1, 1, 1}))[0]);
  // A slab whose top is the ground, as wide as anybody likes: one that is wider is the same, and one further down isn't.
  const auto floor = smoke_with(with(0, -.5, {100, 100, 1}));
  EXPECT_EQ(floor, smoke_with(with(5, -.25, {3000, 3000, .5}))); EXPECT_NE(floor[0], plain[0]);
  EXPECT_NE(floor[0], smoke_with(with(0, -.75, {100, 100, 1}))[0]);
}

TEST(Smoke, TheBuildPutsInWhatTheStoreHas) {
  Folder f;
  Plume plume(f.put(200, 512));
  const Built none = packed(plume, f.at);
  ASSERT_EQ(none.states.size(), 1u);
  EXPECT_EQ(none.states[0].of, 31u); EXPECT_EQ(none.states[0].called, "Smoke"); EXPECT_EQ(none.gas(plume).samples()->size(), 1u);
  const auto all = names(none);
  {
    sim::List list(f.at, all[0]);
    for (std::uint32_t n = 0; n < 16; ++n) {
      sim::Entry e;
      e.moment = n, e.name = all[n], e.machine = "here";
      if (n == 6) e.samples.push_back({f.put(200, 512), 512, {}, {}, {}});  // nothing is there yet
      if (n > 6) e.samples.push_back({f.put(std::uint8_t(n)), 64, {-float(n), 0, 0}, {1, 1, float(n)}, {2, 2, 2}});
      list.add(e);
    }
  }
  const Built some = packed(plume, f.at);
  const S::GasOf& g = some.gas(plume);
  ASSERT_EQ(g.samples()->size(), 10u);
  EXPECT_EQ(g.samples()->Get(0)->low(), nullptr); EXPECT_EQ(g.samples()->Get(9)->high()->z(), 15);
  EXPECT_EQ(g.low()->x(), -15); EXPECT_EQ(g.high()->z(), 15);
  EXPECT_EQ(some.container->package()->blobs()->Get(g.samples()->Get(3)->bricks())->role()->str(), "field");
  EXPECT_EQ(names(some), all);
}

// ---- Liquids -------------------------------------------------------------------------------------------------------------

std::vector<std::uint8_t> skin_file(std::uint32_t points, std::uint32_t triangles) {
  S::ShapeMeshT m;
  m.points = points, m.indices.assign(3 * triangles, 0), m.bare = true;
  flatbuffers::FlatBufferBuilder b;
  b.Finish(S::ShapeMesh::Pack(b, &m));
  return {b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize()};
}
const std::vector<std::uint8_t> kSkin = skin_file(3, 1);
const sim::Digest kDry = starts().put(202, 512), kDryFaces = starts().store.put(kSkin);
Poured poured() { return Poured(kDry, 512, kDryFaces, kSkin.size()); }
std::vector<ir::Hash> liquid_with(const std::function<void(Poured&)>& change = {}) {
  Poured f = poured();
  if (change) change(f);
  return names(packed(f));
}

TEST(Poured, ARunThatCannotBeIsRefusedByWhatIsWrongWithIt) {
  Poured good = poured();
  EXPECT_EQ(refused(good), "");
  const std::vector<std::pair<std::function<void(Poured&)>, std::string>> cases = {
      {[](Poured& f) { f.solver().cell = 0; }, "is of no liquid there is"},
      {[](Poured& f) { f.solver().tension = -1; }, "is of no liquid there is"},
      {[](Poured& f) { f.solver().fills.clear(); }, "is nowhere as it begins"},
      {[](Poured& f) { f.solver().fills[0]->of.clear(); }, "fills nothing"},
      {[](Poured& f) { f.solver().fills[0]->of = {f.water}; }, "holds something"},
      {[](Poured& f) { f.solver().fills[0]->level = 1.5; }, "no amount there is"},
      {[](Poured& f) { f.run().space = f.vessel; }, "a liquid lies in the scene"},
      {[](Poured& f) { f.run().gravity = std::make_unique<S::Vec3>(1, 0, -9.81); }, "a liquid falls along z"},
      {[](Poured& f) { f.shape().sample_step *= 2; }, "samples"},
      {[](Poured& f) { f.set(f.vessel, P::Scale, {0, 1, 1}); }, "has no size"},
  };
  for (const auto& [change, why] : cases) {
    Poured f = poured();
    change(f);
    const std::string said = refused(f);
    EXPECT_NE(said.find(why), std::string::npos) << why << "\n  said: " << said;
  }
}

TEST(Poured, AStepsNameHangsOnAllThatActsOnTheStepAndOnWhatCameBefore) {
  const auto plain = liquid_with();
  ASSERT_EQ(plain.size(), 37u);
  const auto same_until = [&](const std::function<void(Poured&)>& change) { return shared(plain, liquid_with(change)); };
  EXPECT_EQ(same_until([](Poured& f) { f.solver().fills[0]->level = .6; }), 0u);
  EXPECT_EQ(same_until([](Poured& f) { f.solver().fills[0]->level = 0, f.solver().fills[0]->litres = 500; }), 0u);
  EXPECT_EQ(same_until([](Poured& f) { f.solver().weight = 900; }), 0u);
  EXPECT_EQ(same_until([](Poured& f) { f.set(f.floor, P::Translation, {0, 0, -.6}); }), 0u);
  // How it is drawn costs nothing, nor that its vessel isn't seen.
  EXPECT_EQ(plain, liquid_with([](Poured& f) { f.set(f.water, P::BaseColor, {1, 0, 0}); }));
  // Two vessels that move by different ways are the same until they part.
  const auto tips = [](double to) { return liquid_with([=](Poured& f) { f.turns(f.vessel, P::Translation, {0, 0, 1}, {to, 0, 1}, 15, 20); }); };
  EXPECT_EQ(shared(tips(1), tips(2)), 6u + 16);
}

TEST(Poured, TheBuildPutsInWhatTheStoreHas) {
  Folder f;
  const sim::Digest dry = f.put(202, 512), skin = f.store.put(kSkin);
  Poured poured(dry, 512, skin, kSkin.size());
  const Built none = packed(poured, f.at);
  ASSERT_EQ(none.states.size(), 1u);
  EXPECT_EQ(none.states[0].of, 31u); EXPECT_EQ(none.states[0].called, "Liquid");
  const auto all = names(none);
  {
    sim::List list(f.at, all[0]);
    for (std::uint32_t n = 0; n < 16; ++n) {
      const auto faces = skin_file(3 + n, 1 + n);
      sim::Entry e;
      e.moment = n, e.name = all[n], e.machine = "here";
      e.samples.push_back({f.put(std::uint8_t(n)), 64, {0, 0, 0}, {1, 1, float(n)}, {2, 2, 2}});
      e.samples.push_back({f.store.put(faces), faces.size(), {}, {}, {}});
      list.add(e);
    }
  }
  const Built some = packed(poured, f.at);
  const S::ScenePackage& p = *some.container->package();
  const S::SampledMesh& s = *p.composition()->nodes()->Get(poured.water)->kind_as_Surface()->source_as_SampledMesh();
  ASSERT_EQ(s.samples()->size(), 10u);  // from the first that is seen on
  for (std::uint32_t k = 0; k < 10; ++k) {
    const S::ShapeSample& at = *s.samples()->Get(k);
    EXPECT_EQ(at.count(), 9 + k); EXPECT_EQ(at.triangles(), 7 + k); EXPECT_EQ(at.high()->z(), 6 + k); EXPECT_EQ(at.fastest()->x(), 2);
    EXPECT_EQ(p.blobs()->Get(at.points())->role()->str(), "shape"); EXPECT_EQ(p.blobs()->Get(at.mesh())->role()->str(), "faces");
  }
  EXPECT_EQ(names(some), all);
}

/// A part of a sea, 24 by 26 cells: what `Poured` fills is none of it, and goes through it.
struct Splashing : Poured {
  std::uint32_t top, thin, first;  // the field, the surface of what is thin, and the first of the trackers that say how it goes

  explicit Splashing(const sim::Digest& dry = kDry, const sim::Digest& skin = kDryFaces) : Poured(dry, 512, skin, kSkin.size(), 30, 0) {
    using palladion::eval::test::axis;
    using palladion::eval::test::column_data;
    top = grid({axis(24, .025, .05, S::Spread::Repeat), axis(26, .025, .05, S::Spread::Repeat)}, frame);
    grid_column(top, "top", 3);
    grid_samples(top, 1, {column_data(std::vector<float>(24 * 26 * 3))});
    along_time(top);
    for (int k = 0; k < 6; ++k) {
      S::NodeKindUnion t;
      t.Set(S::TrackerT{});
      const std::uint32_t at = add(std::move(t), 0, "Tracker");
      if (k == 0) first = at;
      base(at, P::Value, k == 5 ? expr({b.time().id, b.constant(0).id}) : constant({k == 4 ? 1. : .1 * k, 0}));
    }
    auto sea = std::make_unique<S::LiquidSeaT>();
    sea->high = .1, sea->wide = std::make_unique<S::Vec3>(1.2, 1.3, 1.2), sea->lots = {2}, sea->top = top;
    sea->waves = std::make_unique<S::ResourceRef>(ref(column_data(std::vector<float>{1, 0, 3, 1, .05f, 0, 0, 2, 4, 1, 0, .02f})));
    for (std::uint32_t k = 0; k < 6; ++k) sea->of.push_back(first + k);
    solver().fills.clear(), solver().sea = std::move(sea);
    S::NodeKindUnion same;
    same.Set(S::SurfaceT(*pkg->composition->nodes[water]->kind.AsSurface()));
    thin = add(std::move(same), 0, "Liquid");
    along_time(thin);
    run().gives.push_back(top), run().gives.push_back(thin);
  }
};

TEST(Splashing, ARunThatCannotBeIsRefusedByWhatIsWrongWithIt) {
  Splashing good;
  EXPECT_EQ(refused(good), "");
  const std::vector<std::pair<std::function<void(Splashing&)>, std::string>> cases = {
      {[](Splashing& f) { f.run().gives.pop_back(); }, "gives not three things"},
      {[](Splashing& f) { f.solver().sea->top = f.water; }, "no field of two axes"},
      {[](Splashing& f) { f.grid_of(f.top).columns[0]->width = 2; }, "no field of two axes"},
      {[](Splashing& f) { f.solver().sea->depth = 0; }, "is a part of no sea there is"},
      {[](Splashing& f) { f.solver().sea->wide = nullptr; }, "is a part of no sea there is"},
      {[](Splashing& f) { f.solver().sea->of.pop_back(); }, "a Tracker for each number"},
      {[](Splashing& f) { f.solver().sea->of[1] = f.floor; }, "which has none"},
      {[](Splashing& f) { f.solver().sea->lots = {3}; }, "waves of its sea"},
      {[](Splashing& f) { f.solver().sea->lots.assign(13, 0), f.solver().sea->of.assign(30, f.first); }, "12 at most"},
      {[](Splashing& f) { f.run().settle = 3; }, "going for a while"},
  };
  for (const auto& [change, why] : cases) {
    Splashing f;
    change(f);
    const std::string said = refused(f);
    EXPECT_NE(said.find(why), std::string::npos) << why << "\n  said: " << said;
  }
}

TEST(Splashing, TheBuildPutsInHowHighItStands) {
  Folder f;
  const sim::Digest dry = f.put(202, 512), skin = f.store.put(kSkin), clear = f.put(203, 64);
  Splashing sea(dry, skin);
  const Built none = packed(sea, f.at);
  const auto all = names(none);
  ASSERT_EQ(all.size(), 31u);
  const auto high = [](std::uint32_t n) {
    std::vector<float> v(24 * 26 * 3);
    for (std::size_t k = 0; k < v.size(); ++k) v[k] = float(1000 * n + k);
    return v;
  };
  {
    sim::List list(f.at, all[0]);
    for (std::uint32_t n = 0; n < 5; ++n) {
      const auto top = palladion::eval::test::column_data(high(n));
      sim::Entry e;
      e.moment = n, e.name = all[n], e.machine = "here";
      e.samples.push_back({f.put(std::uint8_t(n)), 64, {0, 0, 0}, {1, 1, 1}, {2, 2, 2}});
      e.samples.push_back({skin, kSkin.size(), {}, {}, {}});
      e.samples.push_back({clear, 64, {0, 0, 0}, {1, 2, 1}, {2, 2, 2}});
      e.samples.push_back({skin, kSkin.size(), {}, {}, {}});
      e.samples.push_back({f.store.put(top), top.size(), {}, {}, {}});
      list.add(e);
    }
  }
  const Built some = packed(sea, f.at);
  const auto& nodes = *some.container->package()->composition()->nodes();
  EXPECT_EQ(nodes.Get(sea.water)->kind_as_Surface()->source_as_SampledMesh()->samples()->size(), 5u);
  const auto& thin = *nodes.Get(sea.thin)->kind_as_Surface()->source_as_SampledMesh()->samples();
  ASSERT_EQ(thin.size(), 5u);
  EXPECT_EQ(some.blob(thin.Get(3)->points()), clear);
  EXPECT_EQ(thin.Get(3)->high()->y(), 2);
  const auto& samples = *nodes.Get(sea.top)->kind_as_SampledField()->samples();
  ASSERT_EQ(samples.size(), 1u);
  EXPECT_EQ(samples.Get(0)->count(), 5u);
  const auto held = some.container->resource(samples.Get(0)->values()->Get(0)->index());
  const auto* v = flatbuffers::GetRoot<S::ColumnData>(held.data())->singles();
  ASSERT_EQ(v->size(), 5u * 24 * 26 * 3);
  EXPECT_EQ(v->Get(4 * 24 * 26 * 3 + 7), 4007.f);
  EXPECT_EQ(names(some), all);
}

// ---- Stiff bodies --------------------------------------------------------------------------------------------------------

std::vector<ir::Hash> stiff_names(const std::function<void(Blocks&)>& change = {}, std::int64_t until = 0) {
  Blocks f(2, 30, until);
  if (change) change(f);
  return names(packed(f));
}
TEST(Loose, ARunThatCannotBeIsRefusedByWhatIsWrongWithIt) {
  Blocks good;
  EXPECT_EQ(refused(good), "");
  const std::vector<std::pair<std::function<void(Blocks&)>, std::string>> cases = {
      {[](Blocks& f) { f.run().gives = {f.floor}; }, "which is no Table"},
      {[](Blocks& f) { f.pkg->composition->nodes[f.table]->kind.AsTable()->columns[0]->rate = 0xFFFFFFFFu; }, "not a place, a turn, a speed and a spin"},
      {[](Blocks& f) { f.thing(1).rows = {0}; }, "which another has too"},
      {[](Blocks& f) { f.thing(1).rows = {7}; }, "which its table hasn't"},
      {[](Blocks& f) { f.thing(0).of = {f.floor}; }, "which doesn't go where"},
      {[](Blocks& f) { f.thing(0).of = {}; }, "is made of nothing"},
      {[](Blocks& f) { f.thing(0).lead = 0xFFFFFFFFu; }, "has no place where it begins"},
      {[](Blocks& f) { f.thing(0).bounce = 2; }, "is of no stuff there is"},
      {[](Blocks& f) { f.on().node = f.blocks[0]; }, "which goes where the run itself goes"},
      {[](Blocks& f) { f.thing(2).sizes = std::make_unique<S::ResourceRef>(f.ref(palladion::eval::test::column_data(std::vector<float>{1, 0}))); }, "of which copy 1 has no size"},
      {[](Blocks& f) { f.hold(1, {0}), f.set(f.pin, P::Strength, {1}); }, "some are held longer than others"},
      {[](Blocks& f) { f.held().with = f.floor; }, "it goes with its lead"},
      {[](Blocks& f) { f.run().space = f.leads[0]; }, "does not lie in the run's space itself"},
      {[](Blocks& f) { f.set(f.leads[0], P::Scale, {1, 2, 1}); }, "stretched, skewed or mirrored by what it lies in"},
      {[](Blocks& f) { f.turns(f.leads[0], P::Translation, {0, 0, 1}, {0, 0, 2}, 10, 20); }, "is moved by hand at"},
      {[](Blocks& f) { f.turns(f.blocks[1], P::Scale, {1, 1, 1}, {2, 2, 2}, 10, 20); }, "keeps its size"},
      {[](Blocks& f) { f.turns(f.floor, P::Scale, {4, 4, .1}, {5, 5, .1}, 10, 20); }, "grows, shrinks or is stretched"},
      {[](Blocks& f) { f.turns(f.pin, P::Strength, {0}, {1}, 10, 12); }, "is taken hold of again"},
      {[](Blocks& f) { f.turns(f.leads[0], P::Translation, {0, 0, 1}, {0, 0, 2}, 0, 1); }, "is moved by hand at"},
      {[](Blocks& f) { f.turns(f.part(0), P::Angle, {0}, {1}, 10, 20); }, "which moves, turns or grows beside the rest of it at"},
      {[](Blocks& f) { f.turns(f.blocks[0], P::Skew, {0, 0, 0}, {1, 0, 0}, 10, 20); }, "which is skewed otherwise at"},
      {[](Blocks& f) { f.thing(1).of.push_back(f.surface(f.blocks[1], f.b.param(0), f.b.param(1), f.b.param(0) * f.b.time())); }, "which changes its shape at"},
      {[](Blocks& f) { E e = f.row(0, 2); f.base(f.floor, P::Angle, expr({e.id})); }, "goes by the rows of Loose"},
      {[](Blocks& f) { E e = f.read(f.blocks[0], S::ReadChannel::PointsBox, 2); f.base(f.floor, P::Angle, expr({e.id})); }, "goes by where Box"},
      {[](Blocks& f) { E e = f.row(0, 2); f.base(f.blocks[1], P::Visible, expr({e.id})); }, "is worked out from the Visible of Box"},
      {[](Blocks& f) { E e = f.row(0, 2); f.base(f.part(1), P::Angle, expr({e.id})); }, "is worked out from the Angle of Box"},
      {[](Blocks& f) { E e = f.read(f.blocks[0], S::ReadChannel::PointsBox, 2); f.base(f.leads[1], P::Angle, expr({e.id})); }, "is worked out from where Group"},
  };
  for (const auto& [change, why] : cases) {
    Blocks f;
    f.more({1, 2}, 1);
    change(f);
    const std::string said = refused(f);
    EXPECT_NE(said.find(why), std::string::npos) << why << "\n  said: " << said;
  }
}

TEST(Loose, AStepsNameHangsOnAllThatActsOnTheStepAndOnWhatCameBefore) {
  const auto plain = stiff_names();
  ASSERT_EQ(plain.size(), 55u);  // the start, 24 steps in which it is tried what rests, 30 of the scene
  EXPECT_EQ(plain, stiff_names());
  const auto same = [&](const std::function<void(Blocks&)>& change) { return shared(plain, stiff_names(change)); };
  EXPECT_EQ(same([](Blocks& f) { f.thing(1).density = 900; }), 0u);
  EXPECT_EQ(same([](Blocks& f) { f.set(f.leads[1], P::Translation, {.1, 0, .4}); }), 0u);
  EXPECT_EQ(same([](Blocks& f) { f.on().friction = .1; }), 0u);
  EXPECT_EQ(same([](Blocks& f) { f.turns(f.floor, P::Translation, {0, 0, -.05}, {0, 0, .3}, 10, 20); }), 24u + 11);
  EXPECT_EQ(same([](Blocks& f) { f.set(f.blocks[0], P::BaseColor, {1, 0, 0}); }), 55u) << "its colour is no matter";
  // A second block is held until some frame, and then falls.
  EXPECT_EQ(shared(plain, stiff_names({}, 10)), 1u);
  EXPECT_EQ(shared(stiff_names({}, 10), stiff_names({}, 20)), 24u + 11);
  const auto held = stiff_names({}, 10);
  EXPECT_EQ(held, stiff_names([](Blocks& f) { f.set(f.floor, P::Visible, {0}); }, 10)) << "what is hidden stands in the way too";
  EXPECT_EQ(shared(held, stiff_names([](Blocks& f) { f.turns(f.leads[1], P::Translation, {0, 0, .4}, {1, 0, .4}, 5, 10); }, 10)), 24u + 6) << "and moved by hand";
  EXPECT_EQ(shared(held, stiff_names([](Blocks& f) { f.thing(1).goes = std::make_unique<S::ResourceRef>(f.ref(palladion::eval::test::column_data(std::vector<float>{1, 0, 0, 0, 0, 0}))); }, 10)), 24u + 11) << "thrown as it is let go";
}

// What is held is where its lead is, so the way that it is led may go by where it is; and by where another is that is held as long.
TEST(Loose, WhatIsHeldMayBeMovedFromWhereItIs) {
  const auto moved = [](std::uint32_t by, bool both) {
    Blocks f(3, 30, 10);
    f.led(1), f.led(2);
    if (!both) f.held().points = nullptr, f.run().reads.pop_back(), f.hold(0, {1});
    const std::uint32_t way = f.frames(5);
    f.t().root = f.par({f.t().root, way});
    S::ProgressClipT to;
    to.value = std::make_unique<S::ExprRefT>();
    to.value->outputs = {(f.b.param(1) + f.b.param(0)).id, f.b.param(2).id, (f.b.param(3) + f.b.param(0) * f.read(f.blocks[by], S::ReadChannel::PointsBox, 2, P::Translation, true)).id};
    S::ClipContentUnion u;
    u.Set(std::move(to));
    f.clip(f.leads[1], P::Translation, way, std::move(u), S::ClipMode::Absolute);
    return refused(f);
  };
  EXPECT_EQ(moved(1, true), "");
  EXPECT_EQ(moved(2, true), "");
  EXPECT_NE(moved(2, false).find("is let go at"), std::string::npos) << moved(2, false);
  // Where the other was as the move began is enough, as long as it was held then.
  const auto after = [](std::int64_t other, std::int64_t from) {
    Blocks f(3, 30, 20);
    f.led(1), f.led(2);
    const std::uint32_t pin = f.pin;
    S::NodeKindUnion k;
    k.Set(S::PinT{});
    f.pin = f.add(std::move(k), 0, "Hold"), f.turns(f.pin, P::Strength, {1}, {0}, other, other);
    f.led(2), f.held().points = nullptr, f.run().reads.pop_back(), f.hold(0, {2});
    f.pin = pin, f.hold(0, {1});
    const std::uint32_t way = f.frames(5);
    f.t().root = f.par({f.t().root, f.seq({f.frames(from), way})});
    S::ProgressClipT to;
    to.value = std::make_unique<S::ExprRefT>();
    to.value->outputs = {f.b.param(1).id, f.b.param(2).id, (f.b.param(3) + f.b.param(0) * f.read(f.blocks[2], S::ReadChannel::PointsBox, 2, P::Translation, true)).id};
    S::ClipContentUnion u;
    u.Set(std::move(to));
    f.clip(f.leads[1], P::Translation, way, std::move(u), S::ClipMode::Absolute);
    return refused(f);
  };
  EXPECT_EQ(after(10, 5), "");
  EXPECT_NE(after(10, 12).find("is let go at"), std::string::npos) << after(10, 12);
}

// Steps are taken before any run is there.
TEST(Loose, WhatTakesStepsGoesByNoRun) {
  const auto said = [](const std::function<std::vector<std::uint32_t>(Blocks&)>& step, bool spring = false) {
    Blocks f;
    const std::uint32_t follower = f.group();
    f.base(follower, P::Translation, constant({0, 0, 0}));
    const auto to = step(f);
    if (spring) f.spring(follower, P::Translation, f.t().root, expr(to), 100, 20);
    else f.step(follower, P::Translation, f.t().root, to);
    return refused(f);
  };
  const auto high = [](Blocks& f) { return std::vector{f.b.constant(0).id, f.b.constant(0).id, f.read(f.blocks[0], S::ReadChannel::PointsBox, 2).id}; };
  const auto by_row = [](Blocks& f) { return std::vector{f.b.constant(0).id, f.b.constant(0).id, f.row(0, 2).id}; };
  EXPECT_NE(said(high).find("goes by where Box"), std::string::npos) << said(high);
  EXPECT_NE(said(high).find("it takes steps"), std::string::npos) << said(high);
  EXPECT_NE(said(by_row, true).find("goes by the rows of Loose"), std::string::npos) << said(by_row, true);
  EXPECT_EQ(said([](Blocks& f) { return std::vector{f.b.constant(0).id, f.b.constant(0).id, f.read(f.floor, S::ReadChannel::PointsBox, 2).id}; }), "");
}

// What bends is stiff pieces, each going its own way; how many and which is pieces_test's.
TEST(Loose, WhatTheyTouchMayBend) {
  const auto on = [](const std::function<E(Blocks&, E)>& high) {
    return [high](Blocks& f) {
      const E u = f.b.param(0), v = f.b.param(1);
      f.on().node = f.surface(0, f.b.constant(4) * u - f.b.constant(2), f.b.constant(4) * v - f.b.constant(2), high(f, u));
      f.base(f.on().node, P::Translation, constant({0, 0, 0}));
    };
  };
  const auto still = on([](Blocks& f, E u) { return f.b.constant(0) * u; });
  const auto rises = on([](Blocks& f, E u) { return f.b.constant(.1) * u * f.b.time(); });
  EXPECT_EQ(shared(stiff_names(still), stiff_names(rises)), 0u) << "a sheet of one piece, and one of several";
  EXPECT_EQ(stiff_names(rises), stiff_names(rises));
  const auto twice = on([](Blocks& f, E u) { return f.b.constant(.2) * u * f.b.time(); });
  EXPECT_LT(shared(stiff_names(rises), stiff_names(twice)), 27u) << "they begin alike";
  Blocks torn;
  on([](Blocks& f, E u) { return f.b.constant(20) * u * u * f.b.time(); })(torn);
  EXPECT_NE(refused(torn).find("which is stretched or bent at"), std::string::npos) << refused(torn);
  Blocks nothing;  // there is none of it when the run begins
  const E t = nothing.b.time();
  nothing.on().node = nothing.surface(0, t * nothing.b.param(0), t * nothing.b.param(1), nothing.b.constant(0));
  nothing.base(nothing.on().node, P::Translation, constant({0, 0, 0}));
  EXPECT_NE(refused(nothing).find("touches Surface, which has no size when it begins"), std::string::npos) << refused(nothing);
}

/// Copies of a block of .1 across that stand in the way, where a table has them: that, the Copies and the block.
struct Pegs { std::uint32_t rows, copies, peg; };
Pegs pegs(Blocks& f, std::vector<float> at, bool sway = false) {
  const std::uint32_t rows = f.rows(std::uint32_t(at.size() / 3));
  S::TableT& t = *f.pkg->composition->nodes[rows]->kind.AsTable();
  t.samples[0]->values[0] = f.ref(palladion::eval::test::column_data(at));
  if (sway) {
    std::vector<float> there = at;
    for (std::size_t k = 0; k < there.size(); k += 3) there[k] += .1f;
    auto next = std::make_unique<S::TableSamplesT>();
    for (std::size_t c = 0; c < 4; ++c) next->values.push_back(t.samples[0]->values[c]);
    next->values[0] = f.ref(palladion::eval::test::column_data(there));
    t.samples.push_back(std::move(next)), t.sample_step = 10 * f.frame;
  }
  S::CopiesT c;
  c.table = rows, c.place = 0;
  S::NodeKindUnion k;
  k.Set(std::move(c));
  const std::uint32_t copies = f.add(std::move(k), 0, "Copies"), peg = f.cube({0, 0, 0}, {.1, .1, .1});
  f.pkg->composition->nodes[peg]->parent = std::int32_t(copies);
  S::BakeBodyT q;
  q.node = peg;
  f.run().reads.push_back(std::make_unique<S::BakeReadT>()), f.run().reads.back()->what.Set(std::move(q));
  return {rows, copies, peg};
}

// Copies stand in the way each by itself, where their rows say.
TEST(Loose, WhatTheyTouchMayBeCopies) {
  const auto with = [&](std::vector<float> at, bool sway = false) { return stiff_names([&, at, sway](Blocks& f) { pegs(f, at, sway); }); };
  const auto plain = with({1, 0, .5, 1, 1, .5});
  EXPECT_EQ(plain, with({1, 0, .5, 1, 1, .5}));
  EXPECT_EQ(shared(plain, with({1, 0, .5, 1, 1.2f, .5})), 0u);
  EXPECT_EQ(shared(plain, stiff_names()), 0u);
  const auto sways = with({1, 0, .5, 1, 1, .5}, true);
  EXPECT_GE(shared(plain, sways), 1u) << "they begin at the same places";
  EXPECT_LT(shared(plain, sways), 30u);
  Blocks f;
  pegs(f, {0, 0, .1f, 1, 1, .5});
  ir::Diagnostics d;
  j::BuildOptions o;
  o.blob_root = starts().at;
  EXPECT_TRUE(j::build_package(f.wire(), d, o));
  EXPECT_NE(messages(d).find("reach into each other: Box at line"), std::string::npos) << "where a copy is, a block is: " << messages(d);
}

/// How many things the scene leads, or has away, in each step of a run of stiff bodies.
std::vector<std::uint32_t> led_in(Package& f) {
  const Built b = packed(f);
  ir::Diagnostics d;
  const auto evaluator = palladion::eval::SceneEvaluator::create(*b.container, d);
  std::vector<j::detail::BakeRun> runs;
  if (!evaluator || !j::detail::bake_runs(*b.container->package(), *b.container, *evaluator, *j::blobs_at(starts().at), d, runs)) throw std::runtime_error(messages(d));
  std::vector<std::uint32_t> out{0};
  for (std::uint32_t n = runs[0].plan->settle + 1; n <= runs[0].plan->moments(); ++n) {
    const std::vector<std::uint8_t> given = runs[0].plan->given(n);
    std::memcpy(&out.emplace_back(), given.data() + 12, 4);  // behind the gravity
  }
  return out;
}
// One that went elsewhere, was gone, and is back where it began is told so: nobody knows it from one that never moved.
TEST(Loose, ACopyThatComesBackIsThere) {
  Blocks f;
  const Pegs its = pegs(f, {1, 0, .5, 1, 1, .5});
  S::TableT& t = *f.pkg->composition->nodes[its.rows]->kind.AsTable();
  t.sample_step = 5 * f.frame;
  const auto sample = [&](float x, bool gone) {
    auto next = std::make_unique<S::TableSamplesT>();
    const std::vector<std::uint32_t> second{1};
    flatbuffers::FlatBufferBuilder fbb;
    if (gone) next->rows = std::make_unique<S::ResourceRef>(f.ref(palladion::eval::test::finish(fbb, S::CreateRowListDirect(fbb, &second))));
    const std::vector<float> places = gone ? std::vector<float>{1, 1, .5} : std::vector<float>{x, 0, .5, 1, 1, .5}, zero(gone ? 3 : 6, 0.f), whole = gone ? std::vector<float>{0, 0, 0, 1} : std::vector<float>{0, 0, 0, 1, 0, 0, 0, 1};
    for (const auto& v : {places, whole, zero, zero}) next->values.push_back(f.ref(palladion::eval::test::column_data(v)));
    t.samples.push_back(std::move(next));
  };
  sample(2, false), sample(0, true), sample(1, false), sample(1, false), sample(1, false);
  const std::vector<std::uint32_t> led = led_in(f);
  ASSERT_EQ(led.size(), 31u);
  EXPECT_EQ(led[3], 1u) << "it goes there";
  EXPECT_EQ(led[12], 1u) << "it is away";
  EXPECT_EQ(led[15], 1u) << "it is back";
  EXPECT_EQ(led[20], 0u) << "and stands";
}

// What decides where the copies in the way are may go by no run, whichever of their columns it is; how they look may.
TEST(Loose, WhereCopiesInTheWayAreGoesByNoRun) {
  const auto formula = [](Blocks& f, std::uint32_t rows, std::vector<E> of, S::ColumnKind kind) {
    auto x = std::make_unique<S::ColumnT>();
    x->name = "worked out", x->kind = kind, x->width = std::uint8_t(of.size()), x->source = S::ColumnSource::Formula, x->formula = std::make_unique<S::ExprRefT>();
    for (const E& e : of) x->formula->outputs.push_back(e.id);
    f.pkg->composition->nodes[rows]->kind.AsTable()->columns.push_back(std::move(x));
    return 4u;
  };
  const auto said = [](const std::function<void(Blocks&, const Pegs&)>& change) {
    Blocks f;
    change(f, pegs(f, {1, 0, .5, 1, 1, .5}));
    return refused(f);
  };
  const auto copies = [](Blocks& f, const Pegs& p) -> S::CopiesT& { return *f.pkg->composition->nodes[p.copies]->kind.AsCopies(); };
  EXPECT_EQ(said([](Blocks&, const Pegs&) {}), "");
  const std::string by_box = said([&](Blocks& f, const Pegs& p) { copies(f, p).place = formula(f, p.rows, {f.b.constant(1), f.b.constant(1), f.read(f.blocks[0], S::ReadChannel::PointsBox, 2)}, S::ColumnKind::Place); });
  EXPECT_NE(by_box.find("is worked out from where the copies of Copies"), std::string::npos) << by_box;
  EXPECT_NE(by_box.find("goes by where Box"), std::string::npos) << by_box;
  const std::string shown = said([&](Blocks& f, const Pegs& p) { copies(f, p).shown = formula(f, p.rows, {f.row(0, 2)}, S::ColumnKind::Number); });
  EXPECT_NE(shown.find("goes by the rows of Loose"), std::string::npos) << shown;
  const std::string clock = said([](Blocks& f, const Pegs& p) {
    std::erase_if(f.pkg->composition->nodes[p.rows]->properties, [](const auto& q) { return q->id == P::SampleTime; });
    f.base(p.rows, P::SampleTime, expr({f.row(0, 2).id}));
  });
  EXPECT_NE(clock.find("goes by the rows of Loose"), std::string::npos) << clock;
  const std::string own = said([&](Blocks& f, const Pegs& p) { copies(f, p).table = f.table; });
  EXPECT_NE(own.find("goes by the rows of Loose"), std::string::npos) << own;
  EXPECT_EQ(said([&](Blocks& f, const Pegs& p) {
              S::ColumnReadT r;
              r.table = p.rows, r.column = formula(f, p.rows, {f.row(0, 2)}, S::ColumnKind::Number);
              f.pkg->composition->column_reads.push_back(std::make_unique<S::ColumnReadT>(r));
              const std::uint32_t c = f.b.column(std::uint32_t(f.pkg->composition->column_reads.size() - 1)).id;
              f.base(p.peg, P::BaseColor, expr({c, c, c}));
            }),
            "");
}

// A bone holds the rows that its rig is told, by however many rigs.
TEST(Loose, WhatABoneLeadsGoesByWhatItsRigIsTold) {
  const auto said = [](bool rows, bool twice) {
    Blocks f;
    std::uint32_t rig = palladion::eval::test::add_bent(f, rows ? f.row(0, 2) : f.b.constant(.2)).first;
    if (twice) rig = palladion::eval::test::add_bent(f, palladion::eval::test::rig_number(f, rig, 1)).first;
    f.base(f.floor, P::Angle, expr({palladion::eval::test::rig_number(f, rig, 1).id}));
    return refused(f);
  };
  EXPECT_EQ(said(false, true), "");
  for (const bool twice : {false, true}) EXPECT_NE(said(true, twice).find("goes by the rows of Loose"), std::string::npos) << said(true, twice);
}

// Who holds together is part of what a run is; and a place is one of a thing's own space, as large as it is.
TEST(Loose, WhatHoldsTogetherIsPartOfTheRun) {
  constexpr std::uint32_t kSpace = 0xFFFFFFFF;
  const auto joint = [](std::function<std::array<std::uint32_t, 2>(Blocks&)> who, std::vector<float> at, float slack = 0, float knock = 0) {
    return [=](Blocks& f) {
      auto q = std::make_unique<S::StiffJointT>();
      const auto [a, b] = who(f);
      q->a = a, q->b = b, q->slack = slack, q->knock = knock, q->area = 1;
      q->places = std::make_unique<S::ResourceRef>(f.ref(palladion::eval::test::column_data(at)));
      f.run().solver.AsStiffSolver()->joints.push_back(std::move(q));
    };
  };
  const auto two = [](Blocks& f) { return std::array{f.blocks[0], f.blocks[1]}; };
  const auto space = [](Blocks& f) { return std::array{f.blocks[1], kSpace}; };
  const auto plain = stiff_names();
  const auto held = stiff_names(joint(two, {0, 0, .75f, 0, 0, -.75f}));
  EXPECT_EQ(held, stiff_names(joint(two, {0, 0, .75f, 0, 0, -.75f})));
  EXPECT_EQ(shared(plain, held), 0u);
  EXPECT_EQ(shared(held, stiff_names(joint(two, {0, 0, .75f, 0, 0, -.75f}, .1f))), 0u);
  EXPECT_EQ(shared(held, stiff_names(joint(two, {0, 0, .75f, 0, 0, -.75f}, 0, 2))), 0u);
  EXPECT_EQ(shared(held, stiff_names(joint(space, {0, 0, 0, 0, 0, 1}, .6f))), 0u);
  EXPECT_EQ(shared(held, stiff_names(joint([](Blocks& f) { return std::array{f.blocks[0], f.floor}; }, {0, 0, -.5f, 0, 0, .5f}))), 0u);
  const auto says = [](const std::function<void(Blocks&)>& change) {
    Blocks f;
    change(f);
    return refused(f);
  };
  EXPECT_NE(says(joint([](Blocks& f) { return std::array{f.floor, f.blocks[0]}; }, {0, 0, 0, 0, 0, 0})).find("which is none of its things"), std::string::npos);
  EXPECT_NE(says(joint([](Blocks& f) { return std::array{f.blocks[0], f.pin}; }, {0, 0, 0, 0, 0, 0})).find("nothing that they touch"), std::string::npos);
  EXPECT_NE(says(joint(space, {0, 0, 0, 0, 0, 0}, -1)).find("less than nothing"), std::string::npos);
  EXPECT_NE(says(joint(two, {0, 0, .75f, 0, 0, -.75f, 1})).find("are 7 numbers"), std::string::npos);
  EXPECT_NE(says([&](Blocks& f) {
              joint(two, {0, 0, .75f, 0, 0, -.75f})(f);
              flatbuffers::FlatBufferBuilder fbb;
              const std::vector<double> at(6, 0.);
              f.run().solver.AsStiffSolver()->joints[0]->places = std::make_unique<S::ResourceRef>(f.ref(palladion::eval::test::finish(fbb, S::CreateColumnDataDirect(fbb, nullptr, &at))));
            }).find("are 0 numbers"), std::string::npos);
  // Of copies one, by its row.
  const auto copy = [&](std::uint32_t row) {
    return [&, row](Blocks& f) {
      const std::uint32_t copies = f.more({1, 2}, 1).first;
      joint([&](Blocks&) { return std::array{copies, copies}; }, {0, 0, .5f, 0, 0, -.5f})(f);
      f.run().solver.AsStiffSolver()->joints[0]->a_row = 0, f.run().solver.AsStiffSolver()->joints[0]->b_row = row;
    };
  };
  EXPECT_EQ(says(copy(1)), "");
  EXPECT_EQ(shared(stiff_names(copy(1)), stiff_names([](Blocks& f) { f.more({1, 2}, 1); })), 0u);
  EXPECT_NE(says(copy(9)).find("copy 9"), std::string::npos);
  EXPECT_NE(says(copy(0)).find("holds"), std::string::npos);
}

// Its slack is metres, however large the scene's units are.
TEST(Loose, ARopeIsAsLongAsItSays) {
  const auto in = [](double metres, float slack) {
    return stiff_names([=](Blocks& f) {
      f.run().metres = metres;
      const double k = 1 / metres;
      f.set(f.floor, P::Translation, {0, 0, -.0625 * k}), f.set(f.floor, P::Scale, {4 * k, 4 * k, .125 * k});
      for (std::size_t i = 0; i < 2; ++i) f.set(f.leads[i], P::Translation, {0, 0, (.125 + .5 * double(i)) * k}), f.set(f.blocks[i], P::Scale, {.25 * k, .25 * k, .25 * k});
      auto q = std::make_unique<S::StiffJointT>();
      q->a = f.blocks[0], q->b = f.blocks[1], q->slack = slack;
      q->places = std::make_unique<S::ResourceRef>(f.ref(palladion::eval::test::column_data(std::vector<float>{0, 0, .5, 0, 0, -.5})));
      f.run().solver.AsStiffSolver()->joints.push_back(std::move(q));
    });
  };
  EXPECT_EQ(in(1, .5f), in(.5, .5f));
  EXPECT_EQ(shared(in(1, .5f), in(1, .25f)), 0u);
}

// Which way a break looks stays square to it as its thing is stretched, and has a length of 1.
TEST(Loose, ABreaksWayIsSquareToItOnWhatIsStretched) {
  const auto broken = [](bool stretched, std::array<double, 3> way) {
    return stiff_names([=](Blocks& f) {
      const std::array<double, 3> size{.5, .25, .25};
      std::vector<float> at{.5, 0, 0, 0, 0, -.5};
      if (!stretched) {  // the same thing, whose mesh is as large as it is
        std::vector<double> points;
        for (int k = 0; k < 8; ++k)
          for (std::size_t a = 0; a < 3; ++a) points.push_back((k >> a & 1 ? .5 : -.5) * size[a]);
        for (std::size_t a = 0; a < 3; ++a) at[a] *= float(size[a]);
        f.pkg->composition->nodes[f.blocks[0]]->kind.AsSurface()->source.AsMeshResource()->data =
            std::make_unique<S::ResourceRef>(f.ref(palladion::eval::test::mesh_data(points, {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5})));
      }
      f.set(f.blocks[0], P::Scale, stretched ? std::vector<double>{size[0], size[1], size[2]} : std::vector<double>{1, 1, 1});
      auto q = std::make_unique<S::StiffJointT>();
      q->a = f.blocks[0], q->b = f.blocks[1], q->way = std::make_unique<S::Vec3>(way[0], way[1], way[2]);
      q->places = std::make_unique<S::ResourceRef>(f.ref(palladion::eval::test::column_data(at)));
      f.run().solver.AsStiffSolver()->joints.push_back(std::move(q));
    });
  };
  const auto plain = broken(true, {1, 1, 0});
  EXPECT_EQ(plain, broken(false, {1, 2, 0}));
  EXPECT_EQ(plain, broken(true, {3, 3, 0}));
  EXPECT_EQ(shared(plain, broken(true, {0, 0, 0})), 0u);
}

// Of a thing in several bodies a joint holds to the one that is nearest, by its faces and not by its corners.
TEST(Loose, AJointHoldsToWhatIsNearest) {
  const auto held = [](bool named) {
    return stiff_names([=](Blocks& f) {
      const std::uint32_t both = f.group();
      std::vector<std::uint32_t> of;
      for (int k = 0; k < 2; ++k) {  // a large wedge with a slope through 0 0 2, and a small block a little beside that place
        of.push_back(f.cube(k ? std::array{0., 0., 2.75} : std::array{0., 0., 0.}, k ? std::array{.5, .5, .5} : std::array{1., 1., 1.}));
        f.pkg->composition->nodes[of.back()]->parent = std::int32_t(both);
        S::BakeBodyT q;
        q.node = of.back();
        f.run().reads.push_back(std::make_unique<S::BakeReadT>()), f.run().reads.back()->what.Set(std::move(q));
      }
      f.pkg->composition->nodes[of[0]]->kind.AsSurface()->source.AsMeshResource()->data =
          std::make_unique<S::ResourceRef>(f.ref(palladion::eval::test::mesh_data({-4, -4, 0, 4, -4, 0, 4, 4, 0, -4, 4, 0, -4, -4, 4, -4, 4, 4}, {0, 2, 1, 0, 3, 2, 0, 1, 4, 3, 5, 2, 1, 2, 5, 1, 5, 4, 0, 4, 5, 0, 5, 3})));
      auto q = std::make_unique<S::StiffJointT>();
      q->a = f.blocks[0], q->b = named ? of[0] : both;
      q->places = std::make_unique<S::ResourceRef>(f.ref(palladion::eval::test::column_data(std::vector<float>{0, 0, .5, 0, 0, 2.125})));
      f.run().solver.AsStiffSolver()->joints.push_back(std::move(q));
    });
  };
  EXPECT_EQ(held(false), held(true));
}

TEST(Loose, ItGoesInTheTimeOfTheLayerThatItLiesIn) {
  Blocks f(2, 30);
  f.run().gives.clear(), f.run().solver.AsStiffSolver()->things.clear(), f.run().reads.pop_back();
  const auto [copies, its] = f.more({1, 2}, 1);  // whose table lies elsewhere
  auto e = std::make_unique<S::ExprRefT>();
  e->outputs = {(f.b.time() * f.b.constant(.5)).id};
  f.pkg->composition->nodes[copies]->own_time = std::move(e);
  EXPECT_EQ(names(packed(f)).size(), 1u + 24 + 15);
}

// And so does what bends in there: at half the pace, twice as long, all is as it is in the scene itself.
TEST(Loose, WhatBendsInTheirLayerGoesInItsTime) {
  const auto in = [](double pace) {
    Blocks f(2, std::int64_t(15 / pace));
    f.run().gives.clear(), f.run().solver.AsStiffSolver()->things.clear(), f.run().reads.pop_back();
    const std::uint32_t layer = f.group();
    auto e = std::make_unique<S::ExprRefT>();
    e->outputs = {(f.b.time() * f.b.constant(pace)).id};
    f.pkg->composition->nodes[layer]->own_time = std::move(e);
    const std::uint32_t copies = f.more({1, 2}, 1).first;
    f.pkg->composition->nodes[copies]->parent = std::int32_t(layer), f.run().space = layer;
    const E u = f.b.param(0), v = f.b.param(1);
    f.on().node = f.surface(layer, f.b.constant(4) * u - f.b.constant(2), f.b.constant(4) * v - f.b.constant(2), f.b.constant(.1) * u * f.b.time());
    f.base(f.on().node, P::Translation, constant({0, 0, 0}));
    return names(packed(f));
  };
  const auto whole = in(1);
  EXPECT_EQ(whole.size(), 1u + 24 + 15);
  EXPECT_EQ(in(.5), whole);
}

TEST(Loose, ARunOfItsFirstMomentAloneAndOfThingsThatAreWeighed) {
  Blocks f(2, 30);
  f.run().steps = 0, f.t().root = f.frames(1);
  EXPECT_NO_THROW(names(packed(f)));
  Blocks g(2, 30);
  g.thing(0).masses = std::make_unique<S::ResourceRef>(g.ref(palladion::eval::test::column_data(std::vector<float>{2})));  // and the second, of the same shape, by its stuff
  EXPECT_EQ(refused(g), "");
}

TEST(Loose, WhatReachesIntoAnotherIsSaidByName) {
  Blocks f;
  f.set(f.leads[1], P::Translation, {.05, 0, .29});
  ir::Diagnostics d;
  j::BuildOptions o;
  o.blob_root = starts().at;
  EXPECT_TRUE(j::build_package(f.wire(), d, o));
  EXPECT_NE(messages(d).find("reach into each other: Box at line"), std::string::npos) << messages(d);
  EXPECT_NE(messages(d).find("by 10 mm"), std::string::npos) << messages(d);
}

TEST(Loose, TheBuildPutsInWhereTheyAre) {
  Folder f;
  Blocks blocks(3, 100);
  // What a shader is told of how one of them went (package.fbs Followed): the wake of what is thrown into a sea.
  S::NodeKindUnion follows;
  follows.Set(S::TrackerT{});
  const std::uint32_t goes = blocks.add(std::move(follows), 0, "Tracker");
  blocks.base(goes, S::PropertyId::Value, expr({blocks.read(blocks.blocks[1], S::ReadChannel::World, 12).id, blocks.b.constant(0).id}));
  const std::uint32_t went = blocks.grid({axis(1, 0, 1. / 120), axis(1)});
  {
    std::vector<float> one(1);
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    fbb.Finish(S::CreateColumnDataDirect(fbb, &one));
    blocks.grid_column(went, "place", 1, {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()});
    auto& of = *blocks.pkg->composition->nodes[went]->kind.AsSampledField();
    of.followed = std::make_unique<S::FollowedT>(), of.followed->of = {goes};
  }
  const auto way = [&](const Built& b, double frame) {
    const auto& field = *b.container->package()->composition()->nodes()->Get(went)->kind_as_SampledField();
    const auto& rate = *b.container->package()->frame_rate();
    return flatbuffers::GetRoot<S::ColumnData>(b.container->resource(field.columns()->Get(0)->data()->index()).data())->singles()->Get(std::uint32_t(std::lround(frame * rate.den() / rate.num() * 120)));
  };
  const Built none = packed(blocks, f.at);
  ASSERT_EQ(none.states.size(), 1u);
  EXPECT_FLOAT_EQ(way(none, 50), 0) << "it isn't known yet that it goes";
  EXPECT_EQ(none.states[0].called, "Loose"); EXPECT_EQ(none.states[0].of, 101u);
  const auto number = [](const Built& b, const S::Table& t, std::uint32_t piece, std::uint32_t column, std::uint32_t at) {
    return flatbuffers::GetRoot<S::ColumnData>(b.container->resource(t.samples()->Get(piece)->values()->Get(column)->index()).data())->singles()->Get(at);
  };
  ASSERT_EQ(none.table(blocks).samples()->size(), 1u);
  EXPECT_FLOAT_EQ(number(none, none.table(blocks), 0, 0, 5), .4f) << "before anything is worked out they are where they begin";
  EXPECT_EQ(number(none, none.table(blocks), 0, 1, 3), 1);
  const auto all = names(none);
  {
    sim::List list(f.at, all[0]);
    for (std::uint32_t n = 0; n < 90; ++n) {
      std::vector<float> at(13 * 4);  // three blocks and the floor
      for (std::size_t i = 0; i < at.size(); ++i) at[i] = float(n) + float(i) / 100;
      std::vector<std::uint8_t> bytes(4 * at.size());
      std::memcpy(bytes.data(), at.data(), bytes.size());
      sim::Entry e;
      e.moment = n, e.name = all[n], e.machine = "here", e.samples.push_back({f.store.put(bytes), bytes.size(), {}, {}, {}});
      list.add(e);
    }
  }
  const Built some = packed(blocks, f.at);
  const S::Table& t = some.table(blocks);
  ASSERT_EQ(t.samples()->size(), 2u);
  EXPECT_EQ(t.samples()->Get(0)->count(), 64u); EXPECT_EQ(t.samples()->Get(1)->count(), 2u);
  EXPECT_FLOAT_EQ(number(some, t, 1, 1, 4 * 3 + 4 + 2), 24 + 65 + .18f);  // of moment 65 the second block's turn, z
  EXPECT_FLOAT_EQ(number(some, t, 0, 3, 3 * 3 * 2 + 8), 24 + 2 + .38f);   // of moment 2 the third's spin about z
  EXPECT_FLOAT_EQ(way(some, 2), 24 + 2 + .13f) << "what was worked out is what is followed";
  EXPECT_FLOAT_EQ(way(some, 50), 24 + 50 + .13f);
  EXPECT_EQ(names(some), all);
}

// ---- A cloth and stiff bodies in one run ---------------------------------------------------------------------------------

TEST(Together, OneRunGivesTheClothAndTheThings) {
  Folder f;
  const sim::Digest start = f.put(1);
  Blocks blocks(2, 20);
  const std::uint32_t with = blocks.covered({blocks.blocks[1]}, .6, start);
  const Built none = packed(blocks, f.at);
  ASSERT_EQ(none.states.size(), 1u);
  EXPECT_EQ(none.states[0].called, "Cloth with Loose"); EXPECT_EQ(none.states[0].of, 21u);
  const auto all = names(none);
  ASSERT_EQ(all.size(), 1u + 24 + 20);
  {
    sim::List list(f.at, all[0]);
    for (std::uint32_t n = 0; n < 24 + 6; ++n) {
      std::vector<std::uint8_t> rows(4 * 13 * 3, 0);
      sim::Entry e;
      e.moment = n, e.name = all[n], e.machine = "here";
      e.samples.push_back({f.put(std::uint8_t(n)), 64, {0, 0, 0}, {1, 1, float(n)}, {}}), e.samples.push_back({f.store.put(rows), rows.size(), {}, {}, {}});
      list.add(e);
    }
  }
  const Built some = packed(blocks, f.at);
  const auto& nodes = *some.container->package()->composition()->nodes();
  const S::Bake &its = *nodes.Get(with)->kind_as_Bake(), &theirs = *nodes.Get(blocks.bake)->kind_as_Bake();
  EXPECT_EQ(its.done(), 6u); EXPECT_EQ(theirs.done(), 6u);
  EXPECT_TRUE(std::ranges::equal(*its.run()->bytes(), *theirs.run()->bytes()));
  EXPECT_EQ(some.table(blocks).samples()->Get(0)->count(), 6u);
  const auto& drawn = *nodes.Get(blocks.cloth)->kind_as_Surface()->source_as_SampledMesh();
  ASSERT_EQ(drawn.samples()->size(), 6u);
  EXPECT_EQ(some.blob(drawn.samples()->Get(2)->points()), f.put(26)); EXPECT_EQ(drawn.samples()->Get(2)->high()->z(), 26);
}

TEST(Together, TheirNamesHangOnAllOfBoth) {
  const auto run = [](const std::function<void(Blocks&, S::BakeT&)>& change = {}) {
    Blocks f(2, 20);
    const std::uint32_t its = f.covered({f.blocks[0], f.blocks[1]}, .6, kStart);
    if (change) change(f, *f.pkg->composition->nodes[its]->kind.AsBake());
    return names(packed(f));
  };
  const auto plain = run();
  EXPECT_EQ(plain, run());
  const auto same = [&](const std::function<void(Blocks&, S::BakeT&)>& change) { return shared(plain, run(change)); };
  EXPECT_EQ(same([](Blocks& f, S::BakeT&) { f.thing(1).density = 900; }), 0u);
  EXPECT_EQ(same([](Blocks&, S::BakeT& b) { b.solver.AsClothSolver()->parts[0]->fabric->weight = .3; }), 0u);
  EXPECT_EQ(same([](Blocks&, S::BakeT& b) { b.reads.erase(b.reads.begin()); }), 0u) << "which of them it meets";
  EXPECT_EQ(same([](Blocks& f, S::BakeT&) { f.set(f.cloth, P::Translation, {-.5, -.4, .6}); }), 0u) << "where it lies among them";
  EXPECT_EQ(same([](Blocks& f, S::BakeT&) { f.turns(f.floor, P::Translation, {0, 0, -.05}, {0, 0, .3}, 10, 20); }), 24u + 11);
  EXPECT_EQ(same([](Blocks& f, S::BakeT&) { f.tied(std::uint32_t(f.pkg->composition->nodes.size() - 1), {0}, f.blocks[1]); }), 0u) << "what it is tied to";
  EXPECT_EQ(same([](Blocks& f, S::BakeT&) { f.set(f.cloth, P::BaseColor, {1, 0, 0}); }), plain.size());
}

TEST(Together, WhatCannotBeIsRefusedByWhatIsWrongWithIt) {
  const std::vector<std::pair<std::function<void(Blocks&, S::BakeT&)>, std::string>> cases = {
      {[](Blocks&, S::BakeT&) {}, ""},
      {[](Blocks& f, S::BakeT& b) { b.with = f.floor; }, "only a cloth or a liquid is, with stiff bodies"},
      {[](Blocks& f, S::BakeT& b) { f.run().with = b.with; }, "only a cloth or a liquid is, with stiff bodies"},
      {[](Blocks& f, S::BakeT& b) { b.step = f.frame / 2, f.pkg->composition->nodes[f.cloth]->kind.AsSurface()->source.AsSampledMesh()->sample_step = f.frame / 2; }, "which goes in other steps"},
      {[](Blocks& f, S::BakeT& b) { b.with = 0xFFFFFFFFu; (void)f; }, "one simulation that goes by another's is not done yet"},
      {[](Blocks& f, S::BakeT&) { f.set(f.cloth, P::Translation, {-.5, -.5, .43}); }, "inside Box at line"},
      {[](Blocks& f, S::BakeT&) { f.turns(f.cloth, P::Translation, {-.5, -.5, .6}, {0, 0, .6}, 5, 10); }, "lies in something that moves"},
      {[](Blocks& f, S::BakeT&) {
         f.covered({f.blocks[0]}, .8, kStart);
         f.pkg->blobs.pop_back();  // both begin as the same file has it
         f.pkg->composition->nodes[f.cloth]->kind.AsSurface()->source.AsSampledMesh()->samples[0]->points = std::uint32_t(f.pkg->blobs.size() - 1);
       },
       "meets several cloths"},
      {[](Blocks& f, S::BakeT&) {
         const std::uint32_t its = std::uint32_t(f.pkg->composition->nodes.size() - 1);
         f.tied(its, {0}, f.more({1, 1}, 2).first);
       },
       "of which there are many and all loose"},
      {[](Blocks& f, S::BakeT&) { f.tied(std::uint32_t(f.pkg->composition->nodes.size() - 1), {0, 1}, f.blocks[1]); }, ""},
      {[](Blocks& f, S::BakeT&) {
         S::BakePinT& p = f.tied(std::uint32_t(f.pkg->composition->nodes.size() - 1), {0}, f.blocks[1]);
         flatbuffers::FlatBufferBuilder fbb;
         const std::vector<std::uint32_t> among{0, 1, 2};
         p.among = std::make_unique<S::ResourceRef>(f.ref(palladion::eval::test::finish(fbb, S::CreateRowListDirect(fbb, &among))));
         p.shares = std::make_unique<S::ResourceRef>(f.ref(palladion::eval::test::column_data(std::vector<float>{.5, .25, .25})));
       },
       "hangs from points of Box"},
  };
  for (const auto& [change, why] : cases) {
    Blocks f(2, 20);
    const std::uint32_t its = f.covered({f.blocks[0], f.blocks[1]}, .6, kStart);
    change(f, *f.pkg->composition->nodes[its]->kind.AsBake());
    const std::string said = refused(f);
    if (why.empty()) EXPECT_EQ(said, "");
    else EXPECT_NE(said.find(why), std::string::npos) << why << "\n  said: " << said;
  }
}

}  // namespace
