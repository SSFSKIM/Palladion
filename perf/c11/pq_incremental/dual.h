// Recombine self-contained track strips. CPU only, fixed Hybrid64
// wide width 64. Map records the actual pass-one and tmask decisions.
#include <chrono>
#ifdef PQ_SPANS
#include "palladion/perf/pdl.h"
#endif
namespace palladion::render::tier0::point::dual {
using Bits=std::vector<uint16_t>;
struct Map {
  int cols=0;
  Bits one,two,exact;
  void reset(const DisplayList& d) {
    cols=(d.width+63)/64;
    size_t size=cols*((d.height+3)/4);
    one.assign(size,0); two.assign(size,0); exact.assign(size,0);
  }
  void counts(int r,const std::vector<uint8_t>& v) {
    for(size_t t=0;t<v.size();++t) {
      size_t i=r*cols+t/16;
      if(v[t]) one[i]|=1u<<(t%16);
      if(v[t]>=2) two[i]|=1u<<(t%16);
    }
  }
#ifdef PQ_PATCH
  std::vector<U>* owners=nullptr;
  bool filterAlt=false;
#endif
  void allow(int r,int tile,[[maybe_unused]] U paint) {
    exact[r*cols+tile/16]|=1u<<(tile%16);
#ifdef PQ_PATCH
    if(owners) owners->at(r*cols*16+tile)=paint;
#endif
  }
};
#include "pq-dual.inc"
struct Part {
  StripBuffer hybrid,mask;
  Map map;
  std::vector<U> ordinal;
};
struct Price {
#ifdef PQ_PATCH
  N spanChecks=0,ownerTests=0;
#endif
  N fresh=0,ordinary=0,second=0,freshcmd=0,partcmd=0,outcmd=0,freshdata=0,partdata=0,outdata=0;
  N eligible=0,flips=0,dynamic=0,entries=0,exits=0,paired=0,union4=0;
  N heads=0,scans=0,skips=0,changed=0,rgb=0,peak=0,bytes=0;
  N forms=0,alphaMask=0,coverageCells=0,coveragePixels=0,maxNumerator=0,chronIn=0,chronOut=0;
  void print(const char* name) const {
    std::cout<<name;
    for(auto n:{fresh,ordinary,second,freshcmd,partcmd,outcmd,freshdata,partdata,outdata,
                eligible,flips,dynamic,entries,exits,paired,union4,heads,scans,skips,changed,rgb,peak,bytes,forms,alphaMask,coverageCells,coveragePixels,maxNumerator,chronIn,chronOut})
      std::cout<<'\t'<<n;
    std::cout<<std::endl;
  }
};
// A covered-up error need not be visible. Compare the ordered
// per-cell command vocabulary independent of span coalescing.
void canonical(const StripBuffer& a,const StripBuffer& b) {
  check(a.tiles.size()==b.tiles.size() && a.sample_bits==b.sample_bits,"tile metadata");
  for(size_t i=0;i<a.tiles.size();i+=4) {
    auto* x=&a.tiles[i]; auto* y=&b.tiles[i];
    check(x[3]==y[3],"complex bits");
    for(U col=0;col<64;col+=4) {
      U ai=0,bi=0;
      auto read=[&](const StripBuffer& s,const U* t,U& at) {
        while(at<t[1]) {
          const U* cmd=&s.commands[2*(t[0]+at++)];
          U start=(cmd[0]>>4)&63,end=(cmd[0]>>10)&63;
          check(start%4==0 && end%4==3,"unaligned span");
          if(start<=col && end>=col) return cmd;
        }
        return static_cast<const U*>(nullptr);
      };
      for(;;) {
        auto* l=read(a,x,ai); auto* r=read(b,y,bi);
        if(!l || !r) { check(l==r,"command count"); break; }
        check((l[0]&0xffff000fu)==(r[0]&0xffff000fu),"paint or op");
        U op=l[0]&15;
        if(op==kOpFill) continue;
        U stride=op==kOpAlpha?2:8;
        auto ptr=[&](const StripBuffer& s,const U* t,const U* cmd) {
          return &s.data.at(t[2]+cmd[1]+stride*(col-((cmd[0]>>4)&63)));
        };
        check(!std::memcmp(ptr(a,x,l),ptr(b,y,r),4*stride*sizeof(U)),"coverage words");
      }
    }
  }
}
// Oracle-only: distinguish changed branch decisions from cells
// actually emitting a different command, including empty and full.
// Compare intrinsic coverages at exact denominator 64*255.
void audit(const Part& p,const Bits& flips,Price& c) {
  for(size_t t=0;t<flips.size();++t) for(U m=flips[t];m;m&=m-1) {
    U col=4*std::countr_zero(m);
    auto decode=[&](const StripBuffer& s) {
      std::vector<std::array<U,18>> cmds;
      const U* h=s.tiles.data()+4*t;
      for(U i=0;i<h[1];++i) {
        auto cmd=&s.commands[2*(h[0]+i)];
        U op=cmd[0]&15,start=(cmd[0]>>4)&63,end=(cmd[0]>>10)&63;
        if(col<start || col>end) continue;
        auto& e=cmds.emplace_back();
        e[0]=cmd[0]>>16; e[1]=op;
        for(U x=0;x<4;++x) for(U y=0;y<4;++y) {
          U a=h[2]+cmd[1],off=col+x-start;
          U q=64*255;
          if(op==kOpAlpha) q=((s.data.at(a+off*2)>>(y*8))&255)*64;
          if(op==kOpMask) {
            U j=a+off*8+y*2;
            q=(std::popcount(s.data.at(j))+std::popcount(s.data.at(j+1)))*255;
          }
          e[2+x*4+y]=q;
        }
      }
      return cmds;
    };
    auto a=decode(p.hybrid),b=decode(p.mask);
    size_t i=0,j=0;
    bool changed=false;
    while(i<a.size() || j<b.size()) {
      std::array<U,18> empty{};
      U ai=i<a.size()?a[i][0]:~0u,bj=j<b.size()?b[j][0]:~0u;
      auto& x=ai<=bj?a[i++]:empty;
      auto& y=bj<=ai?b[j++]:empty;
      if(x[1]==y[1]) { check(x==y,"same opcode changed"); continue; }
      check(!changed,"multiple changed static draws in one analytic cell");
      changed=true;
      ++c.forms;
      c.alphaMask+=x[1]==kOpAlpha && y[1]==kOpMask;
      N delta=0;
      for(int k=2;k<18;++k) {
        N d=std::abs(int(x[k])-int(y[k]));
        c.coveragePixels+=d!=0; delta=std::max(delta,d);
      }
      c.coverageCells+=delta!=0;
      c.maxNumerator=std::max(c.maxNumerator,delta);
    }
  }
}
struct Pages {
  std::vector<U> prefix;
  std::array<U,7> base{};
  std::array<const std::vector<U>*,6> data{};
  N redirects=0;
  void bind(const std::array<Part,3>& parts,bool initial) {
    redirects=0;
    for(U i=0;i<6;++i) {
      auto& p=parts[i/2];
      auto& v=(i%2?p.mask:p.hybrid).data;
      check(v.size()<=UINT32_MAX-base[i],"coverage address");
      base[i+1]=base[i]+U(v.size());
      data[i]=&v;
    }
    if(initial) {
      auto& f=parts.front();
      prefix=f.hybrid.commands;
      for(size_t i=0;i<prefix.size();i+=2)
        prefix[i]=(prefix[i]&65535)|(f.ordinal.at(prefix[i]>>16)<<16);
    }
  }
};
struct Mix {
  ThreadPool pool{1};
  StripBuilder stock{pool};
  Observe observer{pool};
  std::array<Part,3> parts;
  void build(Part& p,const DisplayList& d,const std::vector<U>& track,U g,Price& c,bool single=false) {
    DisplayList l{d.width,d.height,{}};
    p.ordinal.clear();
    for(U i=0;i<d.draws.size();++i) if(track[i]==g && d.draws[i].color[3]>0 && !d.draws[i].path->empty()) {
      p.ordinal.push_back(i);
      l.draws.push_back(d.draws[i]);
    }
    p.map.reset(l);
    observer.map=&p.map;
    observer.build(l,{},p.hybrid);
    observer.map=nullptr;
    if(single) {
      c.ordinary+=p.hybrid.stats.segments;
      c.partcmd+=p.hybrid.stats.commands;
      c.partdata+=p.hybrid.data.size();
      return;
    }
    stock.build(l,{Mode::Mask64},p.mask);
    check(p.ordinal.size()==p.hybrid.paints.size() && p.hybrid.paints==p.mask.paints,"paint order");
    c.ordinary+=p.hybrid.stats.segments;
    c.second+=p.mask.stats.segments;
    c.partcmd+=p.hybrid.stats.commands+p.mask.stats.commands;
    c.partdata+=p.hybrid.data.size()+p.mask.data.size();
  }
  StripBuffer assemble(const DisplayList& d,Bits& flips,bool repair,Price& c,Pages* pages=nullptr) {
    StripBuffer out;
    auto& f=parts[0].hybrid;
    out.width=d.width; out.height=d.height; out.wide_w=64;
    out.tiles_x=f.tiles_x; out.tiles_y=f.tiles_y;
    out.sample_bits=f.sample_bits;
    out.positions=f.positions;
    out.tiles.resize(f.tiles.size());
    flips.resize(f.tiles.size()/4);
    // Re-establish current active paint ordinals; never reuse last
    // frame's entities, even if geometry and RGBA all match.
    std::vector<U> rank(d.draws.size());
    U used=0;
    for(size_t i=0;i<d.draws.size();++i)
      if(d.draws[i].color[3]>0 && !d.draws[i].path->empty()) rank[i]=used++;
    U prefix=pages?U(pages->prefix.size()/2):0;
    if(pages) {
      check(d.draws.size()<=65536,"active slots");
      used=U(d.draws.size());
      for(U i=0;i<used;++i) rank[i]=i;
    }
    out.paints.resize(used);
    N storage=0;
    for(auto& p:parts) {
      for(size_t i=0;i<p.ordinal.size();++i) {
        U j=p.ordinal[i];
        auto& paint=out.paints[rank[j]];
        paint=p.hybrid.paints[i];
        paint.entity=d.draws[j].entity;
      }
      storage+=sizeof(Part)+4*p.ordinal.capacity()+
        2*(p.map.one.capacity()+p.map.two.capacity()+p.map.exact.capacity());
      for(auto b:{&p.hybrid,&p.mask})
        storage+=4*(b->tiles.capacity()+b->commands.capacity()+b->data.capacity()+
                   b->simple.capacity()+b->complex.capacity())+
                 b->paints.capacity()*sizeof(Paint)+b->positions.capacity()*sizeof(SamplePosition);
    }
    c.bytes=std::max(c.bytes,storage);
    for(size_t t=0;t<flips.size();++t) {
      if(pages) {
        bool hot=false;
        for(U i=1;i<parts.size();++i) {
          auto& p=parts[i];
          hot|=(p.map.one[t] | p.hybrid.tiles[4*t+1] | p.mask.tiles[4*t+1])!=0;
        }
        if(!hot) {
          auto h=f.tiles.data()+4*t;
          std::copy_n(h,4,out.tiles.data()+4*t);
          (h[3]?out.complex:out.simple).push_back(U(t));
          continue;
        }
        ++pages->redirects;
      }
      U seen=0,complex=0;
      for(auto& p:parts) {
        auto& m=p.map;
        complex|=m.two[t]|(m.one[t]&seen);
        seen|=m.one[t];
      }
      c.eligible+=std::popcount(U(parts[0].map.exact[t]));
      flips[t]=parts[0].map.exact[t]&complex;
      c.flips+=std::popcount(U(flips[t]));
      struct Cursor {
        const StripBuffer* src;
        const Part* part;
        U at,end,base,bits,page;
      };
      Cursor streams[6];
      int n=0;
      for(int g=0;g<3;++g) {
        auto& p=parts[g];
        U use=complex&p.map.exact[t];
        if(g) c.dynamic+=std::popcount(use);
        if(!g && !repair) use=0;
        auto open=[&](const StripBuffer& b,U bits) {
          if(!bits) return;
          ++c.heads;
          const U* h=b.tiles.data()+4*t;
          if(h[1]) streams[n++]={&b,&p,h[0],h[0]+h[1],h[2],bits,U(2*g+(&b==&p.mask))};
        };
        U keep=65535u^use;
#ifdef PQ_PATCH
        // A sparse alternative replaces the edge owner only. Other
        // static fills can span even a fully promoted wide tile.
        if(p.map.owners) keep=65535u;
#endif
        open(p.hybrid,keep);
        open(p.mask,use);
      }
      const U first=U(out.commands.size()/2);
      for(;;) {
        Cursor* best=nullptr;
        U key=~0u;
        for(int i=0;i<n;++i) {
          auto& v=streams[i];
          if(v.at==v.end) continue;
          ++c.scans;
          U ordinal=v.part->ordinal[v.src->commands[2*v.at]>>16];
          if(ordinal<key) { best=&v; key=ordinal; }
        }
        if(!best) break;
        auto& v=*best;
        const U* cmd=&v.src->commands[2*v.at++];
        U op=cmd[0]&15,lo=(cmd[0]>>4)&63,hi=(cmd[0]>>10)&63;
        U take=v.bits & (65535u<<(lo/4)) & ((1u<<(hi/4+1))-1);
#ifdef PQ_PATCH
        if(v.part->map.owners && (v.page==0 || v.part->map.filterAlt)) {
          ++c.spanChecks;
          for(U m=take&flips[t];m;m&=m-1) {
            ++c.ownerTests;
            U x=std::countr_zero(m);
            bool owner=(*v.part->map.owners)[16*t+x]==(cmd[0]>>16);
            if(owner!=(v.page==1)) take&=~(1u<<x);
          }
        }
#endif
        if(!take) { ++c.skips; continue; }
        // A per-pixel stream, not a per-command byte match. Preserve
        // paint order on every column and only split at 4-pixel cuts.
        while(take) {
          U a=std::countr_zero(take),b=a+std::countr_one(take>>a);
          take&=~((1u<<b)-1);
          out.commands.push_back(command_word(op,4*a,4*b-1,rank[key]));
          if(op==kOpFill) out.commands.push_back(0);
          else {
            U stride=op==kOpMask?8:2;
            U firstWord=v.base+cmd[1]+stride*(4*a-lo);
            if(pages) out.commands.push_back(pages->base[v.page]+firstWord);
            else {
              out.commands.push_back(U(out.data.size()));
              auto start=v.src->data.begin()+firstWord;
              out.data.insert(out.data.end(),start,start+stride*4*(b-a));
            }
          }
        }
      }
      U len=U(out.commands.size()/2)-first;
      if(len) {
        auto* h=out.tiles.data()+4*t;
        h[0]=prefix+first; h[1]=len; h[2]=0; h[3]=complex;
      }
      (len && complex?out.complex:out.simple).push_back(U(t));
    }
    return out;
  }
  void frame(const DisplayList& d,const std::vector<U>& track,bool initial,Bits& flips,Price& c) {
    for(U g=initial?0:1;g<3;++g) build(parts[g],d,track,g,c);
    auto combined=assemble(d,flips,true,c);
    StripBuffer fresh;
    stock.build(d,{},fresh);
    c.fresh+=fresh.stats.segments; c.freshcmd+=fresh.stats.commands; c.freshdata+=fresh.data.size();
    c.outcmd+=combined.commands.size()/2; c.outdata+=combined.data.size();
    Overlay a,b;
    resolve(fresh,pool,a);
    resolve(combined,pool,b);
    auto bytes=[](auto& x,auto& y) {
      return x.size()==y.size() && !std::memcmp(x.data(),y.data(),x.size()*sizeof(x[0]));
    };
    check(bytes(a.rgba,b.rgba) && bytes(a.alpha_at,b.alpha_at) &&
          a.entity==b.entity && a.overflows==b.overflows,"recombined result");
    check(fresh.paints==combined.paints && fresh.simple==combined.simple &&
          fresh.complex==combined.complex,"palette or class lists");
    canonical(fresh,combined);
    audit(parts[0],flips,c);
    // Same global class and current moving tracks. Leave *only*
    // static coverage in the form chosen without the other tracks.
    Price ignore; Bits tmp;
    auto naive=assemble(d,tmp,false,ignore);
    resolve(naive,pool,b);
    check(bytes(a.alpha_at,b.alpha_at) && a.entity==b.entity,"static coverage changed IDs");
    for(size_t j=0;j<a.rgba.size();j+=4) {
      c.changed+=std::memcmp(&a.rgba[j],&b.rgba[j],16)!=0;
      N delta=0;
      for(int k=0;k<3;++k) delta=std::max<N>(delta,std::abs(int(a.rgba[j+k]*255+.5f)-int(b.rgba[j+k]*255+.5f)));
      c.rgb+=delta>0;
      c.peak=std::max(c.peak,delta);
    }
  }
};
void test() {
  Price c;
  Mix m;
  Bits flips;
  Fixture f(64,8);
  f.add(rect(9.2265625f,-2,20,20),3);
  f.add(rect(11.5f,-2,1,20),7,.5f);
  m.frame(f.list,{0,1},true,flips,c);
  for(auto v:flips) c.union4+=std::popcount(v);
  c.print("witness");
  check(c.flips && c.rgb,"missing RGB8 witness");
  check(c.union4==c.flips,"witness union");
}
N changes(const Bits& a,const Bits& b) {
  N n=0;
  for(size_t t=0;t<a.size();++t) n+=std::popcount(U(a[t]&~b[t]));
  return n;
}
void sheet_trial() {
  const sheet::Program s;
  Mix m;
  std::array<Bits,sheet::panels> base;
  for(bool edit:{false,true}) {
    Price c;
    Bits prior,ever;
    std::array<Bits,sheet::panels> chronological;
    for(U j=0;j<sheet::panels;++j) {
      U i=edit?(j*7+1)%sheet::panels:j;
      auto l=s.bind(sheet::at(i,edit,false),false);
      Bits f;
      m.frame(l,s.track,!edit && !j,f,c);
      if(j) { c.entries+=changes(f,prior); c.exits+=changes(prior,f); }
      else ever=f;
      for(size_t t=0;t<f.size();++t) ever[t]|=f[t];
      if(edit) c.paired+=changes(f,base[i])+changes(base[i],f);
      else base[i]=f;
      chronological[i]=f;
      prior=std::move(f);
    }
    for(auto v:ever) c.union4+=std::popcount(v);
    for(U i=1;i<sheet::panels;++i) {
      c.chronIn+=changes(chronological[i],chronological[i-1]);
      c.chronOut+=changes(chronological[i-1],chronological[i]);
    }
    check(c.flips>=c.forms && c.forms>=c.coverageCells,"static census");
    c.print(edit?"edit":"original");
    check(c.flips && c.entries && c.exits && (!edit || c.paired),"no interaction changes");
  }
}
#ifdef PQ_STORE
#include "admit.h"
#elif defined(PQ_STREAM)
#include "stream.h"
#ifdef PQ_PATCH
#include "patch.h"
#ifdef PQ_SPANS
#include "spans.h"
#endif
#endif
#endif
}
#ifdef PQ_SPANS
int main(int argc,char** argv) {
#else
int main() {
#endif
  try {
    using namespace palladion::render::tier0::point::dual;
#ifdef PQ_STORE
    admit::run();
#elif defined(PQ_SPANS)
    if(argc==1) spans::test();
    else if(argc==3) spans::captures(argv[1],argv[2]);
    else throw std::runtime_error("expected either no arguments or W-math and W-illus-flat");
#elif defined(PQ_PATCH)
    patch::test();
#elif defined(PQ_STREAM)
    compare();
#else
    test();
    sheet_trial();
#endif
  } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
