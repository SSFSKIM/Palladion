// A scanline is a sparse derivative, not a per-pixel draw list.
#define WIND_STUDY
#include "lattice.cpp"
using Digits=array<L,16>;
struct Counts {
  L lanes=0,side=0,project=0,fallback=0,skipped=0;
  L updates=0,words=0,nonsingle=0,scans=0,scatters=0,adds=0,fullAdds=0;
  L touched=0,rows=0,records=0,multiPeak=0,maxRow=0,maxBand=0,depth=0;
};
struct Record { int x; L mask; bool operator==(const Record&) const = default; };
struct Entry {
  L single=0;
  int sign=0;
  U slot=0;
};
struct RowDelta {
  int w;
  vector<Entry> entry;
  vector<L> present;
  vector<Digits> multi;
  int n=0,first=0,last=0;
  Counts c;
  explicit RowDelta(int width):w(width),entry(w+1),present(w/64+1){}
  void reset(U bound,bool evenOdd) {
    ++c.rows;
    n=evenOdd?1:int(bit_width(bound));
    assert(n>0 && n<=16);
    first=w; last=0; multi.clear();
    c.maxBand=max<L>(c.maxBand,bound); c.depth=max<L>(c.depth,n);
  }
  void apply(Digits& a,L v,int sign) {
    for(int j=0;j<n && v;++j) {
      ++c.adds;
      L carry=v&(sign>0?a[j]:~a[j]);
      a[j]^=v; v=carry;
    }
  }
  void put(int x,L v,int sign) {
    if(!v) return;
    ++c.updates;
    auto& cell=entry[x];
    if(!cell.single) {
      cell.single=v; cell.sign=sign;
      present[x/64]|=L(1)<<(x%64);
      first=min(first,x); last=max(last,x);
      ++c.touched;
    } else {
      if(cell.sign) {
        cell.slot=multi.size(); multi.emplace_back();
        ++c.nonsingle;
        apply(multi.back(),cell.single,cell.sign); cell.sign=0;
      }
      apply(multi[cell.slot],v,sign);
    }
  }
  void emit(vector<Record>& records) {
    Digits accum{};
    L mask=0,dirty=0;
    c.multiPeak=max<L>(c.multiPeak,multi.size());
    for(int tile=first/64;tile<=last/64;++tile) {
      ++c.scans;
      for(L b=present[tile];b;b&=b-1) {
        int x=64*tile+countr_zero(b);
        ++dirty;
        auto& cell=entry[x];
        if(cell.sign) apply(accum,cell.single,cell.sign);
        else {
          L carry=0;
          for(int j=0;j<n;++j) {
            ++c.fullAdds;
            L a=accum[j],v=multi[cell.slot][j];
            accum[j]=a^v^carry;
            carry=(a&v)|((a^v)&carry);
          }
        }
        cell={};
        L next=0;
        for(int j=0;j<n;++j) next|=accum[j];
        c.words+=n;
        if(mask!=next) {
          records.push_back({x,next}); mask=next; ++c.records;
        }
      }
      present[tile]=0;
    }
    assert(mask==0);
    c.maxRow=max(c.maxRow,dirty);
  }
};

