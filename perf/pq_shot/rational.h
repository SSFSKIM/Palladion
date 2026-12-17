// Extend the packet compiler from integer y samples to real intervals.
// Only a packet still unstable inside one grid unit needs rational cuts.
struct Cut {
  I n=0,d=1;
  bool operator<(Cut b) const {return Exact(n)*b.d<Exact(b.n)*d;}
  bool operator==(Cut b) const {return Exact(n)*b.d==Exact(b.n)*d;}
};
struct PartialJump { U id;int y;Cut lo,hi;Vec delta; };
vector<PartialJump> pieces;
bool partial=false;
Cut leftCut,rightCut;
L ambiguous=0,pairs=0,inversions=0,segments=0,cutSort=0,maxPacket=0,maxCuts=0;
static Exact gap(Crossing a,Crossing b) {
  return Exact(a.num)*b.dy-Exact(b.num)*a.dy;
}
Exact slope(U i,U j) const {
  auto [a,b]=s.all[i].l;auto [c,d]=s.all[j].l;
  if(a.y>b.y) swap(a,b);
  if(c.y>d.y) swap(c,d);
  return Exact(b.x-a.x)*(d.y-c.y)-Exact(d.x-c.x)*(b.y-a.y);
}
bool certify(vector<Crossing>& v,int end) {
  // Sort at lo+epsilon. At an exact tie all those jumps occur at
  // the same x, so any internal order telescopes to the same result.
  sort(v.begin(),v.end(),[&](Crossing a,Crossing b){
    ++sorts;
    if(auto g=gap(a,b)) return g<0;
    if(auto d=slope(a.id,b.id)) return d<0;
    return a.id<b.id;
  });
  for(size_t k=1;k<v.size();++k) {
    ++order;
    auto a=at(s.all[v[k-1].id].l,v[k-1].id,end);
    auto b=at(s.all[v[k].id].l,v[k].id,end);
    if(gap(a,b)>0) return false;
  }
  return true;
}
void walk(const vector<Crossing>& v,int lo,int hi) {
  for(size_t k=0;k<v.size();) {
    size_t base=k;
    do {
      auto u=v[k++].id;
      change(u,1);log.push_back(u);++applied;
    } while(k<v.size() && equal(v[base],v[k]) && slope(v[base].id,v[k].id)==0);
    record(v[base].id,lo,hi,color());
  }
  peakLog=max<L>(peakLog,log.size());
}
void resolveUnit(vector<Crossing>& group,int y) {
  assert(group.size()>=2 && !partial);
  ++ambiguous;
  maxPacket=max<L>(maxPacket,group.size());
  vector<Cut> cuts{{0,1},{1,1}};
  for(size_t j=1;j<group.size();++j) for(size_t k=0;k<j;++k) {
    ++pairs;
    auto a=group[k],b=group[j];
    Exact g=gap(a,b),d=slope(a.id,b.id);
    assert(g<=0);
    if(g+d<=0) continue;
    assert(g<0 && d>0 && d<=INT64_MAX);
    cuts.push_back({I(-g),I(d)});++inversions;
  }
  sort(cuts.begin(),cuts.end(),[&](Cut a,Cut b){++cutSort;return a<b;});
  cuts.erase(unique(cuts.begin(),cuts.end()),cuts.end());
  assert(cuts.size()>2);
  maxCuts=max<L>(maxCuts,cuts.size()-2);
  auto saved=log.size();
  RGB initial=cur,expected{};
  U original=pick,expectedPick=0;
  partial=true;
  for(size_t i=1;i<cuts.size();++i) {
    ++segments;
    leftCut=cuts[i-1];rightCut=cuts[i];
    if(i>1) {
      while(log.size()>saved) {change(log.back(),-1);log.pop_back();++undos;}
      cur=initial;pick=original;
      sort(group.begin(),group.end(),[&](Crossing a,Crossing b) {
        ++sorts;
        Exact g=gap(a,b),d=slope(a.id,b.id);
        // Inversion roots are in (0,1); large nonintersecting gaps
        // need no multiplication by a rational denominator.
        if(g<0 && g+d<=0) return true;
        if(g>0 && g+d>=0) return false;
        Exact v=g*leftCut.d+d*leftCut.n;
        if(v) return v<0;
        if(d) return d<0;
        return a.id<b.id;
      });
    }
    walk(group,y,y);
    if(i==1) {expected=cur;expectedPick=pick;}
    else assert(expected==cur && expectedPick==pick);
  }
  partial=false;
}
