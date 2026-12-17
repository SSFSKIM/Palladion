// Commands refer to immutable coverage pages for one synchronous resolve.
struct Work {
  N tiles=0,chunks=0,commands=0,predicates=0,applies=0,maskWords=0,alphaWords=0;
  N pageProbes=0,redirect=0,prefix=0,raw=0,entries=0,highest=0;
  N paintSlots=0, payloadCommands=0;
  void print(const char* stage,const char* arm,const Price& plan) const {
    const N publish=raw+2*(prefix+entries)+5*tiles+12*paintSlots;
    std::cout<<stage<<'\t'<<arm;
    for(auto n:{tiles,chunks,3*chunks,commands,predicates,applies,maskWords,alphaWords,
                pageProbes,redirect,prefix,raw,entries,highest,plan.heads,plan.scans,plan.skips,paintSlots,payloadCommands,publish}) std::cout<<'\t'<<n;
    std::cout<<std::endl;
  }
  void count(const StripBuffer& s) {
    for(size_t i=0;i<s.tiles.size();i+=4) {
      ++tiles;
      U first=s.tiles[i],len=s.tiles[i+1];
      commands+=len; chunks+=(len+63)/64; predicates+=256*N(len);
      highest=std::max(highest,N(len));
      for(U j=first;j<first+len;++j) {
        auto w=s.commands[2*j];
        N lanes=4*(((w>>10)&63)-((w>>4)&63)+1);
        applies+=lanes;
        payloadCommands+=(w&15)!=kOpFill;
        alphaWords+=2*lanes*((w&15)==kOpAlpha);
        maskWords+=2*lanes*((w&15)==kOpMask);
      }
    }
    raw+=s.data.size(); paintSlots+=s.paints.size();
    entries+=s.commands.size()/2;
  }
};
// Exercise the actual staging order and mirror arithmetic without
// constructing a merged data array. All fixtures consist of full groups.
#include "pq-pixel.inc"
void staged(const StripBuffer& fb,const Pages& pages,Overlay& out,Work& w) {
  const int W=out.width=fb.width,H=out.height=fb.height;
  out.rgba.resize(size_t(W)*H*4);
  out.alpha_at.resize(size_t(W)*H*4);
  out.entity.resize(size_t(W)*H);
  out.overflows=0;
  w.paintSlots+=fb.paints.size();
  int sb[4];
  for(int j=0;j<4;++j) sb[j]=int((fb.sample_bits>>(j*8))&255);
  Pixel lanes[256];
  U cmd[128];
  Paint paints[64];
  const U* data[64]{};
  auto dispatch=[&](U tile) {
    auto* h=&fb.tiles[4*tile];
    U first=h[0],count=h[1],complex=h[3];
    const U prefix=U(pages.prefix.size()/2);
    const auto& source=first<prefix?pages.prefix:fb.commands;
    if(first>=prefix) first-=prefix;
    check(2*(size_t(first)+count)<=source.size(),"command bounds");
    int tx=tile%fb.tiles_x,ty=tile/fb.tiles_x;
    ++w.tiles;
    w.highest=std::max(w.highest,N(count));
    for(int i=0;i<256;++i) {
      lanes[i].overflows=0;
      lanes[i].reset(((complex>>((i%64)/4))&1)?kFragments:1);
    }
    for(U start=0;start<count;start+=64) {
      U n=std::min(64u,count-start);
      ++w.chunks;
      w.commands+=n;
      w.predicates+=256*N(n);
      std::copy_n(&source[2*(first+start)],2*n,cmd);
      for(U j=0;j<n;++j) {
        U op=cmd[2*j]&15;
        paints[j]=fb.paints.at(cmd[2*j]>>16);
        if(op==kOpFill) continue;
        ++w.payloadCommands;
        // Simulated translation of an absolute address into six
        // separate CPU vectors. Never repeat the lookup per pixel.
        U address=h[2]+cmd[2*j+1];
        U page=0;
        for(;page<6;++page) {
          ++w.pageProbes;
          if(address<pages.base[page+1]) break;
        }
        check(page<6,"invalid page");
        U width=((cmd[2*j]>>10)&63)-((cmd[2*j]>>4)&63)+1;
        U end=address+(op==kOpMask?8:2)*width;
        check(end>=address && end<=pages.base[page+1],"page crossing");
        data[j]=pages.data[page]->data()+(address-pages.base[page]);
      }
      for(int i=0;i<256;++i) {
        int lx=i%64,ly=i/64;
        auto& s=lanes[i];
        const bool simple=s.kf==1;
        for(U ci=0;ci<n;++ci) {
          U w0=cmd[2*ci];
#include "pq-apply.inc"
          ++w.applies;
          w.maskWords+=2*(op==kOpMask);
          w.alphaWords+=2*(op==kOpAlpha);
        }
      }
    }
    for(int i=0;i<256;++i) {
      int px=tx*64+i%64,py=ty*4+i/64;
      auto& s=lanes[i];
      bool simple=s.kf==1;
#include "pq-store.inc"
      out.overflows+=s.overflows;
    }
  };
  for(U tile:fb.simple) dispatch(tile);
  for(U tile:fb.complex) dispatch(tile);
}
struct Consume {
  Pages pages;
  Mix mix;
  Work stock,packed,live;
  Price build,pack,plan;
  void reset() {
    stock=packed=live={};
    build=pack=plan={};
  }
  void report(const char* label) {
    stock.print(label,"fresh",{});
    packed.print(label,"packed",pack);
    live.print(label,"direct",plan);
    check(live.maskWords==stock.maskWords && live.alphaWords==stock.alphaWords && live.applies==stock.applies,
          "per-pixel workload changed");
    check(live.pageProbes && live.commands && live.chunks && live.predicates==live.commands*256,"staging missing");
  }
  void frame(const DisplayList& d,const std::vector<U>& track,bool initial) {
    check(d.width%64==0 && d.height%4==0,"partial consumer group");
    for(U g=initial?0:1;g<3;++g) mix.build(mix.parts[g],d,track,g,build);
    finish(d,initial,false);
  }
  void finish(const DisplayList& d,bool initial,bool patch) {
    Bits tmp;
    pages.bind(mix.parts,initial);
    auto view=mix.assemble(d,tmp,true,plan,&pages);
    check(view.data.empty(),"still copying coverage");
    live.redirect+=pages.redirects;
    if(initial) live.prefix+=pages.prefix.size()/2;
    live.entries+=view.commands.size()/2;
    live.raw+=pages.base[6]-(initial?0:pages.base[patch?1:2]);
    Overlay got;
    staged(view,pages,got,live);
    // Ordinary full build, then the materialized track control.
    StripBuffer base;
    mix.stock.build(d,{},base);
    build.fresh+=base.stats.segments;
    stock.count(base);
    check(view.simple==base.simple && view.complex==base.complex,"staging lists");
    // Validation only, AFTER consuming the original pages. Recreate a
    // logical flat address space to compare every ordered word, even
    // where a uniform opaque backdrop would hide a coverage error.
    {
      StripBuffer copy=view;
      copy.commands.insert(copy.commands.begin(),pages.prefix.begin(),pages.prefix.end());
      for(auto* v:pages.data) copy.data.insert(copy.data.end(),v->begin(),v->end());
      std::vector<U> slot(d.draws.size(),~0u);
      U livePaints=0;
      for(size_t i=0;i<slot.size();++i) if(d.draws[i].color[3]>0 && !d.draws[i].path->empty()) {
        slot[i]=livePaints++;
        check(view.paints[i]==base.paints.at(slot[i]),"stale slot paint");
      }
      check(livePaints==base.paints.size(),"paint count");
      for(size_t i=0;i<copy.commands.size();i+=2) {
        U active=slot.at(copy.commands[i]>>16);
        check(active!=~0u,"command reads disabled paint");
        copy.commands[i]=(copy.commands[i]&65535)|(active<<16);
      }
      canonical(base,copy);
    }
    auto full=mix.assemble(d,tmp,true,pack);
    canonical(base,full);
    packed.count(full);
    Overlay oracle;
    resolve(base,mix.pool,oracle);
    auto equal=[](const auto& a,const auto& b) {
      return a.size()==b.size() && !std::memcmp(a.data(),b.data(),sizeof(a[0])*a.size());
    };
    check(equal(got.rgba,oracle.rgba) && equal(got.alpha_at,oracle.alpha_at) &&
          got.entity==oracle.entity && got.overflows==oracle.overflows,"direct resolve");
  }
};
void compare() {
  {
    Consume w;
    Fixture f(64,8);
    f.add(rect(9.2265625f,-2,20,20),3);
    // Contact without colour or point contribution. The mover has
    // edges but emits no command; it still changes the static form.
    f.add(rect(11.5f,-2,.0001f,20),7,.5f);
    w.frame(f.list,{0,1},true);
    check(w.mix.parts[1].hybrid.commands.empty() && w.mix.parts[1].mask.commands.empty(),
          "witness mover not empty");
    check(w.live.redirect==2,"missed empty mover");
    f.list.draws[1].color={};
    w.frame(f.list,{0,1},false);
    check(w.live.redirect==2,"failed to restore bare static tile");
    w.report("empty");
  }
  const sheet::Program s;
  Consume c;
  for(bool edit:{false,true}) {
    c.reset();
    for(U j=0;j<sheet::panels;++j) {
      U i=edit?(j*7+1)%sheet::panels:j;
      c.frame(s.bind(sheet::at(i,edit,false),false),s.track,!edit && !j);
    }
    c.report(edit?"edit":"original");
    check(c.live.redirect*2<c.live.tiles && c.live.entries*2<c.packed.entries,"prefix not shared");
    check(c.live.highest>512,"missing chunk boundary pressure");
    check(c.live.raw*3<c.packed.raw,"moving nearly full coverage");
  }
}