struct SweepTrial {
  int w,h;
  Field<8,32> field;
  Summary stats;
  Directions testOnly;
  RowDelta directPath,compiled;
  vector<L> bucket;
  vector<int> occupied;
  vector<array<int,64>> scalar;
  vector<int> seen;
  vector<bool> used;
  vector<vector<U>> bandEdges;
  vector<int> rowIds;
  vector<Record> fresh,candidate;
  L edges=0,edgeRows=0,events=0,active=0,maxEvents=0,maxPerRow=0,headers=0,spans=0;
  L changed=0,rawB=0;
  vector<pair<Pixels,Pixels>> check;
  explicit SweepTrial(int width):w(width),h(w*9/16),
    directPath(w),compiled(w),bucket(w+1),scalar(w+1),used(w+1),bandEdges(h){}
  void lane(RowDelta& dest,const LineTest& e,int y,L bits,bool reference) {
    // One signed update per distinct x of this edge in this row, not per sample.
    while(bits) {
      int k=countr_zero(bits); bits&=bits-1;
      int Y=y*1024+sy(k);
      if(reference && (Y<e.a.y || Y>=e.b.y)) continue;
      ++dest.c.lanes;
      I num=(e.a.x-8*xs[k])*e.dy+(Y-e.a.y)*e.dx;
      int x=clamp(1+down(num,1024*e.dy),0,w);
      if(reference) {
        if(!used[x]) {seen.push_back(x); used[x]=true;}
        scalar[x][k]+=e.dir;
      }
      if(!bucket[x]) occupied.push_back(x);
      bucket[x]|=L(1)<<k;
    }
    for(int col:occupied) {
      ++dest.c.scatters; dest.put(col,bucket[col],e.dir); bucket[col]=0;
    }
    occupied.clear();
  }
  void transfer(const LineTest& e,int cell,int y) {
    int Y=y*1024;
    L range=above(e.a.y-Y)&~above(e.b.y-Y);
    if(!range) return;
    auto& c=compiled.c;
    ++c.project;
    I xa=e.a.x*e.dy+(max(Y,e.a.y)-e.a.y)*e.dx;
    I xb=e.a.x*e.dy+(min(Y+1024,e.b.y)-e.a.y)*e.dx;
    int lo=max(0,down(min(xa,xb),1024*e.dy));
    int hi=min(w-1,down(max(xa,xb),1024*e.dy));
    if(lo>hi) {
      ++c.skipped;
      compiled.put(lo>=w?w:0,range,e.dir); return;
    }
    // Charge the failed selection, then emit exactly as in the direct arm.
    if(2*(hi-lo+1)>=popcount(range)) {
      ++c.fallback;
      lane(compiled,e,y,range,false); return;
    }
    L previous=0;
    for(int x=lo;x<=hi && previous!=range;++x) {
      ++c.side;
      Prepared v(e,x*1024,Y);
      int tests;
      L hits=v.field(cell,field,stats,tests);
      assert((previous&~hits)==0);
      compiled.put(x,hits^previous,e.dir); previous=hits;
    }
    compiled.put(hi+1,range^previous,e.dir);
  }
  void checkRow(bool odd) {
    sort(seen.begin(),seen.end()); // diagnostic only, neither arm sorts crossings
    int v[64]={};
    L prev=0;
    U at=0;
    for(int x:seen) {
      L mask=0;
      for(int k=0;k<64;++k) {
        v[k]+=scalar[x][k];
        if(odd?(v[k]&1):v[k]) mask|=L(1)<<k;
      }
      if(mask!=prev) {
        assert(at<candidate.size() && candidate[at].x==x && candidate[at].mask==mask);
        ++at; prev=mask;
      }
      used[x]=false; scalar[x]={};
    }
    for(int a:v) assert(a==0);
    assert(at==candidate.size() && candidate==fresh);
    seen.clear();
  }
  void draw(const List& l,U index,Matrix m,Sweep& s,vector<Line>& lines,Rows& out) {
    Draw d=l.draws[index];
    lines.clear(); s.flatten(l,d,m);
    vector<LineTest> rules;
    vector<int> cells;
    for(auto line:lines) {
      if(line.a.y==line.b.y) continue;
      auto& e=rules.emplace_back(line,testOnly,false);
      ++edges;
      cells.push_back(e.cell<8>());
      for(int y=max(0,down(e.a.y,1024));y<h && y*1024<e.b.y;++y) {
        if(bandEdges[y].empty()) rowIds.push_back(y);
        bandEdges[y].push_back(rules.size()-1); ++edgeRows;
      }
    }
    for(int y:rowIds) {
      auto& v=bandEdges[y];
      directPath.reset(v.size(),d.rule); compiled.reset(v.size(),d.rule);
      fresh.clear(); candidate.clear();
      for(U j:v) {
        lane(directPath,rules[j],y,full,true);
        transfer(rules[j],cells[j],y);
      }
      directPath.emit(fresh); compiled.emit(candidate); checkRow(d.rule);
      for(auto [x,mask]:candidate) out[y].push_back({x,index,mask});
      v.clear();
    }
    rowIds.clear();
  }
  void frame(const List& l,U f,Grammar& program) {
    Stats build;
    Sweep s(w,h,build); vector<Line> lines; s.capture=&lines;
    Snapshot a,b;
    a.bg=paint(l.h.bg,1,false).c; b.bg=a.bg;
    a.style.resize(l.draws.size()); a.ink.resize(l.draws.size()); b.ink.resize(l.draws.size());
    for(U j=0;j<l.draws.size();++j) {
      auto d=l.draws[j]; auto pose=l.groups.at(f*l.h.ng+d.group);
      U alpha=bit_cast<U>(d.alpha*pose.alpha);
      auto p=Grammar::colour(l,d.paint,alpha,false);
      if(!p.a) continue;
      auto [it,ins]=program.slots.try_emplace({d.paint,alpha},program.slots.size());
      program.slotsBytes+=8*ins;
      a.style[j]=it->second; a.ink[j]=p; b.ink[j]=Grammar::colour(l,d.paint,alpha,true);
      draw(l,j,pose.m,s,lines,s.rows);
    }
    vector<U> roots;
    vector<vector<pair<U,L>>> cells(w+1);
    vector<L> touched(w/64+1);
    ++program.generation;
    vector<Sums> control0,control1;
    vector<bool> ready;
    auto& [pixels0,pixels1]=check.emplace_back(Pixels(w*h),Pixels(w*h));
    L frameEvents=0;
    for(int y=0;y<h;++y) {
      for(auto [x,d,m]:s.rows[y]) {
        if(cells[x].empty()) touched[x/64]|=L(1)<<(x%64);
        cells[x].emplace_back(d,m);
      }
      frameEvents+=s.rows[y].size(); maxPerRow=max<L>(maxPerRow,s.rows[y].size());
      Active live; int last=0; Row row;
      auto close=[&](int x){
        if(last==x) return;
        ++spans; active+=live.size();
        U id=program.classify(a,live);
        // Fresh uncompressed direct sampler per interval. Its representative
        // must agree even before the final code quantization.
        auto s0=direct(a,live),s1=direct(b,live);
        if(id>=ready.size()) {
          control0.resize(id+1); control1.resize(id+1); ready.resize(id+1);
        }
        if(ready[id]) assert(control0[id]==s0 && control1[id]==s1);
        control0[id]=s0; control1[id]=s1; ready[id]=true;
        fill(pixels0.begin()+y*w+last,pixels0.begin()+y*w+x,pack(s0));
        fill(pixels1.begin()+y*w+last,pixels1.begin()+y*w+x,pack(s1));
        row.append(x,id); last=x;
      };
      for(U word=0;word<touched.size();++word) {
        ++headers;
        for(L bits=touched[word];bits;bits&=bits-1) {
          int x=word*64+countr_zero(bits);
          close(x);
          for(auto [d,m]:cells[x]) {
            if(m) live[d]=m; else live.erase(d);
          }
          cells[x].clear();
        }
        touched[word]=0;
      }
      close(w); assert(live.empty());
      if(!program.address.empty() && program.bank[program.address.back()[y]]==row)
        roots.push_back(program.address.back()[y]);
      else {
        roots.push_back(program.bank.size());
        program.rowBytes+=4+row.end.size()*6; program.bank.push_back(move(row));
      }
    }
    events+=frameEvents; maxEvents=max(maxEvents,frameEvents);
    program.rowBytes+=4*h; program.address.push_back(move(roots));
    vector<Sums> aa,bb;
    program.evaluate(l,false,&aa); program.evaluate(l,true,&bb);
    for(U i=0;i<aa.size();++i) if(program.usedExpr[i]==program.generation)
      assert(aa[i]==control0.at(i) && bb[i]==control1.at(i));
  }
  void all(const List& l,vector<U> order,const char* name) {
    Grammar g;
    for(U i:order) frame(l,i,g);
    auto a=g.evaluate(l,false),b=g.evaluate(l,true);
    Pixels old(w*h),rev(w*h);
    for(U i=order.size();i--;) {
      for(int y=0;y<h;++y) {
        auto& row=g.bank[g.address[i][y]];
        row.expand(old.data()+y*w,a); row.expand(rev.data()+y*w,b);
      }
      assert(old!=rev && old==check.at(i).first && rev==check.at(i).second);
      for(int j=0;j<w*h;++j) changed+=old[j]!=rev[j];
      rawB+=8*w*h;
    }
    auto& c=compiled.c;
    cout<<name<<" width="<<w<<" poses="<<order.size()<<" edges="<<edges<<" edgeRows="<<edgeRows
        <<" drawRows="<<c.rows<<" maxBand="<<c.maxBand<<" bits="<<c.depth<<endl;
    cout<<"directCross="<<directPath.c.lanes<<" projected="<<c.project<<" off="<<c.skipped
        <<" scalarFallback="<<c.fallback<<" directResidual="<<c.lanes<<" field="<<stats.lookups
        <<" side="<<c.side<<" retest="<<stats.retest<<endl;
    cout<<"updates="<<c.updates<<" touched="<<c.touched<<" singleton="<<c.touched-c.nonsingle
        <<" scans="<<c.scans<<" add="<<c.adds<<" fullAdd="<<c.fullAdds<<" or="<<c.words
        <<" multiPeak="<<c.multiPeak<<" maxRow="<<c.maxRow<<endl;
    assert(c.updates==directPath.c.updates && c.records==events);
    cout<<"events="<<events<<" maxEvents="<<maxEvents<<" maxPerRow="<<maxPerRow
        <<" headers="<<headers<<" intervals="<<spans<<" visits="<<active
        <<" intern="<<g.c.links<<" words="<<a.size()<<" retainedB="<<g.bytes()
        <<" writesB="<<rawB<<" changed="<<changed<<endl;
  }
};
#ifndef FRONT_STUDY
int main(int argc,char** argv) {
  assert(argc==3);
  List math(argv[1]),art(argv[2]);
  SweepTrial(1920).all(math,{119,0,60,30},"math");
  SweepTrial(320).all(art,{51,17},"parallax");
  SweepTrial(1920).all(art,{51,17},"parallax");
  rusage usage{}; getrusage(RUSAGE_SELF,&usage);
  cout<<"peakKiB="<<usage.ru_maxrss<<endl;
}
#endif
