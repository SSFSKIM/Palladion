// Can exact byte-store zeros be certified more cheaply than a full filter?
// The standalone S1 filter implementation is also the dense numerical oracle.
#define PUSH_STUDY
#include "support.cpp"
#include "round.h"
namespace proto {
struct ThreadPool {
  template<class T> void parallel_for(int,T){std::abort();}
};
#include "stored.h"
}

namespace experiment {
using Bits=vector<unsigned char>;
using proto::Target;
using proto::FilterPlan;
constexpr int tile=4;
U packed(Pixel p){return proto::pack8(p.data());}
Pixel quant(Pixel p){Pixel q; proto::unpack8(packed(p),q.data()); return q;}
float bound(Pixel p){return *max_element(p.begin(),p.end());}
bool pm(Pixel p){return bound(p)==p[3];}
struct Bill {
  L layers=0,high=0,low=0,active=0,decimated=0,stored=0;
  L support=0,proved=0,missed=0,nonzeroHalf=0,nonzeroFloat=0;
  L boundDots=0,boundSamples=0,reverse=0,positions=0,passSites=0;
  L geomH=0,geomV=0,proofH=0,proofV=0,alphaOnly=0;
  L hCount=0,vCount=0,watched=0,partialV=0,peakScratch=0;
  float maxTail=0;
  Pixel tail{};
  void add(const Bill& b) {
    layers+=b.layers; high+=b.high; low+=b.low; active+=b.active; decimated+=b.decimated;
    stored+=b.stored; support+=b.support; proved+=b.proved; missed+=b.missed;
    nonzeroHalf+=b.nonzeroHalf; nonzeroFloat+=b.nonzeroFloat;
    boundDots+=b.boundDots; boundSamples+=b.boundSamples; reverse+=b.reverse;
    positions+=b.positions; passSites+=b.passSites;
    geomH+=b.geomH; geomV+=b.geomV; proofH+=b.proofH; proofV+=b.proofV;
    alphaOnly+=b.alphaOnly; hCount+=b.hCount; vCount+=b.vCount;
    watched+=b.watched; partialV+=b.partialV; peakScratch=max(peakScratch,b.peakScratch);
    if(b.maxTail>maxTail) { maxTail=b.maxTail; tail=b.tail; }
  }
  void report(const string& name) const {
    cout<<name<<" layers "<<layers<<" decimated "<<decimated<<" sites "<<high
        <<" low "<<low<<" source "<<active<<" candidate "<<support<<" stored "<<stored
        <<" proved "<<proved<<" missed "<<missed<<" floatTail "<<nonzeroFloat<<" halfTail "<<nonzeroHalf
        <<" peakAlpha255 "<<maxTail*255<<" boundDots "<<boundDots<<" sampleTaps "<<boundSamples
        <<" reverse "<<reverse<<" positions "<<positions<<" windowSites "<<passSites
        <<" geomHV "<<geomH<<"/"<<geomV<<" proofHV "<<proofH<<"/"<<proofV
        <<" scalarFull "<<alphaOnly<<" dotSites "<<hCount<<"/"<<vCount
        <<" keptBilinearNeighbours "<<partialV<<" checkedTerms "<<watched<<" peakScratch "<<peakScratch<<'\n';
    assert(stored+proved+missed==support);
    if(maxTail>0) {
      Pixel accum{};
      for(int j=0;j<256;++j) over(accum.data(),bit_cast<C4>(tail));
      cout<<"repeated "<<name<<" raw"; for(float x:tail) cout<<" "<<x;
      cout<<" pm256"; for(float x:accum) cout<<" "<<x;
      cout<<" byte256 "<<packed(accum)<<'\n';
      assert(packed(tail)==0 && pm(accum));
    }
  }
};
struct Entry {
  int w,h;
  FilterPlan p;
  int r,F,W,H,tw,th,ch;
  bool shadow;
  vector<float> k;
  vector<Pixel> low;
  Bits live,hLive,vLive,needV,baseV;
  vector<double> caps;
  Bill& bill;
  Entry(const Target& t,bool exact,Bill& b): w(t.x1-t.x0),h(t.y1-t.y0),p(proto::plan_filter(t,exact)),
    r(p.radius),F(p.factor),W(p.lw),H(p.lh),tw((W+tile-1)/tile),th((H+tile-1)/tile),
    ch(t.filter==1?4:1),shadow(ch==1),low(W*H),live(W*H),needV(W*H),baseV(W*H),
    caps(tw*th),bill(b) {
    assert(w%F==0 && h%F==0 && F<=16 && r<=114);
    proto::gauss_weights(p.sigma_g,r,k);
    assert(k.front()>0);
    for(int i=1;i<=r;++i) assert(k[r+i]<=k[r+i-1] && k[r+i]==k[r-i]);
    ++bill.layers; bill.decimated+=F!=1; bill.high+=w*h; bill.low+=W*H;
  }
  // Count occupied source sites in every horizontal/vertical support window.
  vector<int> window(const Bits& bits,bool vertical) {
    vector<int> result(W*H);
    int size=vertical?H:W,step=vertical?W:1;
    for(int j=0;j<(vertical?W:H);++j) {
      int origin=vertical?j:j*W,n=0;
      for(int i=0;i<min(size,r);++i) n+=bits[origin+i*step];
      for(int i=0;i<size;++i) {
        if(i+r<size) n+=bits[origin+(i+r)*step];
        if(i>r) n-=bits[origin+(i-r-1)*step];
        result[origin+i*step]=n;
      }
    }
    bill.passSites+=W*H;
    return result;
  }
  void prepare(const Dense& input) {
    for(int y=0;y<H;++y) for(int x=0;x<W;++x) {
      Pixel a{};
      for(int j=0;j<F;++j) for(int i=0;i<F;++i) {
        auto s=input[(F*y+j)*w+F*x+i];
        assert(pm(s));
        bill.active+=s[3]>0;
        for(int c=0;c<4;++c) a[c]+=s[c];
      }
      for(float& v:a) v/=float(F*F);
      assert(pm(a));
      low[y*W+x]=a; live[y*W+x]=a[3]>0;
      caps[(y/tile)*tw+x/tile]+=a[3];
    }
    vector<double> tmp(tw*th);
    // The largest coefficient between a pair of tiles occurs at their
    // nearest sites. Sum masses first, then apply these maxima separably.
    int rad=(r+tile-1)/tile;
    for(int axis=0;axis<2;++axis) {
      int size=axis?th:tw,step=axis?tw:1;
      for(int j=0;j<(axis?tw:th);++j) for(int i=0;i<size;++i) {
        int at=(axis?j:j*tw)+i*step;
        double sum=0;
        for(int t=max(-rad,-i);t<=min(rad,size-1-i);++t) {
          int distance=max(0,abs(t)*tile-(tile-1));
          assert(distance<=r);
          sum+=caps[at+t*step]*k[r+distance]; ++bill.boundDots;
        }
        tmp[at]=sum;
      }
      caps.swap(tmp);
    }
    for(double& v:caps) v*=1.0001;
  }
  template<class T> void taps(int x,int y,T fn) const {
    if(F==1) {
      if(x>=0 && x<W && y>=0 && y<H) fn(x,y,1.f);
      return;
    }
    float fx=(x+.5f)/F-.5f,fy=(y+.5f)/F-.5f;
    int a=int(floor(fx)),b=int(floor(fy));
    float u=fx-a,v=fy-b;
    for(int j=0;j<2;++j) for(int i=0;i<2;++i) {
      float wt=(i?u:1-u)*(j?v:1-v);
      if(wt && a+i>=0 && b+j>=0 && a+i<W && b+j<H) fn(a+i,b+j,wt);
    }
  }
  void run(const Target& t,const Dense& input,bool exact) {
    assert(t.dx_px==int(t.dx_px) && t.dy_px==int(t.dy_px));
    int dx=shadow?int(t.dx_px):0,dy=shadow?int(t.dy_px):0;
    if(shadow) for(int c=0;c<3;++c) assert(t.shadow[c]>=0 && t.shadow[c]<=t.shadow[3]);
    vector<float> refOut;
    refOut.reserve(w*h*4);
    for(auto a:input) refOut.insert(refOut.end(),a.begin(),a.end());
    proto::apply_filter_cpu(t,refOut,nullptr,exact); // never an input of the skip decision
    prepare(input);
    auto hc=window(live,false);
    hLive.resize(W*H);
    for(int i=0;i<W*H;++i) hLive[i]=hc[i]>0;
    auto vc=window(hLive,true);
    vLive.resize(W*H);
    for(int i=0;i<W*H;++i) vLive[i]=vc[i]>0;
    Bits required(w*h);
    Bits below(W*H);
    float tint=shadow?t.shadow[3]:1.f;
    for(int y=0;y<h;++y) for(int x=0;x<w;++x) {
      int i=y*w+x;
      bool direct=shadow && input[i][3]!=0;
      if(shadow && input[i][3]==1) {
        ++bill.support; required[i]=1; continue;
      }
      bool reach=false;
      float a=0;
      taps(x-dx,y-dy,[&](int u,int v,float z) {
        ++bill.boundSamples;
        if(!vLive[v*W+u]) return;
        reach=true;
        a+=z*float(caps[(v/tile)*tw+u/tile]);
      });
      bool keep=direct || lroundf(clamp(tint*a,0.f,1.f)*255.f)>0;
      bill.support+=direct||reach;
      bill.proved+=reach && !keep;
      required[i]=keep;
      if(!reach) continue;
      taps(x-dx,y-dy,[&](int u,int v,float) {
        ++bill.reverse;
        int j=v*W+u;
        if(!vLive[j]) return;
        baseV[j]=1;
        if(keep) needV[j]=1;
        else below[j]=1;
      });
    }
    auto baseH=window(baseV,true),needH=window(needV,true);
    Dense a(W*H),b(W*H);
    for(int i=0;i<W*H;++i) {
      if(baseH[i]) {
        bill.geomH+=ch*hc[i]; bill.alphaOnly+=hc[i];
      }
      if(baseV[i]) {
        bill.geomV+=ch*vc[i]; bill.alphaOnly+=vc[i];
      }
      bill.partialV+=needV[i] && below[i];
    }
    for(int axis=0;axis<2;++axis) {
      auto& src=axis?a:low;
      auto& dst=axis?b:a;
      auto& present=axis?hLive:live;
      for(int y=0;y<H;++y) for(int x=0;x<W;++x) {
        int i=y*W+x;
        if(axis?!needV[i]:!needH[i] || !hLive[i]) continue;
        (axis?bill.vCount:bill.hCount)++;
        int pos=axis?y:x,size=axis?H:W,stride=axis?W:1;
        int lo=max(-r,-pos),hi=min(r,size-1-pos);
        bill.watched+=hi-lo+1;
        Pixel sum{};
        int n=0;
        for(int j=lo;j<=hi;++j) {
          int u=i+j*stride;
          if(!present[u]) continue;
          if(axis) assert(needH[u]);
          for(int c=4-ch;c<4;++c) sum[c]+=k[r+j]*src[u][c];
          ++n;
        }
        assert(n==(axis?vc[i]:hc[i]));
        (axis?bill.proofV:bill.proofH)+=ch*n;
        dst[i]=sum;
      }
    }
    // Reconstruct using all positive interpolation taps. Check the whole
    // stored RGBA word, and quantify what would go wrong without that store.
    for(int y=0;y<h;++y) for(int x=0;x<w;++x) {
      int i=y*w+x;
      Pixel truth; copy_n(refOut.data()+4*i,4,truth.data());
      assert(pm(truth));
      Pixel result{};
      if(required[i]) {
        ++bill.positions;
        if(!shadow || input[i][3]!=1) taps(x-dx,y-dy,[&](int u,int v,float z) {
          int j=v*W+u;
          assert(!vLive[j] || needV[j]);
          for(int c=4-ch;c<4;++c) result[c]+=z*b[j][c];
        });
        if(shadow) {
          float value=result[3],m=1-input[i][3];
          for(int c=0;c<4;++c) result[c]=input[i][c]+m*t.shadow[c]*value;
        }
        assert(result==truth);
      } else if(truth[3]>0) {
        ++bill.nonzeroFloat; bill.nonzeroHalf+=to_half(truth[3])!=0;
        if(truth[3]>bill.maxTail) {bill.maxTail=truth[3];bill.tail=truth;}
      }
      U out=packed(truth);
      assert(packed(result)==out);
      bill.stored+=out!=0;
      bill.missed+=required[i] && !out;
    }
    // Auxiliary decision arrays incl the reach comparator and diagnostic
    // below mask. Excludes ordinary image/filter storage, allocator metadata.
    bill.peakScratch=max<L>(bill.peakScratch,L(W)*H*(6+4*sizeof(int))+w*h+2*tw*th*sizeof(double));
  }
};
void test(const Target& t,const Dense& input,bool exact,Bill& b) {
  Entry(t,exact,b).run(t,input,exact);
}
void original(const pdl::DisplayList& dl) {
  Execute e(dl,51,Span);
  Bill all[2][2],focal[2],stars[2];
  for(auto it:e.scene.layers[0].items) if(it.layer>=0) {
    auto& l=e.scene.layers[it.layer];
    auto& layer=dl.nodes[l.node];
    assert(layer.filter && layer.clip_path==pdl::kNoClip && layer.layer_opacity==1);
    for(auto c:l.items) if(c.layer>=0) {
      assert(!dl.nodes[e.scene.layers[c.layer].node].filter);
      e.layer(c.layer);
    }
    auto support=e.raster(it.layer,{0,0,e.w,e.h});
    Target t; t.filter=layer.filter; t.sigma_px=layer.sigma;
    t.dx_px=layer.dx; t.dy_px=layer.dy;
    Pixel tint=bit_cast<Pixel>(premul8(layer.shadow_rgba));
    copy(tint.begin(),tint.end(),t.shadow);
    // Same zero-origin phase in each arm, generous crop to contain even
    // a downsampled reconstruction. Canvas clipping still applies.
    t.x1=e.w; t.y1=e.h;
    auto p=proto::plan_filter(t,false);
    int F=p.factor;
    int halo=max(int(ceil(3*t.sigma_px)),(p.radius+3)*F)+int(max(abs(t.dx_px),abs(t.dy_px)))+1;
    auto box=support.box.dilate(halo)&IRect{0,0,e.w,e.h};
    if(box.empty()) {cout<<"empty layer "<<it.layer<<'\n'; continue;}
    t.x0=box.x0/F*F; t.y0=box.y0/F*F;
    t.x1=(box.x1+F-1)/F*F; t.y1=(box.y1+F-1)/F*F;
    assert(t.x1<=e.w && t.y1<=e.h);
    int w=t.x1-t.x0,h=t.y1-t.y0;
    Dense input(w*h);
    for(int y=0;y<e.h;++y) for(auto z:support.rows[y]) for(int x=z.a;x<z.b;++x)
      input[(y-t.y0)*w+x-t.x0]=quant(e.content[y*e.w+x]);
    for(int exact=0;exact<=int(F!=1);++exact) {
      Bill b;
      test(t,input,exact,b);
      if(layer.group==4 && layer.filter==1) focal[exact]=b;
      if(layer.group==2) stars[exact]=b;
      all[exact][t.filter-1].add(b);
      if(F==1) {
        all[1][t.filter-1].add(b);
        if(layer.group==2) stars[1]=b;
      }
    }
  }
  e.s.print("source");
  for(int exact=0;exact<2;++exact) {
    string s=exact?"full":"adaptive";
    for(int i=0;i<2;++i) all[exact][i].report(s+(i?"Shadow":"Blur"));
    stars[exact].report(s+"Stars"); focal[exact].report(s+"Atmosphere");
  }
}

void controls() {
  Target t; t.x1=t.y1=256; t.filter=pdl::Blur; t.sigma_px=26;
  Pixel white{1,1,1,1};
  Dense one(256*256);
  one[128*256+128]=white;
  Bill single,cluster;
  test(t,one,true,single);
  single.report("impulse");
  assert(single.stored==0 && single.proved==157*157 && !single.proofV);
  for(int y=127;y<=129;++y) for(int x=127;x<=129;++x) one[y*256+x]=white;
  test(t,one,true,cluster);
  cluster.report("nine");
  assert(cluster.stored>0); // nine terms that would each round to zero
  Bill scaled;
  test(t,one,false,scaled);
  scaled.report("nineAdaptive");
  assert(scaled.stored>0 && scaled.partialV);
  Bill dense;
  Dense all(256*256,quant(Pixel{.09f,.1f,.2f,.2f}));
  test(t,all,true,dense);
  dense.report("dense");
  assert(dense.proved==0 && dense.support==256*256);
  // A shadow can land on an otherwise blank destination. Do not translate
  // away the original paint or clip the generated alpha at the source box.
  t.filter=pdl::DropShadow; t.dx_px=-19; t.dy_px=23; t.sigma_px=4;
  t.shadow[0]=.25f; t.shadow[3]=.5f;
  Bill displaced;
  test(t,one,true,displaced);
  displaced.report("offset");
  assert(displaced.stored>9 && displaced.proved);
}
}
int main(int argc,char** argv) {
  using namespace experiment;
  assert(argc==3 && nthreads()==1);
  std::cout<<std::unitbuf;
  controls(); original(pdl::load(argv[2]));
}
