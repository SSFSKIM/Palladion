// A package with a room of its own. The reference traces from a differential receiver to
// every element of an emitter, not through the renderer's pictures, tables or basis.
#include <gtest/gtest.h>
#include <cmath>
#include <algorithm>
#include <chrono>
#include <future>
#include "palladion/render/coverage2d/soft.h"
#include "palladion/render/coverage2d/maps.h"
#include "palladion/scene/compose.h"
#include "../src/reads.h"
#include "../src/wide.h"
#include <numbers>
#include <fstream>
#include "palladion/render/coverage2d/cpu.h"
#include "palladion/render/coverage2d/transfer.h"
#include "palladion/scene/frame_program.h"
#include "palladion/scene/pictures.h"
#include "palladion/scene/rest.h"
#include "scene_build.h"

namespace palladion::render::coverage2d {
namespace {
using namespace eval::test;
using P = S::PropertyId;
using RGB = std::array<double, 3>;
using Plane = std::array<double, 4>;

struct Room : Package {
  S::WideLightT w;
  std::vector<std::uint32_t> users;
  Room() {
    w.values = std::make_unique<S::ExprRefT>();
    w.factor = value(4);
  }
  std::uint32_t value(double a) {
    auto& v = w.values->outputs;
    v.push_back(b.constant(a).id);
    return std::uint32_t(v.size() - 1);
  }
  std::uint32_t plane(Plane p, bool sheet, double k = 0, double horizon = 0) {
    std::vector<std::uint32_t> marks;
    for (double x : p) marks.push_back(b.constant(x).id);
    if (sheet) {
      // Drawing at q = (P.xy - k z eye.xy) / (1 - k z).
      for (double x : {1.,0.,0.,0., 0.,1.,-k*horizon,0., 0.,0.,-k,1., 1.,0.,0.,0.}) marks.push_back(b.constant(x).id);
    } else for (double x : {0.,horizon,k,0.}) marks.push_back(b.constant(x).id);
    S::FormPieceT piece;
    piece.shape = S::FormShape::Plane, piece.to = 1;
    return form(std::move(marks), {piece});
  }
  std::uint32_t card(double x, double y, double u, double v, RGB rgb, std::uint32_t parent = 0) {
    using V = S::PathVerb;
    const auto n = path(parent, path_data({V::MoveTo,V::LineTo,V::LineTo,V::LineTo,V::Close}, {x,y,u,y,u,v,x,v}));
    base(n, P::StrokeOpacity, constant({0}));
    base(n, P::FillOpacity, constant({1}));
    base(n, P::FillColor, constant({rgb[0],rgb[1],rgb[2]}));
    return n;
  }
  std::uint32_t lit(std::uint32_t n, std::uint32_t shape, RGB rgb = {1,1,1}, RGB shade = {}) {
    const auto p = form_paint(shape, rgb);
    base(p, P::Shade, constant({shade[0],shade[1],shade[2]}));
    paint_with(n, true, p);
    users.push_back(p);
    return p;
  }
  template <typename T>
  void give(T what, std::uint32_t plane = 0xFFFFFFFFu) {
    auto& g = *w.gives.emplace_back(std::make_unique<S::WideGiverT>());
    g.kind.Set(std::move(what)), g.stands = plane;
  }
  void panel(double x, double y, double u, double v, double z, RGB rgb, double strength = 1) {
    const auto n = card(x,y,u,v,rgb);
    pkg->composition->nodes[n]->part = S::Part::Source;
    S::WidePictureT p;
    p.nodes = {n}, p.strength = value(strength);
    give(std::move(p), plane({0,0,1,-z},true));
  }
  void surface(std::vector<std::uint32_t> nodes, std::vector<double> shares, std::uint32_t sheet,
               std::vector<std::uint32_t> within = {}, std::vector<double> within_shares = {}) {
    S::WideSurfaceT p;
    p.nodes = std::move(nodes);
    for (auto x : shares) p.gives.push_back(value(x));
    p.within = std::move(within);
    for (auto x : within_shares) p.within_gives.push_back(value(x));
    give(std::move(p), sheet);
  }
  void sky(RGB rgb) {
    S::WideSkyT sky;
    sky.ways = {value(0)};
    for (double x : {1.,0.,rgb[0],rgb[1],rgb[2]}) value(x);
    give(std::move(sky));
  }
  void finish_room(bool wide = true, std::uint32_t parent = 0) {
    if (wide) {
      S::NodeKindUnion k;
      k.Set(std::move(w));
      const auto room = add(std::move(k), parent, "WideLight");
      for (auto paint : users) pkg->composition->nodes[paint]->kind.AsFormPaint()->wide = room;
    }
    if (t().intervals.empty()) t().root = frames(1);
  }
};

struct Shot {
  int width = 320, height = 180;
  std::vector<Y5> pixels;
  RGB at(int x, int y) const {
    const auto& p = pixels.at(std::size_t(y*width+x));
    return {from_half(std::uint16_t(p[0])), from_half(std::uint16_t(p[0] >> 16)), from_half(std::uint16_t(p[1]))};
  }
};
Shot shoot(Room& s, int width = 320, int height = 180, int frame = 0) {
  const auto built = build(s);
  ir::Diagnostics d;
  if (!built) throw std::runtime_error("invalid WideLight test package");
  const auto opened = scene::OpenedScene::open(built->file, d);
  if (!opened) throw std::runtime_error(messages(d));
  scene::Worker worker(opened);
  const auto description = worker.describe(frame, {1}, d);
  if (!description) throw std::runtime_error(messages(d));
  CpuExecutor executor;
  CpuFrame made(description, width, height, [&](const ir::Hash& h) { return opened->evaluator().resource(h).value(); });
  return {width, height, made.sizes(0, executor).finish().pixels};
}

double linear(double x) { return x <= .04045 ? x/12.92 : std::pow((x+.055)/1.055,2.4); }
double code(double x) { return x <= .0031308 ? x*12.92 : 1.055*std::pow(x,1/2.4)-.055; }

namespace gather {
#include "../src/wide_gather.h"
}
namespace scan {
using std::max;
using std::min;
struct float3 { float x,y,z; };
#include "../src/wide_read.h"
}

// Read the actual 4K placement without painting eight million unrelated pixels.
std::shared_ptr<const WideField> first_field(Room& s, std::uint32_t parent = 0) {
  s.finish_room(true,parent);
  const auto built=build(s);
  ir::Diagnostics d;
  const auto opened=scene::OpenedScene::open(built->file,d);
  if (!opened) throw std::runtime_error(messages(d));
  auto description=scene::Worker(opened).describe(0,{1},d);
  if (!description) throw std::runtime_error(messages(d));
  SoftStore store;
  Placed placed;
  for (const auto* draw:description->overlay.at(0)->draws) {
    const auto& t=draw->transform;
    paint_draw(*draw,{270*t[0],-270*t[1],270*t[2],-270*t[3],1920+270*t[4],1080-270*t[5]},3840,2160,
        [&](const ir::Hash& h) {return opened->evaluator().resource(h).value();},store,placed);
    if (!placed.forms.empty() && placed.forms.front().wide) return placed.forms.front().wide;
  }
  throw std::runtime_error("no receiver");
}

// A preorder gather consumes a six-row group or skips to a later one.
// Check all branches, not just those selected by one viewing distance.
void bounded(const WideField& field) {
  const auto& room=*field.room;
  ASSERT_LT(room.size(),1u<<24);
  const auto sheets=uint32_t(room[0].x);
  ASSERT_EQ(room[0].y,float(1+6*sheets));
  ASSERT_LT(room[0].y,room[0].z);
  ASSERT_LE(room[0].z,float(room.size()));
  size_t sky=size_t(room[0].y)+1;
  while (sky<size_t(room[0].z)) {
    sky+=1+2*size_t(room[sky].x);
    ASSERT_LE(sky,size_t(room[0].z));
  }
  uint32_t bound=0;
  ASSERT_EQ(field.most.size(),sheets);
  for (uint32_t i=0;i<sheets;++i) {
    const auto run=room[6+6*i];
    const uint32_t begin=uint32_t(run.x),end=uint32_t(run.y);
    ASSERT_LE(begin,end);
    ASSERT_LE(end,room.size());
    ASSERT_EQ((end-begin)%6,0u);
    bound+=(end-begin)/6;
    ASSERT_LT(size_t(run.w),room.size());
    ASSERT_EQ(room[size_t(run.w)].x,float(field.most[i]));
    ASSERT_EQ(room[size_t(run.w)].z,float(kWideLooks));
    if (run.z!=2.f) {
      ASSERT_LE(size_t(run.w)+9,room.size());
      uint32_t previous=begin;
      double all=0;
      for (int stripe=0;stripe<8;++stripe) {
        const auto part=room[size_t(run.w)+1+size_t(stripe)];
        all+=part.z;
        ASSERT_EQ(part.x,float(previous));
        ASSERT_LE(part.x,part.y);
        ASSERT_LE(part.y,float(end));
        for (uint32_t j=previous;j<uint32_t(part.y);j+=6) ASSERT_LE(room[j+2].w,part.y);
        previous=uint32_t(part.y);
      }
      ASSERT_EQ(previous,end);
      ASSERT_EQ(all,double(field.most[i]));
    }
    for(uint32_t j=begin;j<end;j+=6) {
      const auto jump=uint32_t(room[j+2].w);
      if (!jump) continue;
      ASSERT_GT(jump,j);
      ASSERT_LE(jump,end);
      ASSERT_EQ((jump-j)%6,0u);
    }
  }
  const auto& grid=field.input;
  ASSERT_LE(13+field.sites(),uint32_t(grid[1].w));
  ASSERT_EQ(size_t(grid[1].w)+sheets,grid.size());
  // What a probe walks where nothing holds it, against what it is held to: that never bites in a room that is drawn. Each worker
  // of a surface or a stopper has a share of its own.
  uint64_t walked=0, promised=0, looked=0;
  for (uint32_t i=0;i<sheets;++i) {
    const auto plane=room[1+6*i], run=room[6+6*i];
    EXPECT_LE(field.most[i],uint64_t(run.y-run.x)/6);
    promised=std::max(promised,field.most[i]);
    const auto n=gather::wgXYZ(grid[0]);
    for (uint32_t k=0;k<field.sites();k+=1+field.sites()/2000) {
      const auto p=gather::wgXYZ(grid[13+k]);
      const float side=std::abs(gather::wgRow(plane,p));
      uint64_t all=0, looks=0;
      for (int part=0;part<(run.z==2.f ? 1 : 8);++part) {
        const auto of=run.z==2.f ? WideRow{run.x,run.y,room[size_t(run.w)].x,0} : room[size_t(run.w)+1+size_t(part)];
        uint64_t visits=0;
        for (uint32_t c=uint32_t(of.x);c<uint32_t(of.y);++visits) {
          const auto away=gather::wgXYZ(room[c])-p;
          const bool leaf=!(room[c+2].w>0), opens=!leaf && gather::wgDot(away,away)<room[c+3].w;
          if (!opens && run.z!=2.f && side>=1.e-5f && !(gather::wgDot(n,away)<=0)) {
            auto v=gather::wgIntegral(room.data(),c,p,away,side,room[c].w);
            if (run.z==1.f) v=v*gather::wgSmooth(side*room[5+6*i].w);
            looks+=!(gather::wgDot(n,v)<.012f);
          }
          c=leaf || opens ? c+6 : uint32_t(room[c+2].w);
        }
        ASSERT_LE(visits,uint64_t(of.z)) << "sheet " << i << ", part " << part;
        all+=visits;
      }
      ASSERT_LE(looks,kWideLooks) << "sheet " << i;
      walked=std::max(walked,all), looked=std::max(looked,looks);
    }
  }
  uint32_t links=0;
  for (uint32_t k=0;k<field.sites();++k) {
    const auto tag=grid[13+k].w;
    if (tag<0) {
      const auto index=size_t(-tag);
      ASSERT_GE(index,13+field.sites());
      ASSERT_LT(index,size_t(grid[1].w));
      ASSERT_LT(uint32_t(grid[index].x),field.sites());
      ASSERT_LT(uint32_t(grid[index].y),field.sites());
      ++links;
    } else if (tag>0) {
      const uint32_t side=1+(1u<<(uint32_t(tag)&7u));
      ASSERT_LE((uint32_t(tag)>>3)+side*side,field.sites());
    }
  }
  std::printf("walk: %u sites + %u joins, <=%u cells per evaluation, %llu walked of %llu promised, %llu looks, %u sheets, %zu sky rows\n",
              field.sites(),links,bound,(unsigned long long)walked,(unsigned long long)promised,(unsigned long long)looked,sheets,sky-size_t(room[0].y)-1);
  ASSERT_NE(field.read(),nullptr);
}

TEST(WideLight, CloseLightAroundAFold) {
  // A sloping lit panel beside the receiver, with only part of its last
  // cell lit. Slide the edge within that cell, sampling just beyond it.
  for (double edge:{.04,.13,.21}) {
    Room s;
    s.lit(s.card(-8,0,8,4,{}),s.plane({0,0,1,0},false));
    const Plane tilt{0,.8,.6,0};
    const auto dark=s.card(-8,-3,8,0,{}), patch=s.card(-4,-3,edge,0,{});
    const auto source=s.lit(patch,s.plane(tilt,false));
    s.form_light(source,s.form_lamp({0,.8,.6},0,S::FormLampKind::Far),s.stop_list({{0,{.5,0,0}},{1,{.5,0,0}}}));
    s.surface({dark,patch},{0,1},s.plane(tilt,true));
    const auto field=first_field(s);
    bounded(*field);
    const auto* data=field->read();
    constexpr double y=5.5/270;
    double worst=0;
    for(int i=0;i<96;++i) {
      const double x=edge+i/270.;
      // The two cosines give .64*y*u/r² at distance u along the panel.
      // Integrate across analytically and down the panel in log distance.
      double sum=0;
      constexpr int N=1000;
      const double dt=std::log1p(5/y)/N;
      for(int j=0;j<N;++j) {
        const double u=y*std::expm1((j+.5)*dt), a=std::hypot(u+.6*y,.8*y);
        const auto primitive=[&](double t){return (t/(t*t+a*a)+std::atan(t/a)/a)/ (2*a*a);};
        sum+=.64*y*u*(primitive(edge-x)-primitive(-4-x))*(u+y)*dt;
      }
      const double ref=4*linear(.5)*sum/std::numbers::pi;
      const double got=scan::wideAt(data,float(1919.5+270*x),1074,{},0);
      worst=std::max(worst,255*std::abs(code(got)-code(ref)));
    }
    std::printf("edge %.2f: %u probes, max %.3f codes\n",edge,field->sites(),worst);
    EXPECT_LT(worst,1.5);
  }
}

TEST(WideLight, TheHaloIsDimmerThanItsSource) {
  Room s;
  s.lit(s.card(-8,-4,8,4,{}),s.plane({0,0,1,0},false),{.42,.35,.38},{.1,.1,.1});
  s.panel(-1.5,-.02,1.5,.02,.1,{.25,.6,1},32);
  s.finish_room();
  const auto c=shoot(s).at(160,90);
  for (size_t k=0;k<3;++k) {
    const double source=RGB{.25,.6,1}[k], lit=c[k];
    EXPECT_LE(lit,source+.002);
    EXPECT_GT(lit,.55*source);
  }
}

TEST(WideLight, AThinLampDoesNotBreakIntoDotsOnASmallReceiver) {
  Room s;
  s.lit(s.card(-.1,-.1,.1,.1,{}),s.plane({0,0,1,0},false));
  constexpr double d=.02, half=.005;
  s.panel(-1.5,-half,1.5,half,d,{1,0,0});
  const auto field=first_field(s);
  const auto* data=field->read();
  double worst=0;
  for (int i=-25;i<=25;++i) {
    const double x=i/270.;
    const auto angle=[&](double u) {return std::atan2(u*half,d*std::sqrt(u*u+d*d+half*half));};
    const double reference=2*(angle(1.5-x)+angle(1.5+x))/std::numbers::pi;
    const double got=scan::wideAt(data,float(1919.5+i),1079.5f,{},0);
    worst=std::max(worst,255*std::abs(code(got)-code(reference)));
  }
  EXPECT_LT(worst,1.5);
}

TEST(WideLight, TheFaceLookingStraightAtAPanelStaysDimmer) {
  Room s;
  const auto z=s.b.constant(0).id;
  s.lit(s.card(-1,-1,1,1,{}),s.form({z,z,z,s.b.constant(1).id},{S::FormPieceT{}}));
  s.panel(-.1,-.1,.1,.1,2,{.5,0,0},32768);
  const auto field=first_field(s);
  const auto got=scan::wideAt(field->read(),1919.5f,1079.5f,{0,0,1},0);
  EXPECT_LE(got,linear(.5)+.0001);
  EXPECT_GT(got,linear(.48));
}

TEST(WideLight, CloseLineOnAWall) {
  for (double d:{.05,.1,.2}) {
    Room s;
    s.lit(s.card(-8,-4,8,4,{}),s.plane({0,0,1,0},false));
    s.panel(-1.5,-.02,1.5,.02,d,{1,0,0});
    const auto field=first_field(s);
    bounded(*field);
    const auto* data=field->read();
    double worst=0;
    for (int i=0;i<128;++i) {
      const double y=(i+.5)/270.;
      // Solid angle of a rectangle on a parallel plane, divided by pi.
      const auto angle=[&](double v) {return std::atan2(1.5*v,d*std::sqrt(2.25+d*d+v*v));};
      const double ref=2*(angle(y+.02)-angle(y-.02))/std::numbers::pi;
      const double got=scan::wideAt(data,1919.5f,float(1079-i),{},0);
      worst=std::max(worst,255*std::abs(code(got)-code(ref)));
    }
    std::printf("line %.2f: %u probes, max %.3f codes\n",d,field->sites(),worst);
    EXPECT_LT(worst,1.5);
  }
}

// A picture shines equally to every side: dA/r^2. 400 x 400 cells versus a 32 x 32 sheet.
double rectangle(double x, double y, double z, RGB n, double left, double bottom, double right, double top) {
  double sum = 0;
  constexpr int N = 400;
  for (int j = 0; j < N; ++j) for (int i = 0; i < N; ++i) {
    const double dx = left-x+(right-left)*(i+.5)/N, dy = bottom-y+(top-bottom)*(j+.5)/N;
    const double r2 = dx*dx + dy*dy + z*z;
    sum += std::max(0.,dx*n[0]+dy*n[1]+z*n[2]) /(r2*std::sqrt(r2));
  }
  return sum*(right-left)*(top-bottom)/(std::numbers::pi*N*N);
}


// A small facing receiver, illuminated by a hand-built room.
struct LitRoom : Room {
  uint32_t face=card(-1,-1,1,1,{});
  LitRoom() { lit(face,plane({0,0,1,0},false)); }
  void screen(uint32_t n, double z=2) {
    S::WidePictureT part;
    part.nodes={n}, part.strength=value(1.);
    give(std::move(part),plane({0,0,1,-z},true));
  }
  uint32_t source() {
    auto g=group();
    pkg->composition->nodes[g]->part=S::Part::Source;
    return g;
  }
  double red() {
    finish_room();
    return coverage2d::linear(shoot(*this,128,72).at(64,36)[0]);
  }
};

TEST(WideReview, ARefusedScreenRefusesItsReceiverEvenFromTheCache) {
  LitRoom s;
  const auto n=s.card(-1,-1,1,1,{1,0,0},s.source());
  s.overdash(n);
  s.screen(n);
  s.t().root=s.frames(3);
  s.finish_room();
  const auto built=build(s);
  ASSERT_TRUE(built);
  ir::Diagnostics d;
  const auto scene=scene::OpenedScene::open(built->file,d);
  ASSERT_TRUE(scene) << messages(d);
  scene::Worker w(scene);
  for(int i=0;i<3;++i) {
    ir::Diagnostics diagnostics;
    EXPECT_FALSE(w.describe(i,{1},diagnostics)) << i;
    EXPECT_NE(messages(diagnostics).find("node "+std::to_string(n)),std::string::npos) << messages(diagnostics);
  }
}

TEST(WideReview, TwoClocksInOneRoom) {
  LitRoom s;
  auto& hold=s.pkg->composition->nodes[s.face]->own_time;
  hold=std::make_unique<S::ExprRefT>();
  hold->outputs={s.b.constant(0).id};
  s.lit(s.card(2,-1,4,1,{}),s.plane({0,0,1,0},false));
  s.sky({0,.1,0});
  s.w.values->outputs[4]=s.b.time().id;
  const auto g=s.source(), panel=s.card(-1,-1,1,1,{1,0,0},g);
  s.base(g,P::Opacity,expr({s.b.time().id}));
  s.screen(panel);
  s.t().root=s.frames(60);
  s.finish_room();
  const auto shot=shoot(s,320,180,30);
  EXPECT_LT(shot.at(160,90)[0],.01);
  EXPECT_GT(shot.at(226,90)[0],.5);
}

TEST(WideReview, AHostNeedNotShine) {
  LitRoom s;
  const auto host=s.group(), group=s.group();
  const auto panel=s.card(-1,-1,1,1,{1,0,0},group);
  s.pkg->composition->nodes[panel]->order_by.emplace_back(host,S::OrderSide::InFront);
  s.base(panel,P::Order,constant({1}));
  s.screen(group);
  s.base(panel,P::ZIndex,constant({-1}));
  s.base(host,P::ZIndex,constant({-1}));
  EXPECT_GT(s.red(),.1);
}

std::uint32_t row_picture(Room& s, uint32_t parent) {
  S::TableT table;
  table.rows=2, table.sample_step=s.frame;
  S::NodeKindUnion k;
  k.Set(std::move(table));
  S::CopiesT copies;
  copies.table=s.add(std::move(k),0,"Table");
  k.Set(std::move(copies));
  return s.add(std::move(k),parent,"Copies");
}

TEST(WideReview, NoCopiedReceiverUsesItsPrototypesPlace) {
  Room s;
  const auto row=row_picture(s,0);
  const auto path=s.card(-1,-1,1,1,{},row);
  s.lit(path,s.plane({0,0,1,0},false));
  s.panel(0,0,1,1,1,{1,0,0});
  s.finish_room();
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(s.wire(),d));
  EXPECT_NE(messages(d).find("WideLight on a child of Copies"),std::string::npos) << messages(d);
}

TEST(WideReview, NoViewCanDisappearFromALampsPicture) {
  for(bool film : {true,false}) {
    LitRoom s;
    const auto source=s.card(-1,-1,1,1,{},s.source());
    s.paint_with(source,true,s.video_paint(film ? s.footage() : s.view()),S::PaintUnit::Box);
    s.screen(source);
    s.finish_room();
    ir::Diagnostics d;
    const auto built=ir::build_package(s.wire(),d);
    if (film) EXPECT_TRUE(built) << messages(d);
    else {
      EXPECT_FALSE(built);
      EXPECT_NE(messages(d).find("View in a WideLight"),std::string::npos) << messages(d);
    }
  }
}

TEST(WideReview, NoPrototypeSilentlyGivesNothingOrItsParentsShare) {
  for(bool both : {false,true}) {
    LitRoom s;
    const auto row=row_picture(s,s.source());
    const auto child=s.card(-1,-1,1,1,{1,0,0},row);
    if (both) s.surface({row,child},{1.,.3},s.plane({0,0,1,-2},true));
    else s.screen(child);
    s.finish_room();
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.wire(),d));
    EXPECT_NE(messages(d).find("a child of Copies in a WideLight"),std::string::npos) << messages(d);
  }
}

