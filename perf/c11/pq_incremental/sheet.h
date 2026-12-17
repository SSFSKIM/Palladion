// Generated contact-sheet study: one valid, immutable scene and pool of
// screen-space queries, opening sample only. No dependence on a prior raster.
#include <memory>
namespace palladion::render::tier0::point::sheet {
constexpr U panels=16,count=4096+256,groups=3;
using IDs=std::vector<U>;
struct Motion {
  float dx=0,dy=0;
  bool on=true;
  bool operator==(const Motion& v) const {
    return std::bit_cast<U>(dx)==std::bit_cast<U>(v.dx) &&
           std::bit_cast<U>(dy)==std::bit_cast<U>(v.dy) && on==v.on;
  }
};
struct Pose {
  std::array<Motion,groups> move{};
  U label=0;
};
struct Program {
  Fixture f{1920,1080};
  std::array<XY,count> q{};
  std::vector<U> track;
  Program() {
    Trial::backdrop(f);
    check(f.list.draws.size()==2513,"changed opening");
    // Authored bindings. Tracks overlap and are not contiguous in paint order.
    for(U i=0;i<f.list.draws.size();++i) {
      U g=0;
      if(i && i<=2000 && i%83==0) g=1;
      if(i && i<=2000 && i%109==0) g=2;
      if(i==2511) g=1;
      if(i==2512) g=2;
      track.push_back(g);
    }
    U at=0;
    for(int j=0;j<16;++j) for(int i=0;i<16;++i) q[at++]={960+i,536+j};
    std::mt19937 rng(11);
    while(at<count) {
      int x=rng()%1920,y=rng()%1080;
      q[at++]={x,y};
    }
  }
  U entity(U ordinal,const Pose& p) const {
    if(!ordinal) return 0;
    auto i=ordinal-1;
    if(p.label && i==2512) return 0; // covered, explicitly no entity
    return f.list.draws[i].entity+p.label;
  }
  DisplayList bind(const Pose& p,bool ordinal) const {
    auto l=f.list;
    for(U i=0;i<l.draws.size();++i) {
      auto& d=l.draws[i];
      auto m=p.move[track[i]];
      d.transform=curve::Affine::translate(m.dx,m.dy);
      if(!m.on) d.color={};
      if(!ordinal) d.entity=entity(i+1,p);
      else d.entity=i+1;
    }
    return l;
  }
};
struct Price {
  N calls=0,draws=0,flats=0,segs=0,pieces=0,events=0,comparisons=0,workspace=0;
  N probes=0,hits=0,evictions=0,writes=0,reads=0,merged=0,bypass=0;
  N bound=0,labels=0,discovery=0;
  IDs cold(const Program& s,const DisplayList& l,ThreadPool& pool) {
    bound+=l.draws.size();
    Batch b;
    auto ids=b.pick(l,{},pool,s.q);
    ++calls; draws+=b.draws; flats+=b.flats; segs+=b.segs; pieces+=b.pieces;
    events+=b.events; comparisons+=b.comparisons;
    workspace=std::max(workspace,b.workspace);
    return ids;
  }
  void print(const char* stage,const char* arm,N retained) const {
    std::cout<<stage<<'\t'<<arm;
    for(auto n:{calls,draws,flats,segs,pieces,events,comparisons,workspace,probes,hits,evictions,writes,reads,merged,bypass,bound,labels,discovery,retained})
      std::cout<<'\t'<<n;
    std::cout<<std::endl;
  }
};
struct Plan {
  const Program& s;
  bool split;
  Price price{};
  using Key=std::array<Motion,groups>;
  struct Record {
    Key key;
    std::array<uint16_t,count> winner;
  };
  std::array<Record,groups*panels> bank;
  std::array<U,groups> used{},hand{};
  // Ordered lists of immutable source slots. No program pointers enter
  // the key: the plan cannot outlive or switch its source or queries.
  std::array<std::array<uint16_t,4096>,groups> members;
  std::array<U,groups> length{};
  bool indexed=false;
  Plan(const Program& source,bool parts):s(source),split(parts) {}
  IDs run(const Pose& p,ThreadPool& pool) {
    if(split && !indexed) {
      check(s.track.size()<=members[0].size(),"binding plan too large");
      for(U i=0;i<s.track.size();++i) {
        ++price.discovery;
        U g=s.track[i];
        members[g][length[g]++]=uint16_t(i);
      }
      indexed=true;
    }
    U n=split?groups:1;
    U capacity=split?panels:groups*panels;
    std::array<Record*,groups> live{};
    bool found=false;
    for(U g=0;g<n;++g) {
      for(U i=0;i<used[g];++i) {
        ++price.probes;
        Record& e=bank[g*capacity+i];
        if(split ? p.move[g]==e.key[g] : p.move==e.key) {
          live[g]=&e;
          found=true;
          ++price.hits;
          break;
        }
      }
    }
    // Bootstrap all tracks once. If all keys subsequently miss,
    // decline three solves and do one fresh solve without insertion.
    if(split && !found && used[0]) {
      ++price.bypass;
      return price.cold(s,s.bind(p,false),pool);
    }
    for(U g=0;g<n;++g) if(!live[g]) {
      U pos;
      if(used[g]<capacity) pos=used[g]++;
      else {
        ++price.evictions;
        pos=hand[g];
        hand[g]=(pos+1)%capacity;
      }
      Record& e=bank[g*capacity+pos];
      e.key=p.move;
      DisplayList l{s.f.list.width,s.f.list.height,{}};
      if(!split) l=s.bind(p,true);
      else {
        auto m=p.move[g];
        if(m.on) {
          l.draws.reserve(length[g]);
          for(U j=0;j<length[g];++j) {
            U i=members[g][j];
            auto d=s.f.list.draws[i];
            d.entity=i+1;
            d.transform=curve::Affine::translate(m.dx,m.dy);
            l.draws.push_back(d);
          }
        }
      }
      if(l.draws.empty()) e.winner.fill(0);
      else {
        auto v=price.cold(s,l,pool);
        std::copy(v.begin(),v.end(),e.winner.begin());
      }
      price.writes+=count;
      live[g]=&e;
    }
    IDs out(count);
    for(U i=0;i<count;++i) {
      U ordinal=live[0]->winner[i];
      for(U g=1;g<n;++g) ordinal=std::max(ordinal,U(live[g]->winner[i]));
      price.reads+=n;
      price.merged+=n-1;
      ++price.labels;
      out[i]=s.entity(ordinal,p);
    }
    return out;
  }
};
Pose at(U i,bool edit,bool global) {
  Pose p;
  p.move[1]={.375f*i,-.25f*i};
  p.move[2]={-.75f*i,.3125f*i};
  if(edit) {
    if(i>=3 && i<=12) {
      p.move[2].dx+=5.125f;
      p.move[2].dy-=1.25f;
    }
    if(i==6 || i==11) p.move[2].on=false;
    if(i==1 || i==8) p.label=10000;
  }
  if(global) for(auto& m:p.move) {
    m.dx+=i*.875f+(edit?.125f:0);
    m.dy+=i*.25f+(edit?-.125f:0);
  }
  return p;
}
void activation() {
  // No movement, no relabel: dropping the top stack entry exposes
  // the previous one, then both earlier keys reappear unchanged.
  const Program s;
  Trial t;
  auto plan=std::make_unique<Plan>(s,true);
  for(bool visible:{true,false,true}) {
    Pose p;
    p.move[2].on=visible;
    auto got=plan->run(p,t.pool);
    auto l=s.bind(p,false);
    t.builder.build(l,{},t.b);
    resolve(t.b,t.pool,t.truth);
    for(U k=0;k<count;++k) {
      auto [x,y]=s.q[k];
      check(got[k]==t.truth.entity[y*t.b.width+x],"stale activity");
    }
    check(got[5*16+11]==(visible?3511u:3510u),"not exposing the original stack");
  }
  check(plan->price.hits==5,"lost A/B/A state");
}
void study(bool global) {
  const Program s;
  Trial t;
  auto whole=std::make_unique<Plan>(s,false);
  auto split=std::make_unique<Plan>(s,true);
  std::array<IDs,panels> prior;
  for(bool edit:{false,true}) {
    const char* stage=global?(edit?"pan_edit":"pan"):(edit?"local_edit":"local");
    Cost strip,scalar;
    Price fresh;
    split->price=whole->price=Price{};
    N commands=0,words=0,segments=0,changes=0,renamed=0,motion=0,removed=0,zero=0;
    for(U j=0;j<panels;++j) {
      U i=edit?(j*7+1)%panels:j;
      auto p=at(i,edit,global);
      auto got=split->run(p,t.pool);
      auto old=whole->run(p,t.pool);
      // These independent controls are built after both answers.
      auto l=s.bind(p,false);
      auto direct=fresh.cold(s,l,t.pool);
      t.builder.build(l,{},t.b);
      resolve(t.b,t.pool,t.truth);
      if(!i && !edit) check(t.b.stats.segments==10052 && t.b.stats.commands==71901,"frozen opening");
      segments+=t.b.stats.segments;
      commands+=t.b.stats.commands;
      words+=t.b.data.size();
      auto ready=grouped(t.b,s.q,strip);
      check(got==direct && got==old && got==ready && got.size()==count,"strategy disagreement");
      for(U k=0;k<count;++k) {
        auto [x,y]=s.q[k];
        check(got[k]==t.truth.entity[y*t.b.width+x],"fresh ID mismatch");
        check(got[k]==point_id(t.b,x,y,scalar),"scalar ID mismatch");
        if(edit && got[k]!=prior[i][k]) {
          ++changes;
          if(!global) {
            if(i==1) ++renamed;
            if(!p.label && p.move[2].on) ++motion;
            if(!p.move[2].on) ++removed;
            if(!got[k]) ++zero;
          }
        }
      }
      if(!edit) prior[i]=std::move(got);
    }
    auto& a=whole->price;
    auto& b=split->price;
    fresh.print(stage,"fresh",0);
    a.print(stage,"whole",sizeof(Plan));
    b.print(stage,"split",sizeof(Plan));
    std::cout<<"strip\t"<<stage;
    for(auto v:{segments,commands,words,strip.queries,strip.headers,strip.commands,strip.offsets,
                strip.alpha,strip.mask,strip.paints,strip.ids,strip.compares,changes,renamed,motion,removed,zero})
      std::cout<<'\t'<<v;
    std::cout<<std::endl;
    std::cout<<"scalar\t"<<stage;
    for(auto v:{scalar.queries,scalar.headers,scalar.commands,scalar.offsets,scalar.alpha,scalar.mask,
                scalar.paints,scalar.ids,scalar.max_scan}) std::cout<<'\t'<<v;
    std::cout<<std::endl;
    if(edit && !global) {
      check(renamed && motion && removed && zero && a.hits==6,"whole coverage reuse or stale ID");
      check(b.segs*10<a.segs && b.hits>=32,"missed shared work across edit");
    }
    if(!edit && !global) check(b.segs*5<fresh.segs && b.hits>=15,"repeated static draw");
    if(global) check(b.segs<=fresh.segs+fresh.segs/8 && b.bypass>=panels-1,"failed incoherent admission");
    check(sizeof(Plan)<=524288,"retention");
  }
}
}
#ifdef PQ_DUAL
#include "dual.h"
#else
int main() {
  try {
    using namespace palladion::render::tier0::point::sheet;
    activation(); study(false); study(true);
  } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
#endif
