// Rigs in a scene and the meshes that they bend (package.fbs Rig, SkinnedMesh; resources.fbs RigProgram, SkinData), and the stages of a skin
// against the plain form, python/palladion/figures.
#include <gtest/gtest.h>

#include <cmath>
#include <functional>

#include "palladion/eval/divide.h"
#include "palladion/eval/opened_package.h"
#include "palladion/eval/resources.h"
#include "../src/rigs.h"
#include "../src/scene_impl.h"
#include "rig_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;

const S::SkinData& read(const std::vector<std::uint8_t>& bytes) { return *flatbuffers::GetRoot<S::SkinData>(bytes.data()); }

TEST(Rigs, BendAMeshAndAreReadByAnyNode) {
  for (const bool divides : {false, true}) {
    S::SkinDataT skin = bend_skin();
    if (divides) divided(skin);
    BentSheet s(bend_program(), skin, !divides);
    const std::uint32_t held = s.group(0);
    s.base(held, P::Rotation, expr({s.number(1).id, s.number(2).id, s.number(3).id, s.number(0).id}));
    const auto built = build(s);
    ASSERT_TRUE(built && built->container);
    const auto e = evaluator(*built);
    ASSERT_TRUE(e);
    for (const std::int64_t frame : {0, 60, 61, 200}) {
      const auto scene = e->evaluate(frame * s.frame);
      const double angle = .25 * double(frame) / 30;
      const EvaluatedNode& n = scene.nodes[s.mesh];
      ASSERT_EQ(n.geometry.kind, NodeGeometry::Kind::Shape);
      ASSERT_TRUE(n.geometry.bent);
      const std::vector<float>& bent = *n.geometry.bent;
      ASSERT_EQ(bent.size(), 25u);
      EXPECT_NEAR(bent[12 + 4], std::cos(angle), 1e-6);
      EXPECT_NEAR(bent[12 + 5], std::sin(angle), 1e-6);
      EXPECT_NEAR(bent[24], angle, 1e-6);
      EXPECT_NEAR(scene.nodes[held][P::Rotation][0], std::sin(angle / 2), 1e-9);
      EXPECT_NEAR(scene.nodes[held][P::Rotation][3], std::cos(angle / 2), 1e-9);
      std::vector<float> points;
      pose_skin(read(packed<S::SkinData>(bend_skin())), bent, points);
      EXPECT_NEAR(points[7], std::cos(angle), 1e-6);
      EXPECT_NEAR(points[8], std::sin(angle), 1e-6);
      EXPECT_NEAR(points[11], std::sin(angle) + angle * std::cos(angle), 1e-6);  // its key first
      if (divides) {
        const auto mesh = e->resource(n.geometry.resource);
        ASSERT_TRUE(mesh);
        EXPECT_EQ(shape_mesh_problem(*mesh), "");
        EXPECT_EQ(flatbuffers::GetRoot<S::ShapeMesh>(mesh->data())->indices()->size(), 24u);
      }
      for (std::size_t k = 0; k < points.size(); ++k) {
        EXPECT_GE(points[k], n.local_bounds.min[k % 3] - 1e-6);
        EXPECT_LE(points[k], n.local_bounds.max[k % 3] + 1e-6);
      }
    }
  }
}