TEST(WideReview, EveryCopyShines) {
  LitRoom s;
  const auto copies=row_picture(s,s.source());
  s.card(-1,-1,1,1,{1,0,0},copies);
  s.screen(copies);
  EXPECT_GT(s.red(),.1);
}

TEST(WideReview, AScreenCannotContainAViewDependentGridOrShader) {
  for(bool shader : {false,true}) {
    LitRoom s;
    auto g=s.source();
    if (shader) {
      const auto m=s.card(-1,-1,1,1,{1,0,0},g);
      s.paint_with(m,true,s.shader(S::ShaderPoint::Paint,"Hatch"));
    } else {
      S::LatticeLinesT l;
      l.origin=std::make_unique<S::Vec2>(0,0);
      l.step=std::make_unique<S::Vec2>(1,1);
      l.x_first=-7,l.x_last=7,l.y_first=-4,l.y_last=4;
      l.domain_min=std::make_unique<S::Vec2>(-8,-4);
      l.domain_max=std::make_unique<S::Vec2>(8,4);
      S::Path2DT line;
      line.source.Set(std::move(l));
      S::NodeKindUnion k;
      k.Set(std::move(line));
      s.add(std::move(k),g,"Grid");
    }
    s.screen(g);
    s.finish_room();
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.wire(),d));
    EXPECT_NE(messages(d).find("PAINT_UNSUPPORTED"),std::string::npos) << messages(d);
    EXPECT_NE(messages(d).find(shader ? "shader" : "LatticeLines"),std::string::npos) << messages(d);
  }
}

