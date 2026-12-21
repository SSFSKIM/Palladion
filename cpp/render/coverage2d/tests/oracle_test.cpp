#include "palladion/render/coverage2d/oracle.h"
#include "palladion/render/coverage2d/transfer.h"

#include <gtest/gtest.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>

namespace palladion::render::coverage2d {
namespace {
curve::Path box(float l, float r, float top = -2, float bottom = 18) {
  curve::Path p;
  p.move_to({l, top}).line_to({r, top}).line_to({r, bottom}).line_to({l, bottom}).close();
  return p;
}

t0::Draw draw(const curve::Path& p, float opacity = 1, uint32_t id = 1) {
  return {&p, {}, {opacity, 0, 0, opacity}, t0::FillRule::NonZero, id};
}

Output render(const t0::DisplayList& list, bool promote = false, int threads = 1) {
  t0::ThreadPool pool(threads);
  Output out;
  std::vector<uint8_t> demand;
  if (promote) demand.resize(size_t((list.width + 15)/16) * ((list.height + 15)/16), 1);
  Model(pool).render(list, out, demand);
  std::vector<Paint> paints;
  for (const auto& d : list.draws) paints.push_back({d.color, d.entity});
  auto replayed = replay(out.view(), paints);
  EXPECT_EQ(replayed.pixels, out.pixels);
  EXPECT_EQ(replayed.entity, out.entity);
  return out;
}

TEST(Coverage2d, ClosedLoopAloneNeedsSamplesEvenInSimplePixel) {
  // Strictly inside pixel zero, *between* rows of the N-rooks pattern.
  // Using analytic area instead would assign positive alpha.
  auto ring = box(.2f, .8f, .001f, .005f);
  auto a = render({1, 1, {draw(ring)}}, true);
  EXPECT_EQ(a.pixels.at(0), Y5{});
  EXPECT_EQ(a.entity.at(0), 0u);
  ASSERT_EQ(a.masks.size(), 1u);
  EXPECT_EQ(a.masks[0].words.size(), 10u);
  EXPECT_EQ(a.masks[0].words[8] | a.masks[0].words[9], 0u);
}

TEST(Coverage2d, SameRecordDifferentPromotedMasksDifferentKeys) {
  auto left = box(.03125f, .09375f), right = box(.90625f, .96875f);
  auto a = render({1, 1, {draw(left)}}, true), b = render({1, 1, {draw(right)}}, true);
  EXPECT_EQ(canonical(a.view().tile(0)), canonical(b.view().tile(0)));
  EXPECT_EQ(a.pixels, b.pixels);
  ASSERT_EQ(a.masks.size(), 1u);
  ASSERT_EQ(b.masks.size(), 1u);
  EXPECT_NE(a.masks[0].words, b.masks[0].words);
  EXPECT_NE(a.index.at(0).key, b.index.at(0).key);
  EXPECT_FALSE(rebase(a.view(), b.view(), 0));
  auto plain = render({1, 1, {draw(left)}});
  EXPECT_TRUE(plain.masks.empty());
  EXPECT_EQ(plain.index, a.index);
  EXPECT_EQ(plain.words, a.words);
}

TEST(Coverage2d, LocalOffsetsRaggedRowsAndZeroOwner) {
  auto shape = box(2.375f, 18.625f, .125f, 16.75f);
  auto overlay = box(16.2f, 20);
  t0::DisplayList dl{19, 17, {draw(shape, .5f, 19), draw(overlay, .25f, 0)}};
  auto a = render(dl), b = render(dl, false, 4);
  EXPECT_EQ(a.index, b.index);
  EXPECT_EQ(a.words, b.words);
  EXPECT_EQ(a.entity.at(18), 0u);
  EXPECT_EQ(a.entity.at(12), 19u);
  EXPECT_EQ(a.pixels, b.pixels);
  EXPECT_EQ(a.pixels.at(0), Y5{});
  EXPECT_EQ(a.pixels.at(19 + 3), (Y5{0x3800, 0x38000000, 0x38003800, 0x38003800}));
  ASSERT_EQ(a.index.size(), 4u);
  for (size_t i = 0; i < a.index.size(); ++i) {
    auto rec = a.view().tile(i);
    ASSERT_FALSE(rec.empty());
    EXPECT_EQ(canonical(rec), canonical(b.view().tile(i)));
    EXPECT_THROW(canonical(rec.first(rec.size()-1)), std::invalid_argument);
  }
}

TEST(Coverage2d, RejectStaleGeometryButRebindRanks) {
  auto a = box(-1, .5f), b = box(.5f, 3), solid = box(-1, 32), off = box(48, 50);
  auto d = draw(a, .5f), e = draw(b, .5f), s = draw(solid, .5f);
  auto base = render({2, 1, {d, e, s}});
  for (auto changed : {std::vector{e,d,s}, std::vector{e,s}, std::vector{d,e,s,d},
                       std::vector{draw(a,0),e,s}, std::vector{d,e,draw(solid)}}) {
    auto now = render({2, 1, changed});
    EXPECT_FALSE(rebase(base.view(), now.view(), 0));
  }
  // Insert an off-tile draw, change paint and ID. No geometric change.
  auto now = render({2, 1, {draw(off), draw(a,.25f,17), e, s}});
  auto copy = rebase(base.view(), now.view(), 0);
  ASSERT_TRUE(copy);
  EXPECT_EQ(*copy, now.words);
  EXPECT_NE(*copy, base.words);
  EXPECT_EQ(base.index[0].key, now.index[0].key);
  EXPECT_NE(base.pixels, now.pixels);
  auto wide = render({32, 1, {s}});
  EXPECT_NE(wide.index[0].key, wide.index[1].key);
}

TEST(Coverage2d, DeepTileKeepsFullCountAndPointAlpha) {
  auto p = box(-2, 30);
  t0::DisplayList list{1, 1, std::vector<t0::Draw>(65537, draw(p, 0x1p-16f))};
  list.draws.back().entity = 7;
  auto a = render(list);
  EXPECT_EQ(a.words.at(0), 65537u);
  EXPECT_EQ(a.words.at(1), 0u);
  EXPECT_EQ(a.entity.at(0), 7u);
  float t = 1;
  for (size_t i = 0; i < list.draws.size(); ++i) t *= 1.f - 0x1p-16f;
  EXPECT_EQ(a.pixels.at(0)[2], uint32_t(half_bits(1-t))*65537);
}

TEST(Coverage2d, TinyInputsAndTinyDirection) {
  // A denormal affine coefficient times a very large point would span 1 pixel.
  auto p = box(0, 0x1p127f);
  auto d = draw(p);
  d.transform.a = 0x1p-127f;
  auto a = render({2,1,{d}});
  EXPECT_EQ(a.pixels.at(0), Y5{});
  auto tiny = box(0, 0x1p-127f);
  d = draw(tiny);
  d.transform.a = 0x1p127f;
  EXPECT_EQ(render({2,1,{d}}).pixels.at(0), Y5{});
  d.transform.a = 0x1p126f;
  auto normal = box(0, 0x1p-126f);
  d.path = &normal;
  EXPECT_NE(render({2,1,{d}}).pixels.at(0), Y5{});
  // Both endpoint x values are below the direction threshold. Only
  // their y order can choose which end starts the Bernstein walk.
  auto curve = [](float x) {
    curve::Path q;
    q.move_to({0, 190}).cubic_to({450,130},{450,60},{x,0}).close();
    return q;
  };
  auto zero = curve(0), small = curve(0x1p-110f);
  auto z = render({360,192,{draw(zero)}});
  auto q = render({360,192,{draw(small)}});
  EXPECT_EQ(z.words, q.words);
  EXPECT_EQ(z.index, q.index);
}

// The G2 Z-V1 anchor and Z-V0b cancellation control. Shared edge
// regenerated in double and then made local, not two unrelated edges.
TEST(Coverage2d, DeepZoomSharedEdge) {
  struct Point { double x, y; };
  constexpr double center = 1000, scale = 135000;
  constexpr Point p{center - .0062, -.0031}, q{center + .0063, .0029}, r{center + .0004, -.004};
  constexpr double dx = q.x - p.x, dy = q.y - p.y;
  const double length = std::hypot(dx,dy);
  for (bool anchored : {true,false}) {
    const float origin = anchored ? float(center) : 0.f;
    const curve::Affine view{scale,0,0,scale,float(960-scale*(center-origin)),540};
    const curve::Point o = anchored ? curve::Point{} : curve::Point{float(p.x),float(p.y)};
    const auto tri = [&](Point v) { return curve::Point{float(v.x-origin-o.x),float(v.y-o.y)}; };
    const auto line = [&](Point v) { return curve::Point{float(v.x-origin),float(v.y)}; };
    curve::Path a,b;
    a.move_to(tri(p)).line_to(tri(q)).line_to(tri(r)).close();
    b.move_to(line(q)).line_to(line(p));
    for (int i=1;i<200;++i) {
      double t=i/200., h=.0035*std::sin(3.141592653589793*t)/length;
      b.line_to(line({p.x+t*dx-h*dy,p.y+t*dy+h*dx}));
    }
    b.close();
    auto u=draw(a,128.f/255.f), v=draw(b,128.f/255.f);
    u.transform=view*curve::Affine::translate(o.x,o.y);
    v.transform=view;
    t0::DisplayList dl{1920,1080,{u,v}};
    t0::ThreadPool pool(2);
    Output out;
    Model(pool).render(dl,out);
    size_t band=0, misses=0;
    for(int y=0;y<1080;++y) for(int x=0;x<1920;++x){
      const double rx=x+.5-960-scale*(p.x-center),ry=y+.5-540-scale*p.y;
      const double along=(rx*dx+ry*dy)/length,across=std::abs(rx*dy-ry*dx)/length;
      if(along<150 || along>length*scale-150 || across>16)continue;
      ++band;
      misses+=uint16_t(out.pixels[y*1920+x][0])!=half_bits(128.f/255.f);
    }
    EXPECT_GT(band,40000u);
    if (anchored) EXPECT_EQ(misses,0u);
    else EXPECT_GT(misses,0u);
  }
}

}  // namespace
}  // namespace palladion::render::coverage2d
