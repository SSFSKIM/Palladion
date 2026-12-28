// engine.shapes on a GPU against the same worked out plainly on the processor (block_build.h): where points are at a sample
// and between two, whichever way they go; the normals of their triangles, with and without vertices that share one; those that
// samples bring; and the number that a colour follows.
#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <functional>
#include <optional>
#include <random>

#include "block_build.h"
#include "palladion/eval/skin.h"
#include "palladion/gpu/testkit.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/today.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/shapes/shapes.h"
#include "store.h"

namespace palladion::render::shapes::testing {
namespace {

namespace tk = gpu::testkit;
using U = std::uint32_t;
constexpr char kRead[] = "check.shapes", kWords[] = "check.shapes.words";

/// A picture that is a product's words, read back.
void register_reader(graph::Registry& r) {
  using namespace graph;
  std::string why;
  NodeKind k;
  k.id = kRead, k.stage = Stage::Frame;
  PortDecl in;
  in.name = "shapes", in.domain = Domain::Data, in.structure = Structure::Records;
  k.inputs = {in};
  ParamDecl words;
  words.name = "words", words.type = ParamType::U32;
  k.params = {words};
  k.output = fixed(ProductType{Domain::DisplayLinear, Structure::PerPixel, Coverage::None, {}});
  ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
  Component c;
  c.name = "words", c.kind = gpu::SlotKind::Bytes, c.record_bytes = 4, c.memory = gpu::Memory::Readback;
  ASSERT_TRUE(r.add_form({kWords, {c}, ""}, &why)) << why;
  Implementation i;
  i.kind = kRead, i.id = kRead, i.group = kRead;
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {kWords, "", {{kForm}}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    PassTemplate p;
    p.name = "read", p.kind = gpu::PassKind::Copy;
    p.uses = {{SlotRef::input(0), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::output(Port::Main), gpu::Access::Write, gpu::kStageCopy}};
    f.passes = {p};
    return f;
  };
  i.exec.outputs = [](const SizeContext& s) { return std::vector<std::vector<std::uint64_t>>{{4 * std::uint64_t(s.nodes.front()->params[0].u)}}; };
  i.exec.record = [](RecordContext& rc) { rc.list.copy(rc.pass, 0, 0, 4 * std::uint64_t(rc.nodes.front()->params[0].u)); };
  ASSERT_TRUE(r.add_implementation(i, &why)) << why;
  for (auto cls : i.classes) ASSERT_TRUE(r.prefer(kRead, cls, {kRead}, &why)) << why;
}

/// A frame's shapes, each with the value that its colour follows.
struct Asked {
  scene::Shape shape;
  U value = kNoValue;
  std::optional<scene::Shape> plain;  // of one that a rig bends: the same by samples of where the processor has its points
};
struct Stand {
  Blobs blobs;
  std::map<ir::Hash, std::vector<std::uint8_t>> resources;
  std::vector<Asked> all;

  scene::Shape shape(const Mesh& m, const std::vector<Sample>& samples, std::vector<scene::Shape::At> at, bool carried, double step = .25) {
    scene::Shape s;
    const auto bytes = m.bytes();
    s.mesh = ir::blake3(bytes), resources[s.mesh] = bytes;
    for (const Sample& k : samples) s.samples.push_back(blobs.add(block(k)));
    s.at = std::move(at), s.middle = s.at[0], s.step = float(step), s.carried = carried;
    s.points = m.points, s.vertices = m.vertex_count(), s.triangles = U(m.indices.size() / 3);
    return s;
  }
};

/// How far a float's work may be from the processor's.
struct Slack {
  double place = 1e-6, normal = 2e-5, value = 1e-6;
};

class ShapesOnTheGpu : public ::testing::Test {
 protected:
  void SetUp() override {
    std::string why;
    dev_ = tk::open(tk::options(), &why);
    if (dev_) return;
    if (tk::required()) FAIL() << "no device: " << why;
    GTEST_SKIP() << "no device: " << why;
  }
  void TearDown() override {
    if (!dev_) return;
    EXPECT_TRUE(tk::noErrors(*dev_));
    tk::drain(dev_);
  }

