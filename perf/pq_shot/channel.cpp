// Streaming comparison. The previous generator's dense atlas is a source and
// independent reference only. No token from that atlas enters the row merger.
#define CHANNEL_STUDY
#include "exposure.cpp"
using HState=array<uint16_t,8>;
using HSpan=pair<int,HState>;
using HLine=vector<HSpan>;
using Window=array<HLine,8>;

static float widen(U code) {
  U e=code>>10,m=code&1023;
  return e==0?ldexpf(float(m),-24):ldexpf(float(1024+m),int(e)-25);
}
// Only used to simulate the half-word wire. All inputs are already rounded.
static U narrow(float x) {
  if(x==0) return 0;
  U bits=bit_cast<U>(x);
  int e=int(bits>>23)-112;
  U code=e<=0?U(ldexpf(x,24)):U(e*1024)+((bits>>13)&1023);
  assert(widen(code)==x);
  return code;
}
static HState encode(State v) {
  HState out;
  for(U i=0;i<8;++i) out[i]=uint16_t(narrow(v[i]));
  return out;
}
static State decode(const HState& h) {
  State out;
  for(U i=0;i<8;++i) out[i]=widen(h[i]);
  return out;
}
struct Channel {
  vector<float> lut;
  array<Triplet,8> bgMean{},bgCode{};
  struct Entry { array<uint16_t,4> rgba{}; int length{}; Triplet colour{}; };
  array<Entry,512> small{};
  L blank=0,solid=0,trans=0,hits=0,ordinary=0,lutFetch=0,outTable=0,stores=0;
  array<U,15361> packed{};
  explicit Channel() {
    lut.reserve(15361);
    for(U i=0;i<=15360;++i) {
      float x=widen(i);
      assert(narrow(x)==i);
      float d=dec(x);
      lut.push_back(d);
      packed[i]=U(clamp(int(enc(d)*255+.5f),0,255));
    }
    Triplet sum=bg;
    for(int j=0;j<8;++j) {
      if(j) for(int k=0;k<3;++k) sum[k]+=bg[k];
      for(int k=0;k<3;++k) {
        bgMean[j][k]=sum[k]/float(j+1);
        bgCode[j][k]=enc(bgMean[j][k]);
      }
    }
  }
  Triplet close(const HState& v,int length) {
    if(!v[3]) { ++blank; return bgMean[length-1]; }
    if(v[3]==15360) {
      ++solid;
      lutFetch+=3;
      return {lut[v[0]],lut[v[1]],lut[v[2]]};
    }
    ++trans;
    array<uint16_t,4> rgba{v[0],v[1],v[2],v[3]};
    U id=U(length);
    for(auto u:rgba) id=(id^u)*16777619u;
    auto& slot=small[(id^(id>>16))&511u];
    if(slot.length==length && slot.rgba==rgba) { ++hits; return slot.colour; }
    Triplet colour;
    float om=1-widen(v[3]);
    for(int k=0;k<3;++k) colour[k]=dec(widen(v[k])+om*bgCode[length-1][k]);
    slot={rgba,length,colour};
    ++stores;
    return colour;
  }
  pair<Triplet,U> ordered(const array<HState,8>& a) {
    Triplet out{};
    for(int i=0;i<8;) {
      int j=i+1;
      while(j<8 && a[j]==a[i]) ++j;
      auto c=close(a[i],j-i);
      for(int k=0;k<3;++k) out[k]+=float(j-i)*.125f*c[k];
      if(j-i==8 && a[i][3]==15360) {
        ++outTable;
        U word=0xff000000;
        for(int k=0;k<3;++k) word|=packed[a[i][k]]<<(8*k);
        return {out,word};
      }
      i=j;
    }
    ++ordinary; return {out,pack(out)};
  }
};