TEST(WideReview, AWallThatOnlyGivesDoesNotSendItsShade) {
  LitRoom s;
  const Plane plane{0,.8,.6,.5};
  const auto n=s.card(-1,-2,1,-.6,{},s.source());
  s.lit(n,s.plane(plane,false),{1,1,1},{.8,.8,.8});
  s.users.pop_back();
  s.surface({n},{0},s.plane(plane,true));
  EXPECT_LT(s.red(),.001);
}

TEST(WideReview, AHorizonCrossesTheLastStripOfFloor) {
  double prior=0;
  for (int i=-2;i<=14;++i) {
    LitRoom s;
    const auto n=s.card(-1,-1,1,0,{},s.source());
    const double horizon=-i*.004;
    Plane ground{0,1,0,2.6};
    const auto p=s.lit(n,s.plane(ground,false,.1,horizon));
    s.form_light(p,s.form_lamp({0,1,0},0,S::FormLampKind::Far),s.stop_list({{0,{.7,0,0}},{1,{.7,0,0}}}));
    s.surface({n},{1},s.plane(ground,true,.1,horizon));
    s.w.closed=.5;
    const double now=s.red();
    EXPECT_LT(now,.1);
    if(i>-2) EXPECT_NEAR(now,prior,.002) << horizon;
    prior=now;
  }
}

TEST(WideReview, ADarkScreenTakesTheUnseenRoomsLight) {
  const auto draw=[](bool cover) {
    LitRoom s;
    const auto n=s.card(-2,-2,2,2,{},s.source());
    const auto p=s.lit(n,s.plane({0,0,1,1},false));
    s.form_light(p,s.form_lamp({0,0,1},0,S::FormLampKind::Far),s.stop_list({{0,{.6,0,0}},{1,{.6,0,0}}}));
    s.surface({n},{1},s.plane({0,0,1,1},true));
    s.w.closed=.5;
    if(cover) s.panel(-2,-2,2,2,1,{0,0,0});
    return s.red();
  };
  const auto open=draw(false);
  EXPECT_GT(open,.1);
  EXPECT_LT(draw(true),open*.5);
}

TEST(WideReview, ARemoteFadingGroupDoesNotWidenTheScreenAtZero) {
  const auto draw=[](double alpha) {
    LitRoom s;
    const auto panel=s.source();
    s.card(-.2,-.2,.2,.2,{.3,0,0},panel);
    if(alpha>=0) {
      const auto g=s.group(panel);
      s.base(g,P::LayerOpacity,constant({alpha}));
      s.card(40,0,41,1,{.3,0,0},g);
    }
    s.screen(panel,.2);
    return s.red();
  };
  const auto alone=draw(-1);
  EXPECT_GT(alone,.03);
  EXPECT_NEAR(draw(0),alone,.002);
  EXPECT_NEAR(draw(.0001),alone,.002);
}