// One input goes with time, another by where the first has brought a bone, a third by neither. Two meshes ask, one for the first alone: each has
// its numbers, whatever instant or mesh was asked for before it.
TEST(Rigs, AreToldWhatTheirOwnBonesSayAtEveryInstant) {
  S::RigProgramT program = bend_program();
  program.numbers.insert(program.numbers.end(), {0, 0}), program.inputs = {"bend", "lean", "push"};
  program.steps.clear(), program.args.clear(), program.parts.clear();
  const auto step = [&](RigOp op, std::uint32_t count, std::vector<std::uint32_t> args) {
    program.steps.push_back(S::RigStep(std::uint16_t(op), 0, count));
    program.args.insert(program.args.end(), args.begin(), args.end());
  };
  step(RigOp::About, 9, {12});                                              // 15: bent
  step(RigOp::Pack, 12, {15, 16, 17, 18, 19, 20, 21, 22, 23, 9, 10, 11});   // 24
  step(RigOp::ToQuat, 4, {15});                                             // 36
  step(RigOp::About, 9, {13});                                              // 40: leant
  step(RigOp::Pack, 12, {40, 41, 42, 43, 44, 45, 46, 47, 48, 9, 10, 11});   // 49
  program.outputs = {36, 37, 38, 39, 0};
  for (const auto& [second, number] : {std::pair{49u, 14u}, std::pair{24u, 12u}}) {
    auto part = std::make_unique<S::RigPartT>();
    part->joints = {24, second}, part->numbers = {number};
    program.parts.push_back(std::move(part));
  }
  BentSheet s(program);
  auto other = std::make_unique<S::NodeT>(*s.pkg->composition->nodes[s.mesh]);
  other->id += 1000;
  other->kind.AsSurface()->source.AsSkinnedMesh()->part = 1;
  const std::uint32_t second = std::uint32_t(s.pkg->composition->nodes.size());
  s.pkg->composition->nodes.push_back(std::move(other));
  s.its().inputs = {0, 1, 2};
  s.its().values->outputs = {(0.5 * s.b.time()).id, (3. * s.number(1) + s.b.time()).id, s.b.constant(.25).id};
  const auto built = build(s);
  ASSERT_TRUE(built && built->container);
  const auto kept = evaluator(*built);
  ASSERT_TRUE(kept);
  for (const std::int64_t frame : {0, 60, 61, 60, 200, 0, 200}) {
    const auto fresh = evaluator(*built);
    const auto scene = kept->evaluate(frame * s.frame), once = fresh->evaluate(frame * s.frame);
    const double t = double(frame) / 60, bend = .5 * t, lean = 3 * std::sin(bend / 2) + t;
    const std::vector<float>&first = *scene.nodes[s.mesh].geometry.bent, &last = *scene.nodes[second].geometry.bent;
    EXPECT_NEAR(first[4], std::cos(bend), 1e-6) << frame;
    EXPECT_NEAR(first[12 + 4], std::cos(lean), 1e-6) << frame;
    EXPECT_NEAR(first[12 + 5], std::sin(lean), 1e-6) << frame;
    EXPECT_EQ(first[24], .25f) << frame;
    EXPECT_NEAR(last[12 + 5], std::sin(bend), 1e-6) << frame;
    EXPECT_NEAR(last[24], bend, 1e-6) << frame;
    EXPECT_EQ(first, *once.nodes[s.mesh].geometry.bent) << frame;
    EXPECT_EQ(last, *once.nodes[second].geometry.bent) << frame;
  }
}

// Asked at one instant, in one thread: a read that has another value by then, a figure further on its way from its rest, and more rigs than a thread
// keeps the rows of. Each answer is that of a rig which nobody asked before.
TEST(Rigs, WhatAThreadKeepsOfOneIsNoOtherAnswer) {
  Builder b;
  const std::vector<std::uint32_t> outputs{(b.read(0) + .5 * b.time()).id};
  std::string why;
  const auto compiled = Program::compile(b.graph, outputs, 0, why);
  ASSERT_TRUE(compiled) << why;
  const auto bytes = packed<S::RigProgram>(bend_program());
  const auto made = [&](std::size_t numbers = 0) {
    RigPrep rig;
    RigProgram program = read_rig(*flatbuffers::GetRoot<S::RigProgram>(bytes.data()), why);
    program.size += std::uint32_t(numbers);
    rig.program = std::make_shared<const RigProgram>(std::move(program)), rig.kept = RigPrep::alone();
    rig.told = {0}, rig.rest = 0, rig.timed = true;
    rig.values.push_back({std::make_shared<Program>(*compiled), {0}, outputs, {0}, nullptr, true});
    return rig;
  };
  const std::vector<std::uint32_t> places{34, 35, 36, 37};
  const auto asked = [&](const RigPrep& rig, const RigPartOf& part, double read, double told) {
    const auto row = rig_row(rig, part, kFlicksPerSecond, std::span(&read, 1), told);
    return std::vector<double>(row.begin() + places.front(), row.begin() + places.back() + 1);
  };
  const RigPrep kept = made();
  const RigPartOf part = rig_part(*kept.program, places);
  for (const auto& [read, told] : std::vector<std::pair<double, double>>{{.25, 1}, {.75, 1}, {.25, 1}, {.25, .5}, {.25, 1}, {.75, 1}}) {
    const RigPrep fresh = made();
    EXPECT_EQ(asked(kept, part, read, told), asked(fresh, part, read, told));
    EXPECT_NEAR(asked(kept, part, read, told)[1], std::sin((read + .5) * told / 2), 1e-12);
  }
  // Rows of a million numbers: at most eight are kept, and one that is thrown out is made again.
  std::vector<RigPrep> many;
  for (int k = 0; k < 12; ++k) many.push_back(made(1 << 20));
  for (int round = 0; round < 2; ++round)
    for (std::size_t k = 0; k < many.size(); ++k) EXPECT_NEAR(asked(many[k], part, .1 * double(k), 1)[1], std::sin((.1 * double(k) + .5) / 2), 1e-12);
  EXPECT_EQ(asked(kept, part, .25, 1), asked(made(), part, .25, 1));
}

