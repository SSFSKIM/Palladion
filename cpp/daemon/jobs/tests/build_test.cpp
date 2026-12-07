// The build job's stages without a daemon: a composed equation and text typeset into the
// package in frame units, the library's refusals as registered diagnostics with the node's
// source line, and the call counter FD3's closure is shown by.
#include <gtest/gtest.h>

#include <array>
#include <filesystem>
#include <fstream>
#include <unistd.h>

#include "palladion/daemon/jobs/build.h"
#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "scene_build.h"

namespace jobs = palladion::daemon::jobs;
namespace et = palladion::eval::test;
namespace ir = palladion::ir;
namespace S = palladion::schema;

namespace {

std::uint32_t typeset_node(et::Package& p, bool math, std::string source, double size, std::uint32_t line = 0) {
  S::TextStyleT style;
  style.font_size = size;
  style.weight = 400;
  S::NodeKindUnion k;
  if (math) {
    S::EquationT e;
    e.source = std::move(source);
    e.style = std::make_unique<S::TextStyleT>(style);
    k.Set(std::move(e));
  } else {
    S::TextT t;
    t.source = std::move(source);
    t.style = std::make_unique<S::TextStyleT>(style);
    k.Set(std::move(t));
  }
  const std::uint32_t n = p.add(std::move(k), 0, math ? "MathTex" : "Text");
  if (line) p.pkg->composition->nodes[n]->provenance = et::at_line(line);
  return n;
}

et::Package scene(double size) {
  et::Package p;
  typeset_node(p, true, "e^{i\\pi} + 1 = 0", size);
  typeset_node(p, false, "A composed label", size);
  p.t().root = p.seq({p.frames(2)});
  return p;
}

std::optional<ir::BuiltPackage> build(et::Package& p, ir::Diagnostics& d) {
  return jobs::build_package(p.wire(), d);
}

TEST(BuildJob, TypesetsIntoFrameUnits) {
  ir::Diagnostics d;
  et::Package small = scene(0.5), large = scene(1.0);
  const std::uint64_t before = jobs::typeset_calls();
  auto a = build(small, d);
  ASSERT_TRUE(a) << et::messages(d);
  auto b = build(large, d);
  ASSERT_TRUE(b) << et::messages(d);
  EXPECT_EQ(jobs::typeset_calls(), before + 2) << "one batch a build";

  auto ca = ir::parse_container(a->file, ir::Verify::Full, d);
  auto cb = ir::parse_container(b->file, ir::Verify::Full, d);
  ASSERT_TRUE(ca && cb);
  const auto* ta = ca->package()->baked()->typeset();
  const auto* tb = cb->package()->baked()->typeset();
  ASSERT_TRUE(ta && tb);
  ASSERT_EQ(ta->size(), 2u);
  for (std::uint32_t i = 0; i < 2; ++i) {
    EXPECT_GT(ta->Get(i)->width(), 0);
    EXPECT_DOUBLE_EQ(tb->Get(i)->width(), 2 * ta->Get(i)->width());
    EXPECT_DOUBLE_EQ(tb->Get(i)->height(), 2 * ta->Get(i)->height());
  }
  // The package renders with no typesetting: the evaluator draws the outline resources.
  auto e = palladion::eval::SceneEvaluator::create(*cb, d);
  ASSERT_TRUE(e) << et::messages(d);
  const palladion::eval::EvaluatedScene s = e->evaluate(0);
  for (std::uint32_t node : {1u, 2u}) {
    EXPECT_EQ(s.nodes[node].geometry.kind, palladion::eval::NodeGeometry::Kind::PathResource);
    EXPECT_FALSE(s.nodes[node].bounds.empty());
  }
  // The equation's ink is about as wide as the box the library reported for it.
  const double ink = s.nodes[1].bounds.max[0] - s.nodes[1].bounds.min[0];
  EXPECT_NEAR(ink, tb->Get(0)->width(), 0.2 * tb->Get(0)->width());
}

TEST(BuildJob, RefusalNamesNodeAndLine) {
  et::Package p;
  typeset_node(p, true, "x + \\text{\xe4\xb8\xad}", 1.0, 42);  // a CJK character in \text{}
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  EXPECT_FALSE(build(p, d));
  ASSERT_TRUE(d.contains("TYPESET_GLYPH")) << et::messages(d);
  const ir::Diagnostic& x = d.items().front();
  EXPECT_EQ(x.line, 42u);
  EXPECT_NE(x.node_id, 0u);
  EXPECT_NE(x.message.find("PLD_TS_ERR_GLYPH"), std::string::npos) << x.message;
}

TEST(BuildJob, SceneWithoutTextMakesNoCall) {
  et::Package p;
  p.path(0, et::unit_square());
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  const std::uint64_t before = jobs::typeset_calls();
  EXPECT_TRUE(build(p, d)) << et::messages(d);
  EXPECT_EQ(jobs::typeset_calls(), before);
}

// A blob named by digest `fill` repeated, of `size` bytes, with a role.
void name_blob(et::Package& p, std::uint8_t fill, std::uint64_t size, std::string role) {
  std::array<std::uint8_t, 32> bytes;
  bytes.fill(fill);
  auto b = std::make_unique<S::BlobT>();
  b->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const std::uint8_t, 32>(bytes));
  b->size = size;
  b->role = std::move(role);
  p.pkg->blobs.push_back(std::move(b));
}

