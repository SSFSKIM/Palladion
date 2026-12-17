// Ease-in x(t) = x0 + (x1-x0) t^2. Approximate the dwell distribution,
// keeping the actual filtered signal under each displacement interval.
#define ENDPOINT_STUDY
#define DWELL_STUDY
#include "rigid.cpp"
namespace cam::rigid {
constexpr int cells=12;
using LD=long double;
struct Pair {Wide f,g;};
static Pair resolve(const Curve& c,double x,Cost& z) {
  auto p=c.find(x,z);
  Pair out;
  if(!p) {
    bool end=x>=c.last;
    LD origin=c.parts.empty()?0:end?c.last:c.parts.front().start;
    for(int k=0;k<3;++k) {
      LD slope=decode(c.bg[k]),diff=x-origin;
      out.f[k]=(end?c.totalF[k]:0)+slope*diff;
      out.g[k]=(end?c.totalG[k]:0)+slope*diff*(x+origin)*.5L;
    }
  } else {
    ++z.partials;
    double t=clamp((x-p->start)/p->width,0.,1.);
    for(int k=0;k<3;++k) {
      double moment=0;
      LD h=p->width,mass=h*p->q[k].integral(t,z,&moment);
      out.f[k]=p->f[k]+mass;
      out.g[k]=p->g[k]+p->start*mass+h*h*moment;
    }
  }
  return out;
}
static double knot(int j,bool adapt) {
  return adapt?double(j*(j+1))/(cells*(cells+1)):double(j)/cells;
}
struct Ranges {
  V mass{},tilted{};
  double overflow=0;
  void apply(const Curve& c,int x,Leg leg,bool adapt,Cost& z) {
    assert(abs(leg.from-leg.to)>=8); // avoid tiny differences of large prefixes
    double start=x-leg.from;
    auto p=resolve(c,start,z);
    for(int j=1;j<=cells;++j) {
      double a=knot(j-1,adapt),b=knot(j,adapt);
      double end=x-(leg.from+(leg.to-leg.from)*b*b);
      auto q=resolve(c,end,z);
      LD len=LD(end)-start;
      LD lambda=(b-a)/(b+a);
      for(int k=0;k<3;++k) {
        LD df=q.f[k]-p.f[k],dg=q.g[k]-p.g[k];
        LD mean=df/len;
        LD first=(dg-LD(start)*df)/(len*len);
        LD weighted=mean+lambda*(mean-2*first);
        overflow=max(overflow,double(max(-weighted,weighted-1)));
        double w=leg.weight*(b-a);
        mass[k]+=w*mean;tilted[k]+=w*weighted;
      }
      p=q;start=end;
    }
  }
};
static V midpoint(const Curve& c,int x,const Motion& m,int n,Cost& z) {
  V sum{};
  for(auto [a,b,d]:m.legs) for(int i=0;i<n;++i) {
    double t=(i+.5)/n;
    auto q=c.sample(x-(a+(b-a)*t*t),z);
    for(int k=0;k<3;++k) sum[k]+=d*decode(q[k])/n;
  }
  return codes(sum);
}
static vector<V> integrate(const vector<Ramp>& row,V bg,int w,const Motion& m,int n) {
  vector<V> diff(w+1),result(w);
  for(auto [a,b,d]:m.legs) for(int i=0;i<n;++i) {
    double t=(i+.5)/n;
    pose(row,bg,a+(b-a)*t*t,diff,result,d/n);
  }
  for(auto& v:result) v=codes(v);
  return result;
}
static void trial(const char* label,int y,const Curve& c,const vector<Ramp>& row,int w,const Motion& m) {
  int n=4096;
  for(auto a:m.legs) n=max(n,int(ceil(abs(a.to-a.from)*128)));
  auto ref=integrate(row,c.bg,w,m,n*2),coarse=integrate(row,c.bg,w,m,n);
  Error doubling,unweighted,regular,adapted,first,uniform,budget;
  Cost z,zu,za,mid,midMany;
  double outside=0;
  for(int x=0;x<w;++x) {
    Ranges plain,tilt;
    for(auto l:m.legs) {plain.apply(c,x,l,false,zu);tilt.apply(c,x,l,true,za);}
    outside=max(outside,tilt.overflow);
    doubling.add(coarse[x],ref[x],x);
    unweighted.add(expose(c,x,m,z),ref[x],x);
    regular.add(codes(plain.mass),ref[x],x);
    adapted.add(codes(tilt.mass),ref[x],x);
    first.add(codes(tilt.tilted),ref[x],x);
    uniform.add(midpoint(c,x,m,cells+1,mid),ref[x],x);
    budget.add(midpoint(c,x,m,(cells+1)*12,midMany),ref[x],x);
  }
  cout<<label<<" y="<<y<<" pieces="<<c.parts.size()<<" path="<<m.name<<" n="<<n
      <<" size="<<w<<" legs="<<m.legs.size()<<" intervalB="<<sizeof(Piece)*c.parts.size()
      <<" bounds="<<outside;
  doubling.show("double");unweighted.show("speed");regular.show("equal");
  adapted.show("balanced");first.show("tilted");uniform.show("mid13");budget.show("mid156");
  cout<<" balancedSearch="<<za.checks<<" powerPoints="<<za.powers
      <<" constants="<<za.constant<<" toe="<<za.low<<" midSearch="<<mid.checks
      <<" midManySearch="<<midMany.checks<<endl;
  assert(doubling.peak<.01 && outside<.001);
}
static void studyDwell(const Source& s,const char* label) {
  cout<<"study="<<label<<endl;
  auto p=[&](){Atlas a(s,1);return Planar(a);}();
  auto rows=gather(p,s.w,s.h);
  int heavy=0;
  for(int y=1;y<s.h;++y) if(rows[y].size()>rows[heavy].size()) heavy=y;
  auto& row=rows[heavy];
  V bg;
  for(int k=0;k<3;++k) bg[k]=double(p.bg[k])/one;
  Cost z;
  Curve c(bg,row,z);
  for(auto m:vector<Motion>{{"short",{{.375,8.875,1}}},
                             {"long",{{.375,127.875,1}}},
                             {"reverse",{{.375,63.875,.25},{63.875,.375,.75}}}})
    trial(label,heavy,c,row,s.w,m);
}
static void verify() {
  // Equal CDF sag at cell mid-times. Local linear response integrates
  // exactly under the tilted measure, including the first singular cell.
  for(int j=1;j<=cells;++j) {
    double a=knot(j-1,true),b=knot(j,true),u=(a+b)*.5;
    double approx=a+(u*u-a*a)/(b+a);
    assert(abs(u-approx-.5/(cells*(cells+1)))<1e-14);
    double lambda=(b-a)/(a+b);
    assert(abs(.5-lambda/6-(2*a+b)/(3*(a+b)))<1e-14);
  }
  // B(x)=x on [0,1] and black for x<0 would test a single ramp.
  // Use an actual width-one white stripe and its known ramp moment.
  Cost z;
  Curve c({},{ {1,1,{1,1,1}},{2,2,{-1,-1,-1}} },z);
  auto a=resolve(c,0,z),b=resolve(c,1,z);
  LD analytic=pow(LD(toe),3)/(3*12.92L);
  auto high=[](LD x) {
    LD v=(x+.055L)/1.055L;
    return 1.055L*(1.055L*pow(v,4.4L)/4.4L-.055L*pow(v,3.4L)/3.4L);
  };
  analytic+=high(1)-high(toe);
  cout<<"ramp momentErr="<<abs(b.g[0]-a.g[0]-analytic)<<endl;
  assert(abs(b.g[0]-a.g[0]-analytic)<1e-9);
}
} // namespace cam::rigid
int main(int argc,char** argv) {
  assert(argc==3);
  using namespace cam::rigid;
  verify();
  cam::Source stripe(256,1);stripe.snap.bg={};
  for(int i=0;i<254;i+=2) {
    int x=i*1024;
    polygon(stripe,{{x+512,0},{x+1536,0},{x+1536,1024},{x+512,1024}},0xffffffff,1);
  }
  studyDwell(stripe,"stripe");
  for(int arg:{1,2}) {
    cam::Source s(1920,1080);s.prepare(List(argv[arg]),51);
    studyDwell(s,arg==1?"math":"flat");
  }
  rusage usage{};getrusage(RUSAGE_SELF,&usage);
  cout<<"peakKiB="<<usage.ru_maxrss<<endl;
}
