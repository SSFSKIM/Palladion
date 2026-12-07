#include "palladion/reference/pdl.h"

#include <gtest/gtest.h>

#include "builder.h"

using namespace palladion::reference;
using test::B;

static_assert(__cplusplus >= 202302L, "Palladion builds as C++23");

static B sample() {
  B b(64, 32, 7);
  b.draw(b.rect(1, 2, 30, 20), b.solid(10, 20, 30, 40), 0.5f, 1);
  b.push(0.25f);
  b.draw(b.path({pdl::MoveTo, pdl::QuadTo, pdl::CubicTo, pdl::Close}, {{0, 0}, {5, 5}, {10, 0}, {12, 3}, {14, 3}, {16, 0}}),
         b.solid(1, 2, 3));
  b.pop();
  return b;
}

TEST(Pdl, RoundTrip) {
  B b = sample();
  auto bytes = b.bytes();
  pdl::DisplayList d = pdl::parse(bytes.data(), bytes.size());
  EXPECT_EQ(d.width, 64);
  EXPECT_EQ(d.background[0], 7);
  ASSERT_EQ(d.nodes.size(), 4u);
  EXPECT_EQ(d.nodes[0].fill_rule, 1u);
  EXPECT_EQ(d.nodes[0].opacity, 0.5f);
  EXPECT_EQ(d.nodes[1].type, uint32_t(pdl::PushLayer));
  EXPECT_EQ(d.nodes[1].layer_opacity, 0.25f);
  EXPECT_EQ(d.paths[1].point_count, 6u);
  EXPECT_EQ(d.points, b.d.points);
  EXPECT_EQ(d.verbs, b.d.verbs);
}

TEST(Pdl, RejectsDefects) {
  auto bad = [](std::vector<uint8_t> v) {
    EXPECT_THROW(pdl::parse(v.data(), v.size()), std::runtime_error);
  };
  B b = sample();
  auto good = b.bytes();
  auto t = good;
  t.pop_back();
  bad(t);                                        // size disagrees with the header
  t = good;
  t[0] = 'X';
  bad(t);                                        // magic
  B u = sample();
  u.d.nodes.pop_back();                          // unbalanced layer
  bad(u.bytes());
  B r = sample();
  r.d.nodes[0].paint = 9;                        // index out of range
  bad(r.bytes());
  B v = sample();
  v.d.verbs[6] = pdl::LineTo;                    // QuadTo -> LineTo: verbs no longer consume the points
  bad(v.bytes());
  B w = sample();
  w.d.background[3] = 128;                       // translucent background
  bad(w.bytes());
  B m = sample();
  m.d.verbs[5] = pdl::LineTo;                    // the second path starts without a current point
  m.d.verbs[6] = pdl::LineTo;
  m.d.verbs.insert(m.d.verbs.begin() + 7, pdl::LineTo);
  m.d.paths[1].verb_count = 5;
  bad(m.bytes());
}
