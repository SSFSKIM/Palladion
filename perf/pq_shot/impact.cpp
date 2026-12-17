// Standalone phase-census colour diagnostic: all variable classes and
// boundary contacts. The shot's coordinate convention is fixed before panning.
#define IMPACT_STUDY
#include "cut.cpp"
#include "observe.h"
#include "late.h"
namespace impact {
using Color=pq_shot::obs::C;
constexpr U one24=1u<<24;
static I part(Line l,int x,int y) {
  auto [a,b]=l;
  if(a.y==b.y) return 0;
  int dir=a.y<b.y?1:-1;
  if(dir<0) swap(a,b);
  int start=max(a.y,y),end=min(b.y,y+Q);
  if(start>=end) return 0;
  I dy=b.y-a.y,dx=b.x-a.x;
  I va=(a.x-x)*dy+(start-a.y)*dx,vb=(a.x-x)*dy+(end-a.y)*dx;
  if(min(va,vb)>=Q*dy) return 0;
  if(max(va,vb)<=0) return dir*(end-start)*64;
  float slope=float(dx)/float(dy);
  Edge origin=start-a.y<=b.y-end?a:b;
  float left=float(origin.x-x)+float(start-origin.y)*slope;
  float right=float(origin.x-x)+float(end-origin.y)*slope;
  auto F=[](float z){return z<0?0.f:z>=1?z-.5f:(.5f*z)*z;};
  float z=1-left/Q,t=1-right/Q;
  float mean=abs(t-z)<1e-6f?clamp(.5f*(z+t),0.f,1.f):(F(t)-F(z))/(t-z);
  return dir*I(floor((float(end-start)/Q*mean)*65536.f+.5f));
}
static bool inside(I winding,bool odd){return odd?(winding&1):winding!=0;}
static int winding(Line l,int x,int y) {
  auto [a,b]=l;
  if(y<min(a.y,b.y) || y>=max(a.y,b.y)) return 0;
  I d=I(x-a.x)*(b.y-a.y)-I(y-a.y)*(b.x-a.x);
  return b.y>a.y?int(d>0):-int(d<0);
}
static bool arc(const vector<Line>& edges,int x,int y) {
  int n=edges.size();
  if(n<2) return n==1;
  if(n>8) return false;
  int after[8]={},in[8]={}; bool xp=true,xn=true,yp=true,yn=true;
  for(int j=0;j<n;++j) {
    auto [a,b]=edges[j];
    xp&=b.x>=a.x; xn&=b.x<=a.x; yp&=b.y>=a.y; yn&=b.y<=a.y;
    after[j]=-1;
    for(int k=0;k<n;++k) {
      auto [s,t]=edges[k];
      if(j==k || b.x!=s.x || b.y!=s.y) continue;
      if(after[j]!=-1 || (++in[k])>1) return false;
      if(b.x<x || b.x>x+Q || b.y<y || b.y>y+Q) return false;
      I ux=b.x-a.x,uy=b.y-a.y,vx=t.x-b.x,vy=t.y-b.y;
      if(ux*vy==uy*vx && ux*vx+uy*vy<0) return false;
      after[j]=k;
    }
  }
  if(!(xp||xn||yp||yn)) return false;
  int start=-1;
  for(int j=0;j<n;++j) if(!in[j]) { if(start!=-1) return false; start=j; }
  if(start==-1) return false;
  int count=0;
  for(int j=start;j>=0 && count<=n;j=after[j]) ++count;
  return count==n;
}

struct Case {
  int x,y;
  U edge;
  vector<Line> contacts;
  Color under{},paint{};
  vector<Color> over;
  U area=0;
  L mask=0;
  array<U,4> rgb{}; // analytic, simple mask, complex, byte-quantized area
};
static U pixel(Color a,U background) {
  U u=0;
  for(int j=0;j<3;++j) {
    float bg=float((background>>(j*8))&255)/255.f;
    float v=float(a[j])/one24+(1-float(a[3])/one24)*bg;
    u|=U(floor(clamp(v,0.f,1.f)*255.f+.5f))<<(8*j);
  }
  return u;
}
static void resolve(Case& t,U bg) {
  using namespace pq_shot::obs;
  for(int i=0;i<2;++i) {
    Color source=t.paint;
    U area=i?U(popcount(t.mask))*1024:t.area;
    for(auto& k:source) k=U((L(k)*area+32768)/65536);
    Color v=over(t.under,source);
    for(auto a:t.over) v=over(v,a);
    t.rgb[i]=pixel(v,bg);
  }
  Color hit=over(t.under,t.paint),miss=t.under;
  for(auto a:t.over) {hit=over(hit,a);miss=over(miss,a);}
  Color sum{};
  add(sum,hit,t.mask); add(sum,miss,~t.mask);
  t.rgb[2]=pixel(average(sum),bg);
  Color byte=t.paint;
  U cov=(t.area*255u+32768u)/65536u;
  for(auto& k:byte) k=(k*cov+127u)/255u;
  byte=over(t.under,byte);
  for(auto a:t.over) byte=over(byte,a);
  t.rgb[3]=pixel(byte,bg);
  // Strong control: replay all 64 samples from the surviving uniform
  // prefix. This includes independent samples on both sides of the arc.
  pq_shot::obs::Program q;
  q.push_back({t.under,full,0,t.under[3]==one24});
  q.push_back({t.paint,t.mask,1,t.paint[3]==one24});
  for(auto a:t.over) q.push_back({a,full,U(q.size()),a[3]==one24});
  assert(average(sum)==pq_shot::obs::oracle(q));
}
static U difference(U x,U y) {
  U d=0;
  for(int j=0;j<3;++j)
    d=max(d,U(abs(int(x>>(8*j)&255)-int(y>>(8*j)&255))));
  return d;
}
#include "lone.h"
#ifdef RANKED_STUDY
#include "ranked.h"
#endif
struct Error {
  L distinct=0,gt1=0,gt4=0,sq=0;
  U peak=0,x=0,y=0;
  void take(U d,const Case& t) {
    distinct+=d!=0; gt1+=d>1; gt4+=d>4; sq+=d*d;
    if(d>peak) {peak=d; x=t.x; y=t.y;}
  }
  void show() const {cout<<distinct<<"/"<<gt1<<"/"<<gt4<<"/"<<peak<<"@"<<x<<","<<y;}
};
static bool assigned(Line l,int x,int y,int dx,int dy) {
  int row=(y+dy)/16, col=(x+dx)/16;
  if(min(l.a.y,l.b.y)+dy*Q>=(row+1)*T) return false;
  auto v=bandX(l,row*T-dy*Q,T);
  return v.lo<I((col+1)*T-dx*Q)*v.den;
}
static int kind(const Case& t,U flags,int mode,int dx,int dy) {
  if(flags&(1u<<mode)) return 2;
  vector<Line> lines;
  for(auto l:t.contacts) {
    bool keep=mode==0?assigned(l,t.x,t.y,dx,dy):mode==1?true:
      hit(l,t.x,t.y,mode>=3,true);
    if(keep) lines.push_back(l);
  }
  assert(!lines.empty());
  return arc(lines,t.x*Q,t.y*Q)?0:1;
}

#ifdef FIELD_STUDY
#include "field.h"
#else
static void evaluate(const Drawing& art,const vector<Color>& colors,U bg,int w,int h,const char* name) {
  Census c(w,h);
  c.build(art);
  late::test(c,art,name);
  vector<pair<int,int>> shifts={{0,0},{1,0},{4,0},{0,1},{7,9},{16,16}};
  vector<Census::State> states;
  for(auto [x,y]:shifts) states.push_back(c.phase(art,x,y));
  // With no open edge after the uniform cut all surviving layers are
  // constant here. With two, every classifier must use the same six-slot
  // mask path. Only the one-open-draw case can have a phase-dependent colour.
  vector<int> ids(w*h,-1);
  vector<Case> work;
  for(int y=0;y<h;++y) for(int x=0;x<w;++x) {
    auto& a=c.c[y*w+x];
    if(!a.open.latest || a.open.prior>a.cut || (a.open.prior && a.open.latest<=a.cut)) continue;
    ids[y*w+x]=work.size();
    Case t{}; t.x=x;t.y=y;t.edge=a.open.latest;t.paint=colors.at(t.edge-1);
    work.push_back(t);
  }
  L center=0,visits=0,incident=0,active=0;
  vector<vector<U>> touched(h);
  vector<vector<Line>> rows(h);
  for(U d=1;d<=art.size();++d) {
    auto& path=art[d-1]; auto p=colors.at(d-1);
    spans(path,Q,512,w,h,0,0,center,[&](int x,int y){
      int id=ids[y*w+x];
      if(id<0 || c.c[y*w+x].cut>d) return;
      auto& t=work[id];
      if(d<t.edge) t.under=pq_shot::obs::over(t.under,p);
      else if(d>t.edge) t.over.push_back(p);
    });
    vector<int> ys;
    for(auto l:path.segments) {
      c.each(l,[&](int x,int y,I,I) {
        int id=ids[y*w+x];
        if(id<0 || work[id].edge!=d) return;
        auto& t=work[id];
        if(t.contacts.empty()) { touched[y].push_back(U(id)); ys.push_back(y); }
        t.contacts.push_back(l); ++incident;
      });
      if(l.a.y==l.b.y) continue;
      for(int j=max(0,down(min(l.a.y,l.b.y),Q));j<h && j*Q<max(l.a.y,l.b.y);++j) {
        if(rows[j].empty()) ys.push_back(j);
        rows[j].push_back(l);
      }
    }
    sort(ys.begin(),ys.end());
    ys.erase(unique(ys.begin(),ys.end()),ys.end());
    for(int y:ys) {
      for(auto id:touched[y]) {
        auto& t=work[id]; ++active;
        int X=t.x*Q,Y=t.y*Q;
        I area=0; int values[64]={};
        for(auto l:rows[y]) {
          ++visits;
          area+=part(l,X,Y);
          for(int k=0;k<64;++k) values[k]+=winding(l,X+xs[k]*8,Y+sy(k));
        }
        area=abs(area);
        if(path.odd) {area%=131072; if(area>65536) area=131072-area;}
        t.area=U(min<I>(area,65536));
        for(int k=0;k<64;++k) if(inside(values[k],path.odd)) t.mask|=L(1)<<k;
      }
      touched[y].clear(); rows[y].clear();
    }
    // A purely horizontal boundary inside a row can belong to a wide
    // rectangle; both vertical sides then contribute a row segment.
  }
  assert(active==work.size());
  Four four(art,w,h);
  // The uniform translucent suffix isn't known at the edge draw. Resolve
  // only after collecting it, including for the unmodified controls.
  L suffix=0;
  for(auto& t:work) {
    resolve(t,bg);
    four.assess(t,c.c[t.y*w+t.x]);
    if(t.edge>c.c[t.y*w+t.x].cut) suffix+=t.over.size();
  }
  cout<<name<<" suffixBlends="<<suffix<<endl;
  four.show(name);
#ifdef RANKED_STUDY
  rankStudy(work,c,four,states,shifts,name,bg);
#endif
  erase_if(work,[&](auto& t){return t.edge<=c.c[t.y*w+t.x].cut;});
  cout<<name<<" sole="<<work.size()<<" center="<<center<<" contacts="<<incident<<" edgeTests="<<visits<<endl;
  Error fixedCoverage,areaCost;
  for(auto& t:work) {
    fixedCoverage.take(difference(t.rgb[1],t.rgb[2]),t);
    if(kind(t,0,4,0,0)==0) areaCost.take(difference(t.rgb[0],t.rgb[1]),t);
  }
  cout<<name<<" simpleMaskVsFragments=";fixedCoverage.show();
  cout<<" openAnalyticVsSimpleMask=";areaCost.show();cout<<endl;
  for(U i=0;i<states.size();++i) {
    auto [dx,dy]=shifts[i];
    array<Error,5> errors;
    Error alt,pop;
    L flips=0,visibleFlips=0,selector=0,switched=0;
    for(auto& t:work) {
      U at=U(t.y*w+t.x);
      U a=states[0].bits[at],b=states[i].bits[at];
      for(int mode=0;mode<5;++mode) {
        int j=kind(t,a,mode,0,0),k=kind(t,b,mode,dx,dy);
        U err=difference(t.rgb[j],t.rgb[k]);
        errors[mode].take(err,t);
        if(mode==0) {
          if((a^b)&1) {++flips; visibleFlips+=err!=0;}
          else if(j!=k) ++selector;
          switched+=j!=k;
          alt.take(difference(t.rgb[k],t.rgb[kind(t,b,4,dx,dy)]),t);
          pop.take(difference(t.rgb[(a&1)?2:1],t.rgb[(b&1)?2:1]),t);
        }
      }
    }
    cout<<name<<" shift="<<dx<<","<<dy<<" eligibleFlips="<<flips<<" visible="<<visibleFlips
        <<" sameClassSwitch="<<selector<<" changedSelector="<<switched<<" err=";
    for(auto& e:errors) {e.show(); cout<<" ";}
    cout<<"vsPixel=";alt.show();cout<<" pop=";pop.show();cout<<endl;
    if(dx==16) for(auto& e:errors) assert(!e.distinct);
    assert(!errors[4].distinct);
  }
}
static void witnesses() {
  for(bool arc:{false,true}) {
    vector<Edge> p;
    if(arc) p={{937,-1},{71,200},{695,376},{183,440},{985,535},{231,584},
               {745,745},{199,872},{881,1025}};
    else p={{144,-1},{349,1025}};
    p.push_back({2048,1025}); p.push_back({2048,-1}); p.push_back(p.front());
    Drawing art(2);
    for(size_t j=1;j<p.size();++j) {
      auto a=p[j-1],b=p[j]; a.x+=15*Q; b.x+=15*Q; a.y+=7*Q; b.y+=7*Q;
      art[0].segments.push_back({a,b});
    }
    Edge v[]={{16*Q,5*Q},{16*Q,9*Q},{18*Q,9*Q},{18*Q,5*Q},{16*Q,5*Q}};
    for(int j=0;j<4;++j) art[1].segments.push_back({v[j],v[j+1]});
    art[0].opaque=true; art[1].opaque=true;
    evaluate(art,{{one24,one24,one24,one24},{0,0,0,one24}},0xff000000,32,16,arc?"w-arc":"w-line");
  }
}
#endif
static void trial(const List& l,const char* name,U frame) {
  Drawing art;vector<Color> colors;
  Stats st;Sweep s(1920,1080,st); vector<Line> lines; s.capture=&lines;
  for(auto d:l.draws) {
    auto g=l.groups.at(frame*l.h.ng+d.group);
    U ink=l.inks[d.paint].rgba;
    float alpha=float(ink>>24)/255.f*(d.alpha*g.alpha);
    if(!alpha) continue;
    auto& a=art.emplace_back();
    lines.clear(); s.flatten(l,d,g.m);
    for(auto e:lines) if(e.a.x!=e.b.x || e.a.y!=e.b.y) a.segments.push_back(e);
    a.opaque=alpha==1; a.odd=d.rule;
    Color p{};
    for(U i=0;i<4;++i) {
      float v=i==3?alpha:float(ink>>(8*i)&255)/255.f*alpha;
      p[i]=U(floor(double(v)*one24+.5));
    }
    colors.push_back(p);
  }
  evaluate(art,colors,l.h.bg,1920,1080,name);
}
} // namespace impact
int main(int argc,char** argv) {
  assert(argc==3);
#ifndef FIELD_STUDY
#ifdef RANKED_STUDY
  impact::seams();
#endif
  impact::witnesses();
#endif
  impact::trial(List(argv[1]),"math",51);
  List art(argv[2]);
  impact::trial(art,"parallax",51);
#ifndef FIELD_STUDY
  impact::trial(art,"opening",0);
  impact::trial(art,"middle",30);
#endif
  rusage usage{};getrusage(RUSAGE_SELF,&usage);
  cout<<"peakKiB="<<usage.ru_maxrss<<endl;
}
