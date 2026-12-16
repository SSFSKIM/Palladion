// Compiled shot vs fresh spans: exact inside this model, never substitutes an engine key.
#include "coverage.h"
#include <sys/resource.h>
#include <unordered_map>
#include <numeric>
#include <random>

using namespace model;
using Pixels=vector<U>;
using Active=map<U,L>; // draw order => mask
using Sums=array<L,3>;
using Recipe=vector<L>; // sorted stack index:population
struct Hash {
  size_t operator()(const Recipe& a) const {
    L h=a.size(); for(L k:a) h=(h^k)*0x9e3779b185ebca87ull+(h>>23); return h;
  }
};
struct Cost : Stats {
  L pieces=0, visits=0, splitTests=0, links=0, weights=0, liveMax=0;
  L direct=0, pixel=0, edge=0, rowSort=0, maxFrameEvents=0;
  L localLinks=0, localExpr=0, localWeights=0, freshMax=0;
  L readRuns=0, storedRuns=0, rawRuns=0, rawSaved=0, equalRows=0;
  L adjacentTiles=0, revisionTiles=0;
};
struct Snapshot {
  vector<U> style;
  vector<Paint> ink;
  RGB bg;
};
// Independent per-sample control: no split/merge state, no expression intern.
[[maybe_unused]] static Sums direct(const Snapshot& s,const Active& active) {
  Sums sum{};
  bool solid=true;
  for(auto [d,m]:active) solid &= m==full;
  for(int k=0;k<(solid?1:64);++k) {
    RGB c=s.bg;
    for(auto [d,m]:active) if((m>>k)&1) c=over(c,s.ink.at(d));
    for(int i=0;i<3;++i) sum[i]+=c[i]*(solid?64:1);
  }
  return sum;
}

struct Link { U back,style; };
struct Row {
  vector<uint16_t> end;
  vector<U> token;
  void append(int x,U id) {
    if(token.empty() || token.back()!=id) { end.push_back(x); token.push_back(id); }
    else end.back()=x;
  }
  bool operator==(const Row&) const = default;
  void expand(U* out,const vector<U>& words) const {
    int start=0;
    for(size_t i=0;i<end.size();++i) {
      fill(out+start,out+end[i],words.at(token[i]));
      start=end[i];
    }
  }
};

struct Grammar {
  map<pair<U,U>,U> slots;
  vector<Link> stacks={{0,0}};
  unordered_map<L,U> links;
  unordered_map<Recipe,U,Hash> index;
  vector<Recipe> expr;
  vector<U> usedStack={0}, usedExpr;
  U generation=0;
  vector<Row> bank;
  vector<vector<U>> address;
  L slotsBytes=0, exprBytes=0, rowBytes=0;
  Cost c;

