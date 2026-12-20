// Private GoogleTests. Include once at global scope after motion_transmission.h.
namespace pqfilm::reduction {
namespace {
Cell rectangle(double x0,double x1,double t,double low=0,double high=1) {
  return {t,{{x0,low},{x1,low},{x1,high},{x0,high}}};
}

TEST(Reduction, WholeAndCoincident) {
  Census c;
  Step s;
  s.raw={1,2,3,0x3800,0,0x3c00,0,0x3c00};
  s.certified=true;
  s.owner=73;
  const auto raw=s.raw;
  // A full layer with transmission 1/4 multiplies two sides with
  // relative transmissions 1/4 and 1/2. The common factor cancels.
  // Harmless subdivisions do not produce extra transmission levels.
  s.cells={rectangle(0,.5,.0625,0,.2),rectangle(.5,1,.125),
           rectangle(0,.5,.0625,.2,1)};
  c.reduce(s,s.cells,true,{4,3,1});
  ASSERT_EQ(s.kind,Kind::Line);
  EXPECT_DOUBLE_EQ(s.opacity,.5);
  EXPECT_DOUBLE_EQ(s.scale,.125);
  EXPECT_GT(.25*s.x+.5*s.y+s.b,0);
  EXPECT_LT(.75*s.x+.5*s.y+s.b,0);
  for (auto& f:s.cells) f.t=.125;
  c.reduce(s,s.cells,true,{3,2,1});
  EXPECT_EQ(s.kind,Kind::Uniform);
  EXPECT_DOUBLE_EQ(s.scale,.125);
  for (auto& f:s.cells) f.t=0;
  c.reduce(s,s.cells,true,{4,2,2});
  EXPECT_EQ(s.kind,Kind::Zero); // packed partial is still a conflict
  EXPECT_EQ(s.scale,0);
  EXPECT_EQ(s.raw,raw);
  EXPECT_TRUE(s.certified);
  EXPECT_EQ(s.owner,73u);
}

TEST(Reduction, DirectionAndTopology) {
  Census c;
  Step s;
  s.cells={{.5,{{0,0},{1,0},{0,1}}},{0,{{1,0},{1,1},{0,1}}}};
  c.reduce(s,s.cells,true,{2,2,0});
  ASSERT_EQ(s.kind,Kind::Line);
  EXPECT_LT(s.b,0);
  EXPECT_GT(s.x+s.y+s.b,0);
  EXPECT_EQ(s.opacity,1);
  // A stripe has two transitions, not one, despite the two levels.
  s.cells={rectangle(0,.25,1),rectangle(.25,.75,.5),rectangle(.75,1,1)};
  c.reduce(s,s.cells,true,{1,2,0});
  EXPECT_EQ(s.kind,Kind::Complex);
  s.cells[0].t=.75;
  c.reduce(s,s.cells,true,{2,3,0});
  EXPECT_EQ(s.kind,Kind::Complex);
  // Same levels and square totals as a straight vertical bisector.
  s.cells={rectangle(0,.5,1,0,.5),rectangle(.5,1,0,0,.5),
           rectangle(0,.5,0,.5,1),rectangle(.5,1,1,.5,1)};
  c.reduce(s,s.cells,true,{2,2,0});
  EXPECT_EQ(s.kind,Kind::Complex);
  s.cells={rectangle(0,1,1,0,.75),rectangle(0,1,.25,.75,1)};
  c.reduce(s,s.cells,true,{1,1,0});
  ASSERT_EQ(s.kind,Kind::Line);
  EXPECT_GT(s.y,0);
  EXPECT_DOUBLE_EQ(s.opacity,.75);
}

TEST(Reduction, NoMassCutoff) {
  Census c;
  Step s;
  // A real triangular cap with area 2^-51, below common clip epsilons.
  const double h=0x1p-25;
  s.cells={{0,{{0,0},{h,0},{0,h}}},{1,{{h,0},{1,0},{1,1},{0,1},{0,h}}}};
  c.reduce(s,s.cells,true,{1,1,0});
  ASSERT_EQ(s.kind,Kind::Line);
  EXPECT_GT(s.b,0);
  EXPECT_LT(s.x+s.y+s.b,0);
  // Taking low/high to opacity in binary64 would erase low.
  s.cells={rectangle(0,.5,0x1p-60),rectangle(.5,1,1)};
  c.reduce(s,s.cells,true,{2,1,0});
  EXPECT_EQ(s.kind,Kind::Complex);
  EXPECT_GT(s.cells[0].t,0);
  c.reduce(s,s.cells,false,{2,1,0});
  EXPECT_EQ(s.kind,Kind::Uncertain);
  // A nonzero return separated by a tiny zero region must not merge.
  s.cells={rectangle(0,.5,1),rectangle(.5,.5+0x1p-40,0),rectangle(.5+0x1p-40,1,1)};
  c.reduce(s,s.cells,true,{1,2,0});
  EXPECT_EQ(s.kind,Kind::Complex);
}
} // namespace
} // namespace pqfilm::reduction
