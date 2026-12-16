// Find adverse y-monotone arcs. Each arc goes from one grid unit above
// the pixel to one below it, with all x coordinates strictly interior.
struct ArcCost { int area=0,hits=0,ties=0; };
static ArcCost measure(Edge a,Edge b) {
  assert(b.y>a.y);
  int y0=max(a.y,0),y1=min(b.y,Q);
  float slope=float(b.x-a.x)/float(b.y-a.y);
  float xa,xb;
  if(y0-a.y<=b.y-y1) {
    xa=float(a.x)+float(y0-a.y)*slope;
    xb=float(a.x)+float(y1-a.y)*slope;
  } else {
    xa=float(b.x)-float(b.y-y0)*slope;
    xb=float(b.x)-float(b.y-y1)*slope;
  }
  const float u=1-xa/Q,v=1-xb/Q,d=v-u;
  float f=abs(d)<1e-6f?.5f*(u+v):((.5f*v)*v-(.5f*u)*u)/d;
  ArcCost r; r.area=int(floor(float(y1-y0)/Q*f*65536.f+.5f));
  // The analytical integral is a trapezoid here. Reject constructions
  // that would depend on cancellation rather than sampling discrepancy.
  double x0=a.x+double(y0-a.y)*(b.x-a.x)/(b.y-a.y);
  double x1=a.x+double(y1-a.y)*(b.x-a.x)/(b.y-a.y);
  if(abs((y1-y0)*(Q-(x0+x1)/2)/16-r.area)>1) r.ties=100;
  for(int k=0;k<64;++k) if(a.y<=sy(k) && sy(k)<b.y) {
    int c=(8*xs[k]-a.x)*(b.y-a.y)-(sy(k)-a.y)*(b.x-a.x);
    r.hits+=c>0; r.ties+=c==0;
  }
  return r;
}
static int code(int a) {return (clamp(a,0,65536)*255+32768)/65536;}
static void prove(const vector<Edge>& points,const char* family) {
  vector<EdgeRef> lines;
  auto put=[&](U draw,Edge a,Edge b) {
    a.x+=15*Q; b.x+=15*Q; a.y+=7*Q; b.y+=7*Q;
    lines.push_back({{a,b},draw});
  };
  int area=0,hits=0,ties=0;
  for(size_t i=1;i<points.size();++i) {
    auto a=points[i-1],b=points[i];
    assert(a.x>0 && b.x>0 && a.x<Q && b.x<Q && a.y<b.y);
    auto m=measure(a,b); area+=m.area; hits+=m.hits; ties+=m.ties;
    put(0,a,b);
  }
  assert(ties<100 && points.size()<=9);
  put(0,points.back(),{2*Q,Q+1});
  put(0,{2*Q,Q+1},{2*Q,-1});
  put(0,{2*Q,-1},points.front());
  put(1,{Q,-2*Q},{Q,2*Q}); put(1,{Q,2*Q},{3*Q,2*Q});
  put(1,{3*Q,2*Q},{3*Q,-2*Q}); put(1,{3*Q,-2*Q},{Q,-2*Q});
  // A fresh independent half-open winding across every segment of
  // both closed contours at the 64 pattern positions.
  int actual=0;
  for(int k=0;k<64;++k) {
    int winding[2]={};
    for(auto [edge,draw]:lines) {
      auto [a,b]=edge;
      int y=7*Q+sy(k),x=15*Q+8*xs[k];
      if(min(a.y,b.y)>y || y>=max(a.y,b.y)) continue;
      I test=I(x-a.x)*(b.y-a.y)-I(y-a.y)*(b.x-a.x);
      winding[draw]+=b.y>a.y?int(test>0):-int(test<0);
    }
    assert(!winding[1]); actual+=winding[0]!=0;
  }
  assert(actual==hits);
  for(int dx=0;dx<=16;dx++) {
    auto r=classify(lines,32,16,dx,0,nullptr);
    assert(r.eligibility[7*32+15]==(dx%16!=0));
  }
  cout<<family<<" area="<<area<<" hits="<<hits<<" ties="<<ties<<" codes="<<code(area)
      <<"/"<<code(hits*1024)<<" delta="<<abs(code(area)-code(hits*1024))<<" vertices=";
  for(auto p:points) cout<<p.x<<":"<<p.y<<" ";
  cout<<endl;
}
static void search() {
  int best[2]={-1,-1};
  array<vector<Edge>,2> straight;
  for(int x=1;x<Q;++x) for(int y=1;y<Q;++y) {
    Edge a{x,-1},b{y,Q+1}; auto m=measure(a,b);
    int diff=abs(code(m.area)-code(m.hits*1024));
    if(m.ties>=100) continue;
    for(int i=0;i<2;++i) if((!i || !m.ties) && diff>best[i]) {
      best[i]=diff; straight[i]={a,b};
    }
  }
  prove(straight[0],"straight"); prove(straight[1],"strict-straight");

  vector<Edge> vertices;
  for(int k=0;k<64;++k) for(int dx:{-1,0,1}) for(int dy:{-1,0,1})
    vertices.push_back({8*xs[k]+dx,sy(k)+dy});
  for(int x=1;x<Q;x+=8) {
    vertices.push_back({x,-1}); vertices.push_back({x,Q+1});
  }
  sort(vertices.begin(),vertices.end(),[](Edge a,Edge b){return a.y<b.y;});
  struct Hop { U to; ArcCost cost; };
  vector<vector<Hop>> paths(vertices.size());
  for(U i=0;i<vertices.size();++i) for(U j=i+1;j<vertices.size();++j) {
    auto a=vertices[i],b=vertices[j];
    if(a.y>=b.y) continue;
    auto value=measure(a,b);
    if(value.ties<100) paths[i].push_back({j,value});
  }
  for(bool avoid:{false,true}) for(int sign:{-1,1}) {
    constexpr int bad=-1000000000;
    vector<vector<int>> score(9,vector<int>(vertices.size(),bad)),parent=score;
    for(U i=0;i<vertices.size();++i) if(vertices[i].y==-1) score[0][i]=0;
    int best=bad,at=-1,n=0;
    for(int depth=1;depth<=8;++depth)
      for(U i=0;i<vertices.size();++i) if(score[depth-1][i]!=bad)
        for(auto [to,cost]:paths[i]) {
          if(avoid && cost.ties) continue;
          int next=score[depth-1][i]+sign*(cost.area-cost.hits*1024);
          if(next>score[depth][to]) {
            score[depth][to]=next; parent[depth][to]=i;
            if(vertices[to].y==Q+1 && next>best) {best=next;at=to;n=depth;}
          }
        }
    vector<Edge> points;
    for(;n>=0;--n) { points.push_back(vertices.at(at)); at=parent[n][at]; }
    reverse(points.begin(),points.end());
    prove(points,avoid?"strict-arc":"arc");
  }
}