  static Paint colour(const List& l,U key,U alpha,bool edit) {
    U rgba=l.inks.at(key).rgba;
    if(edit) {
      U next=rgba&0xff000000;
      for(int i=0;i<3;++i) {
        U v=(rgba>>(8*i))&255;
        next |= ((v*v+29*key+41+17*i)&255)<<(8*i);
      }
      rgba=next;
    }
    return paint(rgba,bit_cast<float>(alpha),false);
  }
  Snapshot prepare(const List& l,U f,bool edit,Sweep& sweep) {
    Snapshot s;
    s.bg=paint(l.h.bg,1,false).c;
    s.ink.resize(l.draws.size()); s.style.resize(l.draws.size());
    for(U draw=0; draw<l.draws.size(); ++draw) {
      auto d=l.draws[draw]; auto g=l.groups.at(f*l.h.ng+d.group);
      ++sweep.st.scanned;
      U a=bit_cast<U>(d.alpha*g.alpha);
      auto p=colour(l,d.paint,a,edit);
      if(!p.a) continue;
      ++sweep.st.draws;
      s.ink[draw]=p;
      auto [it,ins]=slots.try_emplace({d.paint,a},U(slots.size()));
      if(ins) slotsBytes+=8;
      s.style[draw]=it->second;
      sweep.flatten(l,d,g.m);
      sweep.finish(draw,d.rule);
    }
    return s;
  }
  U push(U p,U ink) {
    ++c.links;
    auto [it,isNew]=links.try_emplace((L(p)<<32)|ink,U(stacks.size()));
    U id=it->second;
    if(isNew) { stacks.push_back({p,ink}); usedStack.push_back(0); }
    return id;
  }
  struct Part { L mask; U stack; };
  U classify(const Snapshot& s,const Active& a) {
    ++c.pieces;
    Part parts[64]={{full,0}};
    int n=1;
    auto first=a.begin();
    // Drop wholly occluded prefixes only if the paint is guaranteed opaque across revisions.
    for(auto r=a.rbegin();r!=a.rend();++r) {
      ++c.visits;
      if(r->second==full && s.ink[r->first].a==one) { first=prev(r.base()); break; }
    }
    for(auto it=first;it!=a.end();++it) {
      auto [d,m]=*it;
      ++c.direct;
      bool opaque=s.ink[d].a==one;
      U slot=s.style[d];
      int stop=n;
      c.splitTests+=stop;
      for(int i=0;i<stop;++i) {
        auto [old,back]=parts[i];
        if(!(old&m)) continue;
        if(old&~m) {
          assert(n<64); parts[n++]={old&~m,back};
        }
        parts[i]={old&m,push(opaque?0:back,slot)};
      }
    }
    c.liveMax=max<L>(c.liveMax,n);
    Recipe q;
    for(int i=0;i<n;++i)
      q.push_back((L(parts[i].stack)<<8)|U(popcount(parts[i].mask)));
    sort(q.begin(),q.end());
    size_t out=0;
    for(auto word:q) {
      if(out && (q[out-1]>>8)==(word>>8)) q[out-1]+=word&255;
      else q[out++]=word;
    }
    q.resize(out); c.weights+=out;
    auto [it,isNew]=index.try_emplace(q,U(expr.size()));
    if(isNew) {
      exprBytes+=4+5*q.size();
      expr.push_back(move(q)); usedExpr.push_back(0);
    }
    U id=it->second;
    if(usedExpr[id]!=generation) {
      ++c.localExpr; c.localWeights+=expr[id].size(); usedExpr[id]=generation;
      for(auto item:expr[id]) {
        for(U j=item>>8;j && usedStack[j]!=generation;j=stacks[j].back) {
          usedStack[j]=generation; ++c.localLinks;
        }
      }
    }
    return id;
  }
  // Evaluate the whole shot once. Re-evaluate once per new palette, without the masks.
  static Sums value(const Recipe& q,const vector<RGB>& colours) {
    Sums ret{};
    for(L item:q) {
      const auto& rgb=colours.at(item>>8);
      for(int k=0;k<3;++k) ret[k]+=rgb[k]*(item&255);
    }
    return ret;
  }
  vector<U> evaluate(const List& l,bool edit,vector<Sums>* exact=nullptr) const {
    vector<Paint> paints(slots.size());
    for(auto [pair,id]:slots) paints[id]=colour(l,pair.first,pair.second,edit);
    vector<RGB> colours={paint(l.h.bg,1,false).c};
    for(U i=1;i<stacks.size();++i) {
      auto [j,k]=stacks[i]; colours.push_back(over(colours.at(j),paints.at(k)));
    }
    vector<U> words;
    for(auto& q:expr) {
      auto sums=value(q,colours);
      if(exact) exact->push_back(sums);
      words.push_back(pack(sums));
    }
    return words;
  }
  template<class Fn>
  static void visit(Sweep& sweep,Fn fn) {
    for(int y=0;y<sweep.h;++y) {
      auto& row=sweep.rows[y];
      sweep.st.events+=row.size();
      sweep.st.peakEvents=max<L>(sweep.st.peakEvents,row.size());
      sort(row.begin(),row.end(),[](Event a,Event b){return a.x<b.x;});
      Active active;
      int last=0;
      for(auto [x,d,m]:row) {
        if(x!=last) fn(y,last,x,active);
        if(!m) active.erase(d);
        else active[d]=m;
        last=x;
      }
      assert(active.empty());
      if(last<sweep.w) fn(y,last,sweep.w,active);
    }
  }
  void compile(const List& l,U frame,int w,int h) {
    Sweep sweep(w,h,c);
    auto s=prepare(l,frame,false,sweep);
    ++generation;
    auto beforeLinks=c.localLinks,beforeWeights=c.localWeights,beforeExpr=c.localExpr;
    vector<Row> rows(h);
    for(auto& row:sweep.rows) c.rowSort+=row.size()*bit_width(row.size());
    auto beforeEvents=c.events;
    visit(sweep,[&](int y,int x,int end,const Active& a){
      c.pixel+=(end-x)*a.size();
      for(auto [d,m]:a) c.edge+=(m!=full);
      rows[y].append(end,classify(s,a));
    });
    c.maxFrameEvents=max(c.maxFrameEvents,c.events-beforeEvents);
    c.freshMax=max(c.freshMax,8*(c.localLinks-beforeLinks)+5*(c.localWeights-beforeWeights)+4*(c.localExpr-beforeExpr));
    vector<U> refs;
    for(int y=0;y<h;++y) {
      auto& row=rows[y];
      assert(row.end.back()==w);
      c.readRuns+=row.end.size();
      if(!address.empty() && bank[address.back()[y]]==row) {
        refs.push_back(address.back()[y]); ++c.equalRows;
      } else {
        refs.push_back(U(bank.size()));
        c.storedRuns+=row.end.size(); rowBytes+=4+6*row.end.size();
        bank.push_back(move(row));
      }
    }
    address.push_back(move(refs)); rowBytes+=4*h;
  }
  L bytes() const { return slotsBytes+8*links.size()+exprBytes+rowBytes+8; }
  void releaseConstruction() {
    decltype(index)().swap(index); decltype(links)().swap(links);
    usedStack.clear(); usedExpr.clear();
  }
};