#ifndef FRONT_STUDY
static State asVersion(State s,U v) {
  if(v) {
    // A deliberately ineligible case for the opaque transfer table. Change
    // the premultiplied channels and both sorts of alpha together.
    for(float& x:s) x=half(x*.6875f);
  }
  return s;
}
static void study(Film& f,const char* name,U v) {
  Channel channel;
  vector<Palette> copy;
  for(auto& p:f.values) {
    auto state=asVersion(p[0],v);
    copy.push_back({state,state});
  }
  Evaluator control(copy,0);
  vector<Triplet> linear(f.w*f.h);
  Pixels bytes(f.w*f.h);
  Window strips;
  L peakWords=0,words=0,intervals=0,pixelOpaque=0,events=0,agreement=0;
  for(int y=0;y<f.h;++y) {
    L n=0;
    for(int j=0;j<8;++j) {
      strips[j].clear();
      for(auto [end,id]:f.frames[j][y]) {
        auto state=encode(copy[id][0]);
        if(!strips[j].empty() && strips[j].back().second==state) strips[j].back().first=end;
        else strips[j].emplace_back(end,state);
      }
      n+=strips[j].size();
    }
    peakWords=max(peakWords,n); words+=n;
    array<U,8> cursors{};
    array<HState,8> current;
    array<int,8> ends{};
    // A lane bit per step changing at each column; one bitmap word per 64.
    vector<unsigned char> which(f.w+1);
    vector<L> present(f.w/64+1);
    for(int j=0;j<8;++j) {
      int x=0;
      for(auto& span:strips[j]) {
        which[x]|=1u<<j; present[x/64]|=L(1)<<(x%64);
        x=span.first;
      }
      assert(x==f.w);
    }
    int left=0;
    auto emit=[&](int right) {
      if(left==right) return;
      ++intervals;
      auto [rgb,encoded]=channel.ordered(current);
      for(int x=left;x<right;++x) {
        linear[y*f.w+x]=rgb; bytes[y*f.w+x]=encoded;
        pixelOpaque+=(current[0][3]==15360);
      }
      left=right;
    };
    for(U block=0;block<present.size();++block) {
      for(L mask=present[block];mask;mask&=mask-1) {
        int x=block*64+countr_zero(mask);
        emit(x);
        for(U b=which[x];b;b&=b-1) {
          ++events;
          U j=countr_zero(b);
          assert(ends[j]==x);
          auto& span=strips[j].at(cursors[j]++);
          current[j]=span.second; ends[j]=span.first;
        }
      }
    }
    emit(f.w);
    for(int end:ends) assert(end==f.w);
  }
  // Strong fresh control: original row merge and unbounded close table keyed by
  // exact state ID + length. Also check independent, uncached step arithmetic.
  f.zip([&](const Sequence& seq,int y,int x,int end){
    auto result=control.eval(seq);
    Inputs source;
    for(U j=0;j<8;++j) source[j]=copy.at(seq[j])[0];
    auto exact=stream(source);
    U word=pack(exact);
    assert(equalBits(result,exact));
    for(int i=x;i<end;++i) {
      assert(equalBits(linear[y*f.w+i],exact) && bytes[y*f.w+i]==word);
      ++agreement;
    }
  });
  assert(agreement==L(f.w*f.h) && events==words);
  cout<<name<<" w="<<f.w<<" fade="<<v<<" source="<<words<<" peakRow="<<peakWords
      <<" intervals="<<intervals<<" opaqueOpening="<<pixelOpaque<<" pixels="<<agreement<<endl;
  L blankFills=0,solidFills=0;
  for(U i=0;i<control.seen.size();++i) {
    if(copy[i][0][3]==0) blankFills+=popcount(control.seen[i]);
    if(copy[i][0][3]==1) solidFills+=popcount(control.seen[i]);
  }
  cout<<"runs="<<control.runs<<" cacheFills="<<control.closes<<" cacheB="<<97*copy.size()
      <<" blankFills="<<blankFills<<" opaqueFills="<<solidFills
      <<" blank="<<channel.blank<<" opaque="<<channel.solid<<" mixed="<<channel.trans
      <<" hits="<<channel.hits<<" misses="<<channel.stores<<" lookups="<<channel.lutFetch
      <<" packedTable="<<channel.outTable<<" packedOrdinary="<<channel.ordinary
      <<" entryB="<<sizeof(Channel::Entry)<<endl;
}
static void poses(List& l,int w,U start,const char* name) {
  Film f(w);
  for(U j=0;j<8;++j) f.prepare(l,start+j);
  cout<<"segments="<<f.geometry.segments<<" crossings="<<f.geometry.crossings<<endl;
  study(f,name,0); study(f,name,1);
}
int main(int argc,char** argv) {
  assert(argc==3);
  List math(argv[1]),art(argv[2]);
  poses(math,1920,50,"math"); poses(art,320,0,"parallax"); poses(art,1920,0,"parallax");
  rusage usage{}; getrusage(RUSAGE_SELF,&usage);
  cout<<"peakKiB="<<usage.ru_maxrss<<endl;
}
#endif
