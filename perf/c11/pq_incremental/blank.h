constexpr U W=1920,H=1080,P=W*H,T=P/64,Cols=W/4,Rows=H/4;
constexpr U none=~0u;
enum class Source { Absent, Strips, External, Missing };
enum class Route { Zero, Compact, Dense, Refuse };
Route route(Source input,bool empty) {
  if(input==Source::Missing) return Route::Refuse;
  if(input==Source::External) return Route::Dense;
  if(input==Source::Absent) return Route::Zero;
  return empty?Route::Zero:Route::Compact;
}
struct Rank { U mask=0,base=0; };
static_assert(sizeof(Rank)==8 && sizeof(Record)==16);
U lookup(const Rank& d,U i) {
  U bit=1u<<i;
  return d.mask&bit?d.base+std::popcount(d.mask&(bit-1)):none;
}
void controls() {
  check(route(Source::Missing,true)==Route::Refuse &&
        route(Source::External,true)==Route::Dense,"unsupported treated as blank");
  check(route(Source::Absent,false)==Route::Zero && route(Source::Strips,true)==Route::Zero &&
        route(Source::Strips,false)==Route::Compact,"source contract");
  Rank d{0x80000005u,19};
  check(lookup(d,0)==19 && lookup(d,1)==none && lookup(d,2)==20 && lookup(d,31)==21,"rank");
  check(from_half(to_half(.5f))==.5f,"round trip");
}
#include "pq-fragments.inc"
struct Raster {
  const StripBuffer& fb;
  N tests=0;
  int sb[4];
  explicit Raster(const StripBuffer& b):fb(b) {
    for(int k=0;k<4;++k) sb[k]=int((b.sample_bits>>(8*k))&255);
  }
  Record operator()(U x,U y) {
    auto h=&fb.tiles[4*(y/4*(W/64)+x/64)];
    U first=h[0],count=h[1],dbase=h[2],complex4=h[3];
    if(!count) return {};
    int lx=x%64,ly=y%4;
    tests+=count;
    Pixel s;
#include "pq-lane.inc"
    Record r;
    for(int k=0;k<4;++k) {
      r[k]=to_half(acc[k]);
      r[4+k]=to_half(1-s.t[k]);
    }
    return r;
  }
};
struct Support {
  std::vector<uint16_t> bits;
  N bounds=0,active=0;
  explicit Support(const StripBuffer& b) {
    check(b.width==int(W) && b.height==int(H) && b.wide_w==64,"fixed grid");
    bits.resize(b.tiles.size()/4);
    for(size_t t=0;t<bits.size();++t) {
      auto h=&b.tiles[4*t];
      for(U j=0;j<h[1] && bits[t]!=65535;++j) {
        ++bounds;
        bits[t]|=span(b.commands[2*(h[0]+j)]);
      }
      active+=std::popcount(bits[t]);
      check(bool(h[1])==bool(bits[t]),"wide support");
    }
  }
  bool cell(U x,U y) const { return (bits[y*(W/64)+x/16]>>(x%16))&1; }
  bool tile(U t,U w) const {
    if(w==64) return bits[t]!=0; // just the nonempty header in the coarse route
    if(w==4) return cell(t%Cols,t/Cols);
    U x=t%(W/8),row=t/(W/8)*2;
    auto i=row*(W/64)+x/8;
    return (bits[i]|bits[i+W/64])&(3u<<(2*(x%8)));
  }
};
struct Run { uint16_t x,end; U base; };
static_assert(sizeof(Run)==8);
struct Access { N words=0,ranks=0; };
enum class Form { Box, Hull, Runs, Ranked };
struct Layout {
  Form form;
  U w,h;
  std::vector<Rank> index;
  std::vector<Run> spans;
  std::vector<U> heads;
  std::array<uint16_t,4> box{};
  std::vector<Record> data;
  N directory=0,walk=0;
  Layout(Form f,U width,const Support& s,Raster& raster):form(f),w(width),h(w==8?8:4) {
    auto append=[&](U x,U y,U dx,U dy) {
      for(U j=0;j<dy;++j) for(U i=0;i<dx;++i) data.push_back(raster(x+i,y+j));
    };
    if(!s.active) return;
    if(f==Form::Ranked) {
      U n=P/(w*h);
      index.resize((n+31)/32);
      for(U t=0;t<n;++t) {
        ++walk;
        auto& d=index[t/32];
        if(!(t%32)) d.base=U(data.size()/(w*h));
        if(!s.tile(t,w)) continue;
        d.mask|=1u<<(t%32);
        append((t%(W/w))*w,(t/(W/w))*h,w,h);
      }
      directory=8*index.size();
      return;
    }
    U left=W,right=0,top=H,bottom=0;
    for(U y=0;y<Rows;++y) {
      if(f==Form::Runs) heads.push_back(U(spans.size()));
      U lo=W,hi=0,begin=0;
      bool inside=false;
      auto put=[&](U l,U r) {
        spans.push_back({uint16_t(l),uint16_t(r),U(data.size())});
        append(l,y*4,r-l,4);
      };
      for(U x=0;x<=Cols;++x) {
        walk+=x<Cols;
        bool on=x<Cols && s.cell(x,y);
        if(on) {
          lo=std::min(lo,x*4);
          hi=x*4+4;
          if(!inside) begin=x*4;
        } else if(inside && f==Form::Runs) put(begin,x*4);
        inside=on;
      }
      if(f==Form::Hull) put(hi?lo:0,hi);
      if(hi) {
        top=std::min(top,y*4); bottom=y*4+4;
        left=std::min(left,lo); right=std::max(right,hi);
      }
    }
    if(f==Form::Box) {
      box={uint16_t(left),uint16_t(right),uint16_t(top),uint16_t(bottom)};
      append(left,top,right-left,bottom-top);
      directory=8;
    } else {
      if(f==Form::Runs) heads.push_back(U(spans.size()));
      directory=4*heads.size()+8*spans.size();
    }
  }
  U address(U x,U y,Access& c) const {
    if(data.empty()) return none;
    if(form==Form::Box) {
      auto [l,r,t,b]=box;
      c.words+=2;
      if(x<l || x>=r || y<t || y>=b) return none;
      return (y-t)*(r-l)+x-l;
    }
    if(form==Form::Ranked) {
      U i=(y/h)*(W/w)+x/w;
      c.words+=2;
      U rank=lookup(index[i/32],i%32);
      if(rank==none) return none;
      ++c.ranks;
      return rank*w*h+(y%h)*w+x%w;
    }
    U lo=y/4,hi=lo+1;
    if(form==Form::Runs) {
      c.words+=2;
      hi=heads[lo+1];
      lo=heads[lo];
    }
    while(lo<hi) {
      U mid=(lo+hi)/2;
      auto& r=spans[mid];
      ++c.words;
      if(x<r.x) hi=mid;
      else if(x>=r.end) lo=mid+1;
      else {
        ++c.words;
        return r.base+(y%4)*(r.end-r.x)+x-r.x;
      }
    }
    return none;
  }
  void report(const char* name,const char* tag,const std::vector<Record>& ref,N tests) const {
    Access c;
    N read=0,nonzero=0;
    for(U i=0;i<P;++i) {
      auto a=address(i%W,i/W,c);
      read+=a!=none;
      auto r=a==none?Record{}:data.at(a);
      nonzero+=r!=Record{};
      check(r==ref[i],"dense mismatch");
    }
    check(read==data.size(),"orphaned data");
    std::cout<<name<<'\t'<<tag;
    N capacity=16*data.capacity()+8*index.capacity()+8*spans.capacity()+4*heads.capacity()+sizeof(box);
    for(N n:{nonzero,read,directory,16*read+directory,walk,tests,c.words,c.ranks,capacity}) std::cout<<'\t'<<n;
    std::cout<<std::endl;
  }
};
// Private owner between completed uses only. Slabs don't move on
// insert. The first half of a retired block holds the free-list link.
struct Pool {
  using Tile=std::array<Record,64>;
  using Page=std::array<Tile,16>;
  static constexpr uint16_t blank=65535;
  static_assert(T<blank);
  std::vector<std::unique_ptr<Page>> pages;
  std::vector<uint16_t> where=std::vector<uint16_t>(T,blank);
  uint16_t free=blank,next=0;
  Tile& get(U slot) { return (*pages.at(slot/16))[slot%16]; }
  uint16_t take() {
    if(free==blank) {
      if(next%16==0) pages.emplace_back(new Page);
      return next++;
    }
    auto out=free;
    free=get(out)[0][0];
    return out;
  }
  void release(uint16_t id) {
    get(id)[0][0]=free;
    free=id;
  }
  N update(const char* name,const Support& support,const StripBuffer* prior,
           const StripBuffer& b,const std::vector<Record>& ref) {
    Scan p;
    Map dirty(T/8);
    if(prior) p.compare(*prior,b,dirty);
    N kept=0,shift=0,old=0,now=0,added=0,gone=0,changed=0;
    // Compare stable slots to positions in two independently packed
    // 8x8 rank lists. Retire before allocating to avoid false peaks.
    for(U t=0;t<T;++t) {
      bool was=where[t]!=blank,on=support.tile(t,8);
      if(was && !on) {
        release(where[t]);
        where[t]=blank;
        ++gone;
      }
      if(was && on && !(dirty[t/8]&(1u<<(t%8)))) {
        ++kept;
        shift+=old!=now;
      }
      old+=was; now+=on;
    }
    Raster raster(b);
    for(U t=0;t<T;++t) if(support.tile(t,8)) {
      if(where[t]==blank) { where[t]=take(); ++added; }
      else if(dirty[t/8]&(1u<<(t%8))) ++changed;
      else continue;
      auto& tile=get(where[t]);
      for(U k=0;k<64;++k)
        tile[k]=raster((t%(W/8))*8+k%8,(t/(W/8))*8+k/8);
    }
    check(added+kept+changed==now && gone+kept+changed==old,"reuse partition");
    for(U i=0;i<P;++i) {
      U x=i%W,y=i/W;
      U id=where[(y/8)*(W/8)+x/8];
      auto value=id==blank?Record{}:get(id)[(y%8)*8+x%8];
      check(value==ref[i],"stale pool value");
    }
    N reads=2*p.pattern+4*p.headers+p.first+p.second+p.pops+p.offsets+2*(p.paint+p.data);
    N bytes=2*T+pages.size()*(sizeof(Page)+sizeof(Page*));
    N priorBytes=prior?4*(prior->tiles.size()+prior->commands.size()+prior->data.size()+1)
                       +prior->paints.size()*sizeof(Paint)+prior->positions.size()*sizeof(SamplePosition):0;
    std::cout<<name<<"\tedit";
    for(N n:{now,added,gone,changed,kept,shift,N(next),bytes,raster.tests,reads,p.refs,p.pops,priorBytes})
      std::cout<<'\t'<<n;
    std::cout<<std::endl;
    return shift;
  }
};
struct Study {
  ThreadPool pool{1};
  StripBuilder builder{pool};
  Pool cache;
  StripBuffer prior;
  N frame(const char* name,const DisplayList& l,bool update=true) {
    StripBuffer b;
    builder.build(l,{},b);
    Support s(b);
    bool any=route(Source::Strips,b.commands.empty())==Route::Compact;
    check(any==bool(s.active),"empty mismatch");
    Overlay o;
    resolve(b,pool,o);
    std::vector<Record> ref(P);
    N picks=0,zeroPick=0;
    for(U i=0;i<P;++i) {
      for(int k=0;k<4;++k) {
        ref[i][k]=to_half(o.rgba[4*i+k]);
        ref[i][k+4]=to_half(o.alpha_at[4*i+k]);
      }
      if(o.entity[i]) {
        ++picks;
        zeroPick+=ref[i]==Record{};
      }
    }
    std::cout<<name<<"\tsource";
    for(N n:{b.stats.segments,b.stats.commands,s.bounds,s.active,picks,zeroPick,o.overflows}) std::cout<<'\t'<<n;
    std::cout<<std::endl;
    auto test=[&](const char* tag,Form form,U w) {
      Raster raster(b);
      Layout layout(form,w,s,raster);
      layout.report(name,tag,ref,raster.tests);
      if(form==Form::Runs || w==4) check(layout.data.size()==16*s.active,"cell count");
    };
    test("box",Form::Box,0);
    test("hull",Form::Hull,0);
    test("runs",Form::Runs,0);
    test("wide",Form::Ranked,64);
    test("eight",Form::Ranked,8);
    test("four",Form::Ranked,4);
    if(!update) return 0;
    auto shifted=cache.update(name,s,prior.tiles.empty()?nullptr:&prior,b,ref);
    prior=std::move(b);
    return shifted;
  }
};
void suite(const char* math,const char* flat) {
  using namespace palladion::perf;
  {
    auto f=pdl::read(math);
    check(f.frame_count==120,"math");
    Study a;
    auto l=pdl::frame(f,0,1);
    a.frame("math0",l);
    for(auto& d:l.draws) ++d.entity;
    a.frame("labels",l);
    l=pdl::frame(f,1,1);
    a.frame("math1",l);
    for(auto& d:l.draws) for(auto& v:d.color) v*=.5f;
    a.frame("paint",l);
    a.frame("math60",pdl::frame(f,60,1),false);
    a.frame("math119",pdl::frame(f,119,1),false);
  }
  {
    auto f=pdl::read(flat);
    check(f.frame_count==60,"illustration");
    Study a;
    a.frame("flat0",pdl::frame(f,0,1),false);
  }
  {
    palladion::curve::Path dot;
    dot.move_to({.25f,.25f}).line_to({3.75f,.25f}).line_to({3.75f,3.75f}).line_to({.25f,3.75f}).close();
    Study a;
    DisplayList l{int(W),int(H),{}};
    auto add=[&](int x,int y,float alpha=1.f) {
      l.draws.push_back({&dot,palladion::curve::Affine::translate(x,y),
                         {alpha,0,0,alpha},FillRule::NonZero,1});
    };
    for(int y=32;y<1040;y+=64) for(int x=32;x<1900;x+=64) add(x,y);
    N count=l.draws.size();
    a.frame("islands",l);
    add(0,0);
    check(a.frame("insert",l)==count,"first rank insertion");
    l.draws.back().transform=palladion::curve::Affine::translate(1912,1072);
    check(a.frame("move",l)==count,"clean spans not shifted");
    l.draws.clear();
    a.frame("blank",l);
    add(248,16,0x1p-30f);
    a.frame("tiny",l);
    check(a.cache.next==count+1,"retired slots not reused");
  }
}
}
int main(int argc,char** argv) {
  try {
    controls();
    check(argc==3,"expected math and flat files");
    suite(argv[1],argv[2]);
  } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
