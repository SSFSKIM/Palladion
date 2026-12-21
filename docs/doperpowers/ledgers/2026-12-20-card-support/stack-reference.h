#pragma once
// Private affine pixel discriminator. Include after stack.h.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>

namespace stack {

inline void referenceControls() {
  Reference oracle;
  unsigned cases=0;
  auto expect=[&](const Scene& s,double red,double green,const char* why) {
    const auto c=oracle.solve(s);
    // The answers here are exactly representable, including the sliver.
    if (c.red!=red||c.green!=green) throw std::runtime_error(why);
    ++cases;
  };
  const Matrix unit{{1,0},{0,1}};
  const Ink mark{unit,{0,0},{.5,.5},{{0,0},.5},1};
  const Scene pair{{mark,mark},{{0,0},.5},{0,0},-1};
  Scene s=pair;
  auto& r=s.ink[0];
  auto& g=s.ink[1];
  r.opacity=.5; g.opacity=.25;
  r.depth.slope=g.depth.slope={.25,-.25};
  expect(s,.375,.25,"stack reference equal ink planes");
  s.block=g.depth;
  s.limit=0;
  expect(s,0,0,"stack reference equal block plane");

  // The red mark wins only in x+y>.5, a triangle of area 1/8.
  s=pair;
  r.opacity=.5; g.opacity=.25;
  r.depth.slope={.25,.25}; g.depth.z=.625;
  expect(s,25./64,15./64,"stack reference triangular order swap");
  // Right half: both inks. Upper left quarter: green alone.
  r.depth={{0,0},.25}; g.depth.z=.5;
  s.block={{0,.5},.5}; s.normal={1,0}; s.limit=0;
  expect(s,3./16,3./16,"stack reference partial blocker");

  s=pair;
  r.map={{-1,0},{0,1}};
  r.radius.x=g.radius.x=.25;
  r.centre.x=-.25; g.centre.x=.25;
  expect(s,.5,.5,"stack reference disjoint halves");
  g.centre=r.centre;
  expect(s,0,.5,"stack reference coincident halves");
  s=pair;
  r.map={{1,1},{1,-1}}; g.opacity=0;
  s.normal={1,0}; s.limit=0;
  expect(s,.25,0,"stack reference mirrored diamond");

  // Perpendicular, slab-limited strips each occupy half the pixel;
  // their quarter-pixel intersection splits evenly along x=y.
  s=pair;
  r.depth.slope={2,0}; g.depth.slope={0,2};
  expect(s,.375,.375,"stack reference two slab clips");
  s=pair;
  r.depth.z=0; g.depth.z=1; g.opacity=.5;
  s.limit=0; s.block.slope={2,0};
  expect(s,.25,.5,"stack reference closed slab and clipped block");

  s=pair;
  r.depth.slope={0x1p-80,0};
  expect(s,.5,.5,"stack reference sub-ulp depth split");
  r.depth.z=1; g.opacity=0;
  expect(s,.5,0,"stack reference sub-ulp slab split");
  s=pair;
  g.opacity=0; r.centre.x=.25; r.radius.x=0x1p-40;
  expect(s,0x1p-39,0,"stack reference sliver");
  std::cout<<"stackReferenceControls cases="<<cases
           <<" coincident=1 block=1 mirror=1 slab=1 sliver=1 exact=1\n";
}

} // namespace stack
