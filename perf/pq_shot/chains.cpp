// Can the exact x coincidences in the math list form reusable sequences?
#define CHAINS_STUDY
#include "eligibility.cpp"
namespace {
struct PathLength {
  U moves=0,consecutive=0,constant=0;
  Z dx=0;
  void take(PathLength p,Z shift) {
    moves=max(moves,p.moves+(shift!=0));
    if(shift) {
      consecutive=max(consecutive,p.consecutive+1);
      constant=max(constant,(shift==p.dx?p.constant:0)+1);
    }
    dx=shift;
  }
};
struct Walk {
  // State by first active index, not PDL ordinal. Width is fixed per walk.
  vector<PathLength> prev;
  U width,edges=0,steps=0,holds=0,links=0,points=0,mostPoints=0;
  U moves=0,consecutive=0,constant=0,end=0,beginDraw=0,peakOut=0;
  Z maxD=0;
  explicit Walk(U w):width(w){}
  void advance(U f,const vector<U>& a,const vector<U>& b,const vector<Link>& tight,
               const vector<U>& sizes) {
    if(!f) prev.resize(a.size());
    assert(prev.size()==a.size());
    vector<PathLength> next(b.size());
    map<pair<U,U>,Z> shift;
    U i=0,j=0;
    while(i<a.size() && j<b.size()) {
      if(a[i]<b[j]) ++i;
      else if(a[i]>b[j]) ++j;
      else { shift[{i,j}]=0; ++i; ++j; }
    }
    for(auto& e:tight) if(kind(e.m)==1) {
      assert(e.m[0]==1); // integer lattice difference, nonempty control sequence
      shift[{e.i,e.j}]=Z(e.m[5]);
    }
    links+=shift.size();
    vector<U> in(b.size()),out(a.size());
    bool any=false;
    for(auto& [pairIJ,dx]:shift) {
      auto [u,v]=pairIJ;
      bool ok=true;
      for(U k=1;k<width;++k) {
        auto p=shift.find({u+k,v+k});
        if(p==shift.end() || p->second!=dx) { ok=false; break; }
      }
      if(!ok) continue;
      // Do not collapse competing predecessor velocities in the constant-run state.
      ++in[v]; assert(in[v]==1);
      peakOut=max(peakOut,++out[u]);
      auto& t=next[v]; t.take(prev[u],dx);
      if(!dx) { ++holds; continue; }
      ++edges; any=true;
      maxD=max(maxD,abs(dx));
      U n=0; for(U k=0;k<width;++k) n+=sizes.at(a[u+k]);
      points+=n; mostPoints=max(mostPoints,n);
      if(t.moves>moves) { moves=t.moves; end=f+1; beginDraw=b[v]; }
      consecutive=max(consecutive,t.consecutive); constant=max(constant,t.constant);
    }
    prev.swap(next); steps+=any;
  }
  void show() const {
    cout<<"width "<<width<<" inspected "<<links<<" holds "<<holds<<" xEdges "<<edges<<" affectedPairs "<<steps
        <<" maxMoveStepsInclHolds "<<moves<<" endFrame "<<end<<" firstDrawAtEnd "<<beginDraw
        <<" maxConsecutive "<<consecutive<<" equalDx "<<constant<<" peakOut "<<peakOut
        <<" maxAbsStep "<<ldexp(double(maxD),-27)<<" pointsOnMovingEdges "<<points
        <<" maxPointsOnEdge "<<mostPoints<<'\n';
  }
};
void checkChains() {
  Walk w(2);
  Aff m{1,1,0,0,1,1,0};
  vector<Link> x{{0,0,m},{1,1,m}};
  vector<U> sizes(10,1);
  w.advance(0,{0,1},{2,3},x,sizes);
  w.advance(1,{2,3},{4,5},x,sizes);
  w.advance(2,{4,5},{4,5},{},sizes);
  w.advance(3,{4,5},{6,7},x,sizes);
  x[1].m[5]=2;
  w.advance(4,{6,7},{8,9},x,sizes);
  assert(w.moves==3 && w.constant==2 && w.consecutive==2 && w.edges==3 && w.holds==1 && w.end==4);
}
}
int main(int argc,char** argv) {
  assert(argc==3);
  cout<<unitbuf;
  controls(); checkChains();
  List l(argv[1]);
  assert(l.h.frames==120);
  for(auto g:l.groups) assert(isUnitMatrix(g.m) && (g.alpha==0 || g.alpha==1));
  vector<U> sizes;
  for(auto d:l.draws) sizes.push_back(l.paths[d.path].count);
  array<Walk,3> walks{Walk(1),Walk(2),Walk(3)};
  cost={};
  switches(l,[&](U f,const auto& a,const auto& b,const auto& tight){
    for(auto& w:walks) w.advance(f,a,b,tight,sizes);
  });
  for(auto& w:walks) w.show();
}
