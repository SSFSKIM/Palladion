// CPU producer only. No publication survives a frame.
namespace spans {
using Words=std::vector<U>;
U bucket(const U* src,U n) {
  U h=0;
  for(U i=0;i<n;++i) h=h*16777619u+src[i];
  return (h*2654435761u)>>18;
}
struct Stats {
  N segments=0,built=0,commands=0,coverage=0,publication=0;
  N heads=0,scans=0,queries=0,hashWords=0,probes=0,compared=0,collisions=0,limited=0;
  N hits=0,saved=0,added=0,peak=0,prefix=0,copyCmd=0,skip=0,pages=0;
  void out(const char* name,const char* arm) const {
    std::cout<<name<<'\t'<<arm;
    for(N x:{segments,built,commands,coverage,publication,heads,scans,queries,hashWords,
             probes,compared,collisions,limited,hits,saved,added,peak,prefix,copyCmd,skip,pages})
      std::cout<<'\t'<<x;
    std::cout<<std::endl;
  }
};
using Heads=std::array<U,16384>;
struct Index {
  struct Link { U shape,off,next; };
  Heads head{};
  std::vector<Link> links;
  Stats c;
  U add(Words& dst,const U* src,U n,U op) {
    check((op==kOpAlpha || op==kOpMask) && n && n<=512 && n%(op==kOpMask?32:8)==0,"shape");
    ++c.queries;
    c.hashWords+=n;
    U& first=head[bucket(src,n)];
    U shape=(n<<4)|op;
    U depth=0;
    for(U id=first;id;) {
      if(depth++==16) { ++c.limited; break; } // safe miss even under collision flooding
      ++c.probes;
      auto& e=links[id-1];
      id=e.next;
      if(e.shape!=shape) continue;
      U i=0;
      for(;i<n;++i) {
        ++c.compared;
        if(dst[e.off+i]!=src[i]) break;
      }
      if(i==n) { ++c.hits; c.saved+=n; return e.off; }
      ++c.collisions;
    }
    check(dst.size()<=UINT32_MAX-n && dst.size()%8==0,"coverage address");
    U start=U(dst.size());
    dst.insert(dst.end(),src,src+n);
    c.added+=n;
    links.push_back({shape,start,first});
    first=U(links.size());
    return start;
  }
  void reset() {
    links.clear();
    head.fill(0);
    c.heads+=head.size();
  }
  static U width(U w) {
    U lo=(w>>4)&63,hi=(w>>10)&63;
    check(lo<=hi && lo%4==0 && hi%4==3,"cut");
    return (hi-lo+1)*((w&15)==kOpMask?8:2);
  }
  // Retarget an ordinary, disjoint command list. Never insert from dst.
  void compact(StripBuffer& b) {
    Words raw;
    raw.swap(b.data);
    for(size_t t=0;t<b.tiles.size();t+=4) {
      auto* h=&b.tiles[t];
      for(U j=0;j<h[1];++j) {
        ++c.scans;
        U* cmd=&b.commands[2*(h[0]+j)];
        U op=cmd[0]&15;
        if(op==kOpFill) continue;
        U n=width(cmd[0]);
        N a=N(h[2])+cmd[1];
        check(a+n<=raw.size(),"source overrun");
        cmd[1]=add(b.data,raw.data()+a,n,op);
      }
      h[2]=0;
    }
  }
  void memory(N extra=0) {
    c.peak=std::max(c.peak,sizeof(Index)+links.capacity()*sizeof(Link)+extra);
  }
};
struct Shared {
  Consume w;
  patch::Patch recovery;
  Index index;
  Heads retained;
  size_t count=0;
  StripBuffer make(const DisplayList& l,const std::vector<U>& tracks,bool initial) {
    auto& c=index.c;
    recovery.prepare(w,l,tracks,initial);
    auto& base=w.mix.parts[0].hybrid;
    if(initial) {
      index.compact(base);
      count=index.links.size();
      retained=index.head;
      c.heads+=2*retained.size(); // zero initialization + save
    } else {
      index.links.resize(count);
      index.head=retained;
      c.heads+=retained.size();
    }
    w.pages.bind(w.mix.parts,initial);
    Bits promoted;
    auto out=w.mix.assemble(l,promoted,true,w.plan,&w.pages);
    recovery.c.ordinary=w.plan.spanChecks;
    recovery.c.tests=w.plan.ownerTests;
    Words tail;
    tail.swap(out.commands);
    out.data=base.data; // paid again even if a mover replaces every cell
    c.prefix+=out.data.size();
    auto& prefix=w.pages.prefix;
    U border=U(prefix.size()/2);
    for(size_t t=0;t<out.tiles.size();t+=4) {
      auto* h=&out.tiles[t];
      U first=h[0];
      h[0]=U(out.commands.size()/2);
      check(!h[2],"nonzero base");
      if(!h[1]) continue;
      if(first<border) {
        check(h[1]<=border-first,"prefix range");
        auto it=prefix.begin()+2*first;
        out.commands.insert(out.commands.end(),it,it+2*h[1]);
        c.copyCmd+=h[1];
        continue;
      }
      for(U j=0;j<h[1];++j) {
        ++c.scans;
        auto cmd=tail.data()+2*(first-border+j);
        U op=cmd[0]&15,a=cmd[1];
        if(op!=kOpFill) {
          U n=Index::width(cmd[0]);
          if(a<base.data.size()) {
            check(N(a)+n<=base.data.size(),"clipped static bounds");
            ++c.skip;
          } else {
            U page=1;
            for(;page<6;++page) {
              ++c.pages;
              if(a<w.pages.base[page+1]) break;
            }
            check(page<6 && N(a)+n<=w.pages.base[page+1],"tail bounds");
            auto src=w.pages.data[page]->data()+(a-w.pages.base[page]);
            a=index.add(out.data,src,n,op);
          }
        }
        out.commands.push_back(cmd[0]);
        out.commands.push_back(a);
      }
    }
    index.memory(sizeof retained);
    c.segments=w.build.ordinary+w.build.second;
    c.built=w.build.partdata+recovery.c.words;
    return out;
  }
};
// Exercise a flat words stream in the same section order as overlay2d.
// Validation reads the packed addresses, not the original builder bases.
void pack(const StripBuffer& b,Stats& c) {
  Words flat;
  N size=b.tiles.size()+b.commands.size()+b.data.size()+b.simple.size()+b.complex.size();
  check(size<=UINT32_MAX,"stream address");
  flat.reserve(size);
  for(auto v:{&b.tiles,&b.commands,&b.data,&b.simple,&b.complex})
    flat.insert(flat.end(),v->begin(),v->end());
  std::vector<Paint> paints=b.paints;
  auto cmdBase=b.tiles.size(),dataBase=cmdBase+b.commands.size();
  check(cmdBase%4==0 && dataBase%2==0 && flat.size()==size && sizeof(Paint)==48,"section alignment");
  N seen=0;
  for(size_t t=0;t<b.tiles.size();t+=4) {
    auto h=flat.data()+t;
    check(N(h[0])+h[1]<=b.commands.size()/2,"command overrun");
    for(U j=0;j<h[1];++j) {
      ++seen;
      auto cmd=flat.data()+cmdBase+2*(h[0]+j);
      check((cmd[0]>>16)<paints.size(),"paint range");
      if((cmd[0]&15)==kOpFill) { check(!cmd[1],"fill offset"); continue; }
      N addr=N(h[2])+cmd[1];
      U n=Index::width(cmd[0]);
      check(addr%8==0 && addr+n<=b.data.size(),"misaligned or short payload");
      check(std::equal(flat.data()+dataBase+addr,flat.data()+dataBase+addr+n,b.data.data()+addr),"flat payload");
    }
  }
  check(seen*2==b.commands.size(),"unused commands");
  c.commands+=seen;
  c.coverage+=b.data.size();
  c.publication+=flat.size()+12*paints.size();
}
struct Study {
  Shared shared;
  Index fresh;
  Stats raw;
  void reset() {
    raw={}; fresh.c={}; shared.index.c={};
    shared.w.reset(); shared.recovery.c={};
  }
  void frame(const DisplayList& l,const std::vector<U>& tracks,bool initial) {
    StripBuffer out;
    if(!tracks.empty()) {
      out=shared.make(l,tracks,initial);
      pack(out,shared.index.c);
    }
    auto& mix=shared.w.mix;
    StripBuffer base;
    mix.stock.build(l,{},base);
    raw.segments+=base.stats.segments;
    raw.built+=base.data.size();
    pack(base,raw);
    auto& c=fresh.c;
    c.segments=raw.segments;
    c.built=raw.built;
    fresh.reset();
    StripBuffer dedup=base; // keep reference unmodified for comparison
    fresh.compact(dedup);
    fresh.memory();
    pack(dedup,c);
    canonical(base,dedup);
    check(base.paints==dedup.paints && base.commands.size()==dedup.commands.size(),"fresh metadata");
    Overlay ref;
    resolve(base,mix.pool,ref);
    for(auto* b:{&dedup,&out}) {
      if(b==&out && tracks.empty()) return;
      check(b->simple==base.simple && b->complex==base.complex,"lists");
      Overlay got;
      resolve(*b,mix.pool,got);
      auto equal=[](const auto& a,const auto& b) {
        return a.size()==b.size() && !std::memcmp(a.data(),b.data(),sizeof(a[0])*a.size());
      };
      check(equal(got.rgba,ref.rgba) && equal(got.alpha_at,ref.alpha_at) &&
            got.entity==ref.entity && got.overflows==ref.overflows,"flat resolve");
    }
    // Validation only: translate the stable current slots to active paint ranks.
    std::vector<U> rank(l.draws.size(),~0u);
    U active=0;
    for(size_t j=0;j<l.draws.size();++j) if(l.draws[j].color[3]>0 && !l.draws[j].path->empty()) {
      rank[j]=active;
      check(out.paints.at(j)==base.paints.at(active++),"live paint");
    }
    check(active==base.paints.size(),"active count");
    for(size_t i=0;i<out.commands.size();i+=2) {
      U r=rank.at(out.commands[i]>>16);
      check(r!=~0u,"inactive slot");
      out.commands[i]=(out.commands[i]&65535u)|(r<<16);
    }
    canonical(base,out);
  }
  void report(const char* label) {
    raw.out(label,"stock");
    fresh.c.out(label,"fresh");
    shared.index.c.out(label,"shared");
    shared.recovery.c.show(label);
    auto& p=shared.w.plan;
    std::cout<<label<<"\tmerge";
    for(N x:{p.heads,p.scans,p.skips,p.spanChecks,p.ownerTests,p.bytes}) std::cout<<'\t'<<x;
    std::cout<<std::endl;
    check(fresh.c.added==fresh.c.coverage && fresh.c.hashWords==fresh.c.saved+fresh.c.added,
          "fresh accounting");
    auto& s=shared.index.c;
    check(s.hashWords==s.saved+s.added,"shared accounting");
  }
};
// No track assumptions on the captured lists. Run only the two
// cold arms on preselected first, middle and last positions.
void captures(const char* math,const char* flat) {
  for(bool illustrated:{false,true}) {
    auto source=perf::pdl::read(illustrated?flat:math);
    check(source.frame_count==(illustrated?60:120),"capture length");
    Study p;
    for(U i:{0u,source.frame_count/2,source.frame_count-1}) {
      p.reset();
      auto l=perf::pdl::frame(source,i,1);
      check(l.width==1920 && l.height==1080,"capture dimensions");
      p.frame(l,{},true);
      auto label=std::string(illustrated?"flat":"math")+std::to_string(i);
      p.raw.out(label.c_str(),"stock");
      p.fresh.c.out(label.c_str(),"fresh");
    }
  }
}
void test() {
  // Equal hash and length, different payload, then a real hit. A
  // different span length and opcode cannot borrow the same address.
  Index index;
  Words a(32),b(32),data;
  b[30]=1; b[31]=0u-16777619u;
  check(bucket(a.data(),32)==bucket(b.data(),32),"not a collision");
  check(index.add(data,a.data(),32,kOpMask)==0,"first offset");
  check(index.add(data,b.data(),32,kOpMask)==32,"collision alias");
  check(index.add(data,a.data(),32,kOpMask)==0,"did not share identical payload");
  check(index.add(data,a.data(),8,kOpAlpha)==64,"length alias");
  check(index.add(data,a.data(),32,kOpAlpha)==72,"opcode alias");
  check(index.add(data,b.data(),32,kOpMask)==32 && data.size()==104,"lost chain");
  check(index.c.collisions>=2,"collision check absent");
  // Run the probe cap to exhaustion with distinct equal hashes.
  for(U i=2;i<=20;++i) {
    b[30]=i; b[31]=0u-i*16777619u;
    auto start=data.size();
    check(index.add(data,b.data(),32,kOpMask)==start,"collision cap aliased");
  }
  check(index.c.limited && index.add(data,a.data(),32,kOpMask)!=0,"expected harmless miss");
  {
    Study p;
    sheet::Program s;
    for(bool edit:{false,true}) {
      p.reset();
      for(U j=0;j<sheet::panels;++j) {
        U i=edit?(j*7+1)%sheet::panels:j;
        p.frame(s.bind(sheet::at(i,edit,false),false),s.track,!edit && !j);
      }
      p.report(edit?"edit":"original");
      check(p.fresh.c.hits && p.shared.index.c.skip && p.shared.index.c.copyCmd,"missing reuse");
    }
    auto l=s.bind(sheet::at(0,false,false),false);
    curve::Path lines;
    for(int y=1;y<l.height;y+=4)
      lines.move_to({-4,float(y)}).line_to({float(l.width+4),float(y)});
    l.draws.push_back({&lines,{},{.5f,0,0,.5f},FillRule::NonZero,5000});
    auto tracks=s.track;
    tracks.push_back(2);
    Study broad; // a new ordinal layout
    broad.frame(l,tracks,true);
    broad.report("wide");
  }
  // Small, independently jittered angled shapes. Cover every
  // static edge with a non-emitting moving line in the second pose.
  {
    Study p;
    Fixture f(512,128);
    std::mt19937 rng(37);
    auto jitter=[&] { return float(rng()%1024)/1024; };
    std::vector<U> tracks;
    for(int y=0;y<128;y+=4) for(int x=0;x<512;x+=4) {
      curve::Path path;
      path.move_to({x+.125f+jitter(),y+.125f+jitter()})
          .line_to({x+2.5f+jitter(),y+.125f+jitter()})
          .line_to({x+1.25f+jitter(),y+2.75f+jitter()}).close();
      f.add(std::move(path),U(tracks.size()+1),.75f);
      tracks.push_back(0);
    }
    curve::Path sweep;
    for(int y=1;y<128;y+=4)
      sweep.move_to({-4,float(y)}).line_to({516,float(y)});
    f.add(std::move(sweep),9999,0);
    tracks.push_back(1);
    p.frame(f.list,tracks,true);
    p.report("jitter");
    check(10*p.fresh.c.saved<p.raw.coverage,"expected poor reuse");
    p.reset();
    f.list.draws.back().color={.5f,0,0,.5f};
    p.frame(f.list,tracks,false);
    p.report("replace");
    check(p.shared.recovery.c.queries && p.shared.index.c.publication>p.raw.publication,"no stale prefix pressure");
  }
}
}
