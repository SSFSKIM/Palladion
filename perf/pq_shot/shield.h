// Inside cam::Atlas. The ordering of the packet itself is unknown.
// Above its largest draw ID, membership cannot change within the packet.
int policy=0; // 0 full control, 1 individual opacity, 2 endpoint certificate
U pick=0; // one plus current front draw; ordinal, not the bound entity
struct WinnerJump {
  U id;
  int lo,hi;
  U winner;
  bool operator==(const WinnerJump&) const=default;
};
vector<WinnerJump> winners;
L equalRgb=0,checked=0,drawReads=0,frontReads=0,individual=0,proofs=0,proved=0,
  rounded=0,unsafe=0,extraBlends=0,skipped=0,hiddenTerms=0,transferred=0;
void winner(U id,int lo,int hi,bool same) {
  U next=live.empty()?0:*live.rbegin()+1;
  if(pick==next) return;
  pick=next;
  equalRgb+=same;
  winners.push_back({id,lo,hi,pick});
}
bool shield(const vector<Range>& v,size_t i,size_t j,int lo) {
  if(live.empty()) return false;
  ++checked;
  U high=0,top=*live.rbegin();
  for(size_t k=i;k<j;++k) {
    ++drawReads;
    high=max(high,s.all[v[k].id].draw);
    if(high>=top) return false;
  }
  auto start=live.end();
  bool masked=false;
  for(auto r=live.rbegin();r!=live.rend();++r) {
    ++frontReads;
    if(*r<=high) break;
    start=std::prev(r.base());
    if(s.snap.ink[*r].a==one) {++individual;masked=true;break;}
  }
  if(!masked) {
    if(policy!=2) return false;
    ++proofs;
    RGB low{},upper{one,one,one};
    U alpha=0;
    for(auto it=start;it!=live.end();++it) {
      auto p=s.snap.ink[*it];
      low=over(low,p);upper=over(upper,p);extraBlends+=2;
      // Diagnostic only: would a rounded-opacity shortcut accept?
      alpha=p.a+U((L(alpha)*(one-p.a)+one/2)/one);
    }
    rounded+=alpha==one;
    unsafe+=alpha==one && low!=upper;
    if(low!=upper) return false;
    assert(cur==low);
    ++proved;
  }
  // The winner cannot change and every possible incoming colour gives
  // the same outgoing RGB. The hidden layers may become visible later:
  // transfer the net signed winding once at the first ordinate.
  assert(pick==top+1);
  ++skipped;hiddenTerms+=j-i;
  for(size_t k=i;k<j;++k) {
    U u=v[k].id;
    auto [a,b]=s.all[u].l;
    if(min(a.y,b.y)<=lo && lo<max(a.y,b.y)) {
      change(u,1);log.push_back(u);++transferred;
    }
  }
  peakLog=max<L>(peakLog,log.size());
  return true;
}
void reportProof() const {
  cout<<"policy="<<policy<<" checked="<<checked<<" drawReads="<<drawReads
      <<" frontReads="<<frontReads<<" opaque="<<individual<<" proofs="<<proofs
      <<" rounded="<<rounded<<" notConstant="<<unsafe<<" endpointPass="<<proved
      <<" extraBlends="<<extraBlends<<" bypass="<<skipped<<" bypassTerms="<<hiddenTerms
      <<" transferred="<<transferred<<" winners="<<winners.size()<<" sameRgb="<<equalRgb<<endl;
}