  /// The products of the scene's groups. `dispatch_ns`: into how small dispatches the passes are cut.
  std::vector<std::vector<U>> run(const Stand& stand, std::shared_ptr<const scene::FrameDescription>& shown, std::uint64_t dispatch_ns = 0) {
    std::string error;
    std::vector<std::vector<U>> out;
    const auto fail = [&](const std::string& why) { return ADD_FAILURE() << why, std::vector<std::vector<U>>(); };
    scene::DescriptionBuilder db;
    scene::View v;
    v.frame_size = {64, 36};
    v.steps.assign(1, scene::CameraStep{});
    db.view(v);
    for (const Asked& a : stand.all) {
      scene::Draw3 d;
      d.kind = scene::Draw3::Kind::Shape, d.mesh = a.shape.mesh, d.shape = std::make_shared<const scene::Shape>(a.shape);
      d.model = {scene::Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
      if (a.value != kNoValue) {
        d.color_by.emplace();
        d.color_by->value = schema::SurfaceValue::Vertex, d.color_by->output = a.value, d.color_by->high = 1;
      }
      db.draw3(d);
    }
    shown = db.finish();
    graph::Registry r;
    graph::register_graph_tuning(r);
    register_kind(r), register_shapes(r), register_reader(r);
    const auto reg = r.freeze(&error);
    if (!reg) return fail(error);
    const auto pipelines = graph::Pipelines::begin(*reg, *dev_, nullptr, &error, 0);
    if (!pipelines) return fail(error);
    auto p = graph::builtin_preset("master-1080p", *reg);
    if (!p) return fail("no preset");
    p->settings->shutter_steps = 1, p->settings->output_width = 16, p->settings->output_height = 8;
    if (dispatch_ns) {
      if (!p->tuning) p->tuning = std::make_unique<schema::TuningT>();
      auto t = std::make_unique<schema::TuningEntryT>();
      t->name = "dispatch_ns", t->value = dispatch_ns;
      p->tuning->entries.push_back(std::move(t));
    }
    const auto preset = graph::resolve_preset(*p, *reg, dev_->deviceClass(), dev_->facts(), &error);
    if (!preset) return fail(error);

    view3d::TestStore store(*dev_);
    const scene::Scene3* scene = shown->scene3.get();
    regions::Producers producers;
    producers.shapes = FrameData::make(*scene, Residents::of(store, {&scene, 1}, [&](const ir::Hash& h) { return std::span<const std::uint8_t>(stand.resources.at(h)); },
                                                             std::make_shared<const Blobs>(stand.blobs), false));
    const regions::FrameContext ctx(shown, *p->settings, {}, producers);
    for (const Group& g : groups_of(*scene)) {
      graph::GraphBuilder b(*reg);
      const auto node = b.add(kKind, {graph::Value::of(group_hash(*scene, g))});
      const U words = U(g.bytes / 4);
      b.picture(b.add(kRead, {graph::Value::u32(words)}, {{graph::Input::of(node)}}));
      auto built = b.build();
      if (!built.graph) return fail(built.errors.at(0).to_string());
      const graph::Canonical canon = graph::canonical(*built.graph);
      const auto lowered = graph::lower(canon.shape, *preset, *reg);
      if (!lowered.plan) return fail(lowered.error);
      graph::LocalResolver resolver(*dev_, dev_->derivedBudget());
      resolver.policy = [](const graph::ProductRequest&) { return graph::Answer::Keep; };
      graph::InstanceContext ic;
      ic.graph = &*built.graph, ic.canonical = &canon, ic.plan = lowered.plan.get(), ic.registry = reg, ic.preset = &*preset;
      ic.resolver = &resolver, ic.pipelines = pipelines, ic.device = dev_.get(), ic.count_dispatches = true, ic.lifetime_fill = 0xA5A5A5A5u;
      ic.frame = ctx.context();
      const graph::Instantiated in = graph::instantiate(ic);
      if (!in.instance) return fail(in.error);
      auto& got = out.emplace_back();
      for (U ui = 0; ui < in.instance->units.size(); ++ui) {
        const graph::Unit& u = in.instance->units[ui];
        auto a = dev_->admit(dev_->frameBudget(), u.reservation);
        if (!a.frame) return fail("not admitted: " + a.what);
        if (!graph::prepare(*in.instance, ui, *a.frame, ic, &error)) return fail(error);
        auto rec = dev_->record(a.frame, u.graph, u.bindings, u.labels);
        if (!graph::record(*in.instance, ui, *rec, *dev_, ic, &error)) return fail(error);
        rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent&) {
          for (U s = 0; s < u.graph.slots.size(); ++s)
            if (u.graph.slots[s].memory == gpu::Memory::Readback)
              if (const auto bytes = raw->readback(s); bytes.size() >= 4 * std::size_t(words)) got.resize(words), std::memcpy(got.data(), bytes.data(), 4 * std::size_t(words));
        });
        gpu::Serial last = 0;
        for (U s = 0; s < u.graph.segments.size(); ++s) {
          const gpu::SegmentRef seg{rec, s};
          last = dev_->submit({&seg, 1});
        }
        const gpu::Completion done = dev_->wait(last);
        if (done.outcome != gpu::Outcome::Completed) return fail("not completed: " + done.what);
        dev_->wait(dev_->mark());
        a.frame->release();
      }
      if (got.empty()) return fail("nothing was read back");
    }
    return out;
  }

