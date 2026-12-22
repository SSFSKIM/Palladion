// engine.expr_surface's declaration is D15's, term by term (a cross-lane contract: N3's wiring makes these nodes and the
// terms enter the kind hashes), its form is D16's, and a described kernel draw becomes the node D15 states.
#include <gtest/gtest.h>

#include <cstring>

#include "palladion/graph/registry.h"
#include "palladion/render/exprnodes/kind.h"

namespace palladion::render::exprnodes {
namespace {

using namespace graph;

TEST(ExprKind, IsDeclaredAsD15States) {
  Registry r;
  register_kind(r);
  const NodeKind* k = r.kind("engine.expr_surface");
  ASSERT_NE(k, nullptr);
  EXPECT_EQ(k->stage, Stage::Data);
  EXPECT_EQ(k->conversion, Conversion::None);
  EXPECT_EQ(k->scene_form, SceneForm::None);
  EXPECT_TRUE(k->inputs.empty());
  struct P {
    const char* name;
    ParamType type;
    std::uint8_t count;
  };
  const P want[] = {{"kernel", ParamType::Hash, 1},    {"outputs", ParamType::Hash, 1},  {"u_samples", ParamType::U32, 1},
                    {"v_samples", ParamType::U32, 1},  {"domain", ParamType::F32, 4},    {"leaf_count", ParamType::U32, 1},
                    {"leaf_steps", ParamType::U32, 1}, {"leaves", ParamType::Hash, 1}};
  ASSERT_EQ(k->params.size(), std::size(want));
  for (std::size_t i = 0; i < std::size(want); ++i) {
    SCOPED_TRACE(want[i].name);
    EXPECT_EQ(k->params[i].name, want[i].name);
    EXPECT_EQ(k->params[i].type, want[i].type);
    if (want[i].type == ParamType::F32) EXPECT_EQ(k->params[i].count, want[i].count);
    EXPECT_FALSE(k->params[i].shape) << "every parameter is a value";
  }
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

// The two hashes: BLAKE3-256 of the u32 / f32 values, little-endian, in order. Order and every bit count: -0.0 and a
// NaN payload are not canonicalised.
TEST(ExprKind, OutputsAndLeavesHashTheirLittleEndianWordsInOrder) {
  const std::uint32_t o[] = {7, 2, 9};
  const std::uint8_t ob[] = {7, 0, 0, 0, 2, 0, 0, 0, 9, 0, 0, 0};
  EXPECT_EQ(outputs_hash(o), ir::blake3(ob));
  const std::uint32_t swapped[] = {2, 7, 9};
  EXPECT_NE(outputs_hash(o), outputs_hash(swapped));
  const float zero[] = {0.0f}, negzero[] = {-0.0f};
  EXPECT_NE(leaves_hash(zero), leaves_hash(negzero));
  float nan1, nan2;
  const std::uint32_t n1 = 0x7fc00000u, n2 = 0x7fc00001u;
  std::memcpy(&nan1, &n1, 4);
  std::memcpy(&nan2, &n2, 4);
  EXPECT_NE(leaves_hash(std::span(&nan1, 1)), leaves_hash(std::span(&nan2, 1)));
}

TEST(ExprKind, ADescribedDrawIsItsNode) {
  scene::Kernel k;
  k.kernel = ir::blake3(std::span<const std::uint8_t>());
  k.outputs = {3, 1, 4};
  k.leaf_count = 2;
  k.params = {1, 2, 3, 4, 5, 6};
  k.u_samples = 9;
  k.v_samples = 5;
  k.domain = {0, 1, -1, 2};
  const Described d = describe(k);
  const Values v = values_of(d.params);
  EXPECT_EQ(v.kernel, k.kernel);
  EXPECT_EQ(v.outputs, outputs_hash(k.outputs));
  EXPECT_EQ(v.u, 9u);
  EXPECT_EQ(v.v, 5u);
  EXPECT_EQ(v.domain[2], -1.0f);
  EXPECT_EQ(v.leaf_count, 2u);
  EXPECT_EQ(v.leaf_steps, 3u);
  EXPECT_EQ(v.leaves, leaves_hash(k.params));
  k.params = {1, 2};  // collapsed: every step reads slot 0
  EXPECT_EQ(values_of(describe(k).params).leaf_steps, 1u);
  k.leaf_count = 0;
  k.params = {};
  EXPECT_EQ(values_of(describe(k).params).leaf_steps, 1u);
}

}  // namespace
}  // namespace palladion::render::exprnodes