TEST(WideReview, AHandMadeRoomHasAnIdentity) {
  const auto make=[](double red) {
    auto room=std::make_shared<scene::WideRoom>();
    room->skies.push_back({{0,1,0,red,0,0}});
    scene::FormUse f;
    f.wide=std::make_shared<const scene::WideUse>(scene::WideUse{room,{1,0,0,1,0,0},{0,0,0,1}});
    return scene::make_form_use(std::move(f))->hash;
  };
  EXPECT_EQ(make(.5),make(.5));
  EXPECT_NE(make(.5),make(.6));
}

// Of a room by hand, under a sky of `points`, a plane that it lights.
scene::FormUse in_a_room(int k, size_t points = 1, std::shared_ptr<const scene::PictureContent> picture = nullptr) {
  auto room = std::make_shared<scene::WideRoom>();
  room->skies.emplace_back(points, std::array<double, 6>{0, 1, 0, .005 * (k + 1), 0, 0});
  if (picture) {
    room->sheets.push_back({scene::WideSheet::Kind::Picture});
    room->sheets.back().picture = std::move(picture);
  }
  room->hash = ir::blake3({reinterpret_cast<const uint8_t*>(&k), sizeof k});
  auto shape = std::make_shared<scene::Form>();
  shape->pieces.push_back({.shape = scene::FormPiece::Shape::Plane, .from = {0, 0, 1, 0}, .to = {0, 0, 0, 1}});
  scene::FormUse f;
  f.form = std::move(shape), f.wide = std::make_shared<const scene::WideUse>(scene::WideUse{room, {1, 0, 0, 1, 0, 0}, {0, 0, 0, 1}});
  return f;
}
std::shared_ptr<const WideField> part_of(const scene::FormUse& f, int part, SoftStore& store, const CpuResources& resources = {}) {
  return wide_field(f, {.01, 0, 0, .01, 0, 0}, {10. * part, 0, 10. * part + 8, 8}, resources, store);
}
// A content whose size takes a resource, so that a room with it is solved as `resources` has it.
std::shared_ptr<const scene::PictureContent> that_asks() {
  scene::Draw2 d;
  d.geometry = scene::GeometryRef::resource(ir::blake3({}));
  d.color = {1, 1, 1, 1}, d.opacity = 1;
  return scene::make_picture_content({d});
}

// A body that moves is another room at each step of an open shutter, and frames are laid out a dozen at once: what lights its parts is
// asked for from all those rooms by turns, and more than once for each part.
TEST(WideReview, ManyRoomsInUseTogetherAreEachSolvedOnce) {
  SoftStore store;
  constexpr int kRooms = 96, kParts = 6;
  std::vector<scene::FormUse> parts;
  for (int k = 0; k < kRooms; ++k) parts.push_back(in_a_room(k));
  std::vector<std::shared_ptr<const WideField>> first;
  for (int asked = 0; asked < 3; ++asked)
    for (int part = 0; part < kParts; ++part)
      for (int k = 0; k < kRooms; ++k) {
        const auto field = part_of(parts[size_t(k)], part, store);
        ASSERT_TRUE(field);
        if (!asked) first.push_back(field);
        else EXPECT_EQ(field, first[size_t(part * kRooms + k)]);
      }
  EXPECT_EQ(wide_kept(store).solves, uint64_t(kRooms));
}

// A room's rows are in the fields that it lights too. They are let go with it, and what is kept is counted whole.
TEST(WideReview, ARoomThatIsLetGoLeavesNoRowsBehind) {
  SoftStore store;
  constexpr size_t kLimit = 1 << 20, kPoints = 500;
  wide_limits(store, kLimit, size_t(128) << 20);
  std::vector<std::weak_ptr<const std::vector<WideRow>>> rows;
  for (int k = 0; k < 100; ++k) {
    const auto f = in_a_room(k, kPoints);
    for (int part = 0; part < 3; ++part) {
      const auto field = part_of(f, part, store);
      if (!part) rows.push_back(field->room);
      else EXPECT_EQ(field->room, rows.back().lock());
    }
    const auto kept = wide_kept(store);
    size_t rooms = 0, bytes = 0;
    for (const auto& r : rows)
      if (const auto held = r.lock()) ++rooms, bytes += held->size() * sizeof(WideRow) + kPoints * 6 * sizeof(double) + 192 * 6 * sizeof(double);
    ASSERT_EQ(rooms, kept.rooms);
    ASSERT_EQ(3 * rooms, kept.fields);
    ASSERT_LE(bytes, kept.room_bytes);  // its rows, its sky, and what that gives from 192 sides
    ASSERT_LE(kept.room_bytes, kLimit);
  }
  EXPECT_LT(wide_kept(store).rooms, 100u);
}

TEST(WideReview, FieldsAreLetGoByTheirOwnLimit) {
  SoftStore store;
  constexpr size_t kLimit = 1 << 18;
  wide_limits(store, size_t(256) << 20, kLimit);
  const auto f = in_a_room(0);
  std::vector<std::weak_ptr<const WideField>> made;
  for (int part = 0; part < 200; ++part) made.push_back(part_of(f, part, store));
  const auto kept = wide_kept(store);
  EXPECT_LE(kept.field_bytes, kLimit);
  EXPECT_GT(kept.fields, 1u);
  EXPECT_LT(kept.fields, made.size());
  EXPECT_EQ(size_t(std::ranges::count_if(made, [](const auto& m) { return !m.expired(); })), kept.fields);
  EXPECT_EQ(part_of(f, 199, store), made.back().lock());
  EXPECT_TRUE(part_of(f, 0, store));
  EXPECT_EQ(wide_kept(store).solves, 1u);
}

// However many are solved beside it, a room in work is no part of what a limit lets go: who asks for it waits for the one that solves it.
TEST(WideReview, ARoomInWorkIsNotSolvedASecondTime) {
  SoftStore store;
  wide_limits(store, 1, 1);
  const auto slow = in_a_room(0, 1, that_asks());
  std::future<std::shared_ptr<const WideField>> second;
  const CpuResources resources = [&](const ir::Hash&) -> std::span<const uint8_t> {
    if (second.valid()) return {};
    EXPECT_EQ(wide_kept(store).working, 1u);
    for (int k = 1; k < 5; ++k) EXPECT_TRUE(part_of(in_a_room(k), 0, store));
    EXPECT_EQ(wide_kept(store).rooms, 1u);
    second = std::async(std::launch::async, [&] { return part_of(slow, 0, store, [](const ir::Hash&) { return std::span<const uint8_t>{}; }); });
    EXPECT_EQ(second.wait_for(std::chrono::milliseconds(300)), std::future_status::timeout);
    return {};
  };
  EXPECT_TRUE(part_of(slow, 0, store, resources));
  EXPECT_TRUE(second.get());
  const auto kept = wide_kept(store);
  EXPECT_EQ(kept.solves, 5u);
  EXPECT_EQ(kept.working, 0u);
}

TEST(WideReview, ARoomThatCannotBeSolvedLeavesNothing) {
  SoftStore store;
  const auto f = in_a_room(0, 1, that_asks());
  std::future<std::shared_ptr<const WideField>> second;
  const CpuResources fails = [&](const ir::Hash&) -> std::span<const uint8_t> {
    // Who waits meanwhile solves it with what he has.
    second = std::async(std::launch::async, [&] { return part_of(f, 0, store, [](const ir::Hash&) { return std::span<const uint8_t>{}; }); });
    second.wait_for(std::chrono::milliseconds(100));
    throw std::runtime_error("it can't be read");
  };
  EXPECT_THROW(part_of(f, 0, store, fails), std::runtime_error);
  EXPECT_TRUE(second.get());
  auto kept = wide_kept(store);
  EXPECT_EQ(kept.solves, 1u);
  EXPECT_EQ(kept.working, 0u);
  SoftStore other;
  EXPECT_THROW(part_of(f, 0, other, [](const ir::Hash&) -> std::span<const uint8_t> { throw std::runtime_error("nor here"); }), std::runtime_error);
  kept = wide_kept(other);
  EXPECT_EQ(kept.working + kept.rooms + kept.fields + kept.room_bytes, 0u);
}

TEST(WideReview, AFlatParentDoesNotCollapseItsRoom) {
  LitRoom s;
  s.base(0,P::Scale,constant({1,1,0}));
  s.sky({.25,0,0});
  EXPECT_NEAR(s.red(),.25,.01);
}
TEST(WideLight, APanelLightsAPlaneAndTwoPanelsTurnAFigure) {
  for (bool flat : {true,false}) {
    Room s;
    auto face = s.card(-4,-3,4,3,{0,0,0});
    const auto z = s.b.constant(0).id;
    s.lit(face, flat ? s.plane({0,0,1,0},false) : s.form({z,z,z,s.b.constant(2).id}, {S::FormPieceT{}}));
    s.panel(-3,-1,-1,1,2,{1,0,0});
    if (!flat) s.panel(1,-1,3,1,2,{0,0,1});
    s.finish_room();
    auto shot = shoot(s);
    double worst = 0;
    for (int ix = 122; ix <= 198; ix += 4) {
      const double x = (ix+.5-160)/22.5, y = -.5/22.5;
      const RGB normal = flat ? RGB{0,0,1} : RGB{x/2,y/2,std::sqrt(1-(x*x+y*y)/4)};
      const auto c = shot.at(ix,90);
      for (int side : {-1,1}) {
        const double want = flat && side > 0 ? 0 : rectangle(x,y,2,normal,2*side-1,-1,2*side+1,1);
        const auto got = c[side+1];
        worst = std::max(worst, flat ? std::abs(code(want)-got)*255 : std::abs(want-linear(got)));
      }
    }
    std::printf("panel %s max %.6f\n", flat ? "codes" : "figure", worst);
    EXPECT_LT(worst, flat ? 2 : .04);
  }
}

