// engine.expr_surface's declaration is D15's, term by term (a cross-lane contract: the terms enter the kind's hash), its
// form is D16's, and a frame's surfaces are shared out among its nodes as D23 states (groups.h).
#include <gtest/gtest.h>

#include <bit>
#include <set>

#include "palladion/graph/registry.h"
#include "palladion/render/exprnodes/groups.h"
#include "palladion/render/exprnodes/kind.h"

namespace palladion::render::exprnodes {
namespace {

using namespace graph;

TEST(ExprKind, IsDeclaredAsD15States) {
  Registry r;
  register_kind(r);
  for (const char* id : {"engine.expr_surface", "engine.expr_patches"}) {  // which makes the same of surfaces cut by the picture
    SCOPED_TRACE(id);
  const NodeKind* k = r.kind(id);
  ASSERT_NE(k, nullptr);
  EXPECT_EQ(k->stage, Stage::Data);
  EXPECT_EQ(k->conversion, Conversion::None);
  EXPECT_EQ(k->scene_form, SceneForm::None);
  const bool fields = k->id == "engine.expr_surface";  // the other kind's formulas read none
  ASSERT_EQ(k->inputs.size(), fields ? 1u : 0u);
  if (fields) {
    EXPECT_TRUE(k->inputs[0].list) << "what is made in the frame for the fields its formulas read";
  }
  ASSERT_EQ(k->params.size(), fields ? 2u : 1u);
  if (fields) {
    EXPECT_TRUE(k->params[1].shape) << "whether they read any";
  }
  EXPECT_EQ(k->params[0].name, "surfaces");
  EXPECT_EQ(k->params[0].type, ParamType::Hash);
  EXPECT_FALSE(k->params[0].shape) << "a value";
  const ProductType t = k->output(TypeArgs{k, {}, {}});
  EXPECT_EQ(t.domain, Domain::Data);
  EXPECT_EQ(t.structure, Structure::Records);
  EXPECT_EQ(t.coverage, Coverage::None);
  EXPECT_FALSE(k->ids);
  EXPECT_FALSE(k->identity);
  EXPECT_FALSE(k->reach);
  EXPECT_FALSE(k->entity);
  EXPECT_EQ(k->reuse, Reuse::Shared);
  EXPECT_FALSE(k->stochastic);
  EXPECT_FALSE(k->frame_cache);
  }
}

TEST(ExprKind, TheFormIsOneByteComponentOfFourByteRecordsRegisteredOnce) {
  Registry r;
  ensure_streams_form(r);
  const Form* f = r.form("expr.streams.v1");
  ASSERT_NE(f, nullptr);
  ASSERT_EQ(f->components.size(), 1u);
  EXPECT_EQ(f->components[0].kind, gpu::SlotKind::Bytes);
  EXPECT_EQ(f->components[0].record_bytes, 4u);
  EXPECT_TRUE(bytes_only(*f));
  EXPECT_NO_THROW(ensure_streams_form(r));
  Registry other;
  Component c = f->components[0];
  c.record_bytes = 8;
  ASSERT_TRUE(other.add_form({"expr.streams.v1", {c}, ""}));
  EXPECT_THROW(ensure_streams_form(other), std::logic_error);
}

/// A draw of a formula: a grid of u x v, and what its leaves hold (one leaf where any).
scene::Draw3 surface(std::uint32_t u, std::uint32_t v, std::vector<float> leaves) {
  scene::Draw3 d;
  d.kind = scene::Draw3::Kind::Kernel;
  d.kernel.outputs = {3, 1, 4};
  d.kernel.leaf_count = leaves.empty() ? 0 : 1;
  d.kernel.params = std::move(leaves);
  d.kernel.u_samples = u, d.kernel.v_samples = v;
  d.kernel.domain = {0, 1, -1, 2};
  return d;
}
/// In runs of three, which no group shows.
scene::Scene3 scene_of(const std::vector<scene::Draw3>& draws) {
  scene::Scene3 s;
  for (std::size_t k = 0; k < draws.size(); k += 3)
    s.add(scene::make_run3({draws.begin() + std::ptrdiff_t(k), draws.begin() + std::ptrdiff_t(std::min(k + 3, draws.size()))}));
  return s;
}
std::vector<std::uint32_t> draws_of(const Group& g) {
  std::vector<std::uint32_t> out;
  for (const Member& m : g.members) out.push_back(m.draw);
  return out;
}

// The small surfaces share two nodes, those with leaves and those without; one of kAloneBytes or more, and one that
// abi.h cannot lay out, has a node of its own; an empty grid and a mesh have none.
TEST(ExprGroups, SurfacesAreSharedOutByTheirLeavesAndTheirSize) {
  std::vector<scene::Draw3> draws{surface(4, 4, {1, 2}), surface(9, 5, {}), surface(256, 256, {1}), scene::Draw3{},
                                  surface(0, 5, {1}), surface(3, 7, {1}), surface(5, 1, {1}), surface(2, 2, {})};
  const scene::Scene3 s = scene_of(draws);
  const std::vector<Group> groups = groups_of(s);
  ASSERT_EQ(groups.size(), 4u);
  using Draws = std::vector<std::uint32_t>;
  EXPECT_EQ(draws_of(groups[0]), (Draws{0, 5}));
  EXPECT_EQ(draws_of(groups[1]), (Draws{1, 7}));
  EXPECT_EQ(draws_of(groups[2]), (Draws{2})) << "3.4 MB";
  EXPECT_EQ(draws_of(groups[3]), (Draws{6})) << "a grid of one row";
  for (const Group& g : {groups[0], groups[1], groups[2]}) {
    std::uint64_t at = 0;
    for (const Member& m : g.members) {
      const scene::Kernel& k = s.draw(m.draw).kernel;
      EXPECT_EQ(m.layout, streams_layout(k.u_samples, k.v_samples, leaf_steps(k)));
      EXPECT_EQ(m.offset, at) << "one after another";
      at += m.layout.bytes();
    }
    EXPECT_EQ(g.bytes, at);
  }
  // What cannot be laid out changes no other surface's node.
  draws[6].kernel.u_samples = 0;
  const scene::Scene3 sound = scene_of(draws);
  const std::vector<Group> without = groups_of(sound);
  ASSERT_EQ(without.size(), 3u);
  for (std::size_t i = 0; i < 3; ++i) EXPECT_EQ(group_hash(sound, without[i]), group_hash(s, groups[i]));
}

// The same surface in several places is evaluated once: they share its streams, and the node is what it is with one.
TEST(ExprGroups, ASurfaceDrawnAgainSharesItsStreams) {
  const scene::Draw3 a = surface(4, 4, {0.0f}), b = surface(3, 7, {1});
  std::vector<scene::Draw3> draws{a, b, a, surface(4, 4, {-0.0f}), b};
  draws[2].model = {scene::Mat4{2}};
  const std::vector<Group> groups = groups_of(scene_of(draws));
  ASSERT_EQ(groups.size(), 1u);
  const auto& m = groups[0].members;
  ASSERT_EQ(m.size(), 5u);
  EXPECT_EQ(m[2].offset, m[0].offset);
  EXPECT_EQ(m[4].offset, m[1].offset);
  EXPECT_EQ((std::vector<bool>{m[0].again, m[1].again, m[2].again, m[3].again, m[4].again}), (std::vector<bool>{0, 0, 1, 0, 1}));
  EXPECT_EQ(groups[0].bytes, m[3].offset + m[3].layout.bytes()) << "another bit is another surface";
  draws.erase(draws.begin() + 3);
  const scene::Scene3 one = scene_of({a, b}), many = scene_of(draws);
  EXPECT_EQ(group_hash(many, groups_of(many)[0]), group_hash(one, groups_of(one)[0]));
}

/// That surface, cut by the picture into so many patches.
scene::Draw3 cut(scene::Draw3 d, std::uint32_t patches, std::uint32_t edges, std::uint8_t name) {
  auto p = std::make_shared<scene::Patches>();
  p->count = patches, p->edges = edges, p->hash.bytes[0] = name;
  d.kernel.bases = {1, 1}, d.kernel.u_samples = 17, d.kernel.v_samples = 17 * patches, d.kernel.patches = std::move(p);
  return d;
}

// A surface cut by the picture is another node kind's, which evaluates such alone, and is laid out as its patches are.
TEST(ExprGroups, SurfacesCutByThePictureHaveNodesOfTheirOwn) {
  const scene::Draw3 a = surface(4, 4, {1}), b = cut(a, 3, 2, 1), c = cut(a, 3, 2, 2);
  const scene::Scene3 s = scene_of({a, b, a, c, b});
  const std::vector<Group> groups = groups_of(s);
  ASSERT_EQ(groups.size(), 2u);
  EXPECT_EQ(draws_of(groups[0]), (std::vector<std::uint32_t>{0, 2}));
  EXPECT_FALSE(groups[0].patches);
  EXPECT_EQ(draws_of(groups[1]), (std::vector<std::uint32_t>{1, 3, 4}));
  EXPECT_TRUE(groups[1].patches);
  EXPECT_EQ(groups[1].members[1].layout, patches_layout(3, 2, 1));
  EXPECT_EQ(groups[1].members[1].offset, patches_layout(3, 2, 1).bytes()) << "other patches are another surface";
  EXPECT_TRUE(groups[1].members[2].again);
  const auto hash = [&](const scene::Draw3& d) {
    const scene::Scene3 one = scene_of({d});
    return group_hash(one, groups_of(one)[0]);
  };
  EXPECT_NE(hash(b), hash(c));
  EXPECT_EQ(hash(b), hash(cut(a, 3, 2, 1)));
}

// The hash is of all that an evaluation reads, bit for bit, and of nothing else.
TEST(ExprGroups, TheHashIsOfWhatIsRead) {
  const auto hash = [](const auto& change) {
    std::vector<scene::Draw3> draws{surface(4, 4, {0.0f, 2}), surface(3, 7, {1})};
    change(draws);
    const scene::Scene3 s = scene_of(draws);
    const std::vector<Group> groups = groups_of(s);
    EXPECT_EQ(groups.size(), 1u);
    return group_hash(s, groups[0]);
  };
  using Draws = std::vector<scene::Draw3>;
  const auto with_nan = [&](std::uint32_t bits) {
    return hash([&](Draws& d) { d[0].kernel.params[0] = std::bit_cast<float>(bits); });
  };
  const std::vector<ir::Hash> hashes = {
      hash([](Draws&) {}),
      hash([](Draws& d) { d[0].kernel.kernel.bytes[0] = 1; }),
      hash([](Draws& d) { std::swap(d[0].kernel.outputs[0], d[0].kernel.outputs[1]); }),
      hash([](Draws& d) { std::swap(d[0].kernel.u_samples, d[1].kernel.u_samples); }),
      hash([](Draws& d) { d[0].kernel.domain[0] = -0.0f; }),
      hash([](Draws& d) { d[0].kernel.params[0] = -0.0f; }),
      hash([](Draws& d) { d[1].kernel.params[0] = 5; }),
      hash([](Draws& d) { std::swap(d[0], d[1]); }),
      hash([](Draws& d) { d.pop_back(); }),
      with_nan(0x7fc00000u),
      with_nan(0x7fc00001u),
  };
  EXPECT_EQ(std::set<ir::Hash>(hashes.begin(), hashes.end()).size(), hashes.size());
  EXPECT_EQ(hashes[0], hash([](Draws& d) {
              d[0].model = {scene::Mat4{1}};
              d[0].material.base_color = {1, 0, 0, 1};
              d[0].entity = 7;
              d.insert(d.begin(), scene::Draw3{});  // a mesh before them
            }));
}

}  // namespace
}  // namespace palladion::render::exprnodes
