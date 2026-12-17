// Exact last-store recovery experiment, historical float H/V + byte input/output.
// Include atmosphere helpers and continue using their taps, crop and records.
#define RESIDUAL_STUDY
#include "atmosphere.cpp"
namespace {
struct Budget {
  L sites=0,residual=0,fallback=0,changed=0,visits=0;
  L hBase=0,vBase=0,hRepair=0,vRepair=0,hQueries=0,peakFallback=0;
  double peakEnvelope=0;
  void print(const char* name) const {
    cout<<name<<" sites "<<sites<<" residual "<<residual<<" fallback "<<fallback<<" maxPerPose "<<peakFallback
        <<" changed "<<changed<<" envelopeTaps "<<visits<<" peakCode "<<peakEnvelope
        <<" hBase "<<hBase<<" vBase "<<vBase<<" hRepair "<<hRepair<<" vRepair "<<vRepair
        <<" hQueries "<<hQueries<<'\n';
  }
};
// Track whether the *whole* source support is the same constant. If so a
// precomputed constant dot gives the original arithmetic (including H rounding).
struct Uniform {
  vector<unsigned char> h,v;  // 0 transparent, 1 plateau, 2 other
  Uniform(const Image& src,Pixel plateau):h(N),v(N) {
    for(int axis=0;axis<2;++axis) {
      int length=axis?B:W,stride=axis?W:1;
      for(int line=0;line<(axis?W:B);++line) {
        int base=line*(axis?1:W),count[3]{2*R+1,0,0};
        auto update=[&](int t,int sign) {
          if(t<0 || t>=length) return;
          int j=base+t*stride;
          int k=axis?h[j]:(src[j]==Pixel{}?0:src[j]==plateau?1:2);
          count[k]+=sign; count[0]-=sign;
        };
        for(int i=0;i<R;++i) update(i,1);
        for(int i=0;i<length;++i) {
          update(i+R,1); update(i-R-1,-1);
          (axis?v:h)[base+i*stride]=count[0]==2*R+1?0:count[1]==2*R+1?1:2;
        }
      }
    }
  }
};

void audit(const Image& src,Pixel plateau,const Image& expected,Budget& cost) {
  Uniform same(src,plateau);
  auto k=weights<float>();
  float kmax=*max_element(k.begin(),k.end());
  Pixel solidH{},solidV{};
  for(float w:k) for(int c=0;c<4;++c) solidH[c]+=w*plateau[c];
  for(float w:k) for(int c=0;c<4;++c) solidV[c]+=w*solidH[c];
  // Build a scalar projection of all error-bearing sources onto x. Any
  // one output y uses at most the peak weight for every such source row.
  array<double,2> lambda{};
  for(int c=0;c<2;++c) lambda[c]=double(plateau[c])/plateau[3];
  array<array<double,2>,W> mass{},error{};
  for(int i=0;i<N;++i) {
    assert(src[i][2]==src[i][3]);
    if(src[i]==plateau || src[i]==Pixel{}) continue;
    ++cost.residual;
    for(int c=0;c<2;++c)
      mass[i%W][c]+=abs(double(src[i][c])-lambda[c]*src[i][3]);
  }
  for(int x=0;x<W;++x) for(int t=max(-R,-x);t<=min(R,W-1-x);++t) {
    for(int c=0;c<2;++c) {
      error[x][c]+=kmax*double(k[t+R])*mass[x+t][c];
      ++cost.visits;
    }
  }
  for(auto e:error) for(double v:e) cost.peakEnvelope=max(cost.peakEnvelope,255*v);

  vector<float> h(N),alpha(N);
  auto getH=[&](int i,int c,L& taps) {
    if(same.h[i]<2) return same.h[i]?solidH[c]:0.f;
    int x=i%W;
    float a=0;
    for(int t=max(-R,-x);t<=min(R,W-1-x);++t) { a+=k[t+R]*src[i+t][c]; ++taps; }
    return a;
  };
  for(int i=0;i<N;++i) h[i]=getH(i,3,cost.hBase);
  for(int i=0;i<N;++i) {
    int y=i/W;
    if(same.v[i]<2) alpha[i]=same.v[i]?solidV[3]:0.f;
    else for(int t=max(-R,-y);t<=min(R,B-1-y);++t) {
      alpha[i]+=k[t+R]*h[i+t*W]; ++cost.vBase;
    }
    assert(alpha[i]==expected[i][3] && alpha[i]==expected[i][2]);
  }
  L before=cost.fallback;
  for(int c=0;c<2;++c) {
    fill(h.begin(),h.end(),-1.f);
    for(int i=0;i<N;++i) {
      if(same.v[i]<2) {
        assert(expected[i][c]==(same.v[i]?solidV[c]:0.f)); continue;
      }
      ++cost.sites;
      int x=i%W,y=i/W;
      double v=lambda[c]*alpha[i];
      double radius=4.1e-5*v+1.000041*error[x][c]+1.e-10;
      assert(abs(double(expected[i][c])-v)<=radius);
      int lo=pack(float(v-radius)),hi=pack(float(v+radius));
      int result=pack(float(v));
      if(lo!=hi) {
        ++cost.fallback;
        float sum=0;
        for(int t=max(-R,-y);t<=min(R,B-1-y);++t) {
          ++cost.hQueries;
          int j=i+t*W;
          if(h[j]<0) h[j]=getH(j,c,cost.hRepair);
          sum+=k[t+R]*h[j]; ++cost.vRepair;
        }
        assert(sum==expected[i][c]);
        cost.changed+=pack(sum)!=result;
        result=pack(sum);
      }
      assert(result==pack(expected[i][c]));
    }
  }
  cost.peakFallback=max(cost.peakFallback,cost.fallback-before);
}

void study(const Source& src) {
  Pixel plateau=q8(src.color);
  Budget shots,hostile;
  for(int f=48;f<=55;++f) {
    Image img=src.render(f);
    for(auto& p:img) p=q8(p);
    auto expected=filter<float>(img);
    if(f==51) check(img,expected,false);
    audit(img,plateau,expected,shots);
  }
  shots.print("atmosphere");
  Image dense(N);
  // Same ink, a different geometry: every cell partially covered.
  for(int i=0;i<N;++i) {
    float cover=(1+((i*73+i/W*19)%255))/256.f;
    for(int c=0;c<4;++c) dense[i][c]=byte8(cover*src.color[c]);
  }
  audit(dense,plateau,filter<float>(dense),hostile);
  hostile.print("partial");
  assert(shots.changed && hostile.fallback && shots.hRepair<2*shots.hBase);
}
}
int main(int argc,char** argv) {
  assert(argc==3 && ::ref::nthreads()==1);
  std::cout<<std::unitbuf;
  study(Source(argv[2]));
}
