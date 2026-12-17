// Same immutable paths and renderer for the lifetime of one cache.
static_assert(sizeof(Record)==16);
struct Block {
  U lo,hi,base;
  N mask() const { return lo|(N(hi)<<32); }
};
static_assert(sizeof(Block)==12);
struct Patch {
  std::vector<Block> directory;
  std::vector<Record> edits;
  Record get(Record r,U tile,U lane) const {
    if(directory.empty()) return r;
    auto& d=directory[tile];
    N bit=N{1}<<lane;
    if(d.mask()&bit) {
      U rank=std::popcount(d.mask()&(bit-1));
      auto& x=edits.at(d.base+rank);
      for(int k=0;k<8;++k) r[k]^=x[k];
    }
    return r;
  }
  N bytes() const { return sizeof(Block)*directory.size()+16*edits.size(); }
};
void test() {
  Patch p;
  p.directory={{0,0,0},{1,1u<<31,0},{0,1,2}};
  p.edits.resize(3);
  p.edits[0][0]=1; p.edits[1][7]=2; p.edits[2][3]=4;
  Record r{}; r[7]=3;
  check(p.get(r,1,63)[7]==1 && p.get(r,1,0)[0]==1 && p.get(r,2,32)[3]==4,"xor rank");
  check(p.get(r,0,0)==r && p.get(r,1,62)==r,"clean lane");
  check(p.get(p.get(r,1,63),1,63)==r,"undo");
  check(from_half(to_half(1.f))==1,"conversion");
}
constexpr U W=1920,H=1080,P=W*H,T=P/64,D=16*P;
U pixel(U tile,U lane) {
  return ((tile/(W/8))*8+lane/8)*W+(tile%(W/8))*8+lane%8;
}
Record pack(const Overlay& o,U i) {
  Record r;
  for(U k=0;k<4;++k) {
    r[k]=to_half(o.rgba[4*i+k]);
    r[k+4]=to_half(o.alpha_at[4*i+k]);
  }
  return r;
}

#include "pq-fragments.inc"
struct Cost {
  N keys=0,draws=0,miss=0,segments=0,words=0,anchor=0;
  N tested=0,issued=0,work=0,changed=0,dirs=0;
  N lookups=0,ranks=0,toggles=0,tables=0,updates=0;
  N allSegments=0,allWork=0,uniqueWork=0,uniqueSegments=0;
  Scan proof;
};
N workload(const StripBuffer& b) {
  N sum=0;
  for(size_t t=0;t<b.tiles.size();t+=4) sum+=256*N(b.tiles[t+1]);
  return sum;
}
void emit(Patch& dst,const StripBuffer& fb,const Map& hot,const std::vector<Record>& base,Cost& cost) {
  int sb[4];
  for(int k=0;k<4;++k) sb[k]=int((fb.sample_bits>>(8*k))&255);
  Pixel s;
  cost.tested+=T;
  for(U tile=0;tile<T;++tile) {
    if(!(hot[tile/8]&(1u<<(tile%8)))) continue;
    ++cost.issued;
    U offset=U(dst.edits.size());
    N mask=0;
    for(U lane=0;lane<64;++lane) {
      U i=pixel(tile,lane);
      int lx=(i%W)%64,ly=(i/W)%4;
      auto h=&fb.tiles[4*((i/W/4)*(W/64)+(i%W)/64)];
      U first=h[0],count=h[1],dbase=h[2],complex4=h[3];
      cost.work+=count;
#include "pq-lane.inc"
      Record delta;
      for(int k=0;k<4;++k) {
        delta[k]=base[i][k]^to_half(acc[k]);
        delta[4+k]=base[i][4+k]^to_half(1-s.t[k]);
      }
      if(delta==Record{}) continue;
      mask|=N{1}<<lane;
      dst.edits.push_back(delta);
    }
    if(!mask) continue;
    if(dst.directory.empty()) dst.directory.resize(T);
    dst.directory[tile]={U(mask),U(mask>>32),offset};
  }
  cost.changed+=dst.edits.size();
  cost.dirs+=dst.directory.size();
}