TEST(WideLight, ASignShinesSidewaysAndItsLightTurnsContinuouslyAcrossTheSheet) {
  Room s;
  const auto z=s.b.constant(0).id, one=s.b.constant(1).id;
  const auto p=s.lit(s.card(-1,-1,1,1,{}),s.form({z,z,z,one},{S::FormPieceT{}}));
  const auto stood=s.plane({0,0,1,0},false);
  s.pkg->composition->nodes[stood]->kind.AsForm()->values->outputs[3]=(s.b.time()*.6-.1).id;
  s.pkg->composition->nodes[p]->kind.AsFormPaint()->stands=stood;
  s.panel(1.2,-1,2.2,1,0,{1,0,0});
  s.panel(-.8,-.8,.8,.8,0,{0,0,1},.25);
  s.t().root=s.frames(21);
  s.finish_room();
  double last=0, jump=0;
  for(int frame=0; frame<=20; ++frame) {
    auto shot=shoot(s,128,72,frame);
    const double blue=linear(shot.at(64,36)[2]);
    if(frame==10) EXPECT_GT(linear(shot.at(70,36)[0]),.08);
    if(frame) jump=std::max(jump,std::abs(last-blue));
    last=blue;
  }
  std::printf("turning by the sign largest change %.6f\n",jump);
  EXPECT_LT(jump,.08);
}

TEST(WideLight, ADisplayShinesThroughItsWallAndNotOnItself) {
  const auto draw=[](bool wall,bool self,double alpha) {
    Room s;
    const auto receiver=s.card(-1,-1,1,1,{});
    s.lit(receiver,s.plane({0,0,1,0},false));
    const auto screen=s.card(-2,-2,2,2,{1,0,0});
    s.pkg->composition->nodes[screen]->part=S::Part::Source;
    s.base(screen,P::Opacity,constant({alpha}));
    S::WidePictureT panel;
    panel.nodes={screen};
    if(self) panel.nodes.push_back(receiver);
    panel.strength=s.value(.4);
    const auto sheet=s.plane({0,0,1,-2},true);
    s.give(std::move(panel),sheet);
    if(wall) {
      const auto node=s.card(-2,-2,2,2,{});
      s.pkg->composition->nodes[node]->part=S::Part::Source;
      s.lit(node,s.plane({0,0,1,-2},false));
      s.surface({node},{0},sheet);
    }
    s.finish_room();
    return linear(shoot(s,128,72).at(64,36)[0]);
  };
  const double lit=draw(false,false,1);
  EXPECT_GT(lit,.1);
  EXPECT_NEAR(draw(true,false,1),lit,.001);
  EXPECT_NEAR(draw(true,false,.5),lit*.5,.002);
  EXPECT_LT(draw(false,true,1),.001);
}

TEST(WideLight, ABoxTakesTheSkyButNotThroughItsOwnSheet) {
  Room s;
  const auto wall=s.card(-4,-3,4,3,{});
  s.lit(wall,s.plane({0,0,1,0},false));
  const auto box=s.card(-1,-1,1,1,{});
  s.pkg->composition->nodes[box]->part=S::Part::Source;
  auto& block=*s.w.stoppers.emplace_back(std::make_unique<S::WideStopperT>());
  block.nodes={box},block.stands=s.plane({0,0,1,-.5},true);
  s.sky({.5,.5,.5});
  s.finish_room();
  const auto shot=shoot(s);
  EXPECT_LT(linear(shot.at(160,90)[0]),.15);
  EXPECT_GT(linear(shot.at(220,90)[0]),.45);
}

TEST(WideLight, AStopperTakesTheSkyFromTheWayItCovers) {
  Room s;
  s.lit(s.card(-4,-3,4,3,{}),s.plane({0,0,1,0},false));
  auto& block=*s.w.stoppers.emplace_back(std::make_unique<S::WideStopperT>());
  const auto n=s.card(-.6,-1,.6,1,{});
  s.pkg->composition->nodes[n]->part=S::Part::Source;
  block.nodes={n},block.stands=s.plane({0,0,1,-1},true);
  S::WideSkyT sky;
  sky.ways={s.value(1)};
  for(double v:{0.,0.,1.,0.,0.})s.value(v);
  sky.ways.push_back(s.value(-1));
  for(double v:{0.,0.,0.,0.,1.})s.value(v);
  s.give(std::move(sky));
  s.finish_room();
  auto shot=shoot(s);
  const auto left=shot.at(137,90),right=shot.at(182,90);
  EXPECT_GT(left[2]-left[0],.045);
  EXPECT_GT(right[0]-right[2],.045);
}

TEST(WideLight, AWallIsOneDrawingEvenInPiecesAndUnderAFade) {
  const auto draw=[](int parts,bool cover,bool clear,double fade) {
    Room s;
    s.lit(s.card(-2,-2,2,2,{}),s.plane({0,0,1,0},false));
    const auto group=s.group();
    s.pkg->composition->nodes[group]->part=S::Part::Source;
    s.base(group,P::LayerOpacity,constant({fade}));
    const auto shape=s.plane({0,.8,.6,.5},false);
    const auto lamp=s.form_lamp({0,0,1},0,S::FormLampKind::Far);
    const auto stops=s.stop_list({{0,{.55,0,0}},{1,{.55,0,0}}});
    std::vector<std::uint32_t> nodes;
    std::vector<double> gives;
    for(int i=0;i<parts;++i) {
      const auto n=s.card(-1.+2.*i/parts,-2.,-1.+2.*(i+1)/parts,-.6,{},group);
      s.form_light(s.lit(n,shape),lamp,stops);
      nodes.push_back(n),gives.push_back(1);
    }
    if(cover||clear) {
      const auto top=s.card(-1,-2,1,-.6,{},group);
      if(clear) s.base(top,P::Opacity,constant({0}));
      s.lit(top,shape);
      nodes.push_back(top),gives.push_back(0);
    }
    s.surface(nodes,gives,s.plane({0,.8,.6,.5},true));
    s.finish_room();
    return linear(shoot(s,128,72).at(64,36)[0]);
  };
  const double whole=draw(1,false,false,1);
  EXPECT_GT(whole,.05);
  EXPECT_NEAR(draw(100,false,false,1),whole,.002);
  EXPECT_NEAR(draw(1,true,false,1),0,.001);
  EXPECT_NEAR(draw(1,true,true,1),whole,.001);
  EXPECT_NEAR(draw(1,false,false,.5),whole*.5,.002);
}

// What a net bends is painted by a picture of itself: the same light comes from it, and none of what in it is not lit.
TEST(WideLight, ASurfaceGivesTheSameThroughAPictureOfItself) {
  const auto draw=[](bool carried,bool lit) {
    Room s;
    s.lit(s.card(-2,-2,2,2,{}),s.plane({0,0,1,0},false));
    const auto shown=s.group(), inside=carried ? s.group() : shown;
    s.pkg->composition->nodes[shown]->part=s.pkg->composition->nodes[inside]->part=S::Part::Source;
    const auto shape=s.plane({0,.8,.6,.5},false);
    auto n=s.card(-1,-2,1,-.6,{.55,.1,.1},inside);
    if(lit) s.form_light(s.lit(n,shape),s.form_lamp({0,0,1},0,S::FormLampKind::Far),s.stop_list({{0,{.55,0,0}},{1,{.55,0,0}}}));
    if(carried) {
      n=s.card(-1,-2,1,-.6,{},shown);
      s.paint_with(n,true,s.soft_picture(inside,{0,0}));
    }
    s.surface({n},{1},s.plane({0,.8,.6,.5},true));
    s.finish_room();
    return linear(shoot(s,128,72).at(64,36)[0]);
  };
  const double whole=draw(false,true);
  EXPECT_GT(whole,.05);
  EXPECT_NEAR(draw(true,true),whole,.002);
  EXPECT_NEAR(draw(true,false),0,.001);
}

// Two drawings that change as one are painted by one picture: each gives its own share, whichever comes first, one that lies on
// another plane none here, and it is all the same where a picture is in a picture.
TEST(WideLight, PartsOfOnePictureGiveTheirOwnShares) {
  const auto draw=[](int carried,std::array<double,2> gives,bool turned=false) {  // a share below 0: on another plane
    Room s;
    s.lit(s.card(-2,-2,2,2,{}),s.plane({0,0,1,0},false));
    const auto shown=s.group();
    s.pkg->composition->nodes[shown]->part=S::Part::Source;
    std::vector<std::uint32_t> in{shown};
    for (int k=0;k<carried;++k) in.push_back(s.group()), s.pkg->composition->nodes[in.back()]->part=S::Part::Source;
    std::vector<std::uint32_t> parts;
    std::vector<double> shares;
    for (int k=0;k<2;++k) {
      const int side=turned ? 1-k : k;
      const double x=side ? 0 : -1, share=gives[std::size_t(side)];
      const auto n=s.card(x,-2,x+1,-.6,{.55,.1,.1},in.back());
      s.form_light(s.lit(n,s.plane({0,.8,.6,.5},false)),s.form_lamp({0,0,1},0,S::FormLampKind::Far),s.stop_list({{0,{.55,0,0}},{1,{.55,0,0}}}));
      if (share<0 && !carried) s.base(n,P::Opacity,constant({0}));
      if (share>=0) parts.push_back(n), shares.push_back(share);
    }
    std::uint32_t carrier=0;
    for (int k=carried;k-->0;) {
      carrier=s.card(-1,-2,1,-.6,{},in[std::size_t(k)]);
      s.paint_with(carrier,true,s.soft_picture(in[std::size_t(k)+1],{0,0}));
    }
    const auto sheet=s.plane({0,.8,.6,.5},true);
    if (carried) s.surface({carrier},{0},sheet,parts,shares);
    else s.surface(parts,shares,sheet);
    s.finish_room();
    const auto shot=shoot(s,128,72);
    return std::array{linear(shot.at(50,36)[0]),linear(shot.at(78,36)[0])};
  };
  for (const auto& gives:std::vector<std::array<double,2>>{{1,0},{0,1},{.4,2.},{1,-1},{-1,.5}}) {
    const auto want=draw(0,gives);
    EXPECT_GT(want[0]+want[1],.01);
    if (gives[0]+gives[1]==1) EXPECT_GT(std::abs(want[0]-want[1]),.01);
    for (int carried:{1,2}) for (bool turned:{false,true}) {
      const auto got=draw(carried,gives,turned);
      for (std::size_t k=0;k<2;++k) EXPECT_NEAR(got[k],want[k],.002) << gives[0] << ' ' << gives[1] << ", in " << carried << (turned ? ", turned" : "");
    }
  }
}

