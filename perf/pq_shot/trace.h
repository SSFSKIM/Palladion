// Exterior winding is constant across the open pixel at any fixed y.
// Its jumps are exactly the opposite of the left-endpoint imbalance
// of the retained local segments. One signed ray fixes the offset.
struct Trace {
  L original=0,local=0,extra=0,endpoint=0,nonzero=0,deep=0,failConstant=0,wrongLanes=0;
  int maxAbs=0;
  void show(const char* name) const {
    cout<<name<<" fullRowTerms="<<original<<" openTerms="<<local<<" synthetic="<<extra
        <<" leftEndpoints="<<endpoint<<" signedSeeds="<<nonzero<<" deepSeeds="<<deep
        <<" maxAbs="<<maxAbs<<" constantFails="<<failConstant<<" badLanes="<<wrongLanes<<endl;
  }
};
static Trace trace;
static int ray(const vector<Line>& lines,int x,int y) {
  int w=0;
  for(auto l:lines) w+=winding(l,x,y);
  return w;
}
static void reduce(Chord& e,int x,int y,Trace& t) {
  auto& local=e.band[2];
  auto& original=e.band[0];
  t.original+=original.size();t.local+=local.size();
  t.nonzero+=!!e.center;t.deep+=abs(e.center)>1;
  assert(ray(original,x+512,y+512)==e.center);
  int diff=e.center-ray(local,x+512,y+512);
  vector<pair<int,int>> jumps;
  for(auto [a,b]:local) {
    if(a.x<=x && y<a.y && a.y<y+Q) jumps.emplace_back(a.y,-1);
    if(b.x<=x && y<b.y && b.y<y+Q) jumps.emplace_back(b.y,1);
  }
  t.endpoint+=jumps.size();
  int base=diff;
  for(auto [v,d]:jumps) if(v<=y+512) base-=d;
  // Coalesce intervals with identical exterior winding. The virtual
  // left column is just a way of feeding an existing row consumer.
  sort(jumps.begin(),jumps.end());
  int prev=y;
  auto span=[&](int stop) {
    t.maxAbs=max(t.maxAbs,abs(base));
    if(prev<stop) for(int j=0;j<abs(base);++j) {
      Line l{{x,prev},{x,stop}};
      if(base<0) swap(l.a,l.b);
      local.push_back(l);++t.extra;
    }
    prev=stop;
  };
  for(size_t j=0;j<jumps.size();) {
    int at=jumps[j].first,signedSum=0;
    while(j<jumps.size() && jumps[j].first==at) signedSum+=jumps[j++].second;
    if(signedSum) {span(at);base+=signedSum;}
  }
  span(y+Q);
  L naive=0;
  for(int k=0;k<64;++k) {
    int u=x+8*xs[k],v=y+sy(k);
    int w=ray(local,u,v);
    assert(w==ray(original,u,v));
    assert(inside(w,e.odd)==bool(e.mask&(L(1)<<k)));
    int drift=0; // only virtual lines can lie on the left border
    for(auto l:local) if(l.a.x==x && l.b.x==x) drift+=winding(l,u,v);
    if(inside(w-drift+diff,e.odd)) naive|=L(1)<<k;
  }
  t.failConstant+=naive!=e.mask;
  t.wrongLanes+=popcount(naive^e.mask);
}
static void stress() {
  // Both border-following directions, repeats, tangencies, centre and
  // named-y ties, self crossings, multiple winding and both rules.
  mt19937 g(887);
  int coords[]={-1024,-1,0,1,128,384,512,640,896,1023,1024,1025,2048};
  Trace t;
  for(int it=0;it<2048;++it) {
    Chord e{};e.odd=it&1;
    auto pts=[&](){return Edge{coords[g()%size(coords)],coords[g()%size(coords)]};};
    Edge start=pts(),a=start;
    int count=3+g()%10;
    for(int i=0;i<count;++i) {
      Edge b=i+1==count?start:pts();
      if(a.x==b.x && a.y==b.y) continue;
      Line l{a,b};
      for(int r=0;r<1+int((it%7)==0);++r) {
        e.band[0].push_back(l);
        if(hit(l,0,0,true,true)) e.band[2].push_back(l);
      }
      a=b;
    }
    e.center=ray(e.band[0],512,512);
    for(int k=0;k<64;++k) if(inside(ray(e.band[0],8*xs[k],sy(k)),e.odd)) e.mask|=L(1)<<k;
    reduce(e,0,0,t);
  }
  assert(t.failConstant && t.deep && t.endpoint);
  t.show("stress");
}