#ifndef FINITE_STUDY
#include "volume.h"

// Cost the immutable 4x4 picture layout of 3707c1524 on our own packed output.
// A page changes iff a logical tile does: new nonuniform tiles never alias.
static L dirty(const Pixels& a,const Pixels& b,int w,int h,L* book=nullptr) {
  L n=0, tiles=0;
  int cols=(w+31)/32;
  vector<uint8_t> pages(cols*((h+31)/32));
  for(int y=0;y<h;y+=4) for(int x=0;x<w;x+=4) {
    bool d=a.empty();
    for(int j=y;j<y+4 && !d;++j) d=!equal(a.begin()+j*w+x,a.begin()+j*w+x+4,b.begin()+j*w+x);
    n+=d;
    if(d && book) {
      pages[y/32*cols+x/32]=1;
      bool uniform=true;
      for(int j=y;j<y+4;++j) for(int k=x;k<x+4;++k) uniform &= b[j*w+k]==b[y*w+x];
      tiles+=!uniform;
    }
  }
  if(book) *book+=pages.size()*4+256*count(pages.begin(),pages.end(),1)+64*tiles;
  return n;
}
static void check(List& l,int w,int h,vector<U> frames,const char* name) {
  Grammar g;
  auto& c=g.c;
  L cap=16<<20, admitted=0, costFailure=0;
  cout<<name<<" "<<w<<" n="<<frames.size()<<" first="<<frames.front()<<" last="<<frames.back()<<endl;
  for(U f:frames) {
    g.compile(l,f,w,h);
    if(g.bytes()<=cap) ++admitted;
    else if(!costFailure) costFailure=g.bytes();
    assert(g.bytes()<192u<<20);
  }
  L stacks=g.links.size(),bytes=g.bytes();
  cout<<"scan="<<c.scanned<<" visible="<<c.draws<<" segments="<<c.segments<<" crossings="<<c.crossings
      <<" drawRuns="<<c.runs<<" events="<<c.events<<" peakRow="<<c.peakEvents
      <<" maxFrameEvents="<<c.maxFrameEvents<<" sortScale="<<c.sortBound<<"+"<<c.rowSort<<endl;
  cout<<"pxLayers="<<c.pixel<<" intervals="<<c.pieces<<" directLayers="<<c.direct
      <<" partial="<<c.edge<<" maxParts="<<c.liveMax<<" prefixChecks="<<c.visits
      <<" splitTests="<<c.splitTests<<" internLinks="<<c.links<<" internTerms="<<c.weights<<endl;
  cout<<"fresh="<<c.localLinks<<","<<c.localExpr<<","<<c.localWeights<<" maxB="<<c.freshMax
      <<" shot="<<stacks<<","<<g.expr.size()<<","<<(g.exprBytes-4*g.expr.size())/5
      <<" slots="<<g.slots.size()<<" exprB="<<g.exprBytes<<" rowB="<<g.rowBytes<<" payloadB="<<bytes
      <<" admitted16="<<admitted<<" firstOverflowB="<<costFailure<<endl;
  cout<<"runs="<<c.readRuns<<" stored="<<c.storedRuns<<" sameRows="<<c.equalRows
      <<" outputB="<<4ull*w*h*frames.size()<<" wordsB="<<4*g.expr.size()<<endl;
  g.releaseConstruction();
  vector<Sums> baseSums,editSums;
  auto base=g.evaluate(l,false,&baseSums),edit=g.evaluate(l,true,&editSums);
  volume(l,w,h,frames,g,baseSums,editSums);
  // Shuffle all queries; a revision has no access to any old picture or draw masks.
  vector<U> order(frames.size()); iota(order.begin(),order.end(),0);
  shuffle(order.begin(),order.end(),mt19937(42));
  Pixels got(w*h),ref(w*h),prev;
  vector<Row> lastRow(h);
  Stats oracle;
  // Fresh, independent per-sample resolve at each position, in shuffled order.
  // Check temporal controls in chronological order separately via expansion.
  L mismatch=0, editCount=0;
  L localBytes=0, localStacks=0, localExpr=0, maxLocalBytes=0;
  for(U pos:order) {
    Sweep sweep(w,h,oracle);
    Grammar fresh;
    ++fresh.generation;
    auto a=fresh.prepare(l,frames[pos],false,sweep);
    auto b=a;
    for(U i=0;i<l.draws.size();++i) if(a.ink[i].a) {
      auto d=l.draws[i]; float alpha=d.alpha*l.groups[frames[pos]*l.h.ng+d.group].alpha;
      b.ink[i]=Grammar::colour(l,d.paint,bit_cast<U>(alpha),true);
    }
    Pixels after(w*h);
    vector<Row> localRows(h);
    vector<U> cursor(h);
    Grammar::visit(sweep,[&](int y,int x,int end,const Active& active){
      auto aa=direct(a,active),bb=direct(b,active);
      fill(ref.begin()+y*w+x,ref.begin()+y*w+end,pack(aa));
      fill(after.begin()+y*w+x,after.begin()+y*w+end,pack(bb));
      const auto& row=g.bank.at(g.address.at(pos).at(y));
      auto i=cursor[y];
      assert(row.end.at(i)>=end);
      assert(baseSums.at(row.token.at(i))==aa && editSums.at(row.token.at(i))==bb);
      if(row.end[i]==end) ++cursor[y];
      localRows[y].append(end,fresh.classify(a,active));
    });
    auto local=fresh.evaluate(l,false), revision=fresh.evaluate(l,true);
    for(int y=0;y<h;++y) localRows[y].expand(got.data()+y*w,local);
    assert(got==ref);
    for(int y=0;y<h;++y) localRows[y].expand(got.data()+y*w,revision);
    assert(got==after);
    localBytes+=fresh.bytes(); maxLocalBytes=max(maxLocalBytes,fresh.bytes());
    localStacks+=fresh.links.size(); localExpr+=fresh.expr.size();
    for(int y=0;y<h;++y) g.bank.at(g.address.at(pos).at(y)).expand(got.data()+y*w,base);
    assert(got==ref);
    for(int y=0;y<h;++y) g.bank.at(g.address.at(pos).at(y)).expand(got.data()+y*w,edit);
    assert(got==after);
    for(int i=0;i<w*h;++i) mismatch+=got[i]!=ref[i]; // stale palette negative
    editCount+=got!=ref; c.revisionTiles+=dirty(ref,got,w,h);
  }
  assert(mismatch && editCount==frames.size() && localExpr==c.localExpr);
  cout<<"localDictB="<<localBytes<<" maxLocalDictB="<<maxLocalBytes<<" localStackTotal="<<localStacks
      <<" localExprTotal="<<localExpr<<endl;
  L history=0, newRows=0;
  for(U pos=0;pos<frames.size();++pos) {
    for(int y=0;y<h;++y) {
      auto& row=g.bank[g.address[pos][y]];
      row.expand(got.data()+y*w,base);
      Row raw;
      for(size_t i=0;i<row.end.size();++i) raw.append(row.end[i],base[row.token[i]]);
      c.rawRuns+=raw.end.size();
      if(raw==lastRow[y]) c.rawSaved+=raw.end.size();
      else ++newRows;
      lastRow[y]=move(raw);
    }
    c.adjacentTiles+=dirty(prev,got,w,h,&history);
    prev=got;
  }
  rusage usage{}; getrusage(RUSAGE_SELF,&usage);
  cout<<"checkedB="<<8ull*w*h*frames.size()<<" stalePixels="<<mismatch
      <<" editTiles="<<c.revisionTiles<<" adjacentTilesInclCold="<<c.adjacentTiles
      <<" allTiles="<<L(w)*h*frames.size()/16<<" finalRuns="<<c.rawRuns
      <<" savedRuns="<<c.rawSaved<<" historyB="<<history
      <<" rawSpanB="<<4*(1+frames.size()*h+newRows)+6*(c.rawRuns-c.rawSaved)
      <<" processHighKiB="<<usage.ru_maxrss<<endl;
}

