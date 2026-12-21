#pragma once
#include "stack.h"
#include "stack-reference.h"
#include "stack-clip.h"
#include "stack-samples.h"

namespace stack {
namespace trial {
inline Scene halves(bool same) {
  const Matrix axes{{1,0},{0,1}};
  Ink r{axes,{-.25,0},{.25,.5},{{0,0},.5},1};
  Ink g=r;
  if (!same) g.centre.x=.25;
  return {{r,g},{{0,0},.75},{1,0},-1};
}
inline void close(Colour x,Colour y) {
  if (!(abs(x.red-y.red)<2e-11 && abs(x.green-y.green)<2e-11))
    throw std::runtime_error("stack reference drift");
}
inline void witnesses() {
  Reference ref;
  Clip clip;
  Samples sample;
  for (bool same:{false,true}) {
    auto s=halves(same);
    const auto whole=sample.solve(s);
    const auto point=sample.point(s);
    const auto exact=ref.solve(s);
    close(whole,{.25,.5});
    close(exact,{same?0.:.5,.5});
    close(clip.solve(s),exact);
    close(point,exact);
    if (sample.pick()!=2 || sample.pointPick()!=(same?2:1))
      throw std::runtime_error("stack witness pick");
    std::cout<<"stackWitness same="<<same<<" modelR="<<whole.red<<" modelG="<<whole.green
             <<" modelPick="<<sample.pick()<<" pointPick="<<sample.pointPick()
             <<" areaR="<<exact.red<<" areaG="<<exact.green
             <<" modelRedCode="<<slab::grey(whole.red)<<" areaRedCode="<<slab::grey(exact.red)<<'\n';
  }
  // Opaque foreground now covers the entire left half. A scalar
  // coverage of one half cannot say whether the red survives at all.
  for (bool hidden:{false,true}) {
    auto s=halves(false);
    if (!hidden) s.ink[0].centre.x=.25;
    s.ink[1].opacity=0;
    s.limit=0;
    const auto whole=sample.solve(s);
    const auto exact=ref.solve(s);
    close(whole,{.25,0});
    close(exact,{hidden?0.:.5,0});
    close(clip.solve(s),exact);
    std::cout<<"stackBlock hidden="<<hidden<<" modelR="<<whole.red
             <<" areaR="<<exact.red<<" pick="<<sample.pick()<<'\n';
  }
}

inline Scene moving(int kind,double t) {
  Scene s=halves(false);
  auto& a=s.ink[0];
  auto& b=s.ink[1];
  // Same physical position at each of the three solves. All poses
  // in the first three groups stay strictly inside both depth planes.
  auto spin=[](double x){return Matrix{{cos(x),sin(x)},{-sin(x),cos(x)}};};
  if (kind==0) {
    a.centre.x=t-.5;
    b.centre.x=.5-t;
  } else if (kind==1) {
    a.radius={.08,.65}; b.radius={.045,.75};
    a.map=spin(2.4*t); b.map=spin(1.5-1.75*t);
    a.centre={.45-t,.14}; b.centre={t-.55,-.08};
    a.opacity=.875;b.opacity=.625;
    a.depth={{.125,.25},.5}; b.depth={{-.125,.125},.5};
  } else if (kind==2) {
    s.normal={1,-.25}; s.limit=1.25*t-.625;
    a.map=spin(.5+t); a.radius={.25,.2};
    b.centre={.5-t,.125}; b.radius={.25,.45}; b.opacity=.75;
    s.block={{-.25,-.125},.5625};
    b.depth={{.25,.25},.5};
  } else {
    a.map=spin(.25-t);
    a.map.x=a.map.x*(-1);
    b.map=spin(1.25*t);
    b.centre={t-.5,.1}; b.radius={.125,.6};
    a.depth={{.5,.25},1.2-.4*t};
    b.depth={{.25,-.5},.4*t-.2};
    s.normal={-.75,1};s.limit=t-.625;
    s.block={{-.25,.375},.75};
  }
  return s;
}

struct Error {
  long different=0;
  double sum=0,worst=0;
  void add(Colour x,Colour y) {
    const double r=x.red-y.red,g=x.green-y.green;
    sum+=r*r+g*g;
    worst=max(worst,max(abs(r),abs(g)));
    different+=slab::grey(x.red)!=slab::grey(y.red)||slab::grey(x.green)!=slab::grey(y.green);
  }
  void print(const char* name,int frames)const {
    std::cout<<" "<<name<<"Diff="<<different<<" "<<name<<"Rms="<<std::sqrt(sum/(frames*2))
             <<" "<<name<<"Max="<<worst;
  }
};

inline void run() {
  referenceControls();clipControls();sampleControls();
  witnesses();
  constexpr int frames=96,steps=8;
  constexpr const char* names[]={"slide","thin","block","crossing"};
  for (int kind=0;kind<4;++kind) {
    Clip clip;
    Reference ref;
    Samples samples;
    Error full,point,integral;
    int picks=0;
    double gap=0;
    for (int f=0;f<frames;++f) {
      Colour truth{},filtered{},sampled{},candidate{};
      auto add=[](Colour& sum,Colour x) {
        if (!(x.red>=-2e-11&&x.green>=-2e-11&&x.red+x.green<=1.001))
          throw std::runtime_error("invalid stack value");
        sum.red+=x.red/steps;sum.green+=x.green/steps;
      };
      for (int k=0;k<steps;++k) {
        const auto input=moving(kind,(steps*f+k+.5)/(steps*frames));
        const auto x=ref.solve(input),y=clip.solve(input);
        gap=max(gap,max(abs(x.red-y.red),abs(x.green-y.green)));
        close(x,y);
        add(truth,x);add(candidate,y);
        add(filtered,samples.solve(input));
        add(sampled,samples.point(input));
        picks+=samples.pick()!=samples.pointPick();
      }
      full.add(filtered,truth);point.add(sampled,truth);integral.add(candidate,truth);
    }
    std::cout<<"stackSweep path="<<names[kind]<<" frames="<<frames<<" steps="<<steps
             <<" poseGap="<<gap<<" posePickDiff="<<picks;
    full.print("model",frames);point.print("point",frames);integral.print("clip",frames);
    std::cout<<'\n';
    clip.print();ref.print();samples.print();
  }
  std::cout<<"stackPASS sweeps=4 poses="<<4*frames*steps<<'\n';
}
} // namespace trial
} // namespace stack
