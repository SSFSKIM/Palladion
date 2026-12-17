// Numerical study, not Q24 or shipping colour. A pixel contains n layers
// with side bits and y-monotone boundaries on a common partition of y.
// Compile the exact box integral as signed boundary contributions to
// a histogram keyed by the *joint* membership, then change all paints.
#define LATTICE_STUDY
#include "actors.cpp"
#include <random>
namespace joint {
constexpr int q=1024;
struct Shape {
  vector<int> x;  // empty: full pixel; otherwise knots strictly inside
  bool left=false;
};
struct Scene {
  vector<int> y;
  vector<Shape> shapes;
  int n() const { return int(shapes.size()); }
  L initial() const {
    assert(n()<64 && y.front()==0 && y.back()==q);
    L start=0;
    for(int i=0;i<n();++i) {
      auto& p=shapes[i];
      assert(p.x.empty() || p.x.size()==y.size());
      for(int x:p.x) assert(0<x && x<q);
      if(p.x.empty() || p.left) start|=L(1)<<i;
    }
    return start;
  }
};
struct Paint { double a,c; }; // unassociated scalar on opaque black
using Palette=vector<Paint>;
using Book=map<L,double>;
struct Counts {
  L tests=0,events=0,compares=0,fragments=0,updates=0,peak=0,atoms=0,blends=0,clipVertices=0;
};
static double paint(L m,const Palette& p) {
  double z=0;
  while(m) {
    auto [a,c]=p[countr_zero(m)];m&=m-1;
    z+=a*(c-z);
  }
  return z;
}
static double applyBook(const Book& b,const Palette& p) {
  double z=0;
  for(auto [m,w]:b) z+=w*paint(m,p);
  return z;
}
static void compact(Book& b) {
  double total=0;
  for(auto [m,w]:b) { assert(w>=-1e-12); total+=w; }
  assert(abs(total-1)<1e-11);
  // Test-only zero tolerance. Do not prune physical slivers in a renderer.
  erase_if(b,[](auto kv){return abs(kv.second)<1e-14;});
}
struct Event { int num,den,i; };
static Book boundary(const Scene& s,Counts& cost) {
  L start=s.initial(),end=start;
  vector<int> edges;
  for(int i=0;i<s.n();++i) if(!s.shapes[i].x.empty()) {
    edges.push_back(i); end^=L(1)<<i;
  }
  Book out{{end,1}}; // right border x=1; x=0 contributes nothing
  vector<Event> ev;
  for(size_t r=1;r<s.y.size();++r) {
    double h=double(s.y[r]-s.y[r-1])/q;
    assert(h>0);
    for(int i:edges) {
      auto& a=s.shapes[i].x;
      ev.clear();
      L left=start;
      for(int j:edges) if(j!=i) {
        ++cost.tests;
        auto& b=s.shapes[j].x;
        int u=b[r-1]-a[r-1],v=b[r]-a[r];
        // Order at row start + epsilon, then draw ordinal for coincident
        // lines. The zero-width intermediate states cancel exactly in R.
        if(u<0 || (!u && (v<0 || (!v && j<i)))) left^=L(1)<<j;
        if(u*v<0) ev.push_back({abs(u),abs(v-u),j});
      }
      cost.events+=ev.size();
      sort(ev.begin(),ev.end(),[&](Event a,Event b) {
        ++cost.compares;
        return a.num*b.den<b.num*a.den;
      });
      double prior=0;
      auto finish=[&](double t) {
        if(t==prior) return;
        double mean=a[r-1]+(a[r]-a[r-1])*.5*(prior+t);
        double w=h*(t-prior)*mean/q;
        out[left]+=w;out[left^(L(1)<<i)]-=w;
        prior=t;
        ++cost.fragments;cost.updates+=2;
      };
      for(auto e:ev) { finish(double(e.num)/e.den);left^=L(1)<<e.i; }
      finish(1);
      cost.peak=max<L>(cost.peak,out.size());
    }
  }
  compact(out);
  cost.atoms+=out.size();
  for(auto [m,w]:out) cost.blends+=popcount(m);
  return out;
}
// Fresh control: repeated convex polygon splitting in paint order. No
// edge/edge events, symbolic perturbations or signed-strip integration.
struct Point { double x,y; };
using Poly=vector<Point>;
static Book clip(const Scene& s,Counts& cost) {
  Book out;
  for(size_t r=1;r<s.y.size();++r) {
    auto visit=[&](auto&& self,int i,const Poly& poly,L mask)->void {
      if(poly.size()<3) return;
      double twice=0;
      Point a=poly[0];
      for(size_t k=2;k<poly.size();++k) {
        auto b=poly[k-1],c=poly[k];
        twice+=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
      }
      assert(twice>=-1e-7);
      if(twice<=1e-10) return;
      if(i==s.n()) {
        out[mask]+=twice*(s.y[r]-s.y[r-1])/(2.*q*q);
        return;
      }
      auto& shape=s.shapes[i];
      if(shape.x.empty()) { self(self,i+1,poly,mask|(L(1)<<i));return; }
      auto side=[&](Point p){return p.x-(shape.x[r-1]*(1-p.y)+shape.x[r]*p.y);};
      Poly l,b;
      Point prev=poly.back();
      double d=side(prev);
      for(auto p:poly) {
        ++cost.clipVertices;
        double e=side(p);
        if(e*d<0) {
          double t=d/(d-e);
          Point meet{prev.x+(p.x-prev.x)*t,prev.y+(p.y-prev.y)*t};
          l.push_back(meet); b.push_back(meet);
        }
        if(e<=0) l.push_back(p);
        if(e>=0) b.push_back(p);
        prev=p;d=e;
      }
      self(self,i+1,l,mask|(L(shape.left)<<i));
      self(self,i+1,b,mask|(L(!shape.left)<<i));
    };
    visit(visit,0,{{0,0},{q,0},{q,1},{0,1}},0);
  }
  compact(out);
  return out;
}
struct Samples {
  array<L,64> masks{};
  vector<double> error; // single-draw analytic area minus population
  explicit Samples(const Scene& s) {
    for(int i=0;i<s.n();++i) {
      auto& p=s.shapes[i];
      double diff=1;
      if(!p.x.empty()) {
        diff=0;
        for(size_t r=1;r<s.y.size();++r)
          diff+=double(p.x[r]+p.x[r-1])*(s.y[r]-s.y[r-1])/(2.*q*q);
        if(!p.left) diff=1-diff;
      }
      for(int k=0;k<64;++k) {
        int y=sy(k);
        size_t r=upper_bound(s.y.begin(),s.y.end(),y)-s.y.begin();
        bool hit=p.x.empty() ||
          ((xs[k]*8*(s.y[r]-s.y[r-1])>p.x[r-1]*(s.y[r]-y)+p.x[r]*(y-s.y[r-1]))!=p.left);
        if(hit) { masks[k]|=L(1)<<i;diff-=1./64; }
      }
      error.push_back(diff);
    }
  }
  double mean(const Palette& p) const {
    double z=0;
    for(auto m:masks) z+=paint(m,p);
    return z/64;
  }
  double adjust(const Scene& s,const Palette& p) const {
    double empty=1,base=0,d=0;
    for(int i=0;i<s.n();++i) {
      auto [a,c]=p[i];
      d*=1-a;
      if(s.shapes[i].x.empty()) {
        empty=a+(1-a)*empty;base=a*c+(1-a)*base;
      } else {
        d+=a*error[i]*(empty*c-base);
        empty*=1-a;base*=1-a;
      }
    }
    return d;
  }
  // Independent enumeration: opaque inclusion or absence of each paint.
  double enumerate(const Scene& s,const Palette& p) const {
    double sum=0;
    for(L m=0;m<(L(1)<<s.n());++m) {
      double weight=1,b=0;
      int edges=0,j=0;
      for(int i=0;i<s.n();++i) {
        bool active=(m>>i)&1;
        weight*=active?p[i].a:1-p[i].a;
        if(!active) continue;
        if(s.shapes[i].x.empty()) { b=p[i].c;edges=0; }
        else { ++edges;j=i; }
      }
      if(edges==1) sum+=weight*error[j]*(p[j].c-b);
    }
    return sum;
  }
};
struct Result { double raw,prob,box; };
static int code(double v) {return int(floor(255*v+.5));}
static Result check(const char* name,const Scene& s,const Palette& p) {
  Counts c;
  auto hist=boundary(s,c),ref=clip(s,c);
  for(auto [m,w]:hist) assert(abs(w-ref[m])<1e-11);
  for(auto [m,w]:ref) assert(abs(w-hist[m])<1e-11);
  Samples a(s);
  double z=a.mean(p),d=a.adjust(s,p),t=applyBook(hist,p);
  assert(abs(d-a.enumerate(s,p))<1e-12);
  assert(abs(t-applyBook(ref,p))<1e-11);
  cout<<name<<" mask="<<255*z<<" prob="<<255*(z+d)<<" joint="<<255*t
      <<" packed="<<code(z)<<"/"<<code(z+d)<<"/"<<code(t)<<endl;
  return {z,z+d,t};
}
static void witnesses() {
  // Integer-endpoint variant of the earlier off-pixel monotone arc.
  vector<int> y{0,200,376,440,535,584,745,872,1024};
  Shape arc{{933,71,695,183,985,231,745,199,885}},edge{vector<int>(y.size(),370)};
  auto one=check("one",{y,{arc}},{{1,1}});
  auto invisible=check("invisible",{y,{edge,arc}},{{1,0},{1,1}});
  auto single=check("single75",{y,{arc}},{{.75,1}});
  auto split=check("split50",{y,{arc,arc}},{{.5,1},{.5,1}});
  auto a=check("nearOpaque",{y,{edge,{},arc}},{{1,0},{nextafter(1.f,0.f),0},{1,1}});
  auto b=check("opaque",{y,{edge,{},arc}},{{1,0},{1,0},{1,1}});
  Shape mate=arc; mate.left=true;
  auto fill=check("partition",{y,{arc,mate}},{{1,1},{1,1}});
  assert(fill.raw==1 && abs(fill.box-1)<1e-12);
  auto equal=[](Result x,Result z){
    assert(x.raw==z.raw && abs(x.box-z.box)<1e-12);
  };
  equal(one,invisible);equal(single,split);equal(one,a);equal(a,b);
  assert(abs(one.prob-one.box)<1e-12 && abs(one.prob-invisible.prob)>.1);
  assert(abs(single.prob-split.prob)>.02 && abs(a.prob-b.prob)<1e-6);
  cout<<"cutSwitch="<<code(a.raw)<<"->"<<code(b.box)<<endl;
}
static void batch(int n,int count,bool dense) {
  mt19937 gen(700+n);
  Counts cost;
  double worst=0,rawPeak=0,probPeak=0,rawSum=0,probSum=0;
  L pointBlends=0,pointWords=0,pointOps=0,coldAtoms=0,largest=0;
  int win=0,lose=0,outside=0,trials=0;
  for(int it=0;it<count;++it) {
    Scene s{{0,q},{}};
    for(int i=0;i<n;++i) {
      int a=1+gen()%1022,b=1+gen()%1022;
      if(dense) { a=1+15*i;b=q-1-i*14-int(i*i/16); }
      Shape h{{a,b},bool(gen()%2)};
      if(!dense && gen()%10==0) h.x.clear();
      else if(!dense && i && gen()%8==0) h.x=s.shapes[gen()%i].x;
      s.shapes.push_back(h);
    }
    auto hist=boundary(s,cost);
    auto ref=clip(s,cost);
    for(auto [m,w]:hist) assert(abs(w-ref[m])<1e-11);
    for(auto [m,w]:ref) assert(abs(w-(hist.count(m)?hist.at(m):0))<1e-11);
    largest=max<L>(largest,hist.size());coldAtoms+=hist.size();
    Samples a(s);
    Book samples;
    for(auto m:a.masks) samples[m]+=1./64;
    pointWords+=samples.size();
    for(auto [m,w]:samples) pointBlends+=popcount(m);
    for(auto& h:s.shapes) if(!h.x.empty()) pointOps+=64;
    for(int edit=0;edit<4;++edit) {
      Palette p;
      for(int i=0;i<n;++i) p.push_back({double(gen()%17)/16,double(gen()%17)/16});
      double raw=a.mean(p),d=a.adjust(s,p),answer=applyBook(hist,p);
      if(n<=8) assert(abs(d-a.enumerate(s,p))<1e-12);
      assert(abs(raw-applyBook(samples,p))<1e-12);
      worst=max(worst,abs(answer-applyBook(ref,p)));
      double err=abs(answer-raw)*255,alt=abs(answer-raw-d)*255;
      rawPeak=max(rawPeak,err);probPeak=max(probPeak,alt);
      rawSum+=err;probSum+=alt;
      win+=alt+1e-9<err;lose+=alt>err+1e-9;
      outside+=raw+d< -1e-12 || raw+d>1+1e-12;
      ++trials;
    }
  }
  assert(coldAtoms==cost.atoms && worst<1e-11);
  cout<<"n="<<n<<" pixels="<<count<<" dense="<<dense<<" tests="<<cost.tests<<" events="<<cost.events
      <<" sort="<<cost.compares<<" fragments="<<cost.fragments<<" updates="<<cost.updates
      <<" peakMap="<<cost.peak<<" maxAtoms="<<largest<<" clipVertices="<<cost.clipVertices
      <<" pointTests="<<pointOps<<" atoms="<<cost.atoms<<"/"<<pointWords<<" blends="<<cost.blends<<"/"<<pointBlends
      <<" edits="<<trials<<" peakRef="<<worst<<" rawMAE="<<rawSum/trials<<" probMAE="<<probSum/trials
      <<" rawMax="<<rawPeak<<" probMax="<<probPeak<<" win="<<win<<" loss="<<lose<<" outside="<<outside<<endl;
}
} // namespace joint
int main() {
  joint::witnesses();
  for(int n:{1,2,4,8,16}) joint::batch(n,1024,false);
  joint::batch(48,1,true);
}