void witness() {
  // The same two popcounts, but overlapping vs disjoint. Swapping sample
  // labels without changing the intersection must not change the recipe.
  Grammar g;
  g.generation=1;
  Snapshot s{{0,1},{Paint{{one,0,0},one},Paint{{0,0,one},one}},RGB{}};
  L left=0xffffffff,right=full^left;
  Active join{{0,left},{1,left}},apart{{0,left},{1,right}},swap{{0,right},{1,left}};
  auto a=g.classify(s,join),b=g.classify(s,apart);
  assert(a!=b && b==g.classify(s,swap));
  assert(pack(direct(s,join))==0xff800000 && pack(direct(s,apart))==0xff800080);
  vector<RGB> colours{s.bg};
  for(U i=1;i<g.stacks.size();++i) {
    auto [j,k]=g.stacks[i]; colours.push_back(over(colours[j],s.ink[k]));
  }
  assert(Grammar::value(g.expr[a],colours)==direct(s,join));
  assert(Grammar::value(g.expr[b],colours)==direct(s,apart));
}

int main(int argc,char** argv) {
  assert(argc==3);
  witness();
  List math(argv[1]), art(argv[2]);
  assert(math.h.frames==120 && art.h.frames==60);
  vector<U> all(120); iota(all.begin(),all.end(),0);
  check(math,1920,1080,all,"math");
  check(art,1920,1080,{0,1,2,3,4,5,6,7,8,9,10,11},"parallax");
}
#endif
