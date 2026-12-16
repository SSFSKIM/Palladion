// Order-preserving batch composition in the domain of horizontal spans.
// PDL positions are used as synthetic exposure steps, not resampled motion.
#define PEEL_STUDY
#include "finite.cpp"
#include <cstring>
using State=array<float,8>;
using Triplet=array<float,3>;
using Sequence=array<U,8>;
using Inputs=array<State,8>;
using Palette=array<State,2>;
using Frame=vector<vector<pair<int,U>>>;

struct StateHash {
  size_t operator()(const Palette& p) const {
    L h=0;
    for(auto& s:p) for(auto x:s) h=(h^bit_cast<U>(x))*0x9e3779b185ebca87ull;
    return h;
  }
};
struct TupleHash {
  size_t operator()(const Sequence& v) const {
    L h=0;
    for(auto x:v) h=(h^x)*0x9e3779b185ebca87ull+(h>>31);
    return h;
  }
};
// binary16 values represented as floats, finite [0,1]. Rounding ties to even.
static float half(float x) {
  if(x==0) return 0;
  int step=max(-24,ilogbf(x)-10);
  return ldexpf(nearbyintf(ldexpf(x,-step)),step);
}
static float dec(float v) {
  return v<=.04045f?v/12.92f:powf((v+.055f)/1.055f,2.4f);
}
static float enc(float v) {
  return v<=.0031308f?12.92f*v:1.055f*powf(v,1.f/2.4f)-.055f;
}
static constexpr Triplet bg={.032f,.012f,.08f};
static Triplet finish(const State& a,Triplet sum,int count) {
  Triplet value;
  for(int k=0;k<3;++k) {
    float b=sum[k]/float(count);
    value[k]=a[3]==1?dec(a[k]):a[3]==0?b:dec(a[k]+(1-a[3])*enc(b));
  }
  return value;
}
static U pack(Triplet c) {
  U v=0xff000000;
  for(int k=0;k<3;++k) v|=U(clamp(int(enc(c[k])*255+.5f),0,255))<<(8*k);
  return v;
}
static bool equalBits(const Triplet& a,const Triplet& b) {
  return memcmp(a.data(),b.data(),sizeof(float)*3)==0;
}
static Triplet stream(const Inputs& input) {
  Triplet closed{},open=bg;
  int n=1;
  for(int j=1;j<8;++j) {
    if(input[j]==input[j-1]) {
      for(int k=0;k<3;++k) open[k]+=bg[k];
      ++n;
    } else {
      auto v=finish(input[j-1],open,n);
      for(int k=0;k<3;++k) closed[k]+=(float(n)/8)*v[k];
      n=1; open=bg;
    }
  }
  auto v=finish(input.back(),open,n);
  for(int k=0;k<3;++k) closed[k]+=(float(n)/8)*v[k];
  return closed;
}
struct Evaluator {
  vector<Palette>& states;
  vector<array<Triplet,8>> cache;
  vector<unsigned char> seen;
  int version;
  L runs=0,closes=0,adds=0;
  array<Triplet,8> prefix{};
  Evaluator(vector<Palette>& table,int v):states(table),cache(table.size()),seen(table.size()),version(v) {
    prefix[0]=bg;
    for(int i=1;i<8;++i) for(int k=0;k<3;++k) prefix[i][k]=prefix[i-1][k]+bg[k];
  }
  Triplet eval(Sequence seq,bool byId=false) {
    Triplet c{};
    for(int i=0;i<8;) {
      ++runs;
      auto id=seq[i]; int j=i+1;
      while(j<8 && (byId?seq[j]==id:states[seq[j]][version]==states[id][version])) ++j;
      int k=j-i-1;
      if(!(seen[id]>>k&1)) {
        cache[id][k]=finish(states[id][version],prefix[k],k+1);
        seen[id]|=1<<k; ++closes;
      }
      for(int a=0;a<3;++a) c[a]+=float(k+1)*.125f*cache[id][k][a];
      ++adds; i=j;
    }
    return c;
  }
};
struct Film {
  int w,h;
  Stats geometry;
  vector<Palette> values;
  unordered_map<Palette,U,StateHash> ids;
  vector<Frame> frames;
  unordered_map<Sequence,U,TupleHash> tuples;
  vector<Sequence> programs;
  Frame placed;
  L sourceRuns=0,steps=0,commands=0,spans=0,heldPixels=0,heldBlocks=0;
  explicit Film(int width):w(width),h(width*9/16),placed(h){}
  void prepare(const List& l,U f) {
    Grammar grammar;
    Sweep sweep(w,h,geometry);
    auto s=grammar.prepare(l,f,false,sweep);
    vector<RGBA> palette;
    for(auto p:s.ink) palette.push_back(rgba(p));
    Recipe q;
    Frame frame(h);
    Grammar::visit(sweep,[&](int y,int x,int end,const Active& active){
      ++steps; commands+=active.size(); q.clear();
      float tr[4]={1,1,1,1};
      for(auto [id,m]:active) {
        q.push_back(L(id)<<4); q.push_back(m);
        U p=points(m);
        for(int k=0;k<4;++k) if(p>>k&1) tr[k]*=1-float(palette[id][3])/one;
      }
      auto c=finite6(q,palette).colour;
      Palette pair{};
      for(int k=0;k<4;++k) {
        pair[0][k]=half(float(c[k])/one);
        pair[0][4+k]=half(1-tr[k]);
      }
      // A post-resolve encoded monochrome override: same alpha and point
      // tests. Different colours can become identical only on the revision.
      pair[1]=pair[0];
      for(int k=0;k<3;++k) pair[1][k]=half(.75f*pair[0][3]);
      auto [it,newValue]=ids.try_emplace(pair,U(values.size()));
      if(newValue) values.push_back(pair);
      auto& row=frame[y];
      if(!row.empty() && row.back().second==it->second) row.back().first=end;
      else { ++sourceRuns; row.emplace_back(end,it->second); }
      assert(x<end);
    });
    frames.push_back(move(frame));
  }
  // Row zipper, no pixel-sized intermediate. The other arm interning tuples
  // has to do this too, exactly once, before repeat queries can be cheaper.
  template<class Fn> void zip(Fn fn) {
    for(int y=0;y<h;++y) {
      array<U,8> i{};
      for(int x=0;x<w;) {
        int end=w;
        Sequence ids{};
        for(int j=0;j<8;++j) {
          auto val=frames[j][y].at(i[j]);
          end=min(end,val.first); ids[j]=val.second;
        }
        assert(end>x);
        fn(ids,y,x,end);
        for(int j=0;j<8;++j) i[j]+=frames[j][y][i[j]].first==end;
        x=end;
      }
    }
  }
  void compile() {
    vector<bool> held((w/8)*((h+7)/8),true);
    zip([&](const Sequence& seq,int y,int x,int end){
      ++spans;
      auto [it,isNew]=tuples.try_emplace(seq,U(programs.size()));
      if(isNew) programs.push_back(seq);
      placed[y].emplace_back(end,it->second);
      bool same=all_of(seq.begin()+1,seq.end(),[&](U j){return j==seq[0];});
      if(same) heldPixels+=end-x;
      else for(int k=x/8;k<=(end-1)/8;++k) held[(y/8)*(w/8)+k]=false;
    });
    heldBlocks=count(held.begin(),held.end(),true);
    tuples.clear(); ids.clear();
  }
  void compare(int v) {
    Evaluator local(values,v),shared(values,v),mutant(values,v);
    vector<Triplet> results;
    for(auto& seq:programs) results.push_back(shared.eval(seq));
    vector<Triplet> words(w*h);
    Pixels packed(w*h);
    for(int y=0;y<h;++y) {
      int x=0;
      for(auto [end,idx]:placed[y]) {
        auto linear=results[idx];
        fill(words.begin()+y*w+x,words.begin()+y*w+end,linear);
        fill(packed.begin()+y*w+x,packed.begin()+y*w+end,pack(linear));
        x=end;
      }
    }
    L diff=0,diffByte=0,denseCloses=0,changed=0;
    zip([&](const Sequence& seq,int y,int x,int end){
      auto c=local.eval(seq),bad=mutant.eval(seq,true);
      Inputs active;
      for(int j=0;j<8;++j) active[j]=values[seq[j]][v];
      Triplet oracle=stream(active);
      assert(equalBits(c,oracle));
      if(!equalBits(bad,oracle)) diff+=end-x;
      if(pack(bad)!=pack(oracle)) diffByte+=end-x;
      U expected=pack(oracle);
      for(int k=x;k<end;++k) {
        assert(equalBits(words[y*w+k],oracle));
        assert(packed[y*w+k]==expected);
      }
      bool held=true;
      for(int j=0;j<8;++j) {
        denseCloses+=(end-x)*(!j || active[j]!=active[j-1]);
        held&=active[j]==active[0];
      }
      changed+=held*(end-x);
    });
    cout<<"override="<<v<<" denseCloses="<<denseCloses<<" heldPx="<<changed
        <<" localRuns="<<local.runs<<" localCache="<<local.closes
        <<" tupleRuns="<<shared.runs<<" tupleCache="<<shared.closes
        <<" idError="<<diff<<" packedError="<<diffByte<<endl;
  }
  void run(const List& l,U start,const char* name) {
    for(U j=0;j<8;++j) prepare(l,start+j);
    compile();
    cout<<name<<" width="<<w<<" first="<<start<<" segments="<<geometry.segments
        <<" crosses="<<geometry.crossings<<" intervals="<<steps<<" cmds="<<commands
        <<" sourceRuns="<<sourceRuns<<" states="<<values.size()<<" jointRuns="<<spans
        <<" programs="<<programs.size()<<" heldPx="<<heldPixels<<" heldBlocks="<<heldBlocks
        <<"/"<<(w/8)*((h+7)/8)<<" sourceB="<<sourceRuns*6+8*(h+1)*4+16*values.size()
        <<" jointB="<<spans*6+(h+1)*4+16*values.size()+32*programs.size()
        <<" checkedB="<<2ull*w*h*16<<endl;
    compare(1);compare(0);
  }
};
#ifndef CHANNEL_STUDY
int main(int argc,char** argv) {
  assert(argc==3);
  List math(argv[1]),art(argv[2]);
  Film(1920).run(math,50,"math");
  Film(320).run(art,0,"parallax");
  Film(1920).run(art,0,"parallax");
  rusage usage{}; getrusage(RUSAGE_SELF,&usage);
  cout<<"peakKiB="<<usage.ru_maxrss<<endl;
}
#endif
