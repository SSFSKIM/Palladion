// Preserve the exact sequence of floating-point terms. Reassociation or
// merging equal terms is not part of the probe's numerical contract.
namespace replay {
struct Bytes {
  vector<uint8_t> data;
  void put(L v,int n) {
    assert(n==8 || (v>>(8*n))==0);
    for(int i=0;i<n;++i) {data.push_back(uint8_t(v));v>>=8;}
  }
  L get(U& p,int n) const {
    L v=0;
    for(int i=0;i<n;++i) v|=L(data.at(p++))<<(8*i);
    return v;
  }
  void var(U v) {
    while(v>=128) {put((v&127)|128,1);v>>=7;}
    put(v,1);
  }
  U read(U& p) const {
    U x=0;
    for(U n=0;n<=28;n+=7) {
      U b=U(get(p,1));x|=(b&127)<<n;
      if(b<128) return x;
    }
    throw logic_error("invalid record");
  }
};
using Node=pair<U,U>;
struct Book {
  bool point=false;
  map<Node,U> intern;
  vector<Node> dag;
  Bytes direct,compiled;
  vector<U> dstart,cstart;
  vector<array<U,2>> ref;
  L terms=0,trials=0,links=0,collapse=0,omit=0,loads=0,mixed=0;
  void reset(bool sample) {*this=Book{};point=sample;}
  void weight(Bytes& b,double w) const {
    if(point) {assert(int(w*64)==w*64);b.put(U(w*64),1);}
    else b.put(bit_cast<L>(w),8);
  }
  double take(const Bytes& b,U& at) const {
    if(point) return b.get(at,1)/64.;
    return bit_cast<double>(b.get(at,8));
  }
  void add(const Site& s,const Areas& a,const vector<Color>& colors) {
    ref.push_back({});
    dstart.push_back(direct.data.size());cstart.push_back(compiled.data.size());
    direct.var(s.paints.size());
    U prior=0;
    for(auto [id,m]:s.paints) {
      assert(id>prior);
      direct.var(((id-prior)<<1)|(m==full));prior=id;
    }
    vector<U> ids,stack;
    double sum=0;
    L words=0;
    bool last=false;
    for(auto [m,w]:a) {
      ++terms;
      stack.clear();
      for(auto it=s.paints.rbegin();it!=s.paints.rend();++it) {
        ++trials;
        auto [d,b]=*it;
        if(b!=full && !(b&m)) continue;
        stack.push_back(d);
        if(colors[d-1][3]==one24) break;
      }
      U node=0;
      for(auto it=stack.rbegin();it!=stack.rend();++it) {
        ++links;
        Node key{node,*it};
        auto [p,added]=intern.emplace(key,U(dag.size()+1));
        if(added) dag.push_back(key);
        node=p->second;
      }
      ids.push_back(node);
      last=(w==1-sum);
      sum+=w;++words;
    }
    assert(!ids.empty() && words<4096 && abs(sum-1)<1e-10);
    omit+=last;
    bool same=all_of(ids.begin(),ids.end(),[&](U x){return x==ids[0];});
    collapse+=same && ids.size()>1;
    // Constant Q24 times near-unit mass rounds identically. Even 4095
    // additions at binary64 precision cannot exhaust the half-unit margin.
    direct.var(U((words<<1)|last));
    compiled.var(same?3:U((words<<1)|last));
    if(same) compiled.var(ids[0]);
    int width=(int(s.e.size())+7)/8;
    size_t j=0;
    for(auto [m,w]:a) {
      direct.put(m,width);
      if(!same) compiled.var(ids[j]);
      if(++j<words || !last) {
        weight(direct,w);
        if(!same) weight(compiled,w);
      }
    }
  }
  static U finish(const array<double,4>& a,U bg) {
    Color c{};
    for(int i=0;i<4;++i) c[i]=U(floor(a[i]+.5));
    return pixel(c,bg);
  }
  static void append(array<double,4>& a,const Color& v,double w) {
    for(int i=0;i<4;++i) a[i]+=v[i]*w;
  }
  U fromDAG(U i,const vector<Color>& values,U bg) {
    U p=cstart.at(i),tag=compiled.read(p),n=tag>>1;
    double total=0;array<double,4> acc{};
    for(U j=0;j<n;++j) {
      auto& v=values.at(compiled.read(p));
      double w=j+1==n && (tag&1)?1-total:take(compiled,p);
      total+=w;append(acc,v,w);++loads;
    }
    assert(p==(i+1<cstart.size()?cstart[i+1]:compiled.data.size()));
    return finish(acc,bg);
  }
  U fromLocal(U i,const vector<Color>& colors,U bg) {
    U p=dstart.at(i),num=direct.read(p),id=0;
    vector<pair<U,L>> paints;U edges=0;
    for(U j=0;j<num;++j) {
      U code=direct.read(p);id+=code>>1;
      L b=(code&1)?full:L(1)<<edges++;
      paints.push_back({id,b});
    }
    U tag=direct.read(p),n=tag>>1;
    double total=0;array<double,4> acc{};
    for(U j=0;j<n;++j) {
      L m=direct.get(p,(edges+7)/8);
      double w=j+1==n && (tag&1)?1-total:take(direct,p);
      // Stop at first opaque hit in reverse, then resume forward with
      // the original rounding. No gratuitous complete-stack baseline.
      auto lo=paints.end();
      while(lo!=paints.begin()) {
        auto [d,b]=*--lo;
        if((b==full || (b&m)) && colors.at(d-1)[3]==one24) break;
      }
      Color v{};
      for(;lo!=paints.end();++lo) {
        auto [d,b]=*lo;
        if(b==full || (b&m)) {v=pq_shot::obs::over(v,colors.at(d-1));++mixed;}
      }
      total+=w;append(acc,v,w);
    }
    assert(p==(i+1<dstart.size()?dstart[i+1]:direct.data.size()));
    return finish(acc,bg);
  }
  void test(const char* name,const vector<Color>& colors,U bg,const vector<U>& query,L index) {
    Bytes nodes;
    for(auto [parent,d]:dag) {nodes.var(parent);nodes.var(d);}
    U diff=0;
    for(int edit=0;edit<2;++edit) {
      vector<Color> palette=colors;
      if(edit) for(U d=1;d<=palette.size();++d) for(U k=0;k<3;++k) {
        auto& v=palette[d-1];v[k]=(d>>(k+2))&1?v[3]-v[k]:0;
      }
      vector<Color> values(1);
      U pos=0;
      while(pos<nodes.data.size()) {
        U parent=nodes.read(pos),d=nodes.read(pos);
        values.push_back(pq_shot::obs::over(values.at(parent),palette.at(d-1)));
      }
      assert(values.size()==dag.size()+1);
      for(U i:query) {
        U expected=ref.at(i)[edit];
        assert(fromLocal(i,palette,bg)==expected);
        assert(fromDAG(i,values,bg)==expected);
        if(edit) diff+=expected!=ref[i][0];
      }
    }
    L offsets=4*dstart.size(),warm=sizeof(Color)*(dag.size()+1);
    cout<<name<<" point="<<point<<" terms="<<terms<<" probes="<<trials<<" linkLookups="<<links
        <<" nodes="<<dag.size()<<" constant="<<collapse<<" omitted="<<omit<<" dirty="<<diff
        <<" loads="<<loads/2<<" directBlends="<<mixed/2<<" directB="<<direct.data.size()
        <<" compiledB="<<compiled.data.size()<<" nodeB="<<nodes.data.size()<<" offsetsB="<<offsets
        <<" warmB="<<warm<<" localTotal="<<index+offsets+direct.data.size()
        <<" dagTotal="<<index+offsets+compiled.data.size()+nodes.data.size()
        <<" liveTotal="<<index+offsets+compiled.data.size()+nodes.data.size()+warm<<endl;
  }
};
static Book area,points;
static vector<U> pixels;
static map<Color,U> labelMap;
static vector<Color> labels;
static vector<uint16_t> alpha;
static vector<Color> labelRef;
static void reset() {
  area.reset(false);points.reset(true);pixels.clear();labelMap.clear();
  labels.clear();alpha.clear();labelRef.clear();
}
static void begin(const Site& s,const Areas& a,const Areas& b,const array<L,64>& raw,
                  const vector<Color>& colors) {
  U xy=U(s.y*1920+s.x);
  if(!pixels.empty()) assert(xy>pixels.back());
  pixels.push_back(xy);
  area.add(s,a,colors);points.add(s,b,colors);
  Color field{};
  for(int j=0;j<4;++j) {
    L m=raw[8+16*j];
    Color c{};
    for(auto [d,bits]:s.paints) if(bits==full || (bits&m)) c=pq_shot::obs::over(c,colors[d-1]);
    field[j]=c[3];
  }
  labelRef.push_back(field);
  auto [it,added]=labelMap.emplace(field,U(labels.size()));
  if(added) labels.push_back(field);
  assert(it->second<=65535);
  alpha.push_back(uint16_t(it->second));
}
static void expect(int edit,U a,U b) {
  area.ref.back()[edit]=a;points.ref.back()[edit]=b;
}
static void check(const char* name,const vector<Color>& colors,U bg) {
  // Select the cheaper index at the image level. Both are addressable
  // in arbitrary order, without a previous pixel or frame.
  vector<L> bits(1920*1080/64);
  for(auto xy:pixels) bits[xy/64]|=L(1)<<(xy%64);
  vector<U> rank;
  U sum=0;
  for(auto m:bits) {rank.push_back(sum);sum+=popcount(m);}
  assert(sum==pixels.size());
  L index=min(4*pixels.size(),12*bits.size());
  vector<U> order=pixels;
  shuffle(order.begin(),order.end(),mt19937(311));
  vector<U> query;
  for(U xy:order) {
    U a=lower_bound(pixels.begin(),pixels.end(),xy)-pixels.begin();
    U b=rank[xy/64]+popcount(bits[xy/64]&low(xy%64));
    assert(a==b && labels.at(alpha.at(b))==labelRef.at(b));
    query.push_back(b);
  }
  L labelBytes=16*labels.size()+2*alpha.size();
  cout<<name<<" pixels="<<sum<<" addressesB="<<index<<" labelKeys="<<labels.size()
      <<" labelB="<<labelBytes<<" finishedB="<<index+labelBytes+4*pixels.size()<<endl;
  area.test(name,colors,bg,query,index+labelBytes);
  points.test(name,colors,bg,query,index+labelBytes);
}
} // namespace replay
