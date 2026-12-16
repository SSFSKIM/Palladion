// Eight concurrent fronts. No consumer sees a later row before emitting this one.
#define FRONT_STUDY
#include "channel.cpp"
#include "winding.cpp"

struct Shape {
  vector<LineTest> edges;
  vector<int> cells;
  vector<int> begin;
  vector<U> live;
  U cursor=0;
  int bottom=0;
};
struct Front {
  map<U,Shape> shapes;
  vector<vector<U>> wake;
  vector<RGBA> palette;
  explicit Front(int h):wake(h){}
};
struct Charge {
  L boxes=0,off=0,starts=0,overhang=0,edges=0,ways=0,flatRepeats=0,bandStarts=0;
  L resident=0,water=0,work=0,peakWork=0,peakAll=0,activePeak=0,open=0;
  L eventPeak=0,rowPeak=0,events=0,intervals=0,visits=0,out=0,changed=0;
  L wakeB=0,tableB=0,oneStepPeak=0,peakPath=0,peakLive=0;
  void account(L temp=0) {
    peakWork=max(peakWork,temp+work);
    water=max(water,resident); peakAll=max(peakAll,resident+temp+work);
    activePeak=max(activePeak,open);
  }
};
#ifdef CURSOR_STUDY
#include "cursor.h"
#endif
struct Scan {
  int w,h;
  const List& l;
  SweepTrial machine;
  Stats stats;
  Sweep flatten;
  vector<Line> lines;
  vector<Front> actors;
  Charge c;
  vector<Event> events;
  vector<Record> emitted;
  vector<pair<int,U>> order;
  explicit Scan(int width,const List& input):w(width),h(w*9/16),l(input),
    machine(w),flatten(w,h,stats) { flatten.capture=&lines; }

#ifdef CURSOR_STUDY
  Queue queue;
  void schedule(U first) { queue.init(l,first,h,actors,c); }
  void activate(U,U,U,int) { assert(false); }
#else
  void schedule(U first) {
    for(U j=0;j<8;++j) {
      auto& f=actors.emplace_back(h);
      f.palette.resize(l.draws.size()); c.tableB+=16*l.draws.size();
      for(U d=0;d<l.draws.size();++d) {
        Draw draw=l.draws[d];
        Group g=l.groups.at((first+j)*l.h.ng+draw.group);
        auto p=paint(l.inks[draw.paint].rgba,draw.alpha*g.alpha,false);
        f.palette[d]=rgba(p);
        if(!p.a) continue;
        ++c.boxes;
        // The input file carries local control bounds. Interval extrema of
        // each successive affine occur at corners, with one guard row.
        const float* b=l.paths.at(draw.path).box;
        float lo=INFINITY,hi=-INFINITY;
        for(int a=0;a<4;++a) {
          auto p=g.m(draw.local({b[(a&1)*2],b[1+(a&2)]}));
          lo=min(lo,p.y*h/l.h.h); hi=max(hi,p.y*h/l.h.h);
        }
        int y=max(0,int(floor(lo))-1),end=min(h,int(ceil(hi))+1);
        if(y>=end) { ++c.off; continue; }
        f.wake[y].push_back(d);
        c.wakeB+=4;
      }
      c.wakeB+=4*(h+1);
    }
  }
  void activate(U j,U first,U d,int y) {
    auto& f=actors[j];
    auto draw=l.draws[d];
    auto g=l.groups.at((first+j)*l.h.ng+draw.group);
    ++c.starts;
    lines.clear(); flatten.flatten(l,draw,g.m);
    order.clear();
    int bottom=0;
    for(U i=0;i<lines.size();++i) {
      auto e=lines[i];
      int low=min(e.a.y,e.b.y),high=max(e.a.y,e.b.y);
      if(low==high || high<=0 || low>=h*1024) continue;
      int begin=max(0,down(low,1024));
      int end=min(h,1+down(high-1,1024));
      assert(begin>=y);
      bottom=max(bottom,end);
      order.emplace_back(begin,i);
    }
    c.peakPath=max<L>(c.peakPath,lines.size());
    if(order.empty()) {++c.overhang; return;}
    auto& shape=f.shapes[d];
    ++c.open;
    sort(order.begin(),order.end());
    c.ways+=order.size()*bit_width(order.size());
    shape.bottom=bottom;
    shape.edges.reserve(order.size()); shape.cells.reserve(order.size()); shape.begin.reserve(order.size());
    shape.live.reserve(order.size());
    for(auto [b,i]:order) {
      shape.begin.push_back(b);
      auto& e=shape.edges.emplace_back(lines[i],machine.testOnly,false);
      shape.cells.push_back(e.cell<8>());
    }
    L bands=1+(bottom-1)/32-order.front().first/32;
    c.bandStarts+=bands; c.flatRepeats+=bands*lines.size();
    c.edges+=order.size(); c.resident+=order.size()*(sizeof(LineTest)+12);
    c.account(lines.size()*16+order.size()*8);
  }
#endif
  void consume(U j,int y,HLine& dst) {
    auto& f=actors[j];
    events.clear();
#ifdef CURSOR_STUDY
    queue.advance(l,j,y,f,machine,flatten,events,emitted,c);
#else
    L live=0,stored=0;
    for(auto it=f.shapes.begin();it!=f.shapes.end();) {
      auto d=it->first;
      auto& a=it->second;
      stored+=a.edges.size()*(sizeof(LineTest)+12);
      while(a.cursor<a.begin.size() && a.begin[a.cursor]==y) a.live.push_back(a.cursor++);
      live+=a.live.size();
      if(!a.live.empty()) {
        machine.compiled.reset(a.live.size(),l.draws[d].rule);
        for(auto i:a.live) machine.transfer(a.edges[i],a.cells[i],y);
        emitted.clear();
        machine.compiled.emit(emitted);
        for(auto [x,mask]:emitted) events.push_back({x,d,mask});
        // bottom is viewport-clipped; a segment can continue below the last row.
        erase_if(a.live,[&](U i){return y+1==h || a.edges[i].b.y<=1024*(y+1);});
      }
      if(a.bottom==y+1) {
        assert(a.live.empty() && a.cursor==a.edges.size());
        c.resident-=a.edges.size()*(sizeof(LineTest)+12); --c.open;
        it=f.shapes.erase(it);
      } else ++it;
    }
    c.peakLive=max(c.peakLive,live);
    c.oneStepPeak=max(c.oneStepPeak,stored);
#endif
    c.eventPeak=max<L>(c.eventPeak,events.size()); c.events+=events.size();
    c.account(events.size()*16);
    // Small row-only sort; no sorting of individual crossings.
    sort(events.begin(),events.end(),[](auto a,auto b){return a.x<b.x;});
    Active current;
    int last=0;
    Recipe q;
    auto finish=[&](int end) {
      if(end==last) return;
      ++c.intervals; c.visits+=current.size();
      q.clear();
      float tr[4]={1,1,1,1};
      for(auto [d,m]:current) {
        q.push_back(L(d)<<4); q.push_back(m);
        U pts=points(m);
        for(int k=0;k<4;++k) if(pts>>k&1) tr[k]*=1-float(f.palette[d][3])/one;
      }
      auto rgba=finite6(q,f.palette).colour;
      State a{};
      for(int k=0;k<4;++k) {
        a[k]=half(float(rgba[k])/one);
        a[k+4]=half(1-tr[k]);
      }
      auto code=encode(a);
      if(!dst.empty() && dst.back().second==code) dst.back().first=end;
      else { dst.emplace_back(end,code); c.work+=sizeof(HSpan); }
      last=end;
    };
    for(auto [x,d,m]:events) {
      finish(x);
      if(m) current[d]=m; else current.erase(d);
    }
    assert(current.empty()); finish(w);
    c.account(events.size()*16);
  }
  void run(const char* name,U first) {
    // Independent control: prepare complete steps with scalar crossing sorts,
    // hold compact state-id rows and compare both input states and output.
    Film ref(w);
    for(U j=0;j<8;++j) ref.prepare(l,first+j);
    schedule(first);
    Window row;
    vector<Triplet> linear(w);
    Pixels codes(w);
    Channel channel;
    L input=0,peakInput=0,produced=0,checks=0;
    for(int y=0;y<h;++y) {
      c.work=0;
      for(U j=0;j<8;++j) {
        row[j].clear();
        for(auto d:actors[j].wake[y]) activate(j,first,d,y);
        consume(j,y,row[j]);
        const auto& expected=ref.frames[j][y];
        assert(expected.size()==row[j].size());
        for(U k=0;k<expected.size();++k) {
          auto [end,id]=expected[k];
          assert(row[j][k].first==end && decode(row[j][k].second)==ref.values[id][0]);
        }
        input+=row[j].size();
      }
      peakInput=max(peakInput,c.work);
      array<U,8> i{};
      for(int x=0;x<w;) {
        array<HState,8> step;
        Inputs baseline;
        int end=w;
        for(int j=0;j<8;++j) {
          auto& span=row[j][i[j]];
          end=min(end,span.first); step[j]=span.second;
          baseline[j]=ref.values.at(ref.frames[j][y][i[j]].second)[0];
        }
        auto [rgb,word]=channel.ordered(step);
        auto dense=stream(baseline);
        assert(equalBits(rgb,dense) && word==pack(dense));
        fill(linear.begin()+x,linear.begin()+end,rgb);
        fill(codes.begin()+x,codes.begin()+end,word);
        for(int k=x;k<end;++k) assert(equalBits(linear[k],dense) && codes[k]==pack(dense));
        for(int j=0;j<8;++j) i[j]+=row[j][i[j]].first==end;
        ++checks; produced+=end-x; x=end;
      }
    }
    assert(!c.resident && !c.open && produced==L(w*h));
#ifdef CURSOR_STUDY
    queue.report();
#endif
    cout<<name<<" w="<<w<<" boxes="<<c.boxes<<" off="<<c.off<<" starts="<<c.starts
        <<" empty="<<c.overhang<<" segments="<<stats.segments<<" controlSegments="<<ref.geometry.segments
        <<" edges="<<c.edges<<" sortScale="<<c.ways<<" maxPath="<<c.peakPath<<endl;
#ifdef CURSOR_STUDY
    constexpr U extra=0;
#else
    constexpr U extra=12;
#endif
    cout<<"edgeB="<<sizeof(LineTest)+extra<<" peakResidentB="<<c.water<<" maxSingleB="<<c.oneStepPeak
        <<" peakShapes="<<c.activePeak<<" peakLiveEdgesOneStep="<<c.peakLive
        <<" paletteB="<<c.tableB<<" wakeB="<<c.wakeB<<" peakInputRowB="<<peakInput
        <<" maxEvents="<<c.eventPeak<<" peakWithWorkB="<<c.peakAll<<endl;
    cout<<"segmentsAt32="<<c.flatRepeats<<" startsAt32="<<c.bandStarts<<" projections="<<machine.compiled.c.project
        <<" fallbackTests="<<machine.compiled.c.lanes<<" lookups="<<machine.stats.lookups
        <<" retests="<<machine.stats.retest<<" events="<<c.events<<" intervals="<<c.intervals
        <<" visits="<<c.visits<<" inputRuns="<<input<<" jointRuns="<<checks<<" outputB="<<16*produced
        <<" compactInputB="<<ref.sourceRuns*6+8*(h+1)*4+16*ref.values.size()<<endl;
  }
};
int main(int argc,char** argv) {
  assert(argc==3);
  List math(argv[1]),art(argv[2]);
  Scan(1920,math).run("math",50);
  Scan(320,art).run("parallax",0);
  Scan(1920,art).run("parallax",0);
  rusage usage{}; getrusage(RUSAGE_SELF,&usage);
  cout<<"peakKiB="<<usage.ru_maxrss<<endl;
}
