namespace patch {
struct Count {
  N queries=0,probes=0,miss=0,evict=0,refs=0,pieces=0,x64=0,comp64=0,adds=0;
  N mask=0,full=0,empty=0,heads=0,ordinary=0,tests=0,sorted=0,emitted=0,words=0;
  N extra=0;
  void show(const char* tag) const {
    std::cout<<tag<<"\trecover";
    for(auto n:{queries,probes,miss,evict,refs,pieces,x64,comp64,adds,mask,full,empty,heads,
                ordinary,tests,sorted,emitted,words,extra}) std::cout<<'\t'<<n;
    std::cout<<std::endl;
  }
};
struct Patch {
  Count c;
  // One source epoch per Patch; no temporal key. Each eligible cell
  // has exactly one edge-bearing static draw, even if nothing emits.
  std::vector<U> owner;
  std::vector<Item> items;
  struct Cell {
    U tag=~0u,op=0;
    std::array<U,32> data{};
  };
  struct Set { Cell lines[4]; U hand=0; };
  std::array<Set,512> sets{};
  Scratch scratch;
  struct Cmd { U word,off; };
  std::vector<Cmd> cmds;
  bool started=false;

  template<int P>
  void recover(const Observe& builder,const Item& it,int xt,Cell& dst) {
    detail::Winding<P> acc[4][4];
    for(const auto& p:scratch.pieces) {
      if(!p.dir || p.j0>xt+3 || p.k0>=p.k1) continue;
      auto bits=detail::range_mask(p.k0,p.k1);
      float threshold[kSamples];
      if(p.j1>=xt) {
        ++c.x64;
        const auto& pat=builder.pat;
        for(int k=0;k<kSamples;++k)
          threshold[k]=p.near?(p.x0f+(pat.sy[k]-p.la)*p.slopef)-pat.sx[k]
                              :float(p.x0+(double(pat.sy[k])-double(p.la))*p.slope)-pat.sx[k];
      }
      for(int x=std::max(p.j0,xt);x<xt+4;++x) {
        auto value=bits;
        if(x<=p.j1) {
          ++c.comp64;
          value&=detail::lt_bits(threshold,float(x));
        }
        ++c.adds;
        acc[p.r][x-xt].add(value,p.dir);
      }
    }
    bool all=true,none=true;
    for(int x=0;x<4;++x) for(int y=0;y<4;++y) {
      N v=acc[y][x].cover(it.rule);
      all&=v==~N{0}; none&=v==0;
      dst.data[8*x+2*y]=U(v);
      dst.data[8*x+2*y+1]=U(v>>32);
    }
    dst.op=none?0u:all?kOpFill:kOpMask;
  }
  const Cell& get(const Observe& b,U idx,U paint) {
    ++c.queries;
    auto& s=sets[(idx*2654435761u)>>23];
    for(auto& e:s.lines) {
      ++c.probes;
      if(e.tag==idx) return e;
    }
    ++c.miss;
    auto& slot=s.lines[s.hand++%4];
    c.evict+=slot.tag!=~0u;
    auto& it=items.at(paint);
    int row=int(idx)/(b.WA/4),xt=4*(int(idx)%(b.WA/4));
    check(it.row0<=row && row<=it.row1,"missing bucket");
    auto start=it.bucket_off.at(row-it.row0);
    auto n=it.bucket_off.at(row-it.row0+1)-start;
    c.refs+=n;
    scratch.pieces.clear();
    b.make_pieces(it,row,scratch);
    c.pieces+=scratch.pieces.size();
    if(n<16) recover<4>(b,it,xt,slot);
    else recover<32>(b,it,xt,slot);
    slot.tag=idx;
    return slot;
  }
  void prepare(Consume& w,const DisplayList& l,const std::vector<U>& tracks,bool initial) {
    auto& mix=w.mix;
    auto& p=mix.parts[0];
    auto& b=mix.observer;
    check(initial!=started,"source epoch");
    if(initial) {
      started=true;
      owner.assign((l.width/64)*(l.height/4)*16,~0u);
      p.map.owners=&owner;
      mix.build(p,l,tracks,0,w.build,true);
      items=std::move(b.items);
      for(auto& it:items) {
        it.draw=nullptr; // source list lifetime ended
        std::vector<U>().swap(it.contours);
      }
      p.mask.tiles.resize(p.hybrid.tiles.size());
    }
    for(U g=1;g<3;++g) mix.build(mix.parts[g],l,tracks,g,w.build);
    auto& dst=p.mask;
    dst.data.clear(); dst.commands.clear();
    for(size_t t=0;t<p.map.exact.size();++t) {
      ++c.heads;
      U promote=p.map.exact[t]&(mix.parts[1].map.one[t]|mix.parts[2].map.one[t]);
      if(!promote) continue; // unused headers aren't read
      cmds.clear();
      // Only the owner. The ordinary stream keeps all other paints.
      for(U m=promote;m;m&=m-1) {
        U x=std::countr_zero(m),idx=U(16*t+x),paint=owner.at(idx);
        const auto& e=get(b,idx,paint);
        if(!e.op) { ++c.empty; continue; }
        U off=0;
        if(e.op==kOpMask) {
          ++c.mask;
          off=U(dst.data.size());
          dst.data.insert(dst.data.end(),e.data.begin(),e.data.end());
        } else ++c.full;
        cmds.push_back({command_word(e.op,x*4,x*4+3,paint),off});
      }
      std::sort(cmds.begin(),cmds.end(),[&](Cmd a,Cmd b) {
        ++c.sorted;
        return a.word<b.word;
      });
      // In paint then column order, adjacent mask cells also have
      // adjacent data: we appended payloads in increasing x.
      auto start=dst.commands.size();
      for(auto e:cmds) {
        if(dst.commands.size()>start) {
          auto& prev=dst.commands[dst.commands.size()-2];
          if(((prev^e.word)&0xffff000fu)==0 && ((prev>>10)&63)+1==((e.word>>4)&63)) {
            prev=(prev&~(63u<<10))|(e.word&(63u<<10));
            continue;
          }
        }
        dst.commands.push_back(e.word);
        dst.commands.push_back(e.off);
      }
      dst.tiles[4*t]=U(start/2);
      dst.tiles[4*t+1]=U((dst.commands.size()-start)/2);
    }
    c.emitted+=dst.commands.size()/2;
    c.words+=dst.data.size();
    N mem=sizeof(Patch)+4*owner.capacity()+items.capacity()*sizeof(Item)
          +scratch.pieces.capacity()*sizeof(Piece)+cmds.capacity()*sizeof(Cmd);
    for(auto& it:items) mem+=it.segs.capacity()*sizeof(curve::Segment)+
      (it.bucket.capacity()+it.bucket_off.capacity())*sizeof(U);
    c.extra=std::max(mem,c.extra);
  }
  void frame(Consume& w,const DisplayList& l,const std::vector<U>& tracks,bool initial) {
    prepare(w,l,tracks,initial);
    w.finish(l,initial,true);
    c.ordinary=w.plan.spanChecks;
    c.tests=w.plan.ownerTests;
  }
};
struct TrialSet {
  Consume dual,filtered,one;
  std::vector<U> owners;
  Patch alt;
  N secondBuild=0;
  void frame(const DisplayList& l,const std::vector<U>& tracks,bool initial) {
    dual.frame(l,tracks,initial);
    // Control: let the full second build benefit from the same
    // ability to leave unrelated spans intact.
    if(initial) {
      owners.assign((l.width/4)*(l.height/4),~0u);
      filtered.mix.parts[0].map.owners=&owners;
      filtered.mix.parts[0].map.filterAlt=true;
    }
    filtered.frame(l,tracks,initial);
    alt.frame(one,l,tracks,initial);
    if(initial) secondBuild=dual.mix.parts[0].hybrid.stats.segments;
    check(one.live.applies==dual.live.applies && one.live.maskWords==dual.live.maskWords &&
          one.live.alphaWords==dual.live.alphaWords,"lane workload");
    check(one.build.second+secondBuild==dual.build.second,"still building all masks");
    check(one.plan.flips==alt.c.queries,"missing promoted cells");
    check(alt.c.emitted<=alt.c.queries,"patch duplicates unrelated fills");
    check(filtered.live.commands==one.live.commands && filtered.live.pageProbes==one.live.pageProbes,
          "unequal staging in matched control");
  }
  void reset() { secondBuild=0; dual.reset(); filtered.reset(); one.reset(); alt.c={}; }
  void report(const char* label) {
    dual.stock.print(label,"fresh",{});
    dual.live.print(label,"dual",dual.plan);
    filtered.live.print(label,"filtered",filtered.plan);
    one.live.print(label,"patch",one.plan);
    alt.c.show(label);
    std::cout<<label<<"\tprepare";
    for(auto n:{dual.build.fresh,dual.build.ordinary,dual.build.second,one.build.second,
                dual.build.partcmd,one.build.partcmd,dual.plan.bytes,one.plan.bytes,
                filtered.plan.spanChecks,filtered.plan.ownerTests,4*owners.capacity()}) std::cout<<'\t'<<n;
    std::cout<<std::endl;
  }
};
void test() {
  // Sixteen nested contours: the running winding at x=88 is 16.
  // A 4-plane accumulator would report a hole for NonZero.
  for(auto rule:{FillRule::NonZero,FillRule::EvenOdd}) {
    TrialSet p;
    Fixture f(128,8);
    curve::Path shape;
    for(int i=0;i<16;++i) {
      float right=90.375f+8*i;
      shape.move_to({-2,-2}).line_to({right,-2}).line_to({right,12}).line_to({-2,12}).close();
    }
    f.add(std::move(shape),1,1,rule);
    f.add(rect(89.5f,-2,.0001f,20),2);
    p.frame(f.list,{0,1},true);
    check(p.alt.c.refs==64 && (rule==FillRule::NonZero?p.alt.c.full:p.alt.c.mask)==2,"deep winding");
  }
  {
    TrialSet p;
    Fixture f(64,8);
    // Tiny Q8 tail extending into the next cell, before its first S1 sample.
    f.add(rect(-2,-2,6.004f,20),1);
    f.add(rect(6.5f,-2,.0001f,20),2);
    p.frame(f.list,{0,1},true);
    check(p.alt.c.empty==2 && !p.one.mix.parts[0].hybrid.data.empty(),"alpha to empty");
  }
  {
    TrialSet p;
    Fixture f(64,8);
    // Far branch, slope 2048. Sample 18 in pixel (8,0) lies exactly
    // on the edge. A non-strict comparison would turn it on.
    curve::Path shape;
    shape.move_to({-2631.9921875f,-1}).line_to({3512.0078125f,2})
         .line_to({5000,2}).line_to({5000,-1}).close();
    f.add(std::move(shape),1);
    f.add(rect(9.5f,-2,.0001f,20),2);
    p.frame(f.list,{0,1},true);
    check(p.alt.c.mask==1 && p.one.mix.parts[0].mask.data.at(0)==(1u<<18)-1,"strict slope tie");
  }
  {
    TrialSet e;
    Fixture f(64,8);
    f.add(rect(9.2265625f,-2,20,20),3);
    f.add(rect(11.5f,-2,.0001f,20),7,.5f);
    e.frame(f.list,{0,1},true);
    check(e.one.mix.parts[1].hybrid.commands.empty() && e.alt.c.queries==2,"empty mover");
    f.list.draws[1].color={};
    e.frame(f.list,{0,1},false);
    check(e.alt.c.queries==2,"mover failed to leave");
    e.report("empty");
  }
  sheet::Program s;
  {
    TrialSet p;
    for(bool edit:{false,true}) {
      p.reset();
      for(U j=0;j<sheet::panels;++j) {
        U i=edit?(j*7+1)%sheet::panels:j;
        p.frame(s.bind(sheet::at(i,edit,false),false),s.track,!edit && !j);
      }
      p.report(edit?"edit":"original");
      check(p.alt.c.queries==(edit?7869u:8552u) && 2*p.alt.c.miss<p.alt.c.queries,"no locality");
      if(!edit) check(p.one.live.raw<p.dual.live.raw,"no static saving");
    }
  }
  // Extra moving open horizontal lines with no covered samples.
  // Each line crosses a full strip; at dense demand they touch all rows.
  auto l=s.bind(sheet::at(0,false,false),false);
  auto tracks=s.track;
  curve::Path sweep;
  for(int y=1;y<l.height;y+=4)
    sweep.move_to({-4,float(y)}).line_to({float(l.width+4),float(y)});
  l.draws.push_back({&sweep,{},{.5f,0,0,.5f},FillRule::NonZero,5000});
  tracks.push_back(2);
  TrialSet d;
  for(U i=0;i<4;++i) {
    d.reset();
    l.draws.back().transform.f=i*.125f;
    l.draws.back().color=i==2?std::array<float,4>{}:std::array<float,4>{.5f,0,0,.5f};
    d.frame(l,tracks,i==0);
    d.report(i==0?"wide":i==1?"phase":i==2?"leave":"return");
    if(i!=2) check(d.alt.c.queries==38567 && d.alt.c.miss>=35000,"dense pressure absent");
  }
}
}
