// The daemon's static read and a full build of the same IR. The read must keep the
// build's parent-local doubles, even when tree order and composition order differ.
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "layout_fixtures.h"
#include "palladion/daemon/core/jobs.h"
#include "palladion/daemon/wire/measure_generated.h"

namespace {

namespace d = palladion::daemon;
namespace W = d::wire;
namespace jt = d::jobs::test;
namespace et = palladion::eval::test;
namespace ir = palladion::ir;
namespace S = palladion::schema;

const d::JobRegistry& registry() {
  static const d::JobRegistry r = [] {
    d::JobRegistry r;
    d::run_registrars(r);
    return r;
  }();
  return r;
}

struct Reply {
  d::Bytes bytes;
  const W::LayoutReply* operator->() const { return flatbuffers::GetRoot<W::LayoutReply>(bytes.data()); }
};

Reply query(const std::vector<d::Bytes>& resources, const std::vector<std::uint32_t>& nodes) {
  const auto* job = registry().find("layout_boxes");
  if (!job) throw std::runtime_error("no layout_boxes job is registered");
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreateLayoutRequestDirect(b, &nodes));
  const d::Bytes payload(b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize());
  EXPECT_TRUE(job->verify(payload));
  const d::Roots roots;
  auto answer = job->run({"layout_boxes", roots, payload, resources, {}});
  EXPECT_TRUE(answer.resources.empty());
  flatbuffers::Verifier v(answer.payload.data(), answer.payload.size());
  if (!v.VerifyBuffer<W::LayoutReply>(nullptr)) throw std::runtime_error("not a LayoutReply");
  return {std::move(answer.payload)};
}

TEST(LayoutBoxes, WrappedColumnAndGroupMatchEveryBakedBit) {
  et::Package p;
  const auto row = jt::flex(p, 0, et::constant({0.25}), S::FlexAlign::Start);
  const auto col = jt::flex(p, row, et::constant({0}), S::FlexAlign::Stretch, S::FlexDirection::Column);
  p.pkg->composition->nodes[col]->kind.AsFlexContainer()->width = et::constant({4});
  const auto group = p.group(row);
  p.path(group, et::unit_square());
  const auto text = jt::text(p, col, "A short sentence that sets on several lines");
  const auto square = p.path(col, et::unit_square());
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics diagnostics;
  const auto built = jt::build(p, diagnostics);
  ASSERT_TRUE(built) << et::messages(diagnostics);
  EXPECT_TRUE(built->of(row).empty());  // root is measured, never packaged
  ASSERT_GT(built->typeset(text)->height() + built->typeset(text)->depth(), 2 * jt::kTextEm);
  const std::vector<std::uint32_t> order{row, col, text, square, group};
  const Reply r = query({p.wire()}, order);
  ASSERT_NE(r->boxes(), nullptr);
  ASSERT_EQ(r->boxes()->size(), order.size());
  ASSERT_NE(r->text_ink(), nullptr);
  ASSERT_EQ(r->text_ink()->size(), 1u);
  const auto& ink = *r->text_ink()->Get(0);
  EXPECT_EQ(ink.node(), text);
  EXPECT_GT(ink.y1() - ink.y0(), 2 * jt::kTextEm);  // several lines, not the unwrapped run
  for (std::uint32_t i = 1; i < order.size(); ++i) {
    SCOPED_TRACE(order[i]);
    const auto placed = built->of(order[i]);
    ASSERT_EQ(placed.size(), 1u);
    const auto& expected = *placed[0];
    const auto& box = *r->boxes()->Get(i);
    auto bits = [](double x) { return std::bit_cast<std::uint64_t>(x); };
    EXPECT_EQ(bits(box.x0()), bits(expected.min()->x()));
    EXPECT_EQ(bits(box.y0()), bits(expected.min()->y()));
    EXPECT_EQ(bits(box.x1()), bits(expected.max()->x()));
    EXPECT_EQ(bits(box.y1()), bits(expected.max()->y()));
    EXPECT_EQ(bits(box.origin_x()), bits(expected.origin()->x()));
    EXPECT_EQ(bits(box.origin_y()), bits(expected.origin()->y()));
    EXPECT_EQ(bits(box.baseline()), bits(expected.baseline()));
  }
  const auto& root = *r->boxes()->Get(0);
  EXPECT_EQ(root.x0(), -3.125);
  EXPECT_EQ(root.x1(), 3.125);
  EXPECT_EQ(root.y1(), -root.y0());
  EXPECT_EQ(root.y1(), r->boxes()->Get(1)->y1());
  EXPECT_EQ(root.origin_x(), 0);
  EXPECT_EQ(root.origin_y(), 0);
  EXPECT_NEAR(root.baseline(), r->boxes()->Get(1)->baseline(), 1e-6);
}

