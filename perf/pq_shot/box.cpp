// Single-view spatial box integral of the already composited plate.
// With no time averaging, this deliberately stays in encoded colour.
#define BOX_STUDY
#include "affine.cpp"
namespace cam {
using Values=array<double,3>;
template<class T> struct Side {T x0,y0,x1,y1;Vec jump;};
struct BoxWork {
  L active=0,bins=0,rowVisits=0,columns=0,writes=0,peak=0,bytes=0,slotB=0,contact=0,sideOnly=0;
  void show(const char* tag) const {
    cout<<tag<<" arcs="<<active<<" bins="<<bins<<" rows="<<rowVisits
        <<" columns="<<columns<<" writes="<<writes<<" peak="<<peak
        <<" binsB="<<bytes<<" slotsB="<<slotB<<" contact="<<contact<<" sideOnly="<<sideOnly<<endl;
  }
};
// Integral over a linear x traversal of clamp(right-x,0,1). Avoid
// subtracting two large antiderivatives for short near-vertical pieces.
static double covered(double a,double b,int right) {
  if(b<=right-1) return 1;
  if(a>=right) return 0;
  if(a>=right-1 && b<=right) return right-.5*(a+b);
  double l=max(a,double(right-1)),r=min(b,double(right));
  return (max(0.,right-1-a)+(r-l)*(right-.5*(l+r)))/(b-a);
}
template<class T> static Side<T> project(const Planar& p,const Arc& arc,Affine m,int axis,bool onlyY=false) {
  Line src=p.lines[arc.id],dst=m.map(src);
  if(axis) {swap(dst.a.x,dst.a.y);swap(dst.b.x,dst.b.y);}
  auto xy=[&](int token) {
    Coord z=p.get(token);
    bool flat=src.a.y==src.b.y;
    int start=flat?src.a.x:src.a.y;
    int length=flat?src.b.x-src.a.x:src.b.y-src.a.y;
    Exact t=Exact(z.whole-start)*z.d+z.n;
    Exact den=Exact(length)*z.d;
    auto resolve=[&](int a,int b) {
      return T(Exact(a)*den+t*(b-a))/T(den*m.den*Q);
    };
    return pair(onlyY?T(0):resolve(dst.a.x,dst.b.x),resolve(dst.a.y,dst.b.y));
  };
  auto [x0,y0]=xy(arc.lo);auto [x1,y1]=xy(arc.hi);
  int sign=m.sign()*(axis?-1:1);
  if(y1<y0) {swap(y0,y1);swap(x0,x1);sign=-sign;}
  Vec jump=arc.delta;
  for(int& k:jump) k*=sign;
  return {x0,y0,x1,y1,jump};
}
template<bool transpose,class T,bool compact=false,class Sink>
static BoxWork sweepBox(const Planar& p,Affine m,int width,int height,vector<uint8_t>& hit,Sink sink) {
  int w=transpose?height:width,h=transpose?width:height;
  BoxWork c;
  vector<vector<Side<T>>> starts(compact?0:h);
  vector<U> head(compact?h:0,UINT32_MAX),next(compact?p.arcs.size():0);
  // A reverse pass prepends indices in original order, so each row
  // sees exactly the same floating accumulation sequence.
  for(U k=0;k<p.arcs.size();++k) {
    U i=compact?U(p.arcs.size()-1-k):k;
    auto& arc=p.arcs[i];
    auto v=project<T>(p,arc,m,transpose,compact);
    if(v.y1==v.y0) {
      // Diagnostic guard only. A horizontal edge changes no row
      // derivative directly but can separate two colours in a pixel.
      if constexpr(!transpose) if(v.y0>0 && v.y0<h && v.y0!=floor(v.y0)) {
        if constexpr(compact) v=project<T>(p,arc,m,transpose);
        for(int x=max(0,int(floor(min(v.x0,v.x1))));x<w && x<max(v.x0,v.x1);++x)
          hit[int(v.y0)*w+x]|=2;
      }
      continue;
    }
    ++c.active;
    if(v.y0>=h || v.y1<=0) continue;
    int index=max(0,int(floor(v.y0)));
    if constexpr(compact) {next[i]=head[index];head[index]=i;}
    else starts[index].push_back(v);
    ++c.bins;
  }
  c.bytes=(head.capacity()+next.capacity())*sizeof(U);
  for(auto& bucket:starts) c.bytes+=bucket.capacity()*sizeof(Side<T>);
  vector<Side<T>> live;
  vector<array<T,3>> diff(w+1);
  for(int y=0;y<h;++y) {
    fill(diff.begin(),diff.end(),array<T,3>{});
    if constexpr(compact) {
      for(U i=head[y];i!=UINT32_MAX;i=next[i]) live.push_back(project<T>(p,p.arcs[i],m,transpose));
    } else live.insert(live.end(),starts[y].begin(),starts[y].end());
    c.peak=max<L>(c.peak,live.size());
    size_t keep=0;
    for(auto v:live) {
      ++c.rowVisits;
      if(v.y1>y+1 && y+1<h) live[keep++]=v;
      T lo=max(v.y0,T(y)),hi=min(v.y1,T(y+1));
      assert(hi>lo);
      auto at=[&](T t) {
        if(t==v.y0) return v.x0;
        if(t==v.y1) return v.x1;
        return v.x0+(v.x1-v.x0)*((t-v.y0)/(v.y1-v.y0));
      };
      T a=at(lo),b=at(hi),len=hi-lo;
      if(b<a) swap(a,b);
      auto add=[&](int x,T value) {
        if(value==0 || x>=w) return;
        ++c.writes;
        for(int j=0;j<3;++j) diff[x][j]+=value*v.jump[j];
      };
      if(b<=0) {add(0,len);continue;}
      if(a>=w) continue;
      int first=max(0,int(floor(a))),last=min(w-1,int(floor(b)));
      if constexpr(!transpose) {
        T prev=0;
        for(int x=first;x<=last;++x) {
          ++c.columns;
          if(b>x && a<x+1) hit[y*w+x]|=1;
          T val=len*covered(a,b,x+1);
          add(x,val-prev);prev=val;
        }
        add(last+1,len-prev);
      } else {
        // Different computation: each differential crossing distributes
        // its step between adjacent prefix entries. Split at every cell
        // boundary and integrate the two linear weights by their midpoint.
        if(a==b) {
          T f=a-first;
          add(first,len*(1-f));add(first+1,len*f);++c.columns;
          continue;
        }
        T slope=len/(b-a);
        if(a<0) add(0,-a*slope);
        for(int x=first;x<=last;++x) {
          ++c.columns;
          T l=max(a,T(x)),r=min(b,T(x+1));
          if(l>=r) continue;
          T mass=(r-l)*slope,f=((l-x)+(r-x))/2;
          add(x,mass*(1-f));add(x+1,mass*f);
        }
      }
    }
    live.resize(keep);
    array<T,3> sum{};
    for(int j=0;j<3;++j) sum[j]=p.bg[j];
    for(int x=0;x<w;++x) {
      for(int j=0;j<3;++j) sum[j]+=diff[x][j];
      int i=transpose?x*width+y:y*width+x;
      c.contact+=hit[i]!=0;
      c.sideOnly+=hit[i]==2;
      sink(i,sum);
    }
  }
  assert(live.empty());
  c.slotB=live.capacity()*sizeof(Side<T>)+diff.size()*sizeof(diff[0]);
  return c;
}
template<class T> static U encode(const array<T,3>& a) {
  U word=0xff000000;
  for(int j=0;j<3;++j) word|=U(floor(clamp(a[j]*255/one,T(0),T(255))+T(.5)))<<(8*j);
  return word;
}
#ifndef RIGID_STUDY
static void boxTest(const Source& s,const Planar& p,const Directions& atlas,Affine m,bool thin) {
  int n=s.w*s.h;
  vector<uint8_t> same(n),hit(n);
  auto point=query(s,p,atlas,m,false,&same);
  vector<Values> check(n);
  Pixels dest(n);
  auto primary=sweepBox<false,double>(p,m,s.w,s.h,hit,[&](int i,Values v){
    check[i]=v;dest[i]=encode(v);
  });
  vector<uint8_t> support(n);
  auto linked=sweepBox<false,double,true>(p,m,s.w,s.h,support,[&](int i,Values v){
    for(int j=0;j<3;++j) assert(bit_cast<L>(v[j])==bit_cast<L>(check[i][j]));
    assert(encode(v)==dest[i]);
  });
  assert(support==hit);
  Diff vsPoint,unanimous,orthogonal,outside,onlySide;
  double worst=0,bound=0;L equalLanes=0,tie=0,unanimousEdge=0;
  auto control=sweepBox<true,long double>(p,m,s.w,s.h,hit,[&](int i,auto v){
    U word=encode(v);
    bool half=true;
    for(int j=0;j<3;++j) {
      worst=max(worst,double(abs(check[i][j]-v[j])*255/one));
      bound=max(bound,double(max(-v[j],v[j]-one)*255/one));
      long double u=v[j]*255/one;
      if(((word^dest[i])>>(8*j))&255) half&=abs(u-floor(u)-.5L)<1e-6;
    }
    tie+=(word!=dest[i] && half);
    orthogonal.add(dest[i],word);
    vsPoint.add(dest[i],point[i]);
    if(same[i]) {++equalLanes;unanimousEdge+=hit[i]!=0;unanimous.add(dest[i],point[i]);}
    if(!hit[i]) outside.add(dest[i],point[i]);
    if(hit[i]==2) onlySide.add(dest[i],point[i]);
    if(thin) {
      // Horizontal white strip spans the viewport, between y=129,143,
      // missing lane 8 at 128 and lane 9 at 152.
      assert(abs(v[0]-(i<s.w?14.L*one/Q:0.L))<1e-6);
      assert(same[i] && point[i]==0xff000000u);
      assert(dest[i]==(i<s.w?0xff030303u:0xff000000u));
    }
  });
  assert(unanimousEdge<=primary.contact);
  if(thin) assert(unanimousEdge==L(s.w) && onlySide.changed==L(s.w));
  primary.show("box");linked.show("linked");control.show("transposed");
  cout<<"checked="<<n<<" worstCodes="<<worst<<" outsideCodes="<<bound<<" nearHalf="<<tie
      <<" same="<<equalLanes<<" sameEdge="<<unanimousEdge;
  orthogonal.show("axis");vsPoint.show("pointError");unanimous.show("unanimous");outside.show("noEdge");
  onlySide.show("onlySide");
  cout<<" outputB="<<dest.size()*4<<endl;
  assert(worst<1e-5 && bound<1e-5 && orthogonal.peak<=1);
}
static void boxes(const Source& s,const char* label,bool thin=false) {
  cout<<"study="<<label<<endl;
  auto mesh=[&](){Atlas a(s,1);return Planar(a);}();
  Directions atlas;
  boxTest(s,mesh,atlas,{1,0,0,1,1,s.w,s.h,"base"},thin);
  if(!thin) boxTest(s,mesh,atlas,{-4,3,3,4,5,s.w,s.h,"mirror"},false);
}
} // namespace cam
int main(int argc,char** argv) {
  assert(argc==3);
  cam::Source t(8,2);t.snap.bg={};
  t.odd={false};t.snap.ink={paint(0xffffffff,1,false)};
  Edge p[]={{-10,129},{9000,129},{9000,143},{-10,143},{-10,129}};
  for(int i=0;i<4;++i) t.insert({p[i],p[i+1]},0);
  cam::boxes(t,"thin",true);
  for(int arg:{1,2}) {
    cam::Source s(1920,1080);s.prepare(List(argv[arg]),51);
    cam::boxes(s,arg==1?"math":"flat");
  }
  rusage usage{};getrusage(RUSAGE_SELF,&usage);
  cout<<"peakKiB="<<usage.ru_maxrss<<endl;
}
#else
} // namespace cam
#endif
