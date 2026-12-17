// Single-colour atmosphere arithmetic diagnostic. One isolated PDL layer,
// not a shipped Y5 producer. Numerical helpers extracted in probe.sh.
#include <cassert>
#include <bit>
#include <iostream>
#include <iomanip>
#include "sample.h"
#include "round.h"
namespace legacy {
struct ThreadPool {
  template<class T> void parallel_for(int,T) { std::abort(); }
};
#include "kernel.h"
}
namespace {
using namespace std;
using H=uint16_t;
using L=uint64_t;
using Pixel=array<float,4>;
using Key=array<H,4>; // b[0..3] = a for a filtered pixel
using Image=vector<Pixel>;
constexpr int X=48,W=744,Y=0,B=720,N=W*B,R=78;
constexpr float sigma=26;
constexpr Pixel ink{111/255.f,214/255.f,1,1};
int pack(float x) {return lround(clamp(x,0.f,1.f)*255.f);}
float byte8(float x) {return pack(x)/255.f;}
float halfStore(float x) {return from_half(to_half(x));}
Pixel q8(Pixel p) {for(auto& x:p) x=byte8(x); return p;}
Pixel gpu8(Pixel p) {for(auto& x:p) x=nearbyint(clamp(x,0.f,1.f)*255.f)/255.f; return p;}
Pixel half4(Pixel p) {for(auto& x:p) x=halfStore(x); return p;}
Key record(Pixel p) {
  Key k;
  for(int i=0;i<4;++i) {assert(p[i]>=0 && p[i]<=1); k[i]=to_half(p[i]);}
  return k;
}
struct Source {
  pdl::DisplayList dl;
  pdl::Node draw;
  Pixel color;
  explicit Source(const char* path):dl(pdl::load(path)) {
    assert(dl.frame_count==60 && dl.width==1920 && dl.height==1080);
    int found=0;
    for(size_t i=0;i<dl.nodes.size();++i) {
      auto l=dl.nodes[i];
      if(l.type!=pdl::PushLayer || l.group!=4 || l.filter!=pdl::Blur) continue;
      assert(l.layer_opacity==1 && l.sigma==sigma && l.clip_path==pdl::kNoClip);
      draw=dl.nodes.at(i+1);
      assert(draw.type==pdl::Draw && draw.group==4 && dl.nodes.at(i+2).type==pdl::PopLayer);
      auto p=dl.paints[draw.paint];
      assert(p.kind==0 && draw.opacity==.85f && p.rgba[3]==255);
      color=bit_cast<Pixel>(::ref::scale(::ref::premul8(p.rgba),draw.opacity));
      for(int c=0;c<4;++c) assert(color[c]==ink[c]*.85f);
      ++found;
    }
    assert(found==1);
  }
  Image render(int f) const {
    assert(dl.group(f,4).opacity==1);
    auto m=::ref::device(dl,f,1,4,draw.local);
    auto d=::ref::build_path(dl,draw.path,m,1080);
    auto b=d.pix().dilate(R) & ::ref::IRect{0,0,1920,1080};
    assert(b.x0>=X && b.y0>=Y && b.x1<=X+W && b.y1<=Y+B);
    Image out(N);
    ::ref::Xings crossings;
    for(int y=d.row0;y<d.row1;++y) {
      array<int,W+1> delta{};
      for(int k=0;k<::ref::NS;++k) ::ref::sample_runs(d,draw.fill_rule,y,k,crossings,[&](int l,int r) {
        assert(l>=X && r<=X+W);
        ++delta[l-X]; --delta[r-X];
      });
      int n=0;
      for(int x=0;x<W;++x) {
        n+=delta[x]; assert(n>=0 && n<=::ref::NS);
        for(int c=0;c<4;++c)
          out[(y-Y)*W+x][c]=float(double(color[c])*n/::ref::NS);
      }
      assert(n+delta[W]==0);
    }
    return out;
  }
};

template<class T> vector<T> weights() {
  if constexpr(is_same_v<T,double>) return ::ref::gauss_kernel(sigma);
  vector<T> k(2*R+1); T sum=0;
  for(int i=-R;i<=R;++i) sum+=(k[i+R]=exp(-float(i*i)/(2*sigma*sigma)));
  for(auto& x:k) x/=sum;
  return k;
}
// Scan in rows with the same increasing tap order per output as the pinned loops.
template<class T> Image filter(const Image& src,bool fp16=false) {
  auto k=weights<T>();
  Image tmp(N),dst(N);
  for(int axis=0;axis<2;++axis) {
    auto& out=axis?dst:tmp;
    auto& a=axis?tmp:src;
    for(int y=0;y<B;++y) {
      array<array<T,4>,W> row{};
      for(int t=-R;t<=R;++t) {
        int yy=y+(axis?t:0);
        if(yy<0 || yy>=B) continue;
        int offset=axis?0:t;
        auto w=k[t+R];
        for(int x=max(0,-offset);x<min(W,W-offset);++x) {
          const Pixel& p=a[yy*W+x+offset];
          for(int c=0;c<4;++c) row[x][c]+=w*p[c];
        }
      }
      for(int x=0;x<W;++x) {
        auto& p=out[y*W+x];
        for(int c=0;c<4;++c) p[c]=float(row[x][c]);
        if(fp16) p=half4(p);
      }
    }
  }
  return dst;
}
void check(const Image& raw,const Image& expected,bool wide,bool fp16=false) {
  vector<float> direct;
  direct.reserve(N*4);
  for(auto p:raw) direct.insert(direct.end(),p.begin(),p.end());
  if(wide) ::ref::gauss_blur(direct,W,B,sigma,0,4);
  else {
    legacy::gauss_1d(direct,W,B,4,sigma,true,nullptr);
    if(fp16) for(auto& v:direct) v=halfStore(v);
    legacy::gauss_1d(direct,W,B,4,sigma,false,nullptr);
    if(fp16) for(auto& v:direct) v=halfStore(v);
  }
  for(int i=0;i<N;++i) for(int c=0;c<4;++c)
    assert(bit_cast<unsigned>(direct[4*i+c])==bit_cast<unsigned>(expected[i][c]));
}

// Composite diagnostic: no tone-map term, backdrop display-linear black
// then white (or steady grey). Exact same-compared raw record -> one run.
float dec(float v) {return v<=.04045f?v/12.92f:powf((v+.055f)/1.055f,2.4f);}
float enc(float v) {return v<=.0031308f?12.92f*v:1.055f*powf(v,1.f/2.4f)-.055f;}
float closeChannel(Key k,int c,float bg) {
  float a=from_half(k[3]);
  if(a==0) return bg;
  return dec(from_half(k[c])+(1-a)*enc(bg));
}
int show(float v) {return int(floorf(enc(clamp(v,0.f,1.f))*255+.5f));}
int output(Key a,Key b,int c,bool steady=false) {
  if(a==b) return show(closeChannel(a,c,.5f));
  return show(.5f*closeChannel(a,c,steady?.5f:0.f)+.5f*closeChannel(b,c,steady?.5f:1.f));
}
void keys(Key k) {cout<<" ["<<k[0]<<","<<k[1]<<","<<k[2]<<","<<k[3]<<"]";}
struct Counts {
  vector<Key> prev=vector<Key>(N),alt=vector<Key>(N);
  L raw=0,changed=0,byteDiff=0,pairs=0,fixed=0,splits=0,rgbSplit=0,lost=0,added=0;
  L outputDiff=0,steadyDiff=0,evenIfBlue=0;
  float drift=0;
  int worst=-1,wf=0,wi=0,wc=0;
  Key q0{},q1{},p0{},p1{};
  void compare(int i,int f,Pixel p,Pixel q) {
    assert(p[3]==q[3] && p[2]==p[3] && q[2]==q[3]);
    Key a=record(p),b=record(q);
    raw+=p!=q; changed+=a!=b; byteDiff+=q8(p)!=q8(q);
    for(int c=0;c<3;++c) drift=max(drift,255*abs(p[c]-q[c]));
    if(f>48) {
      ++pairs;
      bool split=prev[i]!=a,sub=alt[i]!=b;
      splits+=split;
      fixed+=prev[i][3]==a[3];
      rgbSplit+=split && prev[i][3]==a[3];
      if(split!=sub) {
        assert(prev[i][3]==a[3]);
        lost+=split; added+=sub;
        int peak=0,steady=0,channel=0;
        for(int c=0;c<3;++c) {
          int d=abs(output(prev[i],a,c)-output(alt[i],b,c));
          steady=max(steady,abs(output(prev[i],a,c,true)-output(alt[i],b,c,true)));
          if(d>peak) {peak=d; channel=c;}
          if(c==2) evenIfBlue+=d!=0;
        }
        outputDiff+=peak>0; steadyDiff+=steady>0;
        if(peak>worst) {
          worst=peak; wf=f; wi=i; wc=channel;
          p0=prev[i]; p1=a; q0=alt[i]; q1=b;
        }
      }
    }
    prev[i]=a; alt[i]=b;
  }
  void report(const char* tag) const {
    cout<<tag<<" floatDiff "<<raw<<" maxCode "<<drift<<" packedDiff "<<byteDiff<<" halfDiff "<<changed
        <<" pairs "<<pairs<<" sameA "<<fixed<<" splits "<<splits<<" rgbOnly "<<rgbSplit
        <<" lost "<<lost<<" added "<<added<<" flipsOutput "<<outputDiff<<" flipsSteady "<<steadyDiff
        <<" flipsBlue "<<evenIfBlue<<" peak "<<worst;
    if(worst>=0) {
      cout<<" pose "<<wf-1<<"->"<<wf<<" xy "<<X+wi%W<<","<<Y+wi/W<<" c "<<wc;
      keys(p0); keys(p1); keys(q0); keys(q1);
      cout<<" codes "<<output(p0,p1,wc)<<"/"<<output(q0,q1,wc)<<" blue "<<output(p0,p1,2)<<"/"<<output(q0,q1,2);
    }
    cout<<'\n';
  }
};

Pixel recolor(float alpha,Pixel tint=ink) {
  for(float& x:tint) x*=alpha;
  return tint;
}
struct Repair {
  L uncertain=0,wrong=0,horizontal=0,htaps=0,vtaps=0,checks=0;
  // Certify the unquantized-input, float-store paths at the HALF record only.
  // Replay just the unresolved channels with original horizontal rounding.
  template<class T> void run(const Image& src,const Image& baseline) {
    auto k=weights<T>();
    double eps=is_same_v<T,double>?1.e-6:4.1e-5;
    for(int c=0;c<2;++c) {
      vector<float> h(N,-1.f);
      for(int i=0;i<N;++i) {
        int x=i%W,y=i/W;
        float v=baseline[i][3]*ink[c];
        H target=to_half(baseline[i][c]);
        ++checks;
        assert(abs(double(baseline[i][c])-v)<=eps*v);
        H lo=to_half(float(v*(1-eps))),hi=to_half(float(v*(1+eps)));
        if(lo==hi) {assert(lo==target && to_half(v)==target); continue;}
        ++uncertain; wrong+=target!=to_half(v);
        T total=0;
        for(int j=max(-R,-y);j<=min(R,B-1-y);++j) {
          int idx=i+j*W;
          if(h[idx]<0) {
            ++horizontal;
            T sum=0;
            for(int t=max(-R,-x);t<=min(R,W-1-x);++t) {
              sum+=k[t+R]*src[idx+t][c]; ++htaps;
            }
            h[idx]=float(sum);
          }
          total+=k[j+R]*h[idx]; ++vtaps;
        }
        assert(float(total)==baseline[i][c] && to_half(float(total))==target);
      }
    }
  }
  void report(const char* tag) const {
    cout<<tag<<" checks "<<checks<<" uncertain "<<uncertain<<" wrong "<<wrong
        <<" horizontal "<<horizontal<<" hTaps "<<htaps<<" vTaps "<<vtaps<<'\n';
  }
};

#ifndef RESIDUAL_STUDY
void run(const Source& s) {
  Counts d,f,post,pre,stored,late,ratio,half;
  Repair rd,rf;
  L edge=0,preLoss=0,alphaCollision=0;
  Pixel tint=q8(s.color);
  for(auto& x:tint) x/=byte8(s.color[3]);
  cout<<setprecision(9)<<"unormFull";
  for(auto x:s.color) cout<<" "<<pack(x);
  cout<<'\n';
  array<int,256> seen; seen.fill(-1);
  for(int n=0;n<=::ref::NS;++n) {
    Pixel p=s.color;
    for(auto& v:p) v=float(double(v)*n/::ref::NS);
    int a=pack(p[3]),rg=(pack(p[0])<<8)|pack(p[1]);
    if(seen[a]>=0 && seen[a]!=rg) {
      if(!alphaCollision) cout<<"sourceCollision n "<<n-1<<"/"<<n<<" alpha "<<a
          <<" rg "<<(seen[a]>>8)<<","<<(seen[a]&255)<<"/"<<(rg>>8)<<","<<(rg&255)<<'\n';
      ++alphaCollision;
    }
    seen[a]=rg;
  }
  for(int step=48;step<=55;++step) {
    Image src=s.render(step);
    auto fullD=filter<double>(src),fullF=filter<float>(src);
    if(step==51) {
      check(src,fullD,true); check(src,fullF,false);
      // Independent scalar control in the same accumulation order as the full filter.
      vector<float> alpha;
      for(auto p:src) alpha.push_back(p[3]);
      legacy::gauss_1d(alpha,W,B,1,sigma,true,nullptr);
      legacy::gauss_1d(alpha,W,B,1,sigma,false,nullptr);
      for(int i=0;i<N;++i) assert(alpha[i]==fullF[i][3]);
    }
    rd.run<double>(src,fullD); rf.run<float>(src,fullF);
    Image raw8(N),raw16(N);
    for(int i=0;i<N;++i) {
      auto p=src[i];
      edge+=p[3]!=0 && p[3]!=s.color[3];
      raw8[i]=q8(p); raw16[i]=half4(gpu8(p));
      preLoss+=q8(recolor(raw8[i][3]))!=raw8[i];
      Pixel copy;
      legacy::unpack8(legacy::pack8(p.data()),copy.data());
      assert(raw8[i]==copy);
    }
    auto fullQ=filter<float>(raw8),fullH=filter<float>(raw16,true);
    if(step==51) {
      check(raw8,fullQ,false); check(raw16,fullH,false,true);
      cout<<"direct controls passed at f51\n";
    }
    for(int i=0;i<N;++i) {
      Pixel a=fullD[i],b=fullF[i],c=fullQ[i],e=fullH[i];
      d.compare(i,step,a,recolor(a[3]));
      f.compare(i,step,b,recolor(b[3]));
      post.compare(i,step,q8(b),q8(recolor(b[3])));
      pre.compare(i,step,c,recolor(c[3]));
      stored.compare(i,step,q8(c),q8(recolor(c[3])));
      late.compare(i,step,q8(c),q8(recolor(byte8(c[3]))));
      ratio.compare(i,step,q8(c),q8(recolor(c[3],tint)));
      half.compare(i,step,gpu8(e),gpu8(recolor(e[3])));
    }
  }
  cout<<"poses 48..55 sites "<<8*N<<" partial "<<edge<<" preLoss "<<preLoss
      <<" collisionPairs "<<alphaCollision<<" scalarTaps "<<8ull*(L(B)*(W*(2*R+1)-R*(R+1))+L(W)*(B*(2*R+1)-R*(R+1)))<<'\n';
  d.report("double"); f.report("float"); post.report("post8"); pre.report("pre8");
  stored.report("both8"); late.report("late8"); ratio.report("ratio8"); half.report("temp16");
  rd.report("repairDouble"); rf.report("repairFloat");
  assert(rd.wrong>=d.changed && rf.wrong>=f.changed && alphaCollision);
}
#endif
}
#ifndef RESIDUAL_STUDY
int main(int argc,char** argv) {
  assert(argc==3 && ::ref::nthreads()==1 && ::ref::NS==256);
  std::cout<<std::unitbuf;
  run(Source(argv[2]));
}
#endif