// Two figures, of which one turns to the camera's frame, seen by the scene and by a view that has a frame of its own: in one thread, at a
// shutter's instants for the one and then for the other. Each answers as an evaluator that knows of no other. In the view what is read of
// the scene's frame is another node's, since the two frames have changed places there, and is the scene's frame still.
TEST(Rigs, ASceneAndItsViewsHaveTheirFiguresTogether) {
  BentSheet s;
  const std::uint32_t frame = s.group(), own = s.group();
  s.pkg->composition->view_group = frame;
  s.tween(frame, P::Translation, s.t().root, constant({0, 0, 0}), constant({3, 0, 0}));
  s.base(own, P::Translation, constant({.75, 0, 0}));
  auto r = std::make_unique<S::ReadT>();
  r->node = frame, r->channel = S::ReadChannel::Property, r->property = P::Translation, r->component = 0;
  s.pkg->composition->reads.push_back(std::move(r));
  const E where = s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
  const auto [follows, turned] = add_bent(s, where + .25 * s.b.time());
  S::ViewT v;
  v.frame = own;
  const std::uint32_t view = s.view(std::move(v));
  s.paint_with(s.path(0, unit_square()), true, s.video_paint(view), S::PaintUnit::Box);
  const auto built = build(s);
  ASSERT_TRUE(built && built->container);
  ir::Diagnostics d;
  const auto scene = OpenedPackage::open(built->file, d);
  ASSERT_TRUE(scene);
  const SceneEvaluator* const whole = scene->evaluator(d);
  const auto seen = OpenedPackage::view(scene, view, d);
  ASSERT_TRUE(whole && seen);
  const SceneEvaluator* const its = seen->evaluator(d);
  ASSERT_TRUE(its);
  for (const std::uint32_t rig : {s.rig, follows}) {
    EXPECT_EQ(impl_of(*whole).nodes[rig].rig->kept, impl_of(*its).nodes[rig].rig->kept);
    EXPECT_EQ(impl_of(*whole).nodes[rig].rig->program, impl_of(*its).nodes[rig].rig->program);
  }
  EXPECT_NE(impl_of(*whole).nodes[s.rig].rig->kept, impl_of(*whole).nodes[follows].rig->kept);
  for (const std::int64_t f : {0, 60, 61, 60, 200}) {
    std::vector<std::vector<float>> bent;
    for (const SceneEvaluator* e : {whole, its, whole})
      for (const std::int64_t step : {0, 1, 2}) {
        const std::int64_t t = f * s.frame + step * s.frame / 8;
        const auto alone = SceneEvaluator::create(e == whole ? scene->container() : seen->container(), d);
        ASSERT_TRUE(alone);
        const auto now = e->evaluate(t), once = alone->evaluate(t);
        for (const std::uint32_t mesh : {s.mesh, turned}) {
          EXPECT_EQ(*now.nodes[mesh].geometry.bent, *once.nodes[mesh].geometry.bent) << f << " " << step;
          bent.push_back(*now.nodes[mesh].geometry.bent);
        }
        const double angle = 3 * double(t) / double(240 * s.frame) + .25 * FrameGrid::seconds(t);
        EXPECT_NEAR(bent.back()[24], angle, 1e-5) << f << " " << step;
      }
  }
}