  /// Holds every shape of `stand` to the processor's, `mesh(i)` and `normals(i, step)` being the i-th's.
  void check(const Stand& stand, const std::function<const Mesh&(std::size_t)>& mesh, Slack slack = {}, std::uint64_t dispatch_ns = 0,
             const std::function<std::vector<P3>(std::size_t, std::size_t)>& normals = {}) {
    std::shared_ptr<const scene::FrameDescription> shown;
    const auto got = run(stand, shown, dispatch_ns);
    ASSERT_FALSE(got.empty());
    const auto groups = groups_of(*shown->scene3);
    std::size_t seen = 0;
    for (std::size_t g = 0; g < groups.size(); ++g)
      for (const Member& m : groups[g].members) {
        const Asked& a = stand.all[m.draw];
        ++seen;
        for (std::size_t k = 0; k < a.shape.at.size(); ++k) {
          SCOPED_TRACE("shape " + std::to_string(m.draw) + ", step " + std::to_string(k));
          const auto given = normals ? normals(m.draw, k) : std::vector<P3>();
          const scene::Shape& by = a.plain ? *a.plain : a.shape;
          const auto want = posed(mesh(m.draw), by, by.at[k], stand.blobs, a.value, normals ? &given : nullptr);
          double place = 0, normal = 0, value = 0;
          const auto word = [&](std::size_t at) { return double(std::bit_cast<float>(got[g][(m.offset + m.layout.vertices_at(U(k))) / 4 + at])); };
          const auto worse = [](double& worst, double by) { worst = by <= worst ? worst : by; };  // of a NaN too
          for (std::size_t v = 0; v < want.size(); ++v) {
            for (std::size_t c = 0; c < 3; ++c) {
              worse(place, std::fabs(word(6 * v + c) - want[v].place[c]));
              worse(normal, std::fabs(word(6 * v + 3 + c) - want[v].normal[c]));
            }
            if (a.value != kNoValue) worse(value, std::fabs(word(m.layout.values_at() + v) - want[v].value));
          }
          EXPECT_LE(place, slack.place);
          EXPECT_LE(normal, slack.normal);
          EXPECT_LE(value, slack.value);
        }
      }
    EXPECT_EQ(seen, stand.all.size());
  }
  std::unique_ptr<gpu::Device> dev_;
};

/// A sheet that waves, `at` seconds on, its middle at `off` and `size` wide.
Sample wave(const Mesh& m, U across, double at, double off = 0, double size = 1) {
  Sample s;
  s.each = 3;
  for (U i = 0; i < m.points; ++i) {
    const double x = double(i % (across + 1)) / across - .5, y = double(i / (across + 1)) / across - .5;
    const double a = 5 * x + 3 * at, b = 4 * y - 2 * at;
    s.places.push_back({off + size * (x + .05 * std::sin(b)), off + size * y, off + size * .2 * std::sin(a) * std::cos(b)});
    s.speeds.push_back({size * .05 * std::cos(b) * -2, 0, size * .2 * (3 * std::cos(a) * std::cos(b) + 2 * std::sin(a) * std::sin(b))});
    for (int k = 0; k < 3; ++k) s.values.push_back(std::sin(a + k) * (k + 1));
  }
  return s;
}

TEST_F(ShapesOnTheGpu, EveryFormAtASampleAndBetweenTwo) {
  const U n = 24;
  const Mesh m = grid(n, n);
  Stand s;
  for (const auto places : {ir::PlaceForm::Groups, ir::PlaceForm::Floats})
    for (const auto speeds : {ir::SpeedForm::None, ir::SpeedForm::Groups, ir::SpeedForm::Floats})
      for (const auto values : {ir::ValueForm::Bytes, ir::ValueForm::Words})
        for (const bool carried : {true, false}) {
          std::vector<Sample> two{wave(m, n, .5), wave(m, n, .75)};
          for (Sample& k : two) {
            k.place_form = places, k.speed_form = speeds, k.value_form = values;
            if (speeds == ir::SpeedForm::None) k.speeds.clear();
          }
          s.all.push_back({s.shape(m, two, {{0, 0, 0}, {0, 1, .3f}, {0, 1, .8f}, {1, 1, 0}}, carried), U(s.all.size() % 4 == 3 ? kNoValue : s.all.size() % 4)});
        }
  check(s, [&](std::size_t) -> const Mesh& { return m; });
  check(s, [&](std::size_t) -> const Mesh& { return m; }, {}, 20'000);  // cut into many dispatches
}

// A large one has a node of its own, and what is drawn twice is worked out once.
TEST_F(ShapesOnTheGpu, LargeOnesAloneAndTwinsOnce) {
  const U n = 200;
  const Mesh large = grid(n, n), small = grid(20, 20);
  Stand s;
  s.all.push_back({s.shape(small, {wave(small, 20, 0), wave(small, 20, .25)}, {{0, 1, .5f}}, true)});
  s.all.push_back({s.shape(large, {wave(large, n, 0), wave(large, n, .25)}, {{0, 1, .5f}, {0, 1, .75f}}, true), 1});
  s.all.push_back(s.all[0]);
  s.all.push_back({s.all[1].shape, 2});
  s.all.push_back(s.all[1]);
  check(s, [&](std::size_t i) -> const Mesh& { return i == 0 || i == 2 ? small : large; });
  std::shared_ptr<const scene::FrameDescription> shown;
  EXPECT_EQ(run(s, shown).size(), 3u);  // the small ones', and the large one with either value
}

// Far from the origin and small, where a float's product of places is worth nothing.
TEST_F(ShapesOnTheGpu, NormalsOfASmallThingFarAway) {
  const U n = 16;
  const Mesh m = grid(n, n);
  Stand s;
  for (const double size : {1., 1e-3, 1e-8})
    for (const double off : {0., 1000.}) {
      if (off > 0 && size < 1) continue;  // float places cannot tell its points apart
      std::vector<Sample> two{wave(m, n, .5, off, size), wave(m, n, .75, off, size)};
      for (Sample& k : two) k.place_form = ir::PlaceForm::Floats;
      s.all.push_back({s.shape(m, two, {{0, 0, 0}, {0, 1, .5f}}, false)});
    }
  // At 1000 m a float's places are 6e-5 apart, of triangles 0.06 wide: their normals are those of the rounded places.
  check(s, [&](std::size_t) -> const Mesh& { return m; }, {6.2e-5, 4e-3, 1e-6});
}

/// A box's six sides, whose corners are 24 vertices of 8 points.
Mesh box(bool smooth) {
  Mesh m;
  m.points = 8;
  const U sides[6][4]{{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}};
  for (const auto& side : sides) {
    const U first = U(m.vertices.size());
    for (const U p : side) m.shares.push_back(smooth ? p : U(m.shares.size())), m.vertices.push_back(p);
    for (const U k : {0, 1, 2, 0, 2, 3}) m.indices.push_back(first + k);
  }
  return m;
}

TEST_F(ShapesOnTheGpu, VerticesShareANormalWhereTheMeshSays) {
  const Mesh sharp = box(false), smooth = box(true);
  std::vector<Sample> two(2);
  for (int k = 0; k < 2; ++k)
    for (int i = 0; i < 8; ++i) two[k].places.push_back({(i & 1) * 2. - 1 + .2 * k * (i >> 2), (i >> 1 & 1) * 3. - 1, (i >> 2) * (1. + k)});
  Stand s;
  s.all.push_back({s.shape(sharp, two, {{0, 0, 0}, {0, 1, .25f}}, false)});
  s.all.push_back({s.shape(smooth, two, {{0, 0, 0}, {0, 1, .25f}}, false)});
  check(s, [&](std::size_t i) -> const Mesh& { return i ? smooth : sharp; });
  std::shared_ptr<const scene::FrameDescription> shown;
  const auto got = run(s, shown);
  ASSERT_EQ(got.size(), 1u);
  EXPECT_NEAR(std::bit_cast<float>(got[0][5]), -1, 1e-6);  // the first side's own, straight down
}

// What a rig bends: its points where the last joints left them, or as shares of a cage's. Either way as the processor has them, at a step
// of its own and between two, and what is drawn in two slots is worked out from one pose.
TEST_F(ShapesOnTheGpu, WhatARigBends) {
  const U n = 14, joints = 5;
  const Mesh m = grid(n, n);
  std::mt19937 rng(11);
  std::uniform_real_distribution<float> u(-1, 1);
  Stand s;
  for (const bool shared : {false, true}) {
    schema::SkinDataT skin;
    const U cage = shared ? 60 : m.points;
    for (U i = 0; i < 3 * cage; ++i) skin.rest.push_back(.2f * u(rng) + (i % 3 == 0 ? float(i / 3 % (n + 1)) / n : i % 3 == 1 ? float(i / 3 / (n + 1)) / n : 0));
    skin.boxes.assign(6 * joints, 0);
    auto bends = std::make_unique<schema::SkinStageT>();
    bends->joints = std::make_unique<schema::SkinJointsT>();
    bends->joints->begins = {0};
    for (U i = 0; i < cage; ++i) {
      const float w = .5f + .5f * u(rng);
      bends->joints->pulls.push_back(schema::SkinPull(i % joints, w)), bends->joints->pulls.push_back(schema::SkinPull((i * 7 + 1) % joints, 1 - w));
      bends->joints->begins.push_back(U(bends->joints->pulls.size()));
    }
    skin.stages.push_back(std::move(bends));
    if (shared) {
      auto last = std::make_unique<schema::SkinStageT>();
      last->shares = std::make_unique<schema::SkinSharesT>();
      last->shares->begins = {0};
      for (U i = 0; i < m.points; ++i) {
        float left = 1;
        for (U k = 0, all = i % 9; k < all; ++k) {  // from one to nine
          last->shares->of.push_back((i * 5 + 11 * k) % cage), last->shares->share.push_back(.3f * u(rng));
          left -= last->shares->share.back();
        }
        last->shares->of.push_back(i % cage), last->shares->share.push_back(left);
        last->shares->begins.push_back(U(last->shares->of.size()));
      }
      skin.stages.push_back(std::move(last));
    }
    flatbuffers::FlatBufferBuilder fbb;
    fbb.Finish(schema::SkinData::Pack(fbb, &skin));
    const std::vector<std::uint8_t> bytes(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());

    scene::Shape b;
    const auto faces = m.bytes();
    b.mesh = ir::blake3(faces), s.resources[b.mesh] = faces;
    b.skin = ir::blake3(bytes), s.resources[b.skin] = bytes;
    b.points = m.points, b.vertices = m.vertex_count(), b.triangles = U(m.indices.size() / 3), b.step = 1;
    b.at = {{0, 0, 0}, {0, 1, .3f}, {1, 1, 0}}, b.middle = b.at[0];
    for (int k = 0; k < 2; ++k) {
      std::vector<float> bent;
      for (U j = 0; j < joints; ++j)
        for (int i = 0; i < 12; ++i) bent.push_back((i < 9 && i % 4 == 0 ? 1.f : 0.f) + .3f * u(rng));
      b.bent.push_back(std::make_shared<const std::vector<float>>(std::move(bent)));
    }
    std::vector<Sample> plain;
    for (const auto& at : b.at) {
      std::vector<float> bent = *b.bent[at.from], points;
      for (std::size_t i = 0; i < bent.size(); ++i) bent[i] += ((*b.bent[at.to])[i] - bent[i]) * at.share;
      eval::pose_skin(*flatbuffers::GetRoot<schema::SkinData>(bytes.data()), bent, points);
      Sample& k = plain.emplace_back();
      k.place_form = ir::PlaceForm::Floats;
      for (U i = 0; i < m.points; ++i) k.places.push_back({points[3 * i], points[3 * i + 1], points[3 * i + 2]});
    }
    s.all.push_back({b, kNoValue, s.shape(m, plain, {{0, 0, 0}, {1, 1, 0}, {2, 2, 0}}, false)});
  }
  check(s, [&](std::size_t) -> const Mesh& { return m; }, {2e-6, 2e-3, 1e-6});
  check(s, [&](std::size_t) -> const Mesh& { return m; }, {2e-6, 2e-3, 1e-6}, 20'000);
}

// Keys and joints on the card, against the processor's: bones that bend in pieces, joints blended as matrices and as turns, keys that
// are off, points that no key carries and points that nothing pulls, and keys that carry no point at all.
TEST_F(ShapesOnTheGpu, KeysAndJointsBendASkin) {
  const U n = 14, joints = 6, keys = 5;
  const Mesh m = grid(n, n);
  std::mt19937 rng(5);
  std::uniform_real_distribution<float> u(-1, 1);
  Stand s;
  for (const int form : {0, 1, 2, 3, 4}) {  // matrices, turns, keys alone, nothing at all, keys that move nothing
    SCOPED_TRACE(form);
    schema::SkinDataT skin;
    for (U i = 0; i < m.points; ++i) skin.rest.insert(skin.rest.end(), {float(i % (n + 1)) / n, float(i / (n + 1)) / n, .2f * u(rng)});
    if (form < 2) skin.boxes.assign(6 * joints, 0);
    if (form != 3) {
      auto k = std::make_unique<schema::SkinStageT>();
      k->keys = std::make_unique<schema::SkinKeysT>();
      k->keys->first = 1, k->keys->begins = {0};
      for (U key = 0; key < keys; ++key) {
        for (U i = key; form < 4 && i < m.points; i += 2 + key) k->keys->points.push_back(i), k->keys->moves.insert(k->keys->moves.end(), {.1f * u(rng), .1f * u(rng), .1f * u(rng)});
        k->keys->begins.push_back(U(k->keys->points.size()));
      }
      skin.stages.push_back(std::move(k));
    }
    if (form < 2) {
      auto k = std::make_unique<schema::SkinStageT>();
      k->joints = std::make_unique<schema::SkinJointsT>();
      schema::SkinJointsT& j = *k->joints;
      j.turns = form == 1, j.begins = {0};
      j.bends = {schema::SkinBend(3, 2, 1, 0, 0, 0), schema::SkinBend(0, 1, 0, .5f, 0, .25f)};
      for (U i = 0; i < m.points; ++i) {
        const float w = .5f + .4f * u(rng);
        if (i % 11 == 1) j.pulls.push_back(schema::SkinPull(i % joints, 1));
        else if (i % 11) j.pulls.push_back(schema::SkinPull(i % joints, w)), j.pulls.push_back(schema::SkinPull(1u << 31 | i % 2, 1 - w));
        j.begins.push_back(U(j.pulls.size()));
      }
      skin.stages.push_back(std::move(k));
    }
    flatbuffers::FlatBufferBuilder fbb;
    fbb.Finish(schema::SkinData::Pack(fbb, &skin));
    const std::vector<std::uint8_t> bytes(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
    scene::Shape b;
    const auto faces = m.bytes();
    b.mesh = ir::blake3(faces), s.resources[b.mesh] = faces;
    b.skin = ir::blake3(bytes), s.resources[b.skin] = bytes;
    b.points = m.points, b.vertices = m.vertex_count(), b.triangles = U(m.indices.size() / 3), b.step = 1;
    b.at = {{0, 0, 0}, {0, 1, .3f}, {1, 1, 0}}, b.middle = b.at[0];
    for (int k = 0; k < 2; ++k) {
      std::vector<float> bent;
      for (U j = 0; form < 2 && j < joints; ++j)
        for (int i = 0; i < 12; ++i) bent.push_back((i < 9 && i % 4 == 0 ? (j % 2 && i < 8 ? -1.f : 1.f) : 0.f) + .2f * u(rng));  // half of them turned about z by two right angles
      for (U key = 0; key <= keys; ++key) bent.push_back(key == 3 ? 0 : u(rng));
      b.bent.push_back(std::make_shared<const std::vector<float>>(std::move(bent)));
    }
    std::vector<Sample> plain;
    for (const auto& at : b.at) {
      std::vector<float> bent = *b.bent[at.from], points;
      for (std::size_t i = 0; i < bent.size(); ++i) bent[i] += ((*b.bent[at.to])[i] - bent[i]) * at.share;
      eval::pose_skin(*flatbuffers::GetRoot<schema::SkinData>(bytes.data()), bent, points);
      Sample& k = plain.emplace_back();
      k.place_form = ir::PlaceForm::Floats;
      for (U i = 0; i < m.points; ++i) k.places.push_back({points[3 * i], points[3 * i + 1], points[3 * i + 2]});
    }
    s.all.push_back({b, kNoValue, s.shape(m, plain, {{0, 0, 0}, {1, 1, 0}, {2, 2, 0}}, false)});
  }
  check(s, [&](std::size_t) -> const Mesh& { return m; }, {3e-6, 4e-3, 1e-6});
  check(s, [&](std::size_t) -> const Mesh& { return m; }, {3e-6, 4e-3, 1e-6}, 20'000);
}

// Two of one figure stand alike for a moment, and are told by programs of their own: each one's rest is there, for rays' structure of them
// goes from the one or the other's.
TEST_F(ShapesOnTheGpu, TwoThatStandAlikeKeepARestEach) {
  const Mesh m = grid(70, 70);
  ASSERT_GE(m.indices.size() / 3, kRestFrom);
  schema::SkinDataT skin;
  for (U i = 0; i < m.points; ++i) skin.rest.insert(skin.rest.end(), {float(i % 71) / 70, float(i / 71) / 70, 0});
  skin.boxes = {0, 0, 0, 1, 1, 0};
  skin.stages.push_back(std::make_unique<schema::SkinStageT>());
  skin.stages[0]->joints = std::make_unique<schema::SkinJointsT>();
  skin.stages[0]->joints->begins = {0};
  for (U i = 0; i < m.points; ++i) skin.stages[0]->joints->pulls.push_back(schema::SkinPull(0, 1)), skin.stages[0]->joints->begins.push_back(i + 1);
  flatbuffers::FlatBufferBuilder fbb;
  fbb.Finish(schema::SkinData::Pack(fbb, &skin));
  const std::vector<std::uint8_t> bytes(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
  const auto faces = m.bytes();
  std::map<ir::Hash, std::vector<std::uint8_t>> resources{{ir::blake3(faces), faces}, {ir::blake3(bytes), bytes}};
  const auto at = [](float x) { return std::make_shared<const std::vector<float>>(std::vector<float>{1, 0, 0, 0, 1, 0, 0, 0, 1, x, 0, 0}); };
  view3d::TestStore store(*dev_);
  scene::DescriptionBuilder db;
  scene::View v;
  v.frame_size = {64, 36}, v.steps.assign(1, scene::CameraStep{});
  db.view(v);
  std::vector<scene::Shape> all;
  for (const float rest : {0.f, .5f, 0.f}) {
    scene::Shape b;
    b.mesh = ir::blake3(faces), b.skin = ir::blake3(bytes), b.points = m.points, b.vertices = m.vertex_count(), b.triangles = U(m.indices.size() / 3), b.step = 1;
    b.at = {{0, 0, 0}}, b.middle = b.at[0], b.bent = {at(1)}, b.bent_rest = at(rest);
    scene::Draw3 d;
    d.kind = scene::Draw3::Kind::Shape, d.mesh = b.mesh, d.shape = std::make_shared<const scene::Shape>(b);
    d.model = {scene::Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
    db.draw3(d);
    all.push_back(std::move(b));
  }
  const auto shown = db.finish();
  const scene::Scene3* scene = shown->scene3.get();
  const auto data = FrameData::make(*scene, Residents::of(store, {&scene, 1}, [&](const ir::Hash& h) { return std::span<const std::uint8_t>(resources.at(h)); }, nullptr, true));
  ASSERT_EQ(groups_of(*scene).size(), 1u);
  for (const scene::Shape& b : all) EXPECT_NE(data->find(shape_hash(at_rest(b))), nullptr) << (*b.bent_rest)[9];
}

// What has no side at all still has a normal of length one, and triangles whose sides cancel out take the largest one's.
TEST_F(ShapesOnTheGpu, NothingHasANormalThatIsNone) {
  Mesh m;
  m.points = 7;
  m.indices = {0, 1, 2, 0, 2, 1, 3, 3, 3, 4, 5, 6};
  Sample one;
  one.places = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {5, 5, 5}, {0, 0, 1}, {1, 0, 1}, {2, 0, 1}};
  Stand s;
  s.all.push_back({s.shape(m, {one}, {{0, 0, 0}}, false)});
  std::shared_ptr<const scene::FrameDescription> shown;
  const auto got = run(s, shown);
  ASSERT_EQ(got.size(), 1u);
  for (U v = 0; v < 7; ++v) {
    double sum = 0;
    for (U k = 3; k < 6; ++k) sum += std::pow(double(std::bit_cast<float>(got[0][6 * v + k])), 2);
    EXPECT_NEAR(sum, 1, 1e-5) << v;
  }
  for (U v = 0; v < 3; ++v) EXPECT_NEAR(std::fabs(std::bit_cast<float>(got[0][6 * v + 5])), 1, 1e-6) << v;
}

TEST_F(ShapesOnTheGpu, NormalsThatTheSamplesBringAreMixed) {
  const U n = 12;
  Mesh m = grid(n, n);
  std::vector<Sample> two{wave(m, n, 0), wave(m, n, .25)};
  std::mt19937 rng(3);
  std::uniform_real_distribution<double> u(-1, 1);
  const auto unit = [](P3 v) {
    const double l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    return P3{v[0] / l, v[1] / l, v[2] / l};
  };
  for (Sample& k : two)
    for (U i = 0; i < m.points; ++i) k.normals.push_back(unit({u(rng), u(rng), i % 2 ? 1.2 + u(rng) : -1.2 + u(rng)}));
  Stand s;
  s.all.push_back({s.shape(m, two, {{0, 0, 0}, {0, 1, .4f}, {1, 1, 0}}, true)});
  check(s, [&](std::size_t) -> const Mesh& { return m; }, {1e-6, 2e-4, 1e-6}, 0, [&](std::size_t, std::size_t step) {
    const double w = std::array{0., double(.4f), 1.}[step];
    std::vector<P3> out;
    for (U i = 0; i < m.points; ++i) {
      const P3 &a = two[0].normals[i], &b = two[1].normals[i];
      out.push_back(unit({std::lerp(a[0], b[0], w), std::lerp(a[1], b[1], w), std::lerp(a[2], b[2], w)}));
    }
    return out;
  });
}

// A sample that is not what its mesh reads is refused by name before anything is drawn.
TEST_F(ShapesOnTheGpu, SamplesThatDoNotFitAreRefused) {
  const Mesh m = grid(4, 4), other = grid(5, 5);
  const auto refused = [&](const std::function<void(Stand&)>& make, const std::string& says) {
    Stand s;
    make(s);
    view3d::TestStore store(*dev_);
    scene::DescriptionBuilder db;
    scene::View v;
    v.frame_size = {64, 36}, v.steps.assign(1, scene::CameraStep{});
    db.view(v);
    scene::Draw3 d;
    d.kind = scene::Draw3::Kind::Shape, d.mesh = s.all[0].shape.mesh, d.shape = std::make_shared<const scene::Shape>(s.all[0].shape);
    d.model = {scene::Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
    if (s.all[0].value != kNoValue) {
      d.color_by.emplace();
      d.color_by->value = schema::SurfaceValue::Vertex, d.color_by->output = s.all[0].value;
    }
    db.draw3(d);
    const auto shown = db.finish();
    const scene::Scene3* scene = shown->scene3.get();
    try {
      FrameData::make(*scene, Residents::of(store, {&scene, 1}, [&](const ir::Hash& h) { return std::span<const std::uint8_t>(s.resources.at(h)); },
                                            std::make_shared<const Blobs>(s.blobs), false));
      ADD_FAILURE() << "taken: " << says;
    } catch (const std::exception& e) {
      EXPECT_NE(std::string(e.what()).find(says), std::string::npos) << e.what();
    }
  };
  refused([&](Stand& s) { s.all.push_back({s.shape(m, {wave(other, 5, 0)}, {{0, 0, 0}}, true)}); }, "has 36 points, and its mesh 25");
  refused([&](Stand& s) { s.all.push_back({s.shape(m, {wave(m, 4, 0)}, {{0, 0, 0}}, true), 3}); }, "has no value 3");
  refused([&](Stand& s) { s.all.push_back({s.shape(m, {wave(m, 4, 0)}, {{0, 0, 0}}, true)}), s.blobs.all.clear(); }, "no blob");
  refused([&](Stand& s) { s.all.push_back({s.shape(m, {wave(m, 4, 0)}, {{0, 0, 0}}, true)}), s.blobs.all.begin()->second[0] = 'x'; }, "SHAPE_INVALID");
}

}  // namespace
}  // namespace palladion::render::shapes::testing
