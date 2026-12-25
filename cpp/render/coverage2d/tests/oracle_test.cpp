#include "boundary_cases.h"
#include "palladion/render/coverage2d/key.h"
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

// Of a line on a ground, along the rows or the columns: wherever it lies, and up to a quarter of a pixel thin, each has its
// id. (Aslant it takes a little more: at 45 degrees and through the pixels' corners, 0.36 of a pixel.)
TEST(Coverage2d, AThinLineIsNamedAllAlongIt) {
  const auto ground = box(-1, 9, -1, 5);
  for (const float thick : {1.f, .5f, .26f})
    for (float top = 1; top < 2; top += .0625f) {
      const auto across = box(-1, 9, top, top + thick), down = box(top, top + thick, -1, 5);
      const auto a = render({8, 4, {draw(ground, 1, 3), draw(across, .5f, 7)}}), b = render({8, 4, {draw(ground, 1, 3), draw(down, .5f, 7)}});
      for (size_t x = 0; x < 8; ++x) EXPECT_TRUE(a.entity[8 + x] == 7 || a.entity[16 + x] == 7) << thick << " at " << top;
      for (size_t y = 0; y < 4; ++y) EXPECT_TRUE(b.entity[8 * y + 1] == 7 || b.entity[8 * y + 2] == 7) << thick << " at " << top;
    }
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

TEST(Coverage2d, Murmur3PublishedVerification) {
  // aappleby/smhasher src/KeysetTest.cpp VerificationTest and src/main.cpp Murmur3C.
  std::array<uint32_t,64> input{};
  std::array<uint32_t,1024> digests{};
  for (uint32_t i=0;i<256;++i) {
    auto h = key_detail::murmur128(input, i, 256-i);
    std::copy(h.begin(), h.end(), digests.begin()+4*i);
    input[i/4] |= i << (8*(i%4));
  }
  EXPECT_EQ(key_detail::murmur128(digests,4096,0)[0], 0xb3ece62au);
}

TEST(Coverage2d, SegmentOrderIsFreeButMultiplicityAndCountsAreNot) {
  Key k = tile_seed({},3,4,1), other = k;
  EXPECT_NE(k, tile_seed({},3,4,2));
  key_entry(k,0,false,-1,true,false,2);
  key_entry(other,0,false,-1,true,false,4);
  EXPECT_NE(k,other);
  other = k;
  key_segment(k,0,2,1,-5,8);
  key_segment(k,0,1,2,8,-5);
  key_segment(other,0,1,2,8,-5);
  key_segment(other,0,2,1,-5,8);
  EXPECT_EQ(k,other);
  key_segment(other,0,2,1,-5,8);
  key_segment(other,0,2,1,-5,8);
  EXPECT_NE(k,other);
}

// Mixing the rank into the same word as x0 lets a pair of ranks cancel a pair of x0 values in every lane, and
// the terms' sum is then blind to an exchange of the other ends.
TEST(Coverage2d, ExchangedSegmentEndsChangeTheKey) {
  constexpr float xa = 4819.f/1024, xb = 10924.f/1024;
  auto quad = [](float x0, float x1) { return testing::polygon({{-1,-1},{x0,-1},{x1,17},{-1,17}}); };
  auto frame = [&](float x1a, float x1b) {
    auto a = quad(xa, x1a), b = quad(xb, x1b);
    auto da = draw(a), db = draw(b, 1, 2);
    db.color = {0,1,0,1};
    return render({16,16,{da,db}});
  };
  // The fixture's premise: these two segments do collide when the rank is only XORed into the lane.
  auto xored = [](int32_t x1a, int32_t x1b) {
    Key k{};
    auto segment = [&](uint32_t rank, int32_t x0, int32_t x1) {
      for (uint32_t l=0;l<4;++l) {
        uint32_t h = (0x9e3779b9u * (l+1)) ^ ((rank | 0x80000000u) * 0x85ebca6bu);
        for (int32_t w : {x0,-1024,x1,17408}) {
          h ^= std::rotl(uint32_t(w)*0xcc9e2d51u,15)*0x1b873593u;
          h = std::rotl(h,13)*5 + 0xe6546b64u;
        }
        k[l] += key_detail::finish(h);
      }
    };
    segment(0,4819,x1a);
    segment(1,10924,x1b);
    return k;
  };
  ASSERT_EQ(xored(2048,14336), xored(14336,2048));

  auto base = frame(2,14), now = frame(14,2);
  EXPECT_NE(canonical(base.view().tile(0)), canonical(now.view().tile(0)));
  constexpr size_t changed = 15*16 + 8;
  EXPECT_EQ(base.entity.at(changed), 2u);
  EXPECT_EQ(now.entity.at(changed), 1u);
  EXPECT_NE(base.pixels.at(changed), now.pixels.at(changed));
  EXPECT_NE(base.index[0].key, now.index[0].key);
  EXPECT_FALSE(rebase(base.view(), now.view(), 0));
}

// Even with rank as a separate word, using the same word mix in every
// lane let a single draw trade the ends of two contours undetected.
TEST(Coverage2d, ExchangedEndsWithinOneDrawInvalidateCoverage) {
  auto frame = [](float a, float b) {
    curve::Path path;
    auto contour = [&](int x, int y, float end) {
      const float top = float(y) / kGrid;
      path.move_to({-600,top}).line_to({float(x)/kGrid,top}).line_to({end,16}).line_to({-600,16}).close();
    };
    contour(-494862,-153624,a);
    contour(1689391,-939553,b);
    return render({1024,16,{draw(path)}});
  };
  auto before = frame(2,14), after = frame(14,2);
  constexpr size_t pixel = 14*1024 + 12;
  ASSERT_EQ(before.pixels.at(pixel)[1], 0x3c000000u);
  ASSERT_EQ(after.pixels.at(pixel), Y5{});
  ASSERT_NE(canonical(before.view().tile(0)), canonical(after.view().tile(0)));
  EXPECT_NE(before.index[0].key, after.index[0].key);
  EXPECT_FALSE(rebase(before.view(), after.view(), 0));
}

// Its path is never read, so a missing one is no error there; it keeps its index.
TEST(Coverage2d, TransparentDrawNeedsNoPath) {
  auto shape = box(2.375f,18.625f,.125f,16.75f), over = box(9.2f,20);
  t0::DisplayList with{33,17,{draw(shape,.5f,19),draw(shape,0,7),draw(over,.25f,3)}}, without = with;
  with.draws[1].path = nullptr;
  without.draws.erase(without.draws.begin()+1);
  auto a = render(with), b = render(without);
  EXPECT_TRUE(a.pixels==b.pixels);
  EXPECT_TRUE(a.entity==b.entity);
  ASSERT_EQ(a.index.size(),b.index.size());
  for (size_t t=0;t<a.index.size();++t) EXPECT_EQ(a.index[t].key,b.index[t].key) << t;
  with.draws[1].color[3] = .5f;
  EXPECT_THROW(render(with),std::invalid_argument);
}

TEST(LastMap, PlainWithinReachAndAboutAPointInViewBeyondIt) {
  auto narrow = [](const std::array<double,6>& m) {
    return curve::Affine{float(m[0]),float(m[1]),float(m[2]),float(m[3]),float(m[4]),float(m[5])};
  };
  auto map = [&](const std::array<double,6>& m) { return last_map(narrow(m),m,1920,1080); };
  const std::array<double,6> near{135.1,3,-4,-135.2,4096,-4096};
  EXPECT_EQ(map(near),plain_map(narrow(near)));
  for (double k : {30.,2700.,2.7e5,2.7e8}) for (double turn : {0.,.4,2.}) {
    SCOPED_TRACE(k);
    // Mirrored in y as every 2D map is, about a point 1,234 px or more from the path's origin.
    const double c=k*std::cos(turn),s=k*std::sin(turn),X=5000/k+1.25,Y=-3.7*X;
    const std::array<double,6> m{c,-s,-s,-c,960.3-(c*X-s*Y),540.7+s*X+c*Y};
    const auto l = map(m);
    EXPECT_EQ(l.apply(l.about),l.at);
    EXPECT_NEAR(l.at.x,960,1+k*std::fabs(Y)*0x1p-22);
    double worst=0;
    for (int i=0;i<=40;++i) for (int j=0;j<=40;++j) {
      const double u=(i-20)*48/k,v=(j-20)*27/k;
      const curve::Point p{float(X+u),float(Y+v)};
      const auto q=l.apply(p);
      worst=std::max({worst,std::fabs(q.x-(m[0]*p.x+m[2]*p.y+m[4])),std::fabs(q.y-(m[1]*p.x+m[3]*p.y+m[5]))});
    }
    EXPECT_LT(worst,5e-4);
  }
  // Flat or all but flat, whose terms cancel in view, and sizes at which a difference overflows or is denormal.
  for (const std::array<double,6>& m : {std::array<double,6>{0,0,0,0,9e4,0},{100,100,100,100,9e4,0},
                                        {100,100,100,100+1e-9,9e4,0},{1,0,1,0x1p-18,100-0x1p24,36},
                                        {0x1p-122,0,0,1,40,8192},{0x1p127,0,0,1,98,8192}})
    EXPECT_EQ(map(m),plain_map(narrow(m)));
  EXPECT_EQ(map({NAN,0,0,1,9e4,0}).about,curve::Point{});
  // One axis nearly flat, as in a card's turn, still has its point.
  EXPECT_NE(map({1e-3,0,0,500,9e4,-9e4}),plain_map(narrow({1e-3,0,0,500,9e4,-9e4})));
}

// Every vertex has an exact place on the grid; the plain map misses it by the rounding of its translation.
TEST(Coverage2d, LastMapPutsAFarZoomOnTheGrid) {
  constexpr float k = 32769;
  constexpr double t = 100.25+0x1p-8-5*double(k);
  auto at = [](int i) { return 5+float(i)*0x1p-15f; };  // k at(i) + t = 100.25 + 2^-8 + i (1 + 2^-15)
  auto shape = [](float l, float r) {
    curve::Path p;
    p.move_to({l,l}).line_to({r,l}).line_to({l,r}).close();
    return p;
  };
  auto far = shape(at(0),at(4)), here = shape(100.25f+0x1p-8f,104.25f+0x1p-8f);
  auto d = draw(far,.5f), e = draw(here,.5f);
  d.transform = {k,0,0,k,float(t),float(t)};
  const t0::DisplayList dl{200,200,{d}};
  const LastMap map = last_map(d.transform,{k,0,0,k,t,t},200,200);
  t0::ThreadPool pool(1);
  Output plain, about, same;
  Model(pool).render(dl,plain);
  Model(pool).render(dl,about,{},kCurveTolerance,{&map,1});
  const LastMap own = plain_map(d.transform);
  Model(pool).render(dl,same,{},kCurveTolerance,{&own,1});
  const auto want = render({200,200,{e}});
  EXPECT_TRUE(about.index==want.index);
  EXPECT_EQ(about.words,want.words);
  EXPECT_NE(plain.words,want.words);
  EXPECT_EQ(same.words,plain.words);
  EXPECT_THROW(Model(pool).render(dl,same,{},kCurveTolerance,std::vector<LastMap>(2)),std::invalid_argument);
}

TEST(Coverage2d, EdgeOnTheTileBoundaryTouchesThePixelBefore) {
  auto a = box(-1,16,-1,17), b = box(-1,15+0x1p-8f,-1,17);
  auto out = render({16,16,{draw(a,.5f),draw(b,.5f)}});
  EXPECT_EQ(out.pixels.at(8*16+15), (Y5{0x3800,0x38000000,0x38003800,0x38003800}));
}

TEST(Coverage2d, TileBoundariesDoNotChangeThePicture) {
  constexpr int size = 48, extent = testing::kBoundaryExtent, at = testing::kBoundaryPixel;
  for (const auto& pair : testing::boundary_pairs()) {
    Output home;
    for (auto [ux,uy] : {std::array{1,0},std::array{0,1},std::array{1,1}}) for (int s=0;s<=24;++s) {
      const int dx = ux*s, dy = uy*s;
      auto a = testing::polygon(pair.first,float(dx),float(dy)), b = testing::polygon(pair.second,float(dx),float(dy));
      auto out = render({size,size,{draw(a,.5f),draw(b,.5f)}});
      if (!s) {
        home = out;
        // No sample lies in the sliver.
        ASSERT_EQ(home.pixels.at(at*size+at)[1], pair.first_covers ? 0x38000000u : 0u) << pair.name;
      }
      size_t differ = 0;
      for (int y=0;y<extent;++y) for (int x=0;x<extent;++x)
        differ += out.pixels[size_t((y+dy)*size+x+dx)] != home.pixels[size_t(y*size+x)];
      EXPECT_EQ(differ, 0u) << pair.name << " moved by " << dx << "," << dy;
    }
  }
}

// One draw whose edge crosses the whole frame and ends in the band beyond it, 16392 px long. Pixel k has the
// area (k + 4.5) / 16392: in 2^-16, 17.99 in the first pixel and 65518.01 in the last.
// For the tall case the two binary32 values of F(u) near 0.5 in area_right differ by only ~2^-14.
// Their rounded difference divided by the narrow x extent gives 65504, not the real-area 65518.
TEST(Coverage2d, LargestFrameHasBothItsEdges) {
  const auto across = testing::polygon({{-4,1},{16388,0},{16388,3},{-4,3}});
  const auto down = testing::polygon({{1,-4},{3,-4},{3,16388},{0,16388}});
  for (bool tall : {false,true}) {
    SCOPED_TRACE(tall);
    auto out = render({tall ? 1 : 16384, tall ? 16384 : 1, {draw(tall ? down : across)}});
    ASSERT_EQ(out.index.size(), 1024u);
    // n, flags, one entry, sixteen rows, then a payload for each of the tile's sixteen pixels.
    auto first = canonical(out.view().tile(0)), last = canonical(out.view().tile(1023));
    ASSERT_EQ(first.size(), 35u);
    ASSERT_EQ(last.size(), 35u);
    EXPECT_EQ(first[19] & 0x1ffff, 18u);
    EXPECT_EQ(last[34] & 0x1ffff, tall ? 65504u : 65518u);
  }
  // Ends far beyond the band are cut to it.
  auto far = box(16383.25f,1e6f), left = box(-1e6f,.25f);
  auto out = render({16384,1,{draw(far,.5f),draw(left,.5f)}});
  EXPECT_EQ(out.pixels.front()[0], 0x3000u);
  EXPECT_EQ(out.pixels.front()[1], 0x30000000u);
  EXPECT_EQ(out.pixels.back()[0], 0x3600u);  // .75 * .5
  EXPECT_EQ(out.pixels[8000], Y5{});
}

}  // namespace
}  // namespace palladion::render::coverage2d