TEST(Rigs, OnTheWayFromTheirRestTakeAllThatGoesWithThem) {
  for (const auto& [rests, told] : std::vector<std::pair<bool, double>>{{true, 0}, {true, .5}, {true, 1}, {false, 0}, {false, .5}}) {
    BentSheet s;
    if (rests) s.its().rest = 0;
    const std::uint32_t held = s.group(0);
    s.base(held, P::Rotation, expr({s.number(1).id, s.number(2).id, s.number(3).id, s.number(0).id}));
    const auto built = build(s);
    ASSERT_TRUE(built && built->container);
    const auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const auto scene = e->evaluate_as(s.mesh, 60 * s.frame, told);
    const double angle = rests ? .5 * told : .5;  // no other input says where its rest is
    EXPECT_NEAR(scene.nodes[held][P::Rotation][0], std::sin(angle / 2), 1e-9);
    EXPECT_NEAR(e->skin_inputs(s.mesh, scene)[24], angle, 1e-6);
  }
}

TEST(Rigs, WhatIsWrongIsRefusedByName) {
  struct Case {
    const char* what;
    const char* code;
    std::function<void(S::RigProgramT&)> program = {};
    std::function<void(S::SkinDataT&)> skin = {};
    std::function<void(BentSheet&)> scene = {};
  };
  const std::vector<Case> cases{
      {"is told 1 values for 0 inputs", "RIG_INVALID", {}, {}, [](BentSheet& s) { s.its().inputs.clear(); }},
      {"is told an input that its program has not", "", {}, {}, [](BentSheet& s) { s.its().inputs = {3}; }},
      {"by an input that it is not told", "RIG_INVALID", {}, {}, [](BentSheet& s) { s.its().rest = 1; }},
      {"two readings of one name", "RIG_INVALID", {}, {}, [](BentSheet& s) { s.its().readings[1]->name = "elbow"; }},
      {"readings of more numbers than its program gives", "", {}, {}, [](BentSheet& s) { s.its().readings[1]->count = 7; }},
      {"does not say that it waits for input 0", "", {}, {}, [](BentSheet& s) { s.its().readings[0]->waits.clear(); }},
      {"which is no Rig", "SURFACE_MESH_INVALID", {}, {}, [](BentSheet& s) { s.bent().rig = 0; }},
      {"its rig has no part 4", "", {}, {}, [](BentSheet& s) { s.bent().part = 4; }},
      {"names no mesh", "", {}, {}, [](BentSheet& s) { s.bent().mesh = nullptr; }},
      {"has no number 9", "RIG_INVALID", {}, {}, [](BentSheet& s) { s.base(s.group(0), P::Angle, expr({s.number(9).id})); }},
      {"does not run", "PACKAGE_INVALID", [](S::RigProgramT& p) { p.args[0] = 99; }},
      {"takes one number for all of a block's", "PACKAGE_INVALID", [](S::RigProgramT& p) { p.args[13] |= 1u << 31; }},
      {"a number that is not finite", "PACKAGE_INVALID", [](S::RigProgramT& p) { p.numbers[0] = NAN; }},
      {"gives a skin what there is not", "PACKAGE_INVALID", [](S::RigProgramT& p) { p.parts[0]->joints[1] = 30; }},
      {"has other joints than its rig's part 0", "", {}, [](S::SkinDataT& s) { s.boxes.resize(6), s.stages.pop_back(); }},
      {"is pulled by a joint there is not", "PACKAGE_INVALID", {}, [](S::SkinDataT& s) { s.stages[1]->joints->pulls[0] = S::SkinPull(2, 1); }},
      {"carries points that there are not", "PACKAGE_INVALID", {}, [](S::SkinDataT& s) { s.stages[0]->keys->points[0] = 4; }},
      {"takes more numbers than its rig's part gives", "", {}, [](S::SkinDataT& s) { s.stages[0]->keys->first = 1; }},
      {"divides faces, which are then its mesh", "", {}, [](S::SkinDataT& s) { divided(s); }},
      {"comes after its division", "PACKAGE_INVALID", {}, [](S::SkinDataT& s) { divided(s), s.stages.push_back(std::make_unique<S::SkinStageT>(*s.stages[0])); }},
      {"divides no faces", "PACKAGE_INVALID", {}, [](S::SkinDataT& s) { divided(s).divide->levels = 0; }},
  };
  for (const Case& c : cases) {
    S::RigProgramT program = bend_program();
    S::SkinDataT skin = bend_skin();
    if (c.program) c.program(program);
    if (c.skin) c.skin(skin);
    BentSheet s(program, skin);
    if (c.scene) c.scene(s);
    ir::Diagnostics d;
    const auto built = ir::build_package(s.wire(), d);
    const auto open = built ? ir::parse_container(built->file, ir::Verify::Full, d) : std::nullopt;
    EXPECT_FALSE(open && SceneEvaluator::create(*open, d)) << c.what;
    EXPECT_NE(messages(d).find(c.what), std::string::npos) << c.what << ": " << messages(d);
    EXPECT_NE(messages(d).find(c.code), std::string::npos) << c.what << ": " << messages(d);
  }
}