TEST(WideLight, TheUnseenRoomTakesTheAngleAndNotTheArea) {
  // Only the return through the unseen walls reaches a plane facing away
  // from the patch. A nearby square spans almost the whole hemisphere.
  const auto draw=[](double z) {
    Room s;
    s.lit(s.card(-2,-2,2,2,{}),s.plane({0,0,1,0},false));
    const auto n=s.card(-1,-1,1,1,{});
    s.pkg->composition->nodes[n]->part=S::Part::Source;
    const auto p=s.lit(n,s.plane({0,0,1,z},false));
    s.base(p,P::LightGain,constant({0}));
    s.form_light(p,s.form_lamp({0,0,1},0,S::FormLampKind::Far),
                   s.stop_list({{0,{.5,0,0}},{1,{.5,0,0}}}));
    s.surface({n},{.25},s.plane({0,0,1,z},true));
    s.w.closed=.5;
    s.finish_room();
    return linear(shoot(s,128,72).at(64,36)[0]);
  };
  const auto angle=[](double d) { return 4*std::atan2(1.,d*std::sqrt(2.+d*d)); };
  const double away=draw(1);
  EXPECT_GT(away,.01);
  EXPECT_NEAR(draw(.001),away*angle(.001)/angle(1.),.004);
}

TEST(WideLight, AWallTakesTheSkyEvenlyAlongItsFoot) {
  Room s;
  const Plane ground{0,1,0,2.6}, wall{0,0,1,7.5};
  const auto boards=s.card(-8,-4.6,8,-1.1,{}), plaster=s.card(-8,-1.1,8,4.6,{});
  s.lit(boards,s.plane(ground,false,.1,.9),{.54,.42,.29});
  s.lit(plaster,s.plane(wall,false,.1,.9),{.62,.60,.64});
  s.surface({boards},{1},s.plane(ground,true,.1,.9));
  s.surface({plaster},{1},s.plane(wall,true,.1,.9));
  S::WideSkyT sky;
  const auto way=[&](double x,double y,double z,double gray) {
    sky.ways.push_back(s.value(x));
    for (double v : {y,z,gray,gray,gray}) s.value(v);
  };
  way(0,1,0,.6);
  for(int i=0;i<8;++i) {
    const double a=i*std::numbers::pi/4;
    way(std::cos(a),0,std::sin(a),.27);
  }
  way(0,-1,0,.135);
  s.give(std::move(sky));
  s.w.closed=.5;
  s.finish_room();
  auto shot=shoot(s,960,540);
  // Neighbouring floor points see virtually the same half of the sky.
  // The wall must not turn into a dashed line, one dash per emitter cell.
  double worst=0;
  for(int y=345;y<=349;++y) for(int x=100;x<=850;++x) {
    const auto diff=shot.at(x,y)[0]-shot.at(x+17,y)[0];
    worst=std::max(worst,std::abs(diff)*255);
  }
  std::printf("sky along the corner, largest local step %.3f codes\n",worst);
  EXPECT_LT(worst,1.);
}

TEST(WideLight, AShareOfTheSkyOnly) {
  Room s;
  const auto p=s.lit(s.card(-3,-2,3,2,{}),s.plane({0,0,1,0},false));
  s.base(p,P::LightGain,constant({.25}));
  s.sky({.8,.4,.2});
  s.finish_room();
  const auto shot=shoot(s);
  EXPECT_NEAR(linear(shot.at(160,90)[0]),.2,.01);
}

TEST(WideLight, TheSameSkyOverEveryNormal) {
  Room s;
  const auto z = s.b.constant(0).id;
  s.lit(s.card(-3,-2,3,2,{}), s.form({z,z,z,s.b.constant(2).id}, {S::FormPieceT{}}));
  s.sky({.2,.4,.6});
  s.finish_room();
  auto shot = shoot(s);
  for (int i = 119; i < 203; i += 6) {
    auto c = shot.at(i,90);
    for (int k = 0; k < 3; ++k) EXPECT_NEAR(linear(c[k]), .2*(k+1), .04);
  }
}

// The window is the lamp's aperture, not an emitter pasted on the wall. The
// room receives exactly the drawing made by the floor's direct lighting.
enum class Placement { Window, Distant, Sign };
void interior(Room& s, bool wide, double slide = 0, bool rug = true, Placement setup=Placement::Window) {
  constexpr Plane floor{0,1,0,2.6}, wall{0,0,1,7.5};
  auto wallNode=s.card(-7.2,-1.1,7.2,4.1,{}), boards=s.card(-7.2,-4.1,7.2,-1.1,{});
  auto floorShape=s.plane(floor,false,.1,.9);
  const auto plaster=s.lit(wallNode,s.plane(wall,false,.1,.9),{.68,.63,.7},{.31,.27,.4});
  const auto wood=s.lit(boards,floorShape,{.68,.47,.31},{.28,.23,.41});
  const auto panes=s.group();
  s.pkg->composition->nodes[panes]->part=S::Part::Source;
  for (int i=0;i<2;++i) for(int j=0;j<3;++j)
    s.card(.15+2*i, -.87+1.64*j, 2.02+2*i, .65+1.64*j, {1,1,1},panes);
  const auto lamp=s.form_lamp({.26+slide,setup==Placement::Window ? .74 : 1.6,1},0,S::FormLampKind::Far);
  const auto window=s.plane({0,0,1,-3},true);
  const auto aperture=s.soft_picture(panes,{.06,.06},true);
  const auto direct=[&](std::uint32_t paint, RGB color) {
    const auto stops=s.stop_list({{0,color},{1,color}});
    s.form_light(paint,lamp,stops);
    auto& c=s.cast(paint,panes);
    c.picture=aperture, c.stands=window, c.lamp=lamp, c.inverse=true;
  };
  direct(plaster,{.9,.73,.58});
  direct(wood,{.77,.54,.32});
  std::vector<std::uint32_t> surface{boards};
  std::vector<double> shares{1};
  if (rug) {
    const auto mat=s.card(-2.7,-3.35,2.4,-1.66,{});
    direct(s.lit(mat,floorShape,{.67,.12,.14},{.34,.24,.46}),{.9,.21,.12});
    surface.push_back(mat), shares.push_back(.75);
  }
  s.surface(surface,shares,s.plane(floor,true,.1,.9));
  s.surface({wallNode},{1},s.plane(wall,true,.1,.9));
  s.w.closed=.5;
  const auto body=s.group();
  const auto ball=[&](double x, double y, double rx, double ry, RGB color) {
    std::vector<S::PathVerb> verbs;
    std::vector<double> points;
    for(int i=0;i<64;++i) {
      const double a=2*std::numbers::pi*i/64;
      verbs.push_back(i?S::PathVerb::LineTo:S::PathVerb::MoveTo);
      points.push_back(x+rx*std::cos(a)),points.push_back(y+ry*std::sin(a));
    }
    verbs.push_back(S::PathVerb::Close);
    const auto n=s.path(body,path_data(verbs,points));
    s.base(n,P::StrokeOpacity,constant({0})),s.base(n,P::FillOpacity,constant({1}));
    S::FormPieceT piece;
    piece.to=1;
    const auto z=s.b.constant(0).id, xx=s.b.constant(x).id, r=s.b.constant(rx).id;
    const auto shape=s.form({xx,s.b.constant(y-ry+rx).id,z,r, xx,s.b.constant(y+ry-rx).id,z,r},{piece});
    auto paint=s.lit(n,shape,color,{.37,.29,.48});
    s.pkg->composition->nodes[paint]->kind.AsFormPaint()->stands=s.plane({0,0,1,0},false,.1,.9);
    return n;
  };
  ball(-3.12,-1.93,.14,.7,{.21,.17,.28});
  ball(-2.57,-1.90,.14,.71,{.21,.17,.28});
  ball(-2.86,-.45,.72,1.26,{.65,.25,.2});
  ball(-2.86,1.02,.49,.56,{.89,.57,.38});
  ball(-3.16,1.26,.4,.51,{.27,.16,.17});
  S::WideStopperT stopper;
  stopper.nodes={body}, stopper.stands=s.plane({0,0,1,0},true,.1,.9);
  s.w.stoppers.push_back(std::make_unique<S::WideStopperT>(std::move(stopper)));
  if (setup==Placement::Sign) s.panel(-1.5+slide,.4,1.5+slide,.44,-7.45,{1,.3,.6},16);
  s.finish_room(wide);
}