// No persistent keys: borrowed immutable path objects from the same
// live PDL file, fixed dimensions/pattern/algorithm. Only Y5 is cached.
bool same(const DisplayList& a,const DisplayList& b,Cost& c) {
  ++c.keys;
  if(a.width!=b.width || a.height!=b.height || a.draws.size()!=b.draws.size()) return false;
  for(size_t i=0;i<a.draws.size();++i) {
    ++c.draws;
    const auto& x=a.draws[i];
    const auto& y=b.draws[i];
    if(x.path!=y.path || x.rule!=y.rule ||
       std::bit_cast<std::array<U,6>>(x.transform)!=std::bit_cast<std::array<U,6>>(y.transform) ||
       std::bit_cast<std::array<U,4>>(x.color)!=std::bit_cast<std::array<U,4>>(y.color)) return false;
  }
  return true;
}
struct Entry {
  DisplayList key;
  Patch delta;
  bool valid=true;
};
struct Cache {
  ThreadPool pool{1};
  StripBuilder builder{pool};
  StripBuffer anchor;
  std::vector<Record> dense;
  std::vector<Entry> entries;
  Cost c;
  U request(const DisplayList& l) {
    check(l.width==int(W) && l.height==int(H),"frame size");
    U id=0;
    for(;id<entries.size();++id) if(same(l,entries[id].key,c)) break;
    if(id==entries.size()) entries.push_back({l,{},false});
    auto& e=entries[id];
    if(e.valid) return id;
    ++c.miss;
    StripBuffer tmp;
    auto& b=id?tmp:anchor;
    builder.build(l,{},b);
    c.segments+=b.stats.segments;
    c.words+=b.tiles.size()+b.commands.size()+b.data.size()+b.simple.size()+b.complex.size()+12*b.paints.size();
    if(!id) {
      check(entries.size()==1,"cannot change anchor under live deltas");
      Overlay o;
      resolve(anchor,pool,o);
      dense.resize(P);
      for(U i=0;i<P;++i) dense[i]=pack(o,i);
      c.anchor+=P;
      c.work+=workload(b);
    } else {
      check(entries[0].valid,"missing anchor");
      Map hot(T/8);
      c.proof.compare(anchor,b,hot);
      emit(e.delta,b,hot,dense,c);
    }
    e.valid=true;
    return id;
  }
  void evict(U id) {
    check(id && entries.at(id).valid,"bad eviction");
    entries[id].valid=false;
    entries[id].delta={};
  }
  void flip(U id) {
    auto& p=entries[id].delta;
    if(p.directory.empty()) return;
    ++c.toggles;
    c.tables+=p.directory.size();
    for(U t=0;t<T;++t) {
      U j=p.directory[t].base;
      for(N m=p.directory[t].mask();m;m&=m-1) {
        auto& r=dense[pixel(t,std::countr_zero(m))];
        auto& x=p.edits.at(j++);
        for(int k=0;k<8;++k) r[k]^=x[k];
        ++c.updates;
      }
    }
  }
  // Production and verification are separate. The rolling arm owns
  // dense exclusively; the direct reader's test copy stays immutable.
  std::array<U,8> expose(const char* label,const std::array<DisplayList,8>& list,int external=-1) {
    c={};
    constexpr U incoming=~0u;
    std::array<U,8> ids;
    std::vector<Record> ext;
    for(U k=0;k<8;++k) {
      if(int(k)==external) {
        check(k>0,"owned opening required");
        StripBuffer b;
        builder.build(list[k],{},b);
        Overlay o;
        resolve(b,pool,o);
        ext.resize(P);
        for(U i=0;i<P;++i) ext[i]=pack(o,i);
        ids[k]=incoming;
      } else ids[k]=request(list[k]);
    }
    auto immutable=dense;
    std::vector<Record> expanded(P);
    N unique=0,runs=0,serialWork=0,expand=0,slotPeak=0;
    U current=0;
    for(U k=0;k<8;++k) {
      U id=ids[k];
      StripBuffer fresh;
      builder.build(list[k],{},fresh);
      Overlay oracle;
      resolve(fresh,pool,oracle);
      N cost=workload(fresh);
      c.allWork+=cost;
      c.allSegments+=fresh.stats.segments;
      if(!k || ids[k-1]!=id) { ++runs; serialWork+=cost; }
      bool distinct=std::find(ids.begin(),ids.begin()+k,id)==ids.begin()+k;
      if(distinct) {
        ++unique;
        c.uniqueWork+=cost;
        c.uniqueSegments+=fresh.stats.segments;
      }
      if(id==incoming) {
        for(U i=0;i<P;++i) check(ext[i]==pack(oracle,i),"external");
        continue; // pass this dense input through, never touch the owned slot
      }
      auto& p=entries[id].delta;
      if(id!=current) {
        flip(current); // finish previous use, restore anchor, then apply
        flip(id);
        current=id;
      }
      c.lookups+=p.directory.size();
      c.ranks+=p.edits.size();
      if(distinct && !p.directory.empty()) ++expand;
      for(U t=0;t<T;++t) for(U bit=0;bit<64;++bit) {
        U i=pixel(t,bit);
        expanded[i]=p.get(immutable[i],t,bit);
      }
      for(U i=0;i<P;++i) {
        auto wanted=pack(oracle,i);
        check(expanded[i]==wanted,"direct or materialized answer");
        check(dense[i]==wanted,"rolling answer");
      }
    }
    flip(current); // pay to keep a canonical hot anchor for the next job
    check(dense==immutable,"unrestored anchor");
    N store=D,capacity=D,snapshots=0,held=0;
    for(auto& e:entries) {
      snapshots+=e.key.draws.size()*sizeof(Draw);
      if(!e.valid) continue;
      ++held;
      store+=e.delta.bytes();
      capacity+=e.delta.edits.capacity()*16+e.delta.directory.capacity()*sizeof(Block);
      slotPeak=std::max(slotPeak,e.delta.bytes());
    }
    auto& p=c.proof;
    N reads=2*p.pattern+4*p.headers+p.first+p.second+p.pops+p.offsets+2*(p.paint+p.data);
    auto row=[&](const char* part,std::initializer_list<N> nums) {
      std::cout<<label<<'\t'<<part;
      for(auto n:nums) std::cout<<'\t'<<n;
      std::cout<<std::endl;
    };
    row("dense",{unique,runs,N(external>=0),c.allSegments,c.uniqueSegments,c.allWork,c.uniqueWork,serialWork});
    row("build",{c.keys,c.draws,c.miss,c.segments,c.words,c.anchor,c.tested,c.issued,
                 c.work,c.changed,c.dirs,reads,p.refs,p.pops});
    row("cache",{held,store,capacity,slotPeak,snapshots,
         4*(anchor.tiles.size()+anchor.commands.size()+anchor.data.size()+
            anchor.simple.size()+anchor.complex.size())+sizeof(Paint)*anchor.paints.size()});
    row("access",{c.lookups,c.ranks,expand,c.toggles,c.tables,c.updates});
    return ids;
  }
};

