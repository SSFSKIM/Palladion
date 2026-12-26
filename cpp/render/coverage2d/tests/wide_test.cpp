// A package with a room of its own. The reference traces from a differential receiver to
// every element of an emitter, not through the renderer's pictures, tables or basis.
#include <gtest/gtest.h>
#include <cmath>
#include <numbers>
#include <fstream>
#include "palladion/render/coverage2d/cpu.h"
#include "palladion/render/coverage2d/transfer.h"
#include "palladion/scene/frame_program.h"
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
  void surface(std::vector<std::uint32_t> nodes, std::vector<double> shares, std::uint32_t sheet) {
    S::WideSurfaceT p;
    p.nodes = std::move(nodes);
    for (auto x : shares) p.gives.push_back(value(x));
    give(std::move(p), sheet);
  }
  void sky(RGB rgb) {
    S::WideSkyT sky;
    sky.ways = {value(0)};
    for (double x : {1.,0.,rgb[0],rgb[1],rgb[2]}) value(x);
    give(std::move(sky));
  }
  void finish_room(bool wide = true) {
    if (wide) {
      S::NodeKindUnion k;
      k.Set(std::move(w));
      const auto room = add(std::move(k), 0, "WideLight");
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

// Plain area sum: dOmega = dA |z| / r^3. 400 x 400 cells, compared with a 32 x 32 sheet.
double rectangle(double x, double y, double z, RGB n, double left, double bottom, double right, double top) {
  double sum = 0;
  constexpr int N = 400;
  for (int j = 0; j < N; ++j) for (int i = 0; i < N; ++i) {
    const double dx = left-x+(right-left)*(i+.5)/N, dy = bottom-y+(top-bottom)*(j+.5)/N;
    const double r2 = dx*dx + dy*dy + z*z;
    sum += std::max(0.,dx*n[0]+dy*n[1]+z*n[2]) * std::abs(z)/(r2*r2);
  }
  return sum*(right-left)*(top-bottom)/(std::numbers::pi*N*N);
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
void interior(Room& s, bool wide, double slide = 0, bool rug = true) {
  constexpr Plane floor{0,1,0,2.6}, wall{0,0,1,7.5};
  auto wallNode=s.card(-7.2,-1.1,7.2,4.1,{}), boards=s.card(-7.2,-4.1,7.2,-1.1,{});
  auto floorShape=s.plane(floor,false,.1,.9);
  const auto plaster=s.lit(wallNode,s.plane(wall,false,.1,.9),{.68,.63,.7},{.31,.27,.4});
  const auto wood=s.lit(boards,floorShape,{.68,.47,.31},{.28,.23,.41});
  const auto panes=s.group();
  s.pkg->composition->nodes[panes]->part=S::Part::Source;
  for (int i=0;i<2;++i) for(int j=0;j<3;++j)
    s.card(.15+2*i, -.87+1.64*j, 2.02+2*i, .65+1.64*j, {1,1,1},panes);
  const auto lamp=s.form_lamp({.26+slide,.74,1},0,S::FormLampKind::Far);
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
  s.finish_room(wide);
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

// Optional pictures and wires for CoverageCompose and compose-times.
TEST(WideLight, DISABLED_Frames) {
  const auto* dir=std::getenv("PLD_WIDE_FRAMES");
  ASSERT_NE(dir,nullptr);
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
    for (const auto& c:shot.pixels) for (auto v : {c[0]&65535u,c[0]>>16,c[1]&65535u})
      out.put(char(std::lround(std::clamp(double(from_half(std::uint16_t(v))),0.,1.)*255)));
    ASSERT_TRUE(out.good());
  }
}

}  // namespace
}  // namespace palladion::render::coverage2d
