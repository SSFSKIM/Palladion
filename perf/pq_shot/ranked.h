// Included inside impact::. Labels are hard constraints, not preferences.
static int kind(const Case&,U,int,int,int);
static constexpr L named=(L(1)<<8)|(L(1)<<24)|(L(1)<<40)|(L(1)<<56);
static U even(U area) {
  U n=area>>10,tail=area&1023;
  return n+(tail>512 || (tail==512 && (n&1)));
}
struct Order {
  Directions directions;
  L calls=0,pinSteps=0;
  // Pick one canonical direction for both sides: prefer increasing y,
  // increasing x for horizontal. First r bits go to its positive side,
  // and the negative side gets the remainder, reversing the tie-break.
  struct Word { L raw,plain,pinned; bool refused; };
  Word choose(Line e,U n,L raw) {
    ++calls;
    if(e.a.y>e.b.y || (e.a.y==e.b.y && e.a.x>e.b.x)) swap(e.a,e.b);
    auto& table=directions.table[directions.locate(e)];
    // Horizontal line: right-of-positive-X means y strictly below
    // the boundary in coordinate value, direction order is reversed y.
    auto prefix=[&](U k){return e.a.y==e.b.y?~low(64-k):table.prefix[k];};
    bool rev=prefix(popcount(raw))!=raw;
    if(rev) assert(prefix(64-popcount(raw))==~raw);
    // Empty/full sampled fields do not identify which side of the
    // oriented edge was covered. Keep raw if the target is different:
    // the caller must carry an orientation witness for that case.
    if((!raw || raw==full) && n!=U(popcount(raw))) return {raw,raw,raw,true};
    U count=rev?64-n:n;
    L plain=prefix(count);
    L fixed=(rev?~raw:raw)&named;
    int wanted=int(count)-popcount(fixed);
    if(wanted<0 || wanted>60) return {raw,rev?~plain:plain,raw,true};
    U pos=U(wanted);
    while(pos-popcount(prefix(pos)&named)<U(wanted)) { ++pos; ++pinSteps; }
    L pinned=(prefix(pos)&~named)|fixed;
    if(rev) {plain=~plain;pinned=~pinned;}
    assert(U(popcount(plain))==n && U(popcount(pinned))==n && !((pinned^raw)&named));
    return {raw,plain,pinned,false};
  }
};
struct Seam {
  L pairs=0,holes=0,overlap=0,maxMissing=0,maxExtra=0;
  int x0=0,x1=0;
  void add(L a,L b,int x,int y) {
    L missing=popcount(~(a|b)),extra=popcount(a&b);
    ++pairs; holes+=missing!=0; overlap+=extra!=0;
    if(missing>maxMissing) {maxMissing=missing; x0=x; x1=y;}
    maxExtra=max(maxExtra,extra);
  }
  void show(const char* label) {
    cout<<label<<" pairs="<<pairs<<" holes="<<holes<<" overlap="<<overlap
        <<" maxMissing="<<maxMissing<<" maxExtra="<<maxExtra<<" worst="<<x0<<":"<<x1<<endl;
  }
};
static L right(Line l) {
  L m=0;
  for(int k=0;k<64;++k)
    if(I(xs[k]*8-l.a.x)*(l.b.y-l.a.y)>I(sy(k)-l.a.y)*(l.b.x-l.a.x)) m|=L(1)<<k;
  return m;
}
static void seams() {
  Order order;
  Seam same,pinnedSame,split,splitRev,near,nearRaw,nearPinned,splitNear,splitNearRaw;
  L count=0,changed=0,flips=0,fail=0,nearestFail=0,up=0;
  int worst=0,miss=0;
  for(int x=1;x<Q-1;++x) for(int y=1;y<Q-1;++y) {
    Line l{{x,0},{y,Q}},r{{x+1,0},{y+1,Q}};
    // Exact Q16 trapezoid areas, not rounded slope evaluations.
    U left=32*(x+y),rr=65536-left,n=even(rr);
    L a=right(l),b=~a;
    auto u=order.choose(l,n,a),v=order.choose(l,even(left),b);
    assert(u.refused==v.refused && n+even(left)==64);
    ++count; fail+=u.refused; changed+=u.raw!=u.plain;
    flips+=bool((u.raw^u.plain)&named);
    nearestFail+=((u.plain^u.raw)&named)!=0 && !u.refused;
    up+=((left+512)/1024+(rr+512)/1024)!=64;
    same.add(u.plain,v.plain,x,y); pinnedSame.add(u.pinned,v.pinned,x,y);
    int exactGap=abs(int(rr)-int(popcount(a))*1024);
    worst=max(worst,exactGap);
    miss=max(miss,abs(int(rr)-int(popcount(u.pinned))*1024));
    if(!((x+y)&1)) {
      // Both segments on the split side are exactly collinear and
      // occupy this pixel. A one-segment-only rule leaves them alone.
      split.add(u.pinned,b,x,y); splitRev.add(a,v.pinned,x,y);
    }
    auto w=order.choose(r,even(rr-64),right(r));
    near.add(w.plain,v.plain,x,y); nearPinned.add(w.pinned,v.pinned,x,y);
    nearRaw.add(w.raw,v.raw,x,y);
    if((x+y)&1) {
      // Exact line on one side, two snapped halves on the other.
      // The midpoint is displaced 0.5 grid unit, exposing a small gap.
      int mid=(x+y+1)/2;
      Line h0{{x,0},{mid,512}},h1{{mid,512},{y,Q}};
      L piece=(right(h0)&low(32))|(right(h1)&~low(32));
      splitNear.add(piece,v.pinned,x,y); splitNearRaw.add(piece,v.raw,x,y);
    }
  }
  cout<<"straight="<<count<<" changed="<<changed<<" labelsChanged="<<flips
      <<" refused="<<fail<<" labelsOnAdmitted="<<nearestFail<<" halfUpBroken="<<up
      <<" worstQ16="<<worst<<" pinnedQ16="<<miss<<endl;
  same.show("same"); pinnedSame.show("samePinned"); split.show("split"); splitRev.show("splitReverse");
  nearRaw.show("offsetRaw"); near.show("offset"); nearPinned.show("offsetPinned");
  splitNearRaw.show("midpointRaw"); splitNear.show("midpoint");
  assert(!same.holes && !same.overlap && !pinnedSame.holes && !pinnedSame.overlap && flips && split.holes);
}
static void rankStudy(const vector<Case>& work,const Census& c,const Four& four,
                      const vector<Census::State>& states,const vector<pair<int,int>>& shifts,
                      const char* name,U bg) {
  Order order;
  L total=0,hidden=0,changed=0,changedLabels=0,refused=0,rawVsCorrected=0;
  Four::Hist orig,residual,landed,byteResidual;
  vector<Four::Hist> invariant(shifts.size()),hybrid(shifts.size()),ranked(shifts.size());
  L visibleLines=0,noSide=0;
  Four::Hist unmodified;
  for(auto& t:work) {
    Line edge{};
    int n=0;
    for(auto l:t.contacts) if(hit(l,t.x,t.y,true,true)) {edge=l; ++n;}
    auto& cell=c.c[t.y*c.w+t.x];
    bool visible=t.edge>cell.cut;
    bool one=n==1;
    bool inFour=!cell.open.prior && four.tiles[(t.y/4)*four.w+t.x/4].prior;
    U rgb=t.rgb[2],simple=t.rgb[1];
    if(one) {
      U target=even(t.area);
      auto candidate=order.choose(edge,target,t.mask);
      Case copy=t;
      copy.mask=candidate.pinned;
      resolve(copy,bg);
      assert(copy.rgb[0]==t.rgb[0] && copy.rgb[3]==t.rgb[3]);
      if(copy.mask==t.mask) assert(copy.rgb==t.rgb);
      if(!candidate.refused) assert(abs(int(t.area)-int(popcount(copy.mask))*1024)<=512);
      rgb=copy.rgb[2]; simple=copy.rgb[1];
      visibleLines+=visible;
      if(inFour) {
        ++total; hidden+=!visible;
        refused+=candidate.refused;
        noSide+=candidate.refused && (!t.mask || t.mask==full);
        changed+=candidate.raw!=candidate.pinned;
        changedLabels+=bool((candidate.raw^candidate.plain)&named);
        auto code=[](U value){return (value*255+32768)/65536;};
        orig.record(U(abs(int(code(t.area))-int(code(U(popcount(t.mask))*1024)))));
        residual.record(U(abs(int(code(t.area))-int(code(U(popcount(candidate.pinned))*1024)))));
        landed.record(visible?difference(rgb,t.rgb[0]):0);
        unmodified.record(visible?difference(t.rgb[2],t.rgb[0]):0);
        byteResidual.record(visible?difference(rgb,t.rgb[3]):0);
        rawVsCorrected+=visible && rgb!=t.rgb[2];
      }
    }
    if(!visible) continue;
    auto at=t.y*c.w+t.x;
    for(U i=0;i<shifts.size();++i) {
      auto [dx,dy]=shifts[i];
      U base=states[0].bits[at],now=states[i].bits[at];
      auto select=[&](U f,int x,int y){
        int k=kind(t,f,0,x,y);
        // Only adjust complex masks if exactly one segment crosses.
        return k==2?rgb:t.rgb[k];
      };
      invariant[i].record(difference(t.rgb[(base&1)?2:1],t.rgb[(now&1)?2:1]));
      hybrid[i].record(difference(select(base,0,0),select(now,dx,dy)));
      // Same quantized mask in both classes on single segments.
      ranked[i].record(difference((base&1)?rgb:simple,(now&1)?rgb:simple));
    }
  }
  cout<<name<<" oneInFour="<<total<<" hidden="<<hidden<<" corrected="<<changed<<" labelViolations="
      <<changedLabels<<" refused="<<refused<<" noSide="<<noSide<<" visibleChanged="<<rawVsCorrected<<" visibleLines="<<visibleLines
      <<" directionComparisons="<<order.directions.lookups<<" extraRanks="<<order.pinSteps<<endl;
  cout<<name<<" raw=";orig.show(); cout<<" residual=";residual.show();
  cout<<" rawRgb=";unmodified.show();cout<<" rgbToArea=";landed.show(); cout<<" rgbToByte=";byteResidual.show();cout<<endl;
  for(U i:{1,2,3,4}) {
    auto [dx,dy]=shifts[i];
    cout<<name<<" shift="<<dx<<","<<dy<<" pop=";invariant[i].show();
    cout<<" adjust=";hybrid[i].show();cout<<" same=";ranked[i].show();cout<<endl;
  }
}
