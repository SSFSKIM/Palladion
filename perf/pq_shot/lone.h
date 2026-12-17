// Isolate the proposed 4x4 quality row from the G2 cut comparison.
// Count each draw once, using the strip builder's floor/ceil conventions
// and x padding, applied to the probe's snapped segments.
struct Four {
  struct Hist {
    array<L,6> bins{};
    L peak=0;
    void record(U d) {
      ++bins[d==0?0:d==1?1:d<=4?2:d<=8?3:d<=16?4:5];
      peak=max<L>(peak,d);
    }
    void show() const {for(auto n:bins) cout<<n<<","; cout<<"max:"<<peak;}
  };
  int w;
  vector<History> tiles;
  L total=0,eligible=0,lone=0,hidden=0,straight=0,positive=0,negative=0;
  Hist coverage,output,alphaByte;
  Four(const Drawing& art,int width,int height):w(width/4),tiles(w*(height/4)) {
    for(U d=1;d<=art.size();++d) for(auto l:art[d-1].segments) {
      auto [a,b]=l;
      bool horizontal=a.y==b.y;
      int y0=down(min(a.y,b.y),Q),y1=horizontal?y0:down(max(a.y,b.y)-1,Q);
      for(int y=max(y0,0);y<=min(y1,height-1);++y) {
        auto [lo,hi,den]=bandX(l,y*Q,Q);
        float left=float(double(lo)/double(den*Q)),right=float(double(hi)/double(den*Q));
        float pad=horizontal?0.f:.01f;
        int x0=clamp(int(floor(left-pad)),0,width),x1=clamp(int(floor(right+pad)),-1,width-1);
        if(x0>x1) continue;
        for(int j=x0/4;j<=x1/4;++j) tiles[(y/4)*w+j].put(d);
      }
    }
    for(auto tile:tiles) total+=tile.prior!=0;
  }
  void assess(const Case& t,const Cell& cell) {
    if(cell.open.prior || !tiles[(t.y/4)*w+t.x/4].prior) return;
    ++lone;
    vector<Line> lines;
    for(auto l:t.contacts) if(hit(l,t.x,t.y,true,true)) lines.push_back(l);
    if(!arc(lines,t.x*Q,t.y*Q)) return;
    ++eligible;
    straight+=lines.size()==1;
    auto code=[](U q){return int((q*255+32768)/65536);};
    int diff=code(t.area)-code(popcount(t.mask)*1024);
    coverage.record(U(abs(diff))); positive+=diff>0; negative+=diff<0;
    bool covered=cell.cut>t.edge;
    hidden+=covered;
    output.record(covered?0:difference(t.rgb[0],t.rgb[2]));
    alphaByte.record(covered?0:difference(t.rgb[3],t.rgb[2]));
  }
  void show(const char* name) const {
    cout<<name<<" four tiles="<<total<<" lone="<<lone<<" eligible="<<eligible
        <<" lines="<<straight<<" hiddenEligible="<<hidden<<" up="<<positive<<" down="<<negative
        <<" area="; coverage.show(); cout<<" rgb="; output.show(); cout<<" byte="; alphaByte.show(); cout<<endl;
  }
};