TEST(WideLight, RoomAndFigureWalksStayInBounds) {
  Room s;
  interior(s,true);
  const auto built=build(s);
  ir::Diagnostics d;
  auto scene=scene::OpenedScene::open(built->file,d);
  ASSERT_TRUE(scene);
  auto frame=scene::Worker(scene).describe(0,{1},d);
  ASSERT_TRUE(frame);
  SoftStore store;
  Placed placed;
  for(const auto* draw:frame->overlay.at(0)->draws) {
    const auto& t=draw->transform;
    paint_draw(*draw,{135*t[0],-135*t[1],135*t[2],-135*t[3],960+135*t[4],540-135*t[5]},1920,1080,
        [&](const ir::Hash& h) {return scene->evaluator().resource(h).value();},store,placed);
  }
  size_t receivers=0;
  for (const auto& f:placed.forms) if (f.wide) {
    bounded(*f.wide);
    ++receivers;
  }
  EXPECT_GT(receivers,1u);
}

// A lampshade a hand from its wall has 256 cells across, and a probe reads a few thousand of them. The ones it reads size
// the dispatches: with all of them no card would be given the room.
TEST(WideLight, AFineLampIsPricedByWhatAProbeReads) {
  Room s;
  s.lit(s.card(-8,-4,8,4,{}),s.plane({0,0,1,0},false));
  s.panel(-.7,-.55,.7,.55,.05,{1,.84,.6});
  const auto field=first_field(s);
  bounded(*field);
  const uint64_t all=uint64_t(std::ranges::max(field->room->at(12).y-field->room->at(12).x,field->room->at(6).y-field->room->at(6).x))/6;
  EXPECT_GT(all,40000u);
  EXPECT_LT(std::ranges::max(field->most),all/6);
}

// A receiver and, a little before it, a card that shines or that takes the sky, whose plane's row is `by` long; the room's own place
// lies `far` off, so that all that stands in it has large numbers. Gives the group that the light goes into.
std::uint32_t apart(Room& s, double far, double by, bool sky, double size = .5) {
  s.lit(s.card(-size,-size,size,size,{}),s.plane({0,0,1,0},false));
  const auto n=s.card(-.5,-.5,.5,.5,{.6,.8,1});
  s.pkg->composition->nodes[n]->part=S::Part::Source;
  const auto sheet=s.plane({0,0,by,-.3*by},true);
  if (sky) {
    s.sky({.2,.3,.5});
    S::WideStopperT stopper;
    stopper.nodes={n}, stopper.stands=sheet;
    s.w.stoppers.push_back(std::make_unique<S::WideStopperT>(std::move(stopper)));
  } else {
    S::WidePictureT p;
    p.nodes={n}, p.strength=s.value(4);
    s.give(std::move(p),sheet);
  }
  const auto room=s.group();
  s.base(room,P::Translation,constant({-far,-far,0}));
  return room;
}

// Wherever a drawing lies and however long the normal is by which its plane is said, a probe walks as much and the light is the
// same: a plane's row counts for its direction, and places count from amid what is drawn.
TEST(WideLight, AFarDrawingAndALongNormalCostNoMore) {
  const auto field=[](double far,double by,bool sky) {
    Room s;
    const auto room=apart(s,far,by,sky);
    return first_field(s,room);
  };
  for (const bool sky:{false,true}) {
    const auto a=field(0,1,sky);
    bounded(*a);
    for (const auto& b:{field(0,20,sky),field(0x1p20,1,sky),field(0x1p30,1,sky),field(0x1p30,20,sky)}) {
      bounded(*b);
      EXPECT_EQ(a->most,b->most);
      double off=0, most=0;
      for (float x:{1800.f,1919.5f,2030.f}) for (scan::uint c=0;c<3;++c) {
        const double is=scan::wideAt(a->read(),x,1000,{},c);
        most=std::max(most,std::abs(is)), off=std::max(off,std::abs(is-scan::wideAt(b->read(),x,1000,{},c)));
      }
      EXPECT_GT(most,.01);
      EXPECT_LT(off,1e-4*most);
    }
  }
}

// Whatever its numbers are, a gather ends where its price did.
TEST(WideLight, AGatherGoesNoFurtherThanItsPrice) {
  Room s;
  s.lit(s.card(-8,-4,8,4,{}),s.plane({0,0,1,0},false));
  s.panel(-.7,-.55,.7,.55,.05,{1,.84,.6});
  const auto whole=first_field(s);
  const auto held=[&](float to) {
    auto rows=std::make_shared<std::vector<WideRow>>(*whole->room);
    (*rows)[size_t((*rows)[6].w)].x=to;
    WideField f;
    f.room=rows, f.input=whole->input, f.header=whole->header;
    float light=0;
    for (float x:{1800.f,1919.5f,2030.f}) light+=scan::wideAt(f.read(),x,1079.5f,{},0);
    return light;
  };
  const float all=held(float(whole->most.at(0)));
  EXPECT_GT(all,.1f);
  EXPECT_EQ(held(0),0.f);
  EXPECT_GT(held(40),0.f);
  EXPECT_LT(held(40),all);
}

TEST(WideLight, TheFloorLightsTheWallAndTheFigure) {
  Room plain, room;
  interior(plain,false);
  interior(room,true);
  auto a=shoot(plain), b=shoot(room);
  const auto gain = [&](int x, int y) { return b.at(x,y)[0]-a.at(x,y)[0]; };
  std::printf("red gain: wall %.4f corner %.4f figure %.4f\n", gain(180,90),gain(8,16),gain(107,111));
  EXPECT_GT(gain(180,90), .01);
  EXPECT_GT(gain(107,111), .002);
  EXPECT_GT(gain(180,90), gain(8,16));
}

// Single-thread placement cost, excluding scene evaluation and the full-frame raster.
TEST(WideLight, DISABLED_HostTime) {
  for (auto setup:{Placement::Distant,Placement::Window,Placement::Sign}) {
    SoftStore store;
    std::printf("placement %s\n",setup==Placement::Distant ? "distant" : setup==Placement::Sign ? "sign" : "window");
    for (int i=0; i<9; ++i) {
      Room s;
      interior(s,true,i*.015,true,setup);
      const auto built = build(s);
      ir::Diagnostics d;
      const auto opened = scene::OpenedScene::open(built->file, d);
      ASSERT_TRUE(opened) << messages(d);
      const auto description=scene::Worker(opened).describe(0,{1},d);
      ASSERT_TRUE(description) << messages(d);
      const auto& overlay=*description->overlay.at(0);
      const CpuResources resources=[&](const ir::Hash& h) { return opened->evaluator().resource(h).value(); };
      for (int k=0;k<2;++k) {
        Placed placed;
        const auto start=std::chrono::steady_clock::now();
        for (const auto* draw : overlay.draws) {
          const auto& t=draw->transform;
          paint_draw(*draw,{270*t[0],-270*t[1],270*t[2],-270*t[3],1920+270*t[4],1080-270*t[5]},3840,2160,resources,store,placed);
        }
        std::printf("host placement step %d %s %.3f ms (%zu forms)\n",i,k ? "still" : "changed",
            std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count(),placed.forms.size());
      }
    }
  }
}

