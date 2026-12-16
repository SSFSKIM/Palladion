#include <bit>
#include "estimate.h"

namespace fp {
constexpr Scene cases[] = {
  {"foil"},
  {"shift",.065,-.30,.10},
  {"wallBefore",.10,-.2,.2,0,0,0,.18},
  {"wallAfter",.10,-.2,.2,0,0,0,.32},
  {"blindLeft",.052,-.104,.296,0,0,0,.22},
  {"offRight",.08,-.404,-.004,0,0,0,.35},
  {"offLeft",.065,.003,.403,0,0,0,.25},
  {"rotate",.065,-.30,.10,31},
  {"tilted",.055,-.18,.22,73,0,0,.235,.46},
  {"edgeOn",.10,-.2,.2,89.7,0,0,.25,-.2},
  {"spot",.08,-.24,.16,-19,.47,0,.30,.21},
  {"spotCut",.05,-.2,.2,42,.25,0,.25,.28},
  {"spotOff",.065,-.408,-.008,23,.15,.02,.30,.12},
  {"smooth",.6,-.001,.001,24,.001,0,.29,.24},
  {"constant",.35,.12,.12,17},
  {"hidden",.10,-.2,.2,0,0,0,.55},
  {"ill",.12,-.2,.2,17,.00001,.02,.25},
  {"curved",.065,-.2,.2,0,0,0,.25,0,.80},
  {"farOrigin",.12,-.2,.2,17,.00006,.02,.25},
  {"spotBright",.055,-.021,.019,36,.039,0,.23,.19},
  {"smoothBright",.15,-.00045,.00045,-33,.00038,0,.31,-.21},
};

void check() {
  const Shot s(cases[0]);
  auto a=dense(s,false,1024), b=dense(s,true,1024);
  require(std::abs(a.area-.5)<1e-10 && std::abs(b.area-.25)<1e-10,"foil area");
  require(std::abs(mix(a,b).code()-24.1908)<.002,"foil energy");
  const Shot t(cases[1]);
  require(std::abs(mix(dense(t,false,1024),dense(t,true,1024)).code()-52.6258)<.002,"shift energy");
  double en;
  require(mask(Shot(cases[2]),true,en)==1 && mask(Shot(cases[3]),true,en)==1,"same lane");
  std::cout<<"independent scanlines reproduce both foils; wallBefore/After share the visible bit\n";
  for (int k=0;k<2;++k) {
    Shot shot(cases[k]);
    auto x=estimate<float>(shot,false), y=estimate<float>(shot,true);
    auto target=k==0 ? 24.1908 : 52.6258;
    std::cout<<"foil "<<k<<" target="<<target<<" estimate="<<mix(x.result,y.result).code()<<std::endl;
    require(std::abs(mix(x.result,y.result).code()-target)<.5, "missed physical foil");
  }
  for (bool wall : {false,true}) {
    auto flat = estimate<float>(Shot(cases[14]),wall);
    require(flat.arctans==0 && flat.shade==1,"constant took expensive path");
    auto smooth = estimate<float>(Shot(cases[13]),wall);
    require(smooth.arctans==0 && smooth.shade==1,"smooth took expensive path");
  }
  require(estimate<float>(Shot(cases[15]),true).result.area==0,"light through closed wall");
  for (int k : {2,3,5,6,7,10,16,19,20}) {
    Shot shot(cases[k]);
    for (bool wall : {false,true}) {
      auto target=dense(shot,wall,512);
      auto x=estimate<float>(shot,wall);
      if (std::abs(x.result.code()-target.code())>.1)
        throw std::runtime_error(std::string("visible light error: ")+shot.s.name);
    }
  }
  std::cout<<"checks passed\n";
}

void study() {
  std::cout <<std::setprecision(7);
  for (auto test:cases) {
    Shot shot(test);
    Film coarse[2], ref[2], point[2], maskMass[2];
    Estimate x[2], d[2];
    unsigned bits[2];
    for (int j=0;j<2;++j) {
      coarse[j]=dense(shot,j,1536);
      ref[j]=dense(shot,j,3072);
      bits[j]=mask(shot,j,point[j].energy);
      point[j].area=std::popcount(bits[j])*.25;
      maskMass[j]={point[j].area,ref[j].area==0 ? 0 : point[j].area*ref[j].energy/ref[j].area};
      d[j]=estimate<double>(shot,j);
      x[j]=estimate<float>(shot,j);
      require(x[j].edges<=7 && x[j].arctans<=x[j].edges && x[j].shade<=2,"work bound");
      require(std::abs(x[j].result.area-ref[j].area)<.0004,"coverage disagreement");
      require(std::isfinite(x[j].result.code()),"invalid result");
    }
    Film q=mix(ref[0],ref[1]), est=mix(x[0].result,x[1].result);
    // Even perfect full-strip light smeared uniformly under a correct
    // surviving-area weight can be wrong. Use dense inputs for both.
    Film smear{q.area, q.area*ref[0].energy/ref[0].area};
    std::cout<<test.name<<" mask="<<bits[0]<<","<<bits[1]<<" area="<<q.area
      <<" energy="<<q.energy*opacity<<" code="<<q.code()
      <<" coarseDelta="<<mix(coarse[0],coarse[1]).code()-q.code()
      <<" lanes="<<mix(point[0],point[1]).code()
      <<" maskMass="<<mix(maskMass[0],maskMass[1]).code()
      <<" mean="<<mix(x[0].centre,x[1].centre).code()
      <<" smear="<<smear.code()<<" fp64="<<mix(d[0].result,d[1].result).code()
      <<" fp32="<<est.code()<<" err="<<est.code()-q.code()<<" energy32="<<est.energy*opacity
      <<" closed="<<ref[1].code()<<","<<x[1].result.code()
      <<" methods="<<x[0].method<<","<<x[1].method
      <<" calls="<<x[0].shade+x[1].shade<<" atan="<<x[0].arctans+x[1].arctans<<std::endl;
  }
}
} // namespace fp
int main(int argc,char** argv) {
  try {
    if (argc!=2) return 2;
    if (std::string_view(argv[1])=="check") fp::check();
    else if (std::string_view(argv[1])=="compare") fp::study();
    else return 2;
  } catch (const std::exception& e) { std::cerr<<e.what()<<"\n"; return 1; }
}