// What its rig is told by where its own bone is has no beginning.
TEST(Rigs, WaitForWhatTheyAreTold) {
  BentSheet s;
  s.its().values->outputs = {s.number(1).id};
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(s.wire(), d));
  EXPECT_NE(messages(d).find("CYCLE"), std::string::npos) << messages(d);
}

struct Cube {
  std::vector<std::uint32_t> sizes = std::vector<std::uint32_t>(6, 4), corners{0, 3, 2, 1, 4, 5, 6, 7, 0, 1, 5, 4, 1, 2, 6, 5, 2, 3, 7, 6, 3, 0, 4, 7}, edges;
  std::vector<float> sharp;
};
// divide.py's points for it.
TEST(Divide, GoesToTheSurfaceOfThePlainForm) {
  const float cube[8][3] = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}, {0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}};
  struct Case {
    std::uint32_t levels;
    std::vector<std::uint32_t> edges;
    std::vector<float> sharp;
    std::size_t points;
    std::vector<std::array<double, 3>> first;  // points 0, 1, 2, 8, 9 and the last
    double squares;
  };
  const Case cases[] = {
      {1, {}, {}, 26, {{.25, .25, .25}, {.75, .25, .25}, {.75, .75, .25}, {.5, .195216, .195216}, {.195216, .5, .195216}, {.0802469, .5, .5}}, 24.286594},
      {2, {0, 1, 1, 2}, {1.5f, 9}, 98, {{.2510127, .2256221, .2256221}, {.8209635, .1842448, .0885417}, {.7779225, .7479745, .2220775}, {.5147569, .1111111, .0928819}, {.195216, .4965278, .1917438}, {.1355051, .6580785, .6580785}}, 91.867619},
  };
  for (const Case& c : cases) {
    const Cube q;
    const Divided d = divide({8, q.sizes, q.corners, c.edges, c.sharp, {}}, c.levels);
    ASSERT_EQ(d.points.size(), c.points);
    EXPECT_EQ(d.corners.size(), 4 * 6 * (1u << 2 * c.levels));
    double squares = 0;
    std::vector<std::array<double, 3>> at(c.points);
    for (std::size_t i = 0; i < c.points; ++i) {
      double all = 0;
      for (std::uint32_t k = d.points.begins[i]; k < d.points.begins[i + 1]; ++k) {
        all += double(d.points.share[k]);
        for (std::size_t a = 0; a < 3; ++a) at[i][a] += double(d.points.share[k]) * double(cube[d.points.of[k]][a]);
      }
      EXPECT_NEAR(all, 1, 1e-6);
      for (const double x : at[i]) squares += x * x;
    }
    EXPECT_NEAR(squares, c.squares, 1e-4);
    const std::size_t which[] = {0, 1, 2, 8, 9, c.points - 1};
    for (std::size_t k = 0; k < 6; ++k)
      for (std::size_t a = 0; a < 3; ++a) EXPECT_NEAR(at[which[k]][a], c.first[k][a], 1e-6) << k;
  }
}

// Dual quaternions keep a bend's thickness: a point half on each of two joints a half turn apart stays as far from the axis as it was.
TEST(Skin, TurnsMixAsTurns) {
  S::SkinDataT s = bend_skin();
  s.stages.erase(s.stages.begin());
  auto& j = *s.stages[0]->joints;
  j.turns = true, j.begins = {0, 2, 3, 4, 5};
  j.pulls = {S::SkinPull(0, .5f), S::SkinPull(1, .5f), S::SkinPull(0, 1), S::SkinPull(1, 1), S::SkinPull(1, 1)};
  s.rest[1] = 1;
  std::vector<float> bent{1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -1, 0, 0, 0, 0, 0}, points;
  pose_skin(read(packed<S::SkinData>(s)), bent, points);
  EXPECT_NEAR(points[1], std::sqrt(.5), 1e-6);
  EXPECT_NEAR(points[2], std::sqrt(.5), 1e-6);
}

}  // namespace
}  // namespace palladion::eval::test