TEST(LayoutBoxes, EmptyGridHasItsOwnSizeAndBottomBaseline) {
  et::Package p;
  const auto grid = jt::grid(p, 0, 1, 1, et::constant({0}), et::constant({0}));
  auto& spec = *p.pkg->composition->nodes[grid]->kind.AsGridContainer();
  spec.width = et::constant({5});
  spec.height = et::constant({3});
  p.t().root = p.seq({p.frames(1)});
  const Reply r = query({p.wire()}, {grid});
  ASSERT_NE(r->boxes(), nullptr);
  ASSERT_EQ(r->boxes()->size(), 1u);
  const auto& root = *r->boxes()->Get(0);
  EXPECT_EQ(root.x0(), -2.5);
  EXPECT_EQ(root.y0(), -1.5);
  EXPECT_EQ(root.x1(), 2.5);
  EXPECT_EQ(root.y1(), 1.5);
  EXPECT_EQ(root.baseline(), -1.5);
}

TEST(LayoutBoxes, RepliesInRequestOrderNotFlowOrder) {
  et::Package p;
  const auto row = jt::flex(p, 0, et::constant({0}));
  const auto a = p.path(row, et::unit_square()), b = p.path(row, et::unit_square());
  auto& item = p.pkg->composition->nodes[b]->layout_item;
  item = std::make_unique<S::LayoutItemT>();
  item->order = -1;
  p.t().root = p.seq({p.frames(1)});
  const Reply r = query({p.wire()}, {row, a, b});
  ASSERT_NE(r->boxes(), nullptr);
  ASSERT_EQ(r->boxes()->size(), 3u);
  EXPECT_EQ(r->boxes()->Get(1)->origin_x(), 1);
  EXPECT_EQ(r->boxes()->Get(2)->origin_x(), -1);
}

TEST(LayoutBoxes, ReplayableButRejectsBadEnvelopesAndSlotMaps) {
  const auto names = registry().replayable_names();
  ASSERT_NE(std::find(names.begin(), names.end(), "layout_boxes"), names.end());
  EXPECT_FALSE(registry().find("layout_boxes")->verify(d::Bytes{1, 2, 3}));
  et::Package p;
  const auto row = jt::flex(p, 0, et::constant({0}));
  const auto square = p.path(row, et::unit_square());
  p.t().root = p.seq({p.frames(1)});
  const auto wire = p.wire();
  EXPECT_THROW(query({}, {row}), d::JobError);
  EXPECT_THROW(query({wire, wire}, {row}), d::JobError);
  EXPECT_THROW(query({wire}, {}), d::JobError);
  EXPECT_THROW(query({wire}, {square, row}), d::JobError);
  EXPECT_THROW(query({wire}, {row, 99}), d::JobError);
  EXPECT_THROW(query({wire}, {row, row}), d::JobError);
  EXPECT_THROW(query({wire}, {row}), d::JobError);
  auto& item = p.pkg->composition->nodes[square]->layout_item;
  item = std::make_unique<S::LayoutItemT>();
  item->in_flow = false;
  EXPECT_THROW(query({p.wire()}, {row, square}), d::JobError);
}

TEST(LayoutBoxes, ALayoutRefusalReturnsDiagnosticsAndNoBoxes) {
  et::Package p;
  const auto row = jt::flex(p, 0, et::constant({0}));
  const auto col = jt::flex(p, row, et::constant({0}));
  p.base(col, S::PropertyId::Scale, et::constant({2, 1, 1}));
  const auto square = p.path(col, et::unit_square());
  p.t().root = p.seq({p.frames(1)});
  const Reply r = query({p.wire()}, {row, col, square});
  EXPECT_TRUE(!r->boxes() || r->boxes()->size() == 0);
  ASSERT_NE(r->diagnostics(), nullptr);
  ASSERT_GT(r->diagnostics()->size(), 0u);
  EXPECT_NE(r->diagnostics()->Get(0)->str().find("LAYOUT_UNSUPPORTED"), std::string::npos);
}

}  // namespace
