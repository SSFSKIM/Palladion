// Ordered multi-subpath strokes, device space, before stock expansion.
#include "palladion/curve/stroke.h"
namespace palladion::render::tier0::point::reach {
using namespace curve;
constexpr int W=512,H=384;
constexpr float tol=.05f;
struct Ink {
  StrokeStyle style;
  Affine px,scene;
  U entity;
  float alpha;
  std::vector<Path> sub;
};
struct Price {
  N sub=0,control=0,overlap=0,fallback=0,checked=0,skip=0,curves=0,kept_curves=0;
  N original=0,made=0,segments=0,events=0,hits=0,strokes=0,placed=0;
  N oldsegs=0,oldevents=0,oldwork=0,newwork=0;
  void report(const char* tag) const {
    std::cout<<tag;
    for(auto v:{sub,control,overlap,fallback,checked,skip,curves,kept_curves,
                original,made,segments,events,hits,strokes,placed,oldsegs,oldevents,oldwork,newwork}) std::cout<<'\t'<<v;
    std::cout<<std::endl;
  }
};
Path place(const Path& p,Affine a) {
  std::vector<Point> v;
  for(auto q:p.points()) v.push_back(a.apply(q));
  return Path::from(p.verbs(),v);
}
struct Parts {
  std::vector<Verb> verbs;
  std::vector<Point> local,device;
  void append(const Path& a,const Path& b) {
    verbs.insert(verbs.end(),a.verbs().begin(),a.verbs().end());
    local.insert(local.end(),a.points().begin(),a.points().end());
    device.insert(device.end(),b.points().begin(),b.points().end());
  }
  Path expand(const Ink& ink) const {
    if(verbs.empty()) return {};
    return stroke_draw(Path::from(verbs,local),ink.scene,Path::from(verbs,device),ink.style,tol);
  }
};
struct Need {
  std::array<int,H/4+1> prefix{};
  explicit Need(std::span<const XY> q) {
    for(auto p:q) prefix[1+p.y/4]=1;
    for(size_t i=1;i<prefix.size();++i) prefix[i]+=prefix[i-1];
  }
  bool touches(double lo,double hi) const {
    int a=std::clamp(floor_clamped(float(lo),-1,H)>>2,0,H/4);
    int b=std::clamp((floor_clamped(float(hi),-1,H)>>2)+1,0,H/4);
    return prefix[a]!=prefix[b];
  }
  bool discard(const Path& p,const StrokeStyle& s,Price& z) const {
    auto keep=[&](){ ++z.fallback; return false; };
    const auto& pts=p.points();
    const auto& v=p.verbs();
    if(v.empty() || v[0]!=Verb::Move || !(s.width>=.25f && s.width<=16) ||
       !(s.miter_limit>=1 && s.miter_limit<=128)) return keep();
    double lo=16384,hi=-16384;
    for(auto a:pts) {
      if(!(std::abs(a.x)<=16384 && std::abs(a.y)<=16384)) return keep();
      lo=std::min(lo,double(a.y)); hi=std::max(hi,double(a.y));
    }
    // Width is the width actually supplied to stroke_draw, not
    // a local-space expansion transformed through the draw matrix.
    double scale=s.cap==Cap::Square?std::sqrt(2.):1.;
    if(s.join==Join::Miter) scale=std::max(scale,double(s.miter_limit));
    double pad=.5*s.width*scale+1./32;
    if(touches(lo-pad,hi+pad)) { ++z.overlap; return false; }

    bool curved=false;
    size_t i=0;
    for(size_t j=1;j<v.size();++j) {
      auto verb=v[j];
      if(verb==Verb::Move || (verb==Verb::Close && j+1!=v.size())) return keep();
      int n=verb_points(verb);
      if(n>1) {
        curved=true;
        ++z.checked;
        // Monotone controls along one common axis within this
        // curve. Excludes repeated samples and ill-scaled derivatives.
        double dx=0,dy=0;
        bool xp=true,xn=true,yp=true,yn=true;
        for(int a=1;a<=n;++a) {
          auto q=pts[i+a],last=pts[i+a-1];
          double x=double(q.x)-last.x,y=double(q.y)-last.y;
          xp&=x>=.25; xn&=x<=-.25; yp&=y>=.25; yn&=y<=-.25;
          if(a>1 && !(dx*x+dy*y>.999*std::sqrt(dx*dx+dy*dy)*std::sqrt(x*x+y*y))) return keep();
          dx=x; dy=y;
        }
        if(!(xp||xn||yp||yn)) return keep();
      }
      i+=n;
    }
    // Snapping may also move a final handle. Do not assume an
    // apparently open subpath stays open in scene units.
    if(curved && pts.front()!=pts.back() &&
       std::abs(double(pts.front().x)-pts.back().x)<=1./256 &&
       std::abs(double(pts.front().y)-pts.back().y)<=1./256) return keep();
    return true;
  }
};
void chart(Trial& t,const std::vector<Ink>& page,std::span<const XY> q,Price& z) {
  Need need(q);
  Fixture actual(W,H),reference(W,H);
  for(auto& ink:page) {
    Parts all,some;
    std::vector<const Path*> omitted;
    for(const auto& p:ink.sub) {
      auto d=place(p,ink.px);
      ++z.sub; z.control+=d.points().size();
      N n=std::count_if(p.verbs().begin(),p.verbs().end(),[](auto v){return v==Verb::Quad || v==Verb::Cubic;});
      z.curves+=n;
      if(need.discard(d,ink.style,z)) {
        ++z.skip;
        omitted.push_back(&p);
      } else {
        z.kept_curves+=n;
        some.append(p,d);
      }
      all.append(p,d);
    }
    auto kept=some.expand(ink);
    z.placed+=some.device.size();
    z.strokes+=!some.verbs.empty();
    z.made+=kept.points().size();
    actual.add(std::move(kept),ink.entity,ink.alpha);
    // No output inspection until the candidate has made the decision.
    auto truth=all.expand(ink);
    z.original+=truth.points().size();
    reference.add(std::move(truth),ink.entity,ink.alpha);
    for(auto p:omitted) {
      auto outline=stroke_draw(*p,ink.scene,place(*p,ink.px),ink.style,tol);
      double lo=1e30,hi=-1e30;
      for(auto a:outline.points()) { lo=std::min(lo,double(a.y)); hi=std::max(hi,double(a.y)); }
      check(lo>hi || !need.touches(lo,hi),"omitted outline reaches a selected row");
    }
  }
  Batch b;
  auto got=b.pick(actual.list,{},t.pool,q);
  z.segments+=b.segs; z.events+=b.events;
  Batch direct;
  check(got==direct.pick(reference.list,{},t.pool,q),"changed cold control");
  z.oldsegs+=direct.segs; z.oldevents+=direct.events;
  z.oldwork+=direct.comparisons; z.newwork+=b.comparisons;
  t.build(reference);
  for(size_t i=0;i<q.size();++i) {
    auto [x,y]=q[i];
    U id=t.truth.entity[y*W+x];
    check(got[i]==id,"selection changed");
    z.hits+=id!=0;
  }
}
void controls(Trial& t) {
  Price z;
  // Positive device width, almost reversing after nonuniform scaling.
  // Only the allowed miter can put a current ID on the requested row.
  Ink a{{6,Cap::Butt,Join::Miter,64},{.2f,0,0,4,127.375f,160},{},73,0x1p-30f,{}};
  Path spike;
  spike.move_to({-10,20}).line_to({0,0}).line_to({10,20});
  a.sub.push_back(spike);
  auto test=[&](const Ink& ink,XY q,U id) {
    chart(t,{ink},{&q,1},z);
    check(t.truth.entity[q.y*W+q.x]==id,"witness not discriminating");
  };
  XY ray{127,80};
  test(a,ray,73);
  check(!Need({&ray,1}).touches(157,243),"naive support not rejected");
  // A colour hit at this position is not a pick hit. Even the four
  // sample alphas are unchanged over a matching opaque red base.
  Ink back{{100,Cap::Butt,Join::Bevel,1},{},{},41,1,{}};
  Path band;
  band.move_to({20,80}).line_to({240,80});
  back.sub.push_back(band);
  chart(t,{back},{&ray,1},z);
  const auto old=t.truth;
  chart(t,{back,a},{&ray,1},z);
  auto idx=size_t(ray.y*W+ray.x);
  check(old.entity[idx]==41 && t.truth.entity[idx]==73 &&
        !std::memcmp(old.rgba.data()+4*idx,t.truth.rgba.data()+4*idx,16) &&
        !std::memcmp(old.alpha_at.data()+4*idx,t.truth.alpha_at.data()+4*idx,16),
        "missing identical colour and alpha witness");
  a.style.miter_limit=4;
  test(a,ray,0);
  a.style.miter_limit=64;
  Path seam;
  seam.move_to({0,0}).line_to({10,20}).line_to({-10,20});
  a.sub={seam};
  test(a,ray,0);
  a.scene=Affine::scale(1e-9f);
  test(a,ray,73);
  seam.line_to({.0001f,.0001f}); // same device grid step as the move
  a.sub={seam};
  test(a,ray,73);
  Path diag;
  diag.move_to({0,0}).line_to({20,20});
  Ink cap{{8,Cap::Square,Join::Bevel,4},Affine::translate(64.375f,64.5f),{},32,1,{diag}};
  test(cap,{64,59},32);
  XY corner{64,59};
  check(!Need({&corner,1}).touches(60.5,88.5),"radius unexpectedly covers square corner");
  cap.style.cap=Cap::Round;
  test(cap,{64,59},0);
  z.report("witness");
  // Force the rejection path for a potential curve snap, a
  // stationary derivative, and a style outside this proof domain.
  Need want({&ray,1});
  Price pressure;
  Path near;
  near.move_to({190,300}).quad_to({193,302},{196,304}).line_to({190.001f,300});
  check(!want.discard(near,cap.style,pressure),"curve could snap");
  Path cusp;
  cusp.move_to({10,300}).quad_to({24,300},{15,300});
  check(!want.discard(cusp,cap.style,pressure),"turn not certified");
  check(!want.discard(band,back.style,pressure) && pressure.fallback==3,"overwide stroke");
  // Exercise varying nearly reversed miter angles across the
  // limit, both winding directions and both kinds of closure.
  for(float l:{1.f,4.f,16.f,64.f,128.f}) for(float w:{.25f,6.f,16.f})
    for(int i=-64;i<=64;++i) {
      float h=300,dx=float(i)/16;
      Path p;
      p.move_to({100+dx,h+60}).line_to({100,h}).line_to({100-dx,h+60});
      if(i%2==0) p.close();
      StrokeStyle style{w,Cap::Square,Join::Miter,l};
      bool omit=want.discard(p,style,pressure);
      auto out=stroke_draw(p,{},p,style,tol);
      double lo=1e30,hi=-1e30;
      for(auto q:out.points()) { lo=std::min(lo,double(q.y)); hi=std::max(hi,double(q.y)); }
      if(omit) check(lo>hi || !want.touches(lo,hi),"miter escaped support");
      check(lo>=300.-.5*w*std::max(std::sqrt(2.),double(l))-1./32 &&
            hi<=360.+.5*w*std::max(std::sqrt(2.),double(l))+1./32,"miter bound");
    }
  check(z.skip>=2,"no pre-expansion rejection");
}
std::vector<Ink> program(int frame) {
  std::vector<Ink> page;
  for(int i=0;i<16;++i) {
    Ink d{{2+float(i%4),Cap(i%3),Join(i%3),4},
          {1,0,.04f,1,float(frame)/4,float(frame%7)-3},{},U(i==15?0:10+i),i==15?.125f:.75f,{}};
    for(int j=0;j<32;++j) {
      float x=6+30*i,y=4+12*j;
      Path p;
      p.move_to({x,y});
      if((j+i)%5==0) p.line_to({x+13,y+6}).line_to({x+27,y});
      else if((j+i)%7==0) p.cubic_to({x-4,y+18},{x+17,y-6},{x+22,y});
      else {
        for(int m=0;m<3;++m) {
          float u=x+9*m,v=y+(m%2)*3,s=m%2?-1.f:1.f;
          p.cubic_to({u+3,v+s},{u+6,v+2.0625f*s},{u+9,v+3*s});
        }
      }
      if((j+2*i)%6==0) p.close();
      d.sub.push_back(std::move(p));
    }
    page.push_back(std::move(d));
  }
  return page;
}
void run() {
  Trial t;
  controls(t);
  for(int mode=0;mode<3;++mode) {
    Price z;
    for(int i=0;i<8;++i) {
      std::vector<XY> q;
      if(mode==0) q.push_back({200,124+i});
      if(mode==1) for(int y=120;y<136;++y) for(int x=200;x<216;++x) q.push_back({x,y});
      if(mode==2) for(int y=0;y<H;y+=4) for(int x=0;x<W;x+=13) q.push_back({x,y});
      chart(t,program(i),q,z);
    }
    z.report(mode==0?"point":mode==1?"box":"distributed");
    if(mode<2) check(z.skip>z.sub/2 && z.made*2<z.original && z.hits,"weak filter");
    else check(!z.skip && z.made==z.original,"unexpected dense saving");
  }
}
}
int main() {
  try { palladion::render::tier0::point::reach::run(); }
  catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