// Independent room integral. The wall and floor meet at y=-1 in a perspective
// drawing. Sample each on a grid ten times finer in each dimension, lift each
// sample at the eye, and count the projected area of every pair, in double.
// This is deliberately quadratic, so run it on demand.
TEST(WideLight, DISABLED_RoomIntegral) {
  Room s;
  constexpr Plane floor{0,1,0,2.6},wall{0,0,1,7.5};
  constexpr double x0=-7.2,x1=7.2,foot=-1.1, bottom=-4.1, top=4.1;
  const auto a=s.card(x0,foot,x1,top,{}), b=s.card(x0,bottom,x1,foot,{});
  const auto ground=s.plane(floor,false,.1,.9);
  const RGB paint{.60,.52,.44}, shade{.32,.28,.39};
  s.lit(a,s.plane(wall,false,.1,.9),paint,shade);
  s.lit(b,ground,paint,shade);
  const auto patch=s.card(-1.35,-3.35,2.25,-1.85,{});
  const auto sun=s.form_lamp({0,1,0},0,S::FormLampKind::Far);
  const RGB lit{.78,.58,.36};
  s.form_light(s.lit(patch,ground,paint,shade),sun,s.stop_list({{0,lit},{1,lit}}));
  s.surface({b,patch},{1,1},s.plane(floor,true,.1,.9));
  s.surface({a},{1},s.plane(wall,true,.1,.9));
  // A round receiver, half a unit wide, beside the patch.
  const auto ball=s.card(-2.5,-1,-1.5,0,{});
  const auto n=s.b.constant(0).id;
  s.lit(ball,s.form({s.b.constant(-2).id,s.b.constant(-.5).id,n,s.b.constant(.5).id},{S::FormPieceT{}}),paint,shade);
  s.w.closed=.5;
  s.finish_room();
  const auto shot=shoot(s);
  struct Point { double x,y,z,area,solid; RGB sent,source; };
  std::vector<Point> floors,walls;
  constexpr double pi=std::numbers::pi;
  const auto lift=[](double u,double v,bool flat) {
    const double scale=flat ? 3.5/(.9-v) : 1.75;
    return Point{u*scale,.9+(v-.9)*scale,10*(1-scale)};
  };
  for (bool flat : {true,false}) {
    const int ny=flat ? 80 : 120;
    const double dx=(x1-x0)/320,dy=(flat ? foot-bottom : top-foot)/ny;
    for(int j=0;j<ny;++j) for(int i=0;i<320;++i) {
      const double x=x0+dx*(i+.5), y=(flat ? bottom : foot)+dy*(j+.5);
      auto p=lift(x,y,flat);
      const double scale=1-p.z*.1;
      p.area=dx*dy*scale*scale*(flat?10/(.9-y):1);
      const double r2=p.x*p.x+p.y*p.y+p.z*p.z;
      p.solid=p.area*(flat?2.6:7.5)/(2*pi*r2*std::sqrt(r2));
      if(flat && x>-1.35 && x<2.25 && y>-3.35 && y<-1.85)
        for(int k=0;k<3;++k) p.source[k]=4*(linear(lit[k])-linear(shade[k])*linear(paint[k]));
      p.sent=p.source;
      (flat?floors:walls).push_back(p);
    }
  }
  RGB open{};
  const auto see=[&](Point p,RGB n,bool compare=false) {
    RGB sum=open;
    for(bool flat : {true,false}) {
      const double height=flat?p.y+2.6:p.z+7.5;
      if(height<1.e-8) continue;
      for (const auto& q:(flat?floors:walls)) {
        const double x=q.x-p.x, y=q.y-p.y, z=q.z-p.z;
        const double r2=x*x+y*y+z*z;
        double weight=q.area*height*std::max(0.,x*n[0]+y*n[1]+z*n[2])/(pi*r2*r2);
        if(compare && r2<160*q.area) {
          // The floor's last row is deep in metres even at this resolution.
          // Subdivide a cell that subtends a large angle at the sample.
          constexpr int m=12;
          const double du=(x1-x0)/320, dv=flat?(foot-bottom)/80:(top-foot)/120;
          const double u=q.x/(1-.1*q.z), v=.9+(q.y-.9)/(1-.1*q.z);
          weight=0;
          for(int b=0;b<m;++b) for(int a=0;a<m;++a) {
            const double yy=v+dv*((b+.5)/m-.5);
            const auto fine=lift(u+du*((a+.5)/m-.5),yy,flat);
            const double scale=1-.1*fine.z;
            const double da=du*dv*scale*scale*(flat?10/(.9-yy):1)/(m*m);
            const double dx=fine.x-p.x,dy=fine.y-p.y,dz=fine.z-p.z,r=dx*dx+dy*dy+dz*dz;
            weight+=da*height*std::max(0.,dx*n[0]+dy*n[1]+dz*n[2])/(pi*r*r);
          }
        }
        for(int k=0;k<3;++k) sum[k]+=weight*(q.sent[k]-open[k]);
      }
    }
    return sum;
  };
  for(int pass=0;pass<=3;++pass) {
    open={};
    for(auto* sheet:{&floors,&walls}) for(auto& q:*sheet)
      for(int k=0;k<3;++k) open[k]+=.5*q.solid*q.sent[k];
    if(pass==3) break;
    std::vector<RGB> next;
    for(auto* sheet:{&floors,&walls}) for(auto& q:*sheet) {
      RGB light=see(q,sheet==&floors ? RGB{0,1,0}:RGB{0,0,1});
      for(int k=0;k<3;++k) light[k]=q.source[k]+linear(paint[k])*light[k];
      next.push_back(light);
    }
    std::size_t i=0;
    for(auto* sheet:{&floors,&walls}) for(auto& q:*sheet) q.sent=next[i++];
  }
  std::array<double,3> worst{};
  for(int j=4;j<180;j+=4) for(int i=4;i<320;i+=5) {
    const double x=(i+.5-160)/22.5, y=(90-j-.5)/22.5;
    const bool flat=y<foot, face=x>-2.5 && x<-1.5 && y>-1 && y<0;
    if ((x>-1.39 && x<2.29 && y>-3.39 && y<-1.81) || std::abs(y-foot)<.04) continue;
    const double nx=2*(x+2), ny=2*(y+.5), r2=nx*nx+ny*ny;
    // On the silhouette a pixel sees both receivers. Compare interior samples to
    // the differential reference, not a half-covered pixel to one of its halves.
    if (std::abs(x+2)<.53 && std::abs(y+.5)<.53 && (!face || r2>.82)) continue;
    const RGB normal=face ? RGB{nx,ny,std::sqrt(1-r2)} : flat ? RGB{0,1,0}:RGB{0,0,1};
    const auto want=see(face?Point{x,y,0}:lift(x,y,flat),normal,true);
    for (int k=0;k<3;++k) {
      const double expected=code(linear(paint[k])*(linear(shade[k])+want[k]));
      const double error=255*std::abs(shot.at(i,j)[k]-expected);
      auto& maximum=worst[face ? 2 : flat ? 1 : 0];
      if(error>maximum) {
        maximum=error;
        if(error>2) std::printf("maximum at %d,%d ch%d want %.5f got %.5f (%.5f)\n",i,j,k,expected,shot.at(i,j)[k],error);
      }
    }
  }
  std::printf("room max codes wall %.4f floor %.4f figure %.4f\n",worst[0],worst[1],worst[2]);
  for(double e:worst) EXPECT_LE(e,2.);
}

// Optional pictures and wires for CoverageCompose and compose-times.
TEST(WideLight, DISABLED_Frames) {
  const auto* dir=std::getenv("PLD_WIDE_FRAMES");
  ASSERT_NE(dir,nullptr);
  if (std::getenv("PLD_WIDE_PAIR")) {
    for (int k=0;k<3;++k) {
      Room s;
      const auto q=s.b.constant(0).id;
      auto receiver=s.card(-.025,-.025,.025,.025,{});
      const auto shape=k==1 ? s.form({q,q,q,s.b.constant(.025).id},{S::FormPieceT{}}) : s.plane({0,0,1,0},false);
      s.lit(receiver,shape);
      if (k==2) s.panel(-.5,-.5,.5,.5,1,{.6,.2,.3},1);
      else {
        auto source=s.card(-.5,-.5,.5,.5,{});
        s.pkg->composition->nodes[source]->part=S::Part::Source;
        auto paint=s.lit(source,s.plane({0,.8,.6,.15},false));
        s.users.pop_back();
        s.form_light(paint,s.form_lamp({0,.8,.6},0,S::FormLampKind::Far),s.stop_list({{0,{.5,0,0}},{1,{.5,0,0}}}));
        s.surface({source},{1},s.plane({0,.8,.6,.15},true));
      }
      const auto field=first_field(s);
      bounded(*field);
      const auto wire=s.wire();
      std::ofstream out(std::string(dir)+"/tiny"+std::to_string(k)+".wire",std::ios::binary);
      out.write(reinterpret_cast<const char*>(wire.data()),std::streamsize(wire.size()));
      ASSERT_TRUE(out.good());
    }
    for (const bool sky:{false,true}) {  // numbers by which a price could be far too low
      Room s;
      const auto room=apart(s,sky ? 0 : 0x1p30,sky ? 20 : 1,sky,.025);
      s.finish_room(true,room);
      const auto wire=s.wire();
      std::ofstream out(std::string(dir)+"/tiny"+(sky ? "4" : "3")+".wire",std::ios::binary);
      out.write(reinterpret_cast<const char*>(wire.data()),std::streamsize(wire.size()));
      ASSERT_TRUE(out.good());
    }
    for (const bool on:{false,true}) for(const int k:{0,1}) {
      Room s;
      interior(s,on,k*.015);
      const auto wire=s.wire();
      const auto name=std::string(dir)+"/"+(on ? "room" : "dark")+(k ? "1" : "")+".wire";
      std::ofstream out(name,std::ios::binary);
      out.write(reinterpret_cast<const char*>(wire.data()),std::streamsize(wire.size()));
      ASSERT_TRUE(out.good());
    }
    return;
  }
  for (int i=-1;i<=8;++i) {
    Room s;
    interior(s,i>=0,std::max(i,0)*.015);
    const std::string path=std::string(dir)+"/"+(i<0 ? "dark" : i==0 ? "room" : "move"+std::to_string(i));
    if(i<1) {
      const auto wire=s.wire();
      std::ofstream(path+".wire",std::ios::binary).write(reinterpret_cast<const char*>(wire.data()),std::streamsize(wire.size()));
    }
    const auto shot=shoot(s,3840,2160);
    std::ofstream out(path+".rgb",std::ios::binary);
    std::ofstream high,finished;
    if (i==0) high.open(path+".rgb48",std::ios::binary);
    finished.open(path+"-finish.rgb",std::ios::binary);
    int j=0;
    for (const auto& c:shot.pixels) {
      // The existing film finish's stationary sub-code dither, not noise added to light.
      const float q=float(j%shot.width)*.06711056f+float(j/shot.width)*.00583715f, w=52.9829189f*(q-std::floor(q));
      for (auto v : {c[0]&65535u,c[0]>>16,c[1]&65535u}) {
        const double a=std::clamp(double(from_half(std::uint16_t(v))),0.,1.);
        out.put(char(std::lround(a*255)));
        finished.put(char(std::clamp(std::lround(a*255+.9*(w-std::floor(w)-.5)),0L,255L)));
        if (i==0) {
          const auto n=std::uint16_t(std::lround(a*65535));
          high.write(reinterpret_cast<const char*>(&n),2);
        }
      }
      ++j;
    }
    ASSERT_TRUE(out.good());
  }
}

}  // namespace
}  // namespace palladion::render::coverage2d