void suite(const char* math,const char* flat) {
  using namespace palladion::perf;
  using Steps=std::array<DisplayList,8>;
  auto source=pdl::read(math);
  check(source.frame_count==120,"math capture");
  Steps poses;
  for(U k=0;k<8;++k) poses[k]=pdl::frame(source,k,1);
  {
    Cache cache;
    cache.expose("math",poses);
  }
  auto itinerary=std::array<U,8>{0,1,2,2,3,2,0,1};
  Steps repeat;
  for(U k=0;k<8;++k) repeat[k]=poses[itinerary[k]];
  {
    Cache cache;
    auto ids=cache.expose("repeat",repeat);
    check(cache.c.miss==4 && ids[1]==ids[7] && ids[2]==ids[3],"repeat lookup");
    cache.evict(ids[2]);
    cache.expose("refill",repeat);
    check(cache.c.miss==1 && !cache.c.anchor,"one missing pose");
    for(auto& d:repeat[4].draws) for(auto& f:d.color) f*=.5f;
    cache.expose("edit",repeat);
    check(cache.c.miss==1 && cache.entries.size()==5,"paint edit not isolated");
    repeat[4]=poses[3];
  }
  {
    Cache cache;
    cache.expose("external",repeat,4);
    check(cache.c.miss==3,"external rebuilt");
  }
  {
    Cache cache;
    Steps hold;
    hold.fill(poses[0]);
    for(U k=1;k<8;++k) for(auto& d:hold[k].draws) d.entity+=k;
    cache.expose("hold",hold);
    check(cache.c.miss==1 && !cache.c.issued,"ID-only is not colour");
  }
  palladion::curve::Path rect;
  rect.move_to({-1,-1}).line_to({W+1,-1}).line_to({W+1,H+1}).line_to({-1,H+1}).close();
  for(bool outside:{true,false}) {
    Steps art;
    for(U k=0;k<8;++k) {
      auto m=palladion::curve::Affine::translate(outside?float(3000+k):0.f,0);
      art[k]={int(W),int(H),{{&rect,m,{float(k%2),0,0,1},FillRule::NonZero,1}}};
    }
    Cache cache;
    cache.expose(outside?"offscreen":"flash",art);
    if(outside) check(!cache.c.changed && !cache.c.issued && cache.c.miss==8,"empty support");
    else check(cache.c.changed==P && cache.c.miss==2,"all pixels");
  }
  {
    auto illustrated=pdl::read(flat);
    check(illustrated.frame_count==60,"illustration");
    for(U k=0;k<8;++k) poses[k]=pdl::frame(illustrated,k,1);
    Cache cache;
    cache.expose("flat",poses);
  }
}
}
int main(int argc,char** argv) {
  try {
    test();
    check(argc==3,"expected W-math W-illus-flat");
    suite(argv[1],argv[2]);
  } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
