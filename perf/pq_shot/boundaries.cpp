// Work census of authored W-illus PDL only. No flattened paints, raster or interpolation.
#include "coverage.h"
#include <set>
using namespace model;
namespace {
struct Layer {
  U type,group;
  float alpha;
  U filter;
  float sigma,dx,dy;
  U rgba,path,rule;
  Matrix clip;
};
static_assert(sizeof(Layer)==64 && sizeof(Draw)==64);
struct Source {
  Header h;
  vector<uint8_t> verbs;
  vector<P> points;
  vector<Path> paths;
  vector<Stop> stops;
  vector<Ink> inks;
  vector<array<U,16>> nodes;
  vector<Group> groups;
  explicit Source(const char* path) {
    ifstream f(path,ios::binary);
    h=read<Header>(f,1)[0];
    assert(h.magic==0x314c4450 && h.ver==1 && h.frames==60 && h.w==1920 && h.h==1080);
    verbs=read<uint8_t>(f,(h.nv+3)&~3u);
    points=read<P>(f,h.np); paths=read<Path>(f,h.npath);
    stops=read<Stop>(f,h.ns); inks=read<Ink>(f,h.npaint);
    nodes=read<array<U,16>>(f,h.nn);
    groups=read<Group>(f,L(h.ng)*h.frames);
    assert(f.peek()==EOF);
    for(auto [m,a]:groups)
      assert(a==1 && m.a==m.d && m.a>=1 && !m.b && !m.c);
  }
  Matrix at(U f,U g) const { return groups.at(f*h.ng+g).m; }
};
struct Box {
  double x=1e30,y=1e30,r=-1e30,b=-1e30;
  bool empty() const {return x>=r || y>=b;}
  void add(Box q) { x=min(x,q.x); r=max(r,q.r); y=min(y,q.y); b=max(b,q.b); }
  Box project(Matrix m) const {
    // Group matrices are verified positive diagonal. Caller supplies nonempty box.
    return {x*m.a+m.e,y*m.d+m.f,r*m.a+m.e,b*m.d+m.f};
  }
  Box grow(double n) const {return {x-n,y-n,r+n,b+n};}
  Box move(double dx,double dy) const {return {x+dx,y+dy,r+dx,b+dy};}
  Box both(Box q) const {return {max(x,q.x),max(y,q.y),min(r,q.r),min(b,q.b)};}
  L area() const {return empty()?0:L(r-x)*L(b-y);}
};
constexpr Box canvas{0,0,1920,1080};
Box raster(Box q) {
  if(q.empty()) return {};
  return canvas.both({floor(q.x),floor(q.y),ceil(q.r),ceil(q.b)});
}
Box bounds(const Source& s,U path,Matrix m) {
  // Four transformed corners of the stored control box, verified against the points.
  auto p=s.paths.at(path);
  for(U i=0;i<p.count;++i) {
    auto [x,y]=s.points.at(i+p.p);
    assert(x>=p.box[0] && y>=p.box[1] && x<=p.box[2] && y<=p.box[3]);
  }
  Box b;
  for(double x:{p.box[0],p.box[2]}) for(double y:{p.box[1],p.box[3]}) {
    double u=m.a*x+m.c*y+m.e,v=m.b*x+m.d*y+m.f;
    assert(abs(x*m.a)+abs(y*m.c)+abs(m.e)<1e8 && abs(x*m.b)+abs(y*m.d)+abs(m.f)<1e8);
    b.add({u,v,u,v});
  }
  return b.grow(.01);
}

struct D { double x,y; };
D mid(D a,D b){return {(.5*a.x+.5*b.x),(.5*a.y+.5*b.y)};}
struct Ring {
  double outer=0,inner=1e9;
  int winding=0,leaves=0;
  void segment(D a,D b,D c,D d,int depth=6) {
    if(depth) {
      D ab=mid(a,b),bc=mid(b,c),cd=mid(c,d),p=mid(ab,bc),q=mid(bc,cd),m=mid(p,q);
      segment(a,ab,p,m,depth-1); segment(m,q,cd,d,depth-1);
      return;
    }
    ++leaves;
    // Bound the cubic by its control hull. Projection from first endpoint
    // also separates chord and curve from the origin, so winding agrees.
    double norm=sqrt(a.x*a.x+a.y*a.y);
    for(auto v:{a,b,c,d}) {
      inner=min(inner,(a.x*v.x+a.y*v.y)/norm-.001);
      outer=max(outer,sqrt(v.x*v.x+v.y*v.y)+.001);
    }
    assert(inner>0);
    double det=a.x*d.y-a.y*d.x;
    if(a.y<=0 && d.y>0 && det>0) ++winding;
    if(a.y>0 && d.y<=0 && det<0) --winding;
  }
};
Ring ring(const Source& s,U path,Matrix m,D origin) {
  assert(m.a==1 && m.d==1 && !m.b && !m.c && !m.e && !m.f);
  Path p=s.paths.at(path);
  assert(p.n==6 && p.count==13 && s.verbs[p.v]==0 && s.verbs[p.v+5]==4);
  auto get=[&](U i) {
    P v=s.points.at(p.p+i);
    assert(v.x>=16 && v.x<2048 && v.y>=16 && v.y<2048);
    return D{v.x-origin.x,v.y-origin.y};
  };
  assert(get(0).x==get(12).x && get(0).y==get(12).y);
  Ring r;
  for(U i=0;i<4;++i) {
    assert(s.verbs[p.v+i+1]==3);
    r.segment(get(3*i),get(3*i+1),get(3*i+2),get(3*i+3));
  }
  assert(abs(r.winding)==1); return r;
}
bool far(Box b,D c,double radius) {
  double u=clamp(c.x,b.x,b.r)-c.x,v=clamp(c.y,b.y,b.b)-c.y;
  return u*u+v*v>radius*radius;
}

struct Sum {
  L n=0,points=0,grad=0;
  void add(U count,bool g) { ++n; points+=count; grad+=g; }
  void print(const char* name) const { cout<<" "<<name<<"="<<n<<"/"<<points<<"/"<<grad; }
};
struct Item { Draw d; Box b; };
struct Block {
  Layer layer{};
  U parent=0,first=0,end=0,children=0;
  Box clip;
  vector<U> direct;
};
struct ClipCounts {
  Sum all,axis,radial,fullView,masked,kept;
  L changed=0,partial=0,boxSites=0,clipSites=0;
};
void clipped(const Source& s,const Block& block,const Block& parent,const vector<Item>& items) {
  Layer l=block.layer;
  assert(!l.filter && l.alpha==1 && !block.children && block.end-block.first==block.direct.size());
  assert(parent.layer.filter==2 && parent.layer.group==l.group);
  bool globe=l.group==4;
  D c=globe?D{430,345}:D{1560,520};
  Ring r=ring(s,l.path,l.clip,c);
  cout<<"clip g="<<l.group<<" draws=["<<block.first<<","<<block.end<<") radius="<<r.inner<<"/"<<r.outer
      <<" parentDirect="<<parent.direct.size()<<" parentChildren="<<parent.children;
  ClipCounts a;
  for(auto i:block.direct) {
    auto [d,b]=items.at(i);
    U n=s.paths[d.path].count;
    bool grad=s.inks[d.paint].kind;
    a.all.add(n,grad);
    bool axis=b.both(block.clip.grow(1)).empty();
    bool radial=far(b,c,r.outer+1.415);
    if(axis) a.axis.add(n,grad);
    bool discard=axis||radial;
    if(discard) a.radial.add(n,grad);
    U seen=0;
    for(U f=0;f<s.h.frames;++f) {
      Matrix m=s.at(f,l.group);
      Box whole=raster(b.project(m)),clip=raster(block.clip.project(m)),cut=whole.both(clip);
      if(!whole.empty()) a.fullView.add(n,grad);
      if(!cut.empty()) a.masked.add(n,grad);
      a.boxSites+=whole.area(); a.clipSites+=cut.area();
      // Same radial bound in device space applied to fresh boxes at this pose.
      D center{m.a*c.x+m.e,m.d*c.y+m.f};
      bool keep=!cut.empty() && !far(b.project(m),center,m.a*r.outer+1.415);
      if(keep) { assert(!discard); a.kept.add(n,grad); ++seen; }
      else if(!discard) ++a.changed;
    }
    a.partial+=seen>0 && seen<s.h.frames;
  }
  a.all.print("all"); a.axis.print("rejectBox"); a.radial.print("rejectUnion");
  a.fullView.print("view"); a.masked.print("clipBox"); a.kept.print("clipDisk");
  cout<<" furtherFreshRejects="<<a.changed<<" partial="<<a.partial<<" boxSites="<<a.boxSites
      <<" clipSites="<<a.clipSites<<'\n';
  if(globe) {
    // Can the shadow's source alpha be determined before any map colours?
    Draw first=items[block.first].d;
    Ring base=ring(s,first.path,first.local,c);
    Ink ink=s.inks[first.paint];
    assert(!parent.direct.size() && parent.children==1 && parent.layer.path==~0u);
    assert(first.alpha==1 && ink.kind==2 && ink.n>0 && ink.spread==0);
    // The pad gradient has radius gr, independent of its gr+2 backing geometry.
    assert(ink.misc[0]==c.x && ink.misc[1]==c.y && ink.misc[2]==265 && ink.misc[5]==0);
    assert(ink.misc[6]==1 && ink.misc[9]==1 && !ink.misc[7] && !ink.misc[8] && !ink.misc[10] && !ink.misc[11]);
    assert(hypot(ink.misc[3]-c.x,ink.misc[4]-c.y)<ink.misc[2]);
    for(U i=0;i<ink.n;++i) assert((s.stops.at(ink.s+i).rgba>>24)==255);
    cout<<"globe backing radius="<<base.inner<<"/"<<base.outer<<" opaqueStops="<<ink.n
        <<" minMargin="<<base.inner-r.outer<<" leaves="<<r.leaves+base.leaves<<'\n';
    assert(base.inner>r.outer+1.415);
  }
}

struct Work {
  L poses=0,input=0,horiz=0,vert=0,out=0,taps=0,peak=0;
  void charge(Box box,Layer l) {
    ++poses;
    if(box.empty()) return;
    input+=box.area();
    int k=int(ceil(3*l.sigma));
    Box a=canvas.both({box.x-k,box.y,box.r+k,box.b}),b=canvas.both(box.grow(k));
    horiz+=a.area(); vert+=b.area();
    taps+=(a.area()+b.area())*(2*k+1)*(l.filter==1?4:1);
    if(l.filter==2) {
      // Pinned shadow offsets are integral in 1080p, after the blur.
      assert(trunc(l.dx)==l.dx && trunc(l.dy)==l.dy);
      Box shadow=canvas.both(b.move(l.dx,l.dy));
      b=box;
      if(!shadow.empty()) b.add(shadow);
    }
    out+=b.area(); peak=max(peak,b.area());
  }
  void print(const char* label) const {
    cout<<label<<" poses "<<poses<<" input "<<input<<" H "<<horiz<<" V "<<vert
        <<" tapChannels "<<taps<<" output "<<out<<" peakOutput "<<peak<<'\n';
  }
};

void census(const Source& s) {
  vector<Block> blocks(1);
  vector<Item> items;
  U active=0,checks=0;
  set<U> rootGroups;
  for(auto node:s.nodes) {
    if(node[0]==1) {
      Block t;
      Layer l=bit_cast<Layer>(node);
      t.layer=l; t.parent=active; t.first=items.size();
      assert(l.alpha==1);
      if(active) {
        assert(l.group==blocks[active].layer.group);
        ++checks;
      }
      if(l.path!=~0u) t.clip=bounds(s,l.path,l.clip);
      ++blocks[active].children;
      active=blocks.size();
      blocks.push_back(t);
    } else if(node[0]==2) {
      assert(active);
      blocks[active].end=items.size(); active=blocks[active].parent;
    } else {
      assert(!node[0]);
      auto d=bit_cast<Draw>(node);
      if(active) {
        assert(blocks[active].layer.group==d.group);
        ++checks;
      }
      blocks[active].direct.push_back(items.size());
      items.push_back({d,bounds(s,d.path,d.local)});
    }
  }
  assert(!active);
  vector<Box> input(blocks.size());
  U clips=0,blurs=0,shadows=0,shifted=0,zoomed=0,compound=0;
  L baseline=0,joins=0,clipChecks=0;
  Sum direct,masked,blurred,shadowed;
  Work gaussian,shadow,glow,globe,aquarium;
  for(U i=blocks.size();i-->0;) {
    auto& t=blocks[i]; Layer l=t.layer;
    for(auto j:t.direct) {
      auto [d,b]=items.at(j);
      (i==0?direct:l.filter==1?blurred:l.filter==2?shadowed:masked)
        .add(s.paths[d.path].count,s.inks[d.paint].kind!=0);
    }
    if(!i) break;
    if(l.path!=~0u) {
      ++clips; assert(t.parent && !l.filter);
      clipped(s,t,blocks[t.parent],items);
    } else {
      assert(!t.parent && (l.filter==1 || l.filter==2));
      if(!rootGroups.insert(l.group).second) ++compound;
      blurs+=l.filter==1; shadows+=l.filter==2;
      shifted+=l.dx!=0 || l.dy!=0;
    }
  }
  // Count one bounded dense rectangular implementation. Consume child post-clip
  // rectangles, not a union across isolation or sibling filter boundaries.
  for(U f=0;f<s.h.frames;++f) {
    fill(input.begin(),input.end(),Box{});
    for(U i=blocks.size();--i>0;) {
      auto& t=blocks[i]; Layer l=t.layer;
      Matrix m=s.at(f,l.group);
      for(U j:t.direct) {
        Box b=raster(items[j].b.project(m)); ++joins;
        if(!b.empty()) input[i].add(b);
      }
      if(t.parent) {
        Box b=input[i].both(raster(t.clip.project(m))); ++clipChecks;
        if(!b.empty()) input[t.parent].add(b);
        continue;
      }
      if(f && m.a!=s.at(f-1,l.group).a) ++zoomed;
      int k=int(ceil(3*l.sigma));
      baseline+=L(1920)*1080*2*(2*k+1)*(l.filter==1?4:1);
      (l.filter==1?gaussian:shadow).charge(input[i],l);
      if(l.group==4) {
        if(l.filter==1) glow.charge(input[i],l);
        else globe.charge(input[i],l);
      } else if(t.children) aquarium.charge(input[i],l);
    }
  }
  cout<<"layers="<<blocks.size()-1<<" outside="<<blocks[0].children<<" filteredGroups="<<rootGroups.size()
      <<" extraBoundaries="<<compound<<" blur="<<blurs<<" shadow="<<shadows<<" shifted="<<shifted
      <<" clips="<<clips<<" sameGroupChecks="<<checks<<" zoomedFilterPairs="<<zoomed<<'\n';
  direct.print("root"); masked.print("clip"); blurred.print("blur"); shadowed.print("shadow"); cout<<'\n';
  cout<<"boxProjects="<<joins<<" clipProjects="<<clipChecks<<" canvasTapChannels="<<baseline<<'\n';
  gaussian.print("blur"); shadow.print("shadow"); glow.print("atmosphere");
  globe.print("globeShadow"); aquarium.print("aquariumShadow");
  assert(zoomed==(blurs+shadows)*(s.h.frames-1));
  assert(direct.n+masked.n+blurred.n+shadowed.n==items.size());
}
void controls() {
  // Disjoint continuous shapes in the same pixel must not trigger culling.
  Box b{3.1,3,3.25,4},c{3.75,3,3.875,4};
  assert(b.both(c).empty() && !b.both(c.grow(1)).empty() && raster(b).both(raster(c)).area()==1);
  assert(far(b,{10,10},1.415) && !far(b,{3.75,3},1.415));
  // Clipping a shadow's source does not clip its output to the same rectangle.
  Work w; Layer l{}; l.filter=2; l.sigma=1; l.dx=2;
  w.charge({10,10,12,12},l);
  assert(w.input==4 && w.horiz==16 && w.vert==64 && w.out==64 && w.taps==560);
  w={}; l.dx=10; w.charge({0,0,2,2},l);
  assert(w.horiz==10 && w.vert==25 && w.out==75);
  // Integer pixel centres: a source at x=0 blurred to radius 3 stays
  // zero at 4 after recomputation. Bilinear transport of the old blur
  // under zoom samples a strictly positive neighbour instead.
  double zoom=1.0035,weight=4-4/zoom;
  double z=0; for(int j=-3;j<=3;++j) z+=exp(-j*j*.5);
  assert(weight>0 && weight<1);
  cout<<"controls ok freshAt4=0 warpAt4="<<weight*exp(-4.5)/z<<'\n';
}
}
int main(int argc,char** argv) {
  assert(argc==3);
  cout<<unitbuf;
  controls(); census(Source(argv[2]));
}