struct Store {
  std::filesystem::path root =
      std::filesystem::temp_directory_path() / ("k9-blobs-" + std::to_string(::getpid()));
  Store() { std::filesystem::remove_all(root); }
  ~Store() { std::filesystem::remove_all(root); }
  void put(std::uint8_t fill, std::size_t size) {
    std::string id(64, '0');
    for (std::size_t i = 0; i < 64; ++i) id[i] = "0123456789abcdef"[(i % 2 ? fill & 15 : fill >> 4)];
    const auto p = jobs::blob_path(root, "sha256:" + id);
    std::filesystem::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << std::string(size, 'x');
  }
};

et::Package with_blobs() {
  et::Package p;
  p.path(0, et::unit_square());
  p.t().root = p.seq({p.frames(1)});
  name_blob(p, 0x1a, 5, "narration");
  name_blob(p, 0x2b, 0, "");
  return p;
}

TEST(BlobStage, PresentBlobsBuildAndAreListed) {
  Store s;
  s.put(0x1a, 5);
  s.put(0x2b, 3);  // the package states no size: any size is accepted
  et::Package p = with_blobs();
  ir::Diagnostics d;
  auto built = jobs::build_package(p.wire(), d, {.threads = 0, .blob_root = s.root});
  ASSERT_TRUE(built) << et::messages(d);
  ir::Diagnostics dd;
  auto c = ir::parse_container(built->file, ir::Verify::Structure, dd);
  ASSERT_TRUE(c) << et::messages(dd);
  const auto list = jobs::list_blobs(*c->package(), s.root);
  ASSERT_EQ(list.size(), 2u);
  EXPECT_EQ(list[0].id, "sha256:1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a");
  EXPECT_EQ(list[0].role, "narration");
  EXPECT_EQ(list[0].size, 5u);
  EXPECT_TRUE(list[0].present && list[1].present);
  EXPECT_EQ(list[1].stored, 3u);
  // Listed with no store, nothing is present.
  EXPECT_FALSE(jobs::list_blobs(*c->package(), {})[0].present);
}

TEST(BlobStage, MissingAndMismatchedBlobsStopTheBuild) {
  Store s;
  s.put(0x1a, 4);  // the package says 5
  et::Package p = with_blobs();
  ir::Diagnostics d;
  EXPECT_FALSE(jobs::build_package(p.wire(), d, {.threads = 0, .blob_root = s.root}));
  ASSERT_TRUE(d.contains("LOCK_BLOB_MISMATCH")) << et::messages(d);
  ASSERT_TRUE(d.contains("LOCK_BLOB_MISSING")) << et::messages(d);
  for (const ir::Diagnostic& x : d.items()) {
    if (x.code->code == std::string_view("LOCK_BLOB_MISMATCH"))
      EXPECT_NE(x.message.find("(narration)"), std::string::npos) << x.message;
    else
      EXPECT_NE(x.message.find("2b2b"), std::string::npos) << x.message;
  }
  ir::Diagnostics none;
  EXPECT_FALSE(jobs::build_package(p.wire(), none));
  EXPECT_NE(et::messages(none).find("no blob root"), std::string::npos) << et::messages(none);
}

}  // namespace
