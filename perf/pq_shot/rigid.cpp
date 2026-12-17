// Translate one closed colour field at a time. Spatial averaging in
// encoded values first, decode each pose's result before time integration.
#define RIGID_STUDY
#include "box.cpp"
namespace cam::rigid {
using V=Values;
using Wide=array<long double,3>;
constexpr double toe=.04045;
static double decode(double v) {
  v=clamp(v,0.,1.);
  return v<=toe?v/12.92:pow((v+.055)/1.055,2.4);
}
static double code(double e) {
  e=clamp(e,0.,1.);
  return 255*(e<=.0031308?12.92*e:1.055*pow(e,1/2.4)-.055);
}
static V codes(V e) {for(auto& v:e) v=code(v);return e;}
static U packed(V c) {
  U out=0xff000000;
  for(int j=0;j<3;++j) out|=U(lround(c[j]))<<(8*j);
  return out;
}
struct Cost {
  L fragments=0,events=0,sort=0,reads=0,active=0,knots=0,quadratic=0,
    pieces=0,peak=0,bytes=0,capacity=0,checks=0,partials=0,powers=0,constant=0,low=0,hold=0,coalesced=0;
  double drift=0;
};
struct Quad {
  double a,b,c;
  double value(double t) const {return a+t*(b+t*c);}
  double integral(double t,Cost& z,double* moment=nullptr) const {
    if(moment) *moment=0;
    if(t<=0) return 0;
    if(!c && !b) {
      ++z.constant;
      double u=t*decode(a);
      if(moment) *moment=.5*t*u;
      return u;
    }
    // Split at the sRGB knee and the turning point. A partial prefix
    // integrates at most four monotone pieces, no motion-length loop.
    double cuts[5]={0,t};int n=2;
    auto cut=[&](double x){if(x>0 && x<t) cuts[n++]=x;};
    if(c) {
      cut(-b/(2*c));
      double d=b*b-4*c*(a-toe);
      if(d>0) {
        double q=-.5*(b+copysign(sqrt(d),b));
        cut(q/c);cut((a-toe)/q);
      }
    } else cut((toe-a)/b);
    for(int i=1;i<n;++i) for(int k=i;k && cuts[k]<cuts[k-1];--k) swap(cuts[k],cuts[k-1]);
    constexpr double nodes[]={.125233408511468915,.367831498998180194,.587317954286617447,
                              .769902674194304687,.904117256370474857,.981560634246719251};
    constexpr double weights[]={.249147045813402785,.233492536538354809,.203167426723065922,
                                .160078328543346226,.106939325995318431,.047175336386511827};
    double sum=0;
    for(int i=1;i<n;++i) {
      double l=cuts[i-1],r=cuts[i],mid=(l+r)*.5,h=(r-l)*.5;
      if(!h) continue;
      if(value(mid)<=toe) {
        double part=2*h*(value(mid)+c*h*h/3)/12.92;
        sum+=part;++z.low;
        if(moment) *moment+=mid*part+2*h*h*h*(b+2*c*mid)/(3*12.92);
      } else {
        for(int j=0;j<6;++j) {
          double x=mid-h*nodes[j],y=mid+h*nodes[j];
          double u=decode(value(x)),v=decode(value(y));
          sum+=h*weights[j]*(u+v);
          if(moment) *moment+=h*weights[j]*(x*u+y*v);
          z.powers+=2;
        }
      }
    }
    return sum;
  }
};
struct Ramp {
  double x0,x1;
  V jump; // height-weighted, normalized Q24
};
struct Knot {
  double x;
  Wide left,right;
};
struct Piece {
  double start,width;
  array<Quad,3> q;
  V prefix;
#ifdef DWELL_STUDY
  Wide f{},g{};
#endif
};
struct Curve {
  V bg,tail{};
#ifdef DWELL_STUDY
  Wide totalF{},totalG{};
#endif
  double last=0;
  vector<Piece> parts;
  Curve(V back,const vector<Ramp>& row,Cost& z):bg(back) {
    if(row.empty()) return;
    struct E {double x;U index;bool end;};
    vector<E> events;
    for(U i=0;i<row.size();++i) {
      events.push_back({row[i].x0,i,false});
      if(row[i].x1>row[i].x0) events.push_back({row[i].x1,i,true});
    }
    z.fragments+=row.size();z.events+=events.size();
    sort(events.begin(),events.end(),[&](E a,E b){
      ++z.sort;return tie(a.x,a.end,a.index)<tie(b.x,b.end,b.index);
    });
    vector<Knot> nodes;
    vector<U> hot,pos(row.size());
    Wide flat{bg[0],bg[1],bg[2]};
    for(size_t i=0;i<events.size();) {
      double x=events[i].x;
      Wide left=flat;
      z.active=max<L>(z.active,hot.size());
      // Re-evaluate just the ramps spanning this knot, avoiding a
      // persistent huge slope after a narrow nearly vertical segment.
      for(auto id:hot) {
        ++z.reads;
        auto& r=row[id];
        long double f=((long double)x-r.x0)/((long double)r.x1-r.x0);
        for(int j=0;j<3;++j) left[j]+=r.jump[j]*f;
      }
      Wide right=left;
      do {
        auto [at,id,end]=events[i++];
        auto& r=row[id];
        if(end) {
          hot[pos[id]]=hot.back();pos[hot.back()]=pos[id];hot.pop_back();
        } else if(r.x0!=r.x1) {
          pos[id]=hot.size();hot.push_back(id);continue;
        }
        for(int j=0;j<3;++j) {
          flat[j]+=r.jump[j];
          if(!end) right[j]+=r.jump[j];
        }
      } while(i<events.size() && events[i].x==x);
      nodes.push_back({x,left,right});
    }
    assert(hot.empty());
    z.knots+=nodes.size();
    // B'(x)=C(x+1)-C(x). Merge the shifted knots as two monotone
    // lists. At a vertical edge, derivatives on the two sides differ.
    size_t l=0,r=0;
    auto at=[&](size_t i,int shift,double x,bool after)->Wide {
      if(i<nodes.size() && nodes[i].x-shift==x)
        return after?nodes[i].right:nodes[i].left;
      if(!i || i==nodes.size()) return {bg[0],bg[1],bg[2]};
      auto& a=nodes[i-1];auto& b=nodes[i];
      long double t=((long double)x-(a.x-shift))/((long double)(b.x-shift)-(a.x-shift));
      Wide v;
      for(int j=0;j<3;++j) v[j]=a.right[j]+(b.left[j]-a.right[j])*t;
      return v;
    };
    Wide value{bg[0],bg[1],bg[2]},slope{},energy{};
    bool first=true;
    while(l<nodes.size() || r<nodes.size()) {
      double x=min(l<nodes.size()?nodes[l].x:INFINITY,r<nodes.size()?nodes[r].x-1:INFINITY);
      auto ar=at(r,1,x,false),al=at(l,0,x,false);
      if(!first) {
        double h=x-last;
        assert(h>0);
        Piece p{last,h,{},{}};
        bool quad=false;
        for(int j=0;j<3;++j) {
          long double linear=h*slope[j],square=.5L*h*(ar[j]-al[j]-slope[j]);
          p.q[j]={double(value[j]),double(linear),double(square)};
          quad|=abs(square)>1e-12;
          p.prefix[j]=double(energy[j]);
#ifdef DWELL_STUDY
          p.f[j]=energy[j];p.g[j]=totalG[j];
          double moment=0;
          long double mass=(long double)h*p.q[j].integral(1,z,&moment);
          energy[j]+=mass;
          totalG[j]+=last*mass+(long double)h*h*moment;
          totalF[j]=energy[j];
#else
          energy[j]+=h*p.q[j].integral(1,z);
#endif
          value[j]+=linear+square;
        }
        z.quadratic+=quad;parts.push_back(p);
      }
      first=false;last=x;
      // Subtracting one can collapse two distinct representable
      // coordinates. Keep the left limit of the first (above) and
      // the right limit of the last. No interval exists between them.
      while(r+1<nodes.size() && nodes[r+1].x-1==x) {++r;++z.coalesced;}
      ar=at(r,1,x,true);al=at(l,0,x,true);
      for(int j=0;j<3;++j) slope[j]=ar[j]-al[j];
      if(l<nodes.size() && nodes[l].x==x) ++l;
      if(r<nodes.size() && nodes[r].x-1==x) ++r;
    }
    for(int j=0;j<3;++j) {
      z.drift=max(z.drift,double(abs(value[j]-bg[j])));
      tail[j]=double(energy[j]);
    }
    assert(z.drift<1e-7);
    z.pieces+=parts.size();z.peak=max<L>(z.peak,parts.size());
    z.bytes+=parts.size()*sizeof(Piece)+sizeof(tail)+sizeof(last);
    z.capacity=max<L>(z.capacity,parts.capacity()*sizeof(Piece));
  }
  const Piece* find(double x,Cost& z) const {
    if(parts.empty() || x<parts.front().start || x>=last) return nullptr;
    return &*std::prev(upper_bound(parts.begin(),parts.end(),x,[&](double x,const Piece& p){
      ++z.checks;return x<p.start;
    }));
  }
  V sample(double x,Cost& z) const {
    auto p=find(x,z);
    if(!p) return bg;
    V v;
    for(int j=0;j<3;++j) v[j]=clamp(p->q[j].value((x-p->start)/p->width),0.,1.);
    return v;
  }
  V energyAt(double x,const Piece* p,Cost& z) const {
    V result;
    if(!p) {
      bool end=x>=last;
      double origin=parts.empty()?0:end?last:parts.front().start;
      for(int j=0;j<3;++j) result[j]=(end?tail[j]:0)+(x-origin)*decode(bg[j]);
    } else {
      double t=clamp((x-p->start)/p->width,0.,1.);
      ++z.partials;
      for(int j=0;j<3;++j) result[j]=p->prefix[j]+p->width*p->q[j].integral(t,z);
    }
    return result;
  }
  V energy(double x,Cost& z) const {return energyAt(x,find(x,z),z);}
};
struct Leg {double from,to,weight;};
struct Motion {
  const char* name;
  vector<Leg> legs;
};
static V expose(const Curve& c,int x,const Motion& m,Cost& cost) {
  V sum{};double duration=0;
  for(auto [a,b,t]:m.legs) {
    duration+=t;
    double lo=x-max(a,b),hi=x-min(a,b);
    if(lo==hi) {
      auto v=c.sample(lo,cost);++cost.hold;
      for(int j=0;j<3;++j) sum[j]+=t*decode(v[j]);
    } else {
      auto u=c.energy(lo,cost),v=c.energy(hi,cost);
      for(int j=0;j<3;++j) sum[j]+=t*(v[j]-u[j])/(hi-lo);
    }
  }
  assert(abs(duration-1)<1e-12);
  return codes(sum);
}
struct Error {
  L changed=0,over=0;
  int where=-1;
  double peak=0;
  void add(V a,V b,int x) {
    changed+=packed(a)!=packed(b);
    double v=0;
    for(int j=0;j<3;++j) v=max(v,abs(a[j]-b[j]));
    if(v>peak) {peak=v;where=x;}
    over+=v>1;
  }
  void show(const char* what) const {
    cout<<" "<<what<<"="<<changed<<"/"<<over<<"/"<<peak<<"@"<<where;
  }
};
// Opening-neighbour control. Grant even exact unquantized endpoints and
// integrate the linear interpolation in decoded space analytically.
static double primitive(double x) {
  if(x<=toe) return x*x/(2*12.92);
  auto high=[](double v){return (1.055/3.4)*pow((v+.055)/1.055,3.4);};
  return toe*toe/(2*12.92)+high(x)-high(toe);
}
static double rampEnergy(double a,double b,double t) {
  if(t<=0) return 0;
  return abs(b-a)<1e-9?t*decode(a+t*(b-a)/2):(primitive(a+t*(b-a))-primitive(a))/(b-a);
}
struct Opening {
  int start;
  vector<V> sampled,prefix;
  Opening(const Curve& c,int width,const Motion& m) {
    double lo=0,hi=0;
    for(auto l:m.legs) {lo=min({lo,l.from,l.to});hi=max({hi,l.from,l.to});}
    start=-int(ceil(hi))-1;
    Cost ignored;
    V total{};
    for(int i=start;i<=width-int(floor(lo))+1;++i) {
      auto a=c.sample(i,ignored);
      if(!sampled.empty()) for(int j=0;j<3;++j)
        total[j]+=rampEnergy(sampled.back()[j],a[j],1);
      prefix.push_back(total);sampled.push_back(a);
    }
  }
  V value(double x,bool hold) const {
    int i=int(floor(x))-start;
    double t=x-floor(x);
    V v{};
    for(int j=0;j<3;++j) {
      double a=sampled.at(i)[j],b=sampled.at(i+1)[j];
      v[j]=hold?decode(a+t*(b-a)):prefix.at(i)[j]+rampEnergy(a,b,t);
    }
    return v;
  }
  V exposure(int x,const Motion& m) const {
    V energy{};
    for(auto [a,b,t]:m.legs) {
      if(a==b) {
        auto u=value(x-a,true);
        for(int j=0;j<3;++j) energy[j]+=t*u[j];
      } else {
        auto u=value(x-b,false),v=value(x-a,false);
        for(int j=0;j<3;++j) energy[j]+=t*(v[j]-u[j])/(b-a);
      }
    }
    return codes(energy);
  }
};
// Fresh row at each pose: clip every visible jump against the swept
// pixel boxes directly. No knots, interpolation or time prefix.
static void pose(const vector<Ramp>& row,V bg,double shift,vector<V>& diff,vector<V>& sum,double mass) {
  int w=int(diff.size())-1;
  fill(diff.begin(),diff.end(),V{});
  for(auto r:row) {
    double a=r.x0+shift,b=r.x1+shift;
    if(a>=w) continue;
    double prev=0;
    int x=max(0,int(floor(a))),end=max(0,min(w,int(floor(b))+1));
    for(;x<end;++x) {
      double f=covered(a,b,x+1);
      for(int j=0;j<3;++j) diff[x][j]+=(f-prev)*r.jump[j];
      prev=f;
    }
    if(x<w) for(int j=0;j<3;++j) diff[x][j]+=(1-prev)*r.jump[j];
  }
  for(int x=0;x<w;++x) for(int j=0;j<3;++j) {
    bg[j]+=diff[x][j];
    sum[x][j]+=mass*decode(bg[j]);
  }
}
static vector<V> times(const vector<Ramp>& row,V bg,int w,const Motion& m,int count,bool uniform,L& work) {
  vector<V> diff(w+1),result(w);
  if(uniform) {
    for(int k=0;k<count;++k) {
      double t=double(k)/count;
      for(auto [a,b,d]:m.legs) {
        if(t<d) {pose(row,bg,a+(b-a)*t/d,diff,result,1./count);++work;break;}
        t-=d;
      }
    }
  } else {
    for(auto [a,b,t]:m.legs) {
      int n=a==b?1:count;
      for(int k=0;k<n;++k) {pose(row,bg,a+(b-a)*(k+.5)/n,diff,result,t/n);++work;}
    }
  }
  for(auto& v:result) v=codes(v);
  return result;
}
static vector<vector<Ramp>> gather(const Planar& mesh,int w,int h) {
  vector<vector<Ramp>> bands(h);
  Affine identity{1,0,0,1,1,w,h,"base"};
  for(auto& arc:mesh.arcs) {
    auto s=project<double>(mesh,arc,identity,0);
    if(s.y0==s.y1) continue;
    auto at=[&](double y) {
      return s.x0+(s.x1-s.x0)*((y-s.y0)/(s.y1-s.y0));
    };
    for(int y=max(0,int(floor(s.y0)));y<h && y<s.y1;++y) {
      double lo=max(s.y0,double(y)),hi=min(s.y1,double(y+1));
      double a=at(lo),b=at(hi);
      V delta{};
      for(int j=0;j<3;++j) delta[j]=s.jump[j]*(hi-lo)/one;
      bands[y].push_back({min(a,b),max(a,b),delta});
    }
  }
  return bands;
}
static void audit(const char* label,int y,const Curve& c,const vector<Ramp>& row,int width,
                  const Motion& m,bool aligned) {
  int n=2048;
  for(auto l:m.legs) n=max(n,int(ceil(64*abs(l.from-l.to))));
  L coarse=0,dense=0,steps=0;
  auto a=times(row,c.bg,width,m,n,false,coarse);
  auto b=times(row,c.bg,width,m,n*2,false,dense);
  auto u=times(row,c.bg,width,m,8,true,steps);
  Opening linear(c,width,m);
  Error convergence,ours,neighbor,uniform,straight;
  Motion chord{"chord",{{m.legs.front().from,m.legs.back().to,1}}};
  Cost q;
  for(int x=0;x<width;++x) {
    auto v=expose(c,x,m,q);
    convergence.add(a[x],b[x],x);ours.add(v,b[x],x);
    neighbor.add(linear.exposure(x,m),v,x);uniform.add(u[x],v,x);
    straight.add(expose(c,x,chord,q),v,x);
  }
  cout<<label<<" row="<<y<<" fragments="<<row.size()<<" motion="<<m.name
      <<" poses="<<coarse<<"/"<<dense<<" sampleSteps="<<steps<<" opening="<<linear.sampled.size();
  convergence.show("doubleN");ours.show("prefix");neighbor.show("linear");
  uniform.show("U8");straight.show("chord");cout<<endl;
  assert(ours.peak<.02 && convergence.peak<.03);
  if(aligned) assert(neighbor.peak<.0005);
}
static void work(const char* label,const Source& s,const vector<Motion>& motions,bool aligned=false) {
  cout<<"study="<<label<<" size="<<s.w<<"x"<<s.h<<endl;
  auto compile=[&](){
    Atlas a(s,1);a.report();
    cout<<"rationalSort="<<a.cutSort<<" pairs="<<a.pairs<<" pieces="<<a.pieces.size()<<endl;
    return Planar(a);
  };
  auto mesh=compile();
  auto rows=gather(mesh,s.w,s.h);
  int heavy=0;
  L rowCapacity=0;
  for(int y=0;y<s.h;++y) {
    if(rows[y].size()>rows[heavy].size()) heavy=y;
    rowCapacity+=rows[y].capacity()*sizeof(Ramp);
  }
  V bg{};
  for(int j=0;j<3;++j) bg[j]=double(mesh.bg[j])/one;
  Cost cold;
  vector<Cost> warm(motions.size());
  vector<Pixels> pictures(motions.size(),Pixels(s.w*s.h));
  for(int y=0;y<s.h;++y) {
    Curve curve(bg,rows[y],cold);
    if(string_view(label)=="sliver") {
      Cost ignored;
      // Boundary X=Y: integral over [x,x+1] equals 1/2+x−x²/2.
      assert(abs(curve.sample(.5,ignored)[0]-.875)<1e-11);
      // Equal opening neighbours, different values at fractional offsets.
      assert(curve.sample(12,ignored)==curve.sample(13,ignored));
      assert(abs(curve.sample(12.5,ignored)[0]-1)<1e-11);
      assert(abs(curve.sample(13.5,ignored)[0])<1e-11);
    }
    for(size_t i=0;i<motions.size();++i) {
      for(int x=0;x<s.w;++x) pictures[i][y*s.w+x]=packed(expose(curve,x,motions[i],warm[i]));
      if(y==heavy) audit(label,y,curve,rows[y],s.w,motions[i],aligned);
    }
  }
  cout<<label<<" rowsB="<<rowCapacity<<" fragments="<<cold.fragments<<" events="<<cold.events
      <<" sort="<<cold.sort<<" rampReads="<<cold.reads<<" peakRamps="<<cold.active
      <<" knots="<<cold.knots<<" intervals="<<cold.pieces<<" quadratic="<<cold.quadratic
      <<" prefixB="<<cold.bytes<<" peakIntervals="<<cold.peak<<" peakCapacity="<<cold.capacity
      <<" powerPoints="<<cold.powers<<" constants="<<cold.constant<<" toe="<<cold.low
      <<" coalesced="<<cold.coalesced<<" drift="<<cold.drift<<endl;
  for(size_t i=0;i<motions.size();++i) {
    auto c=warm[i];L checksum=0;
    for(U p:pictures[i]) checksum=checksum*65537+p;
    cout<<label<<" query="<<motions[i].name<<" bsearch="<<c.checks<<" nonTail="<<c.partials
        <<" holds="<<c.hold<<" powerPoints="<<c.powers<<" constants="<<c.constant
        <<" toe="<<c.low<<" outputB="<<4*pictures[i].size()<<" checksum="<<checksum<<endl;
  }
}
static void polygon(Source& s,vector<Edge> v,U rgba,float alpha) {
  U d=s.odd.size();
  s.odd.push_back(false);s.snap.ink.push_back(paint(rgba,alpha,false));
  for(size_t i=0;i<v.size();++i) s.insert({v[i],v[(i+1)%v.size()]},d);
}
static void fixtures(const vector<Motion>& m) {
  {
    Cost test;
    double x=.125,y=nextafter(x,1.);
    assert(x!=y && x-1==y-1);
    Curve thin({},{ {x,x,{1,1,1}}, {y,y,{-1,-1,-1}} },test);
    assert(test.coalesced==1 && abs(thin.sample(0,test)[0])<1e-12);
  }
  Source s(128,1);s.snap.bg={};
  polygon(s,{{55*Q,-1},{73*Q,-1},{73*Q,Q+1},{55*Q,Q+1}},0xffeeeeee,1);
  work("square",s,{{"pulse",{{0,0,.25},{0,9,.375},{9,0,.375}}}},true);
  Source t(128,1);t.snap.bg={};
  polygon(t,{{0,0},{Q,Q},{7*Q,Q},{7*Q,0}},0xffffffff,1);
  for(int i=10;i<122;i+=2) {
    int x=i*Q;
    polygon(t,{{x+512,0},{x+1536,0},{x+1536,Q},{x+512,Q}},0xffffffff,1);
  }
  work("sliver",t,{{"one",{{0,1,1}}},{"reverse",{{.375,3.875,.5},{3.875,.375,.5}}}});
  Source b(256,1);b.snap.bg=paint(0xff10151a,1,false).c;
  for(int i=0;i<512;++i) {
    int x=512*i;
    polygon(b,{{x,0},{x+328,Q},{x+700,Q},{x+457,0}},
            (i&1)?0xffed3020:0xff1189ef,(i%3)?.75f:1.f);
  }
  work("dense",b,m);
}
} // namespace cam::rigid
#ifndef ENDPOINT_STUDY
int main(int argc,char** argv) {
  assert(argc==3);
  using namespace cam::rigid;
  vector<Motion> m{{"short",{{.375,8.875,1}}},{"long",{{.375,127.875,1}}},
                   {"turn",{{.375,17.875,.25},{17.875,-2.125,.625},{-2.125,-2.125,.125}}}};
  fixtures(m);
  for(int arg:{1,2}) {
    cam::Source s(1920,1080);s.prepare(List(argv[arg]),51);
    work(arg==1?"math":"flat",s,m);
  }
  rusage usage{};getrusage(RUSAGE_SELF,&usage);
  cout<<"peakKiB="<<usage.ru_maxrss<<endl;
}
#endif
