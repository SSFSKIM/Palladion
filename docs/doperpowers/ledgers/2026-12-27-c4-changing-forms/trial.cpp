// Trial: how a flat drawing that changes shape is averaged over an open shutter. See the page in docs/doperpowers/specs.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <memory>
#include <vector>
using std::vector;
struct V { double x, y; };
V operator+(V a, V b){return {a.x+b.x,a.y+b.y};} V operator-(V a, V b){return {a.x-b.x,a.y-b.y};} V operator*(V a,double s){return {a.x*s,a.y*s};}
V dir(double a){return {std::cos(a),std::sin(a)};} V side(V d){return {-d.y,d.x};} double dot(V a,V b){return a.x*b.x+a.y*b.y;}
using Poly=vector<V>; using Path=vector<Poly>;
struct Draw{ std::function<Path(double)> at; float c[3]; bool even=false; };
struct Scene{ std::string name; vector<Draw> d; float bg[3]; };
constexpr int W=640,H=360,T=16; constexpr double PI=M_PI;
double dec(double c){return c<=.04045?c/12.92:std::pow((c+.055)/1.055,2.4);} double enc(double l){return l<=.0031308?12.92*l:1.055*std::pow(l,1/2.4)-.055;}
using Buf=vector<float>;
void line(Buf&a,V p,V q){ // signed area accumulation, prefix-summed later
  if(p.y==q.y)return; double s=1; if(p.y>q.y){std::swap(p,q);s=-1;} double dx=(q.x-p.x)/(q.y-p.y),x=p.x; if(p.y<0){x-=p.y*dx;}
  for(int y=std::max(0,(int)std::floor(p.y));y<std::min<double>(H,std::ceil(q.y));++y){
    double y0=std::max<double>(y,p.y),y1=std::min<double>(y+1,q.y),dy=y1-y0; if(dy<=0)continue; double xa=x,xb=x+dx*dy; x=xb; double d=s*dy;
    double l=std::min(xa,xb),r=std::max(xa,xb); l=std::clamp<double>(l,0,W);r=std::clamp<double>(r,0,W); float*A=&a[y*(W+2)];
    int i0=(int)l; int i1=(int)std::ceil(r); if(i1<=i0+1){double xm=.5*(l+r)-i0; A[i0]+=d*(1-xm);A[i0+1]+=d*xm;}
    else{ double k=1/(r-l),x0f=l-i0,a0=.5*k*(1-x0f)*(1-x0f),x1f=r-i1+1,am=.5*k*x1f*x1f; A[i0]+=d*a0;
      if(i1==i0+2)A[i0+1]+=d*(1-a0-am); else{double a1=k*(1.5-x0f);A[i0+1]+=d*(a1-a0);for(int i=i0+2;i<i1-1;++i)A[i]+=d*k;double a2=a1+(i1-i0-3)*k;A[i1-1]+=d*(1-a2-am);} A[i1]+=d*am; } } }
void wind(Buf&w,const Path&p,float k){ static thread_local Buf a; a.assign((W+2)*H,0); for(auto&q:p)for(size_t i=0;i<q.size();++i)line(a,q[i],q[(i+1)%q.size()]);
  for(int y=0;y<H;++y){double s=0;for(int x=0;x<W;++x){s+=a[y*(W+2)+x];w[y*W+x]+=k*s;}} }
float cov(float w,bool even){w=std::fabs(w); if(!even)return std::min(w,1.f); w=std::fmod(w,2.f);return w>1?2-w:w;}
Path mix(const Path&a,const Path&b,double t){Path o=a;for(size_t i=0;i<a.size();++i)for(size_t j=0;j<a[i].size();++j)o[i][j]=a[i][j]*(1-t)+b[i][j]*t;return o;}
struct Pic{Buf l;Pic():l(W*H*3,0){}};
void put(Pic&o,const Scene&s,const vector<Buf>&c,double k,const vector<int>*tiles=nullptr,int want=0){
  for(int y=0;y<H;++y)for(int x=0;x<W;++x){ if(tiles&&(*tiles)[y/T*(W/T)+x/T]!=want)continue; float v[3]={s.bg[0],s.bg[1],s.bg[2]};
    for(size_t d=0;d<c.size();++d){float a=c[d][y*W+x];for(int i=0;i<3;++i)v[i]+=(s.d[d].c[i]-v[i])*a;} for(int i=0;i<3;++i)o.l[3*(y*W+x)+i]+=k*dec(v[i]);} }
vector<Buf> covers(const Scene&s,const vector<Path>&p){vector<Buf>c;for(size_t d=0;d<p.size();++d){Buf w(W*H,0);wind(w,p[d],1);for(auto&v:w)v=cov(v,s.d[d].even);c.push_back(w);}return c;}
vector<Path> pose(const Scene&s,double t){vector<Path>p;for(auto&d:s.d)p.push_back(d.at(t));return p;}
struct Cost{double segs=0,mix=0,bins=0;}; // (segment, tile) evaluations; (draw, tile) covers mixed; (segment, tile) binned
constexpr int STEPS=8;
// how far edges move across themselves per tile between two poses, and what touches it
void survey(const vector<Path>&a,const vector<Path>&b,vector<double>&far,vector<double>&segs,vector<double>&draws){
  const int tw=W/T,th=(H+T-1)/T; far.assign(tw*th,0);segs.assign(tw*th,0);draws.assign(tw*th,0);
  for(size_t d=0;d<a.size();++d){vector<char>hit(tw*th,0);for(size_t i=0;i<a[d].size();++i)for(size_t j=0;j<a[d][i].size();++j){size_t k=(j+1)%a[d][i].size();
    V p=a[d][i][j],q=a[d][i][k],u=b[d][i][j],v=b[d][i][k]; auto across=[&](V p,V q,V u,V v){V e=q-p;double l=std::sqrt(dot(e,e));if(l<1e-9)return 0.;V n=side(e*(1/l));return std::max(std::fabs(dot(u-p,n)),std::fabs(dot(v-q,n)));};
    double m=std::max(across(p,q,u,v),across(u,v,p,q)); double x0=std::min({p.x,q.x,u.x,v.x}),x1=std::max({p.x,q.x,u.x,v.x}),y0=std::min({p.y,q.y,u.y,v.y}),y1=std::max({p.y,q.y,u.y,v.y});
    for(int ty=std::max(0,(int)(y0/T));ty<=std::min(th-1,(int)(y1/T));++ty)for(int tx=std::max(0,(int)(x0/T));tx<=std::min(tw-1,(int)(x1/T));++tx){
      // does the tile meet the convex hull of the four? separate along the segment's normal at both ends
      double cx=(tx+.5)*T,cy=(ty+.5)*T; bool out=false; for(auto [g,h]:{std::pair<V,V>{p,q},{u,v}}){V e=h-g;double l=std::sqrt(dot(e,e));if(l<1e-9)continue;V n=side(e*(1/l));double r=T*.5*(std::fabs(n.x)+std::fabs(n.y)),c=n.x*cx+n.y*cy;double lo=std::min({dot(p,n),dot(q,n),dot(u,n),dot(v,n)}),hi=std::max({dot(p,n),dot(q,n),dot(u,n),dot(v,n)});if(c-r>hi||c+r<lo)out=true;}
      if(out)continue; int t=ty*tw+tx; far[t]=std::max(far[t],m);segs[t]++;hit[t]=1;}}
    for(size_t t=0;t<hit.size();++t)draws[t]+=hit[t];}}
struct Method{const char*name;int kind;double px;}; // 0 moments, 1 swept, 2 moments by tile a px apart, 3 swept moments by tile a px apart
// points in space and time: 64 a step and pixel, point i at its own time i/64 of the step; each `n`th of the step is laid by itself
void points(Buf&w,const Path&p,double sx,double sy){ static thread_local vector<int> a; a.assign((W+1)*H,0); for(auto&q:p)for(size_t i=0;i<q.size();++i){V u=q[i],v=q[(i+1)%q.size()];if(u.y==v.y)continue;int g=1;if(u.y>v.y){std::swap(u,v);g=-1;}
  for(int y=std::max(0,(int)std::ceil(u.y-sy));y<H&&y+sy<v.y;++y){double x=u.x+(y+sy-u.y)*(v.x-u.x)/(v.y-u.y);int k=std::clamp((int)std::ceil(x-sx),0,W);a[y*(W+1)+k]+=g;}}
  for(int y=0;y<H;++y){int r=0;for(int x=0;x<W;++x){r+=a[y*(W+1)+x];w[y*W+x]=r;}} }
unsigned rev(unsigned v){unsigned r=0;for(int i=0;i<6;++i)r|=(v>>i&1)<<(5-i);return r;}
unsigned sob(unsigned i){unsigned r=0,v=32;for(;i;i>>=1){if(i&1)r^=v;v^=v>>1;}return r;}
void put_light(Pic&o,const Scene&s,const vector<Buf>&c,double k,const vector<int>&tiles,int want){ // each cover is a share of the time: mixed as light
  for(int y=0;y<H;++y)for(int x=0;x<W;++x){ if(tiles[y/T*(W/T)+x/T]!=want)continue; double v[3]={dec(s.bg[0]),dec(s.bg[1]),dec(s.bg[2])};
    for(size_t d=0;d<c.size();++d){float a=c[d][y*W+x];for(int i=0;i<3;++i)v[i]+=(dec(s.d[d].c[i])-v[i])*a;} for(int i=0;i<3;++i)o.l[3*(y*W+x)+i]+=k*v[i];} }
Pic render(const Scene&s,Method m,Cost&c){ Pic o; vector<double>far,segs,draws;
  for(int k=0;k<STEPS;++k){ auto a=pose(s,double(k)/STEPS),b=pose(s,double(k+1)/STEPS);
    if(m.kind==0){auto p=pose(s,(k+.5)/STEPS);survey(p,p,far,segs,draws);for(size_t t=0;t<segs.size();++t)c.segs+=segs[t],c.bins+=segs[t],c.mix+=draws[t];put(o,s,covers(s,p),1./STEPS);continue;}
    if(m.kind>=4){ survey(a,b,far,segs,draws); vector<int>q(far.size(),0);bool still=false;for(size_t t=0;t<far.size();++t){q[t]=far[t]>1;still|=!q[t];c.bins+=segs[t];c.segs+=segs[t]*(q[t]?2.2:1);c.mix+=draws[t]*(q[t]&&m.kind>=5?m.px:1);}
      {auto p=pose(s,(k+.5)/STEPS);put(o,s,covers(s,p),1./STEPS,&q,0);}
      if(m.kind==4){vector<Buf>cs;const int K=64;for(size_t d=0;d<a.size();++d){Buf w(W*H,0);for(int i=0;i<K;++i)wind(w,mix(a[d],b[d],(i+.5)/K),1.f/K);for(auto&v:w)v=cov(v,s.d[d].even);cs.push_back(w);}put_light(o,s,cs,1./STEPS,q,1);}
      else if(m.kind==6){int n=(int)m.px,each=64/n;vector<vector<double>>mv(a.size());vector<double>x1,x2;for(size_t d=0;d<a.size();++d)survey({a[d]},{b[d]},mv[d],x1,x2);auto mid=covers(s,pose(s,(k+.5)/STEPS));
        for(int j=0;j<n;++j){auto cs=mid;Buf w(W*H);for(size_t d=0;d<a.size();++d){Buf z0(W*H,0);for(int i=j*each;i<(j+1)*each;++i){points(w,mix(a[d],b[d],(i+.5)/64),(rev(i)+.5)/64,(sob(i)+.5)/64);for(int z=0;z<W*H;++z)z0[z]+=cov(w[z],s.d[d].even)/each;}
          for(int y=0;y<H;++y)for(int x=0;x<W;++x)if(mv[d][y/T*(W/T)+x/T]>1)cs[d][y*W+x]=z0[y*W+x];}
          put(o,s,cs,1./STEPS/n,&q,1);}}
      else if(m.kind==7){ // as many times as the tile's fastest edge has pixels to go, 8 at most; only pixels that differ are laid more than once
        vector<int>n(far.size(),0);for(size_t t=0;t<far.size();++t)if(q[t]){int z=2;while(z<far[t]&&z<m.px)z*=2;n[t]=z;}
        vector<Buf>w64(a.size()*64);for(size_t d=0;d<a.size();++d)for(int i=0;i<64;++i){Buf w(W*H);points(w,mix(a[d],b[d],(i+.5)/64),(rev(i)+.5)/64,(sob(i)+.5)/64);for(auto&v:w)v=cov(v,s.d[d].even);w64[d*64+i]=w;}
        for(size_t t=0;t<far.size();++t)c.mix-=q[t]*draws[t]*m.px;
        for(int z=2;z<=(int)m.px;z*=2){ if(std::find(n.begin(),n.end(),z)==n.end())continue; const int each=64/z; vector<char>differs(W*H,0);
          for(int j=0;j<z;++j){vector<Buf>cs(a.size(),Buf(W*H,0));for(size_t d=0;d<a.size();++d)for(int i=j*each;i<(j+1)*each;++i)for(int p=0;p<W*H;++p)cs[d][p]+=w64[d*64+i][p]/each;put(o,s,cs,1./STEPS/z,&n,z);}
          for(size_t d=0;d<a.size();++d)for(int p=0;p<W*H;++p)if(!differs[p])for(int i=1;i<64;++i)if(w64[d*64+i][p]!=w64[d*64][p]){differs[p]=1;break;}
          for(int y=0;y<H;++y)for(int x=0;x<W;++x){int t=y/T*(W/T)+x/T;if(n[t]==z)c.mix+=draws[t]*(differs[y*W+x]?z:1)/256.;}} }
      else{int n=(int)m.px,each=64/n;for(int j=0;j<n;++j){vector<Buf>cs(a.size(),Buf(W*H,0));Buf w(W*H);for(int i=j*each;i<(j+1)*each;++i)for(size_t d=0;d<a.size();++d){points(w,mix(a[d],b[d],(i+.5)/64),(rev(i)+.5)/64,(sob(i)+.5)/64);for(int z=0;z<W*H;++z)cs[d][z]+=cov(w[z],s.d[d].even)/each;}put(o,s,cs,1./STEPS/n,&q,1);}}
      continue;}
    survey(a,b,far,segs,draws); vector<int>n(far.size(),1); int most=1; if(m.kind>=2)for(size_t t=0;t<far.size();++t)n[t]=std::clamp((int)std::ceil(far[t]/m.px),1,64);
    if(m.kind>=2)for(auto&v:n){int q=1;while(q<v)q*=2;v=q;most=std::max(most,q);}
    for(size_t t=0;t<far.size();++t){double f=m.kind&1?2.2:1;c.bins+=segs[t];c.segs+=f*segs[t]*n[t];c.mix+=draws[t]*n[t];}
    for(int q=1;q<=most;q*=2){ if(std::find(n.begin(),n.end(),q)==n.end())continue;
      for(int j=0;j<q;++j){ vector<Buf>cs; if(m.kind==2){vector<Path>p;for(size_t d=0;d<a.size();++d)p.push_back(mix(a[d],b[d],(j+.5)/q));cs=covers(s,p);}
        else{const int K=std::max(8,64/q);for(size_t d=0;d<a.size();++d){Buf w(W*H,0);for(int i=0;i<K;++i)wind(w,mix(a[d],b[d],(j+(i+.5)/K)/q),1.f/K);for(auto&v:w)v=cov(v,s.d[d].even);cs.push_back(w);}}
        put(o,s,cs,1./STEPS/q,&n,q);} } }
  return o;}
Pic exact(const Scene&s,int N){Pic o;for(int i=0;i<N;++i)put(o,s,covers(s,pose(s,(i+.5)/N)),1./N);return o;}
// ---- figures
Poly limb(V a,V b,V c,double r0,double r1,double r2){ // a bent limb with a round joint and round ends
  const int N=24; V up=b-a,lo=c-b; vector<V>mid; vector<double>r; for(int i=0;i<=N;++i){double t=double(i)/N; V p=(a*(1-t)+b*t)*(1-t)+(b*(1-t)+c*t)*t; V q=t<.5?a+up*(2*t):b+lo*(2*t-1); double w=4*t*(1-t); w=w*w*w*w; mid.push_back(q*(1-w)+(p*.5+q*.5)*w); r.push_back(t<.5?r0+(r1-r0)*2*t:r1+(r2-r1)*(2*t-1));}
  Poly l,rr; for(int i=0;i<=N;++i){V d=mid[std::min(i+1,N)]-mid[std::max(i-1,0)];d=d*(1/std::sqrt(dot(d,d)));l.push_back(mid[i]+side(d)*r[i]);rr.push_back(mid[i]-side(d)*r[i]);}
  Poly o=l; V d=mid[N]-mid[N-1];double g=std::atan2(d.y,d.x);for(int i=1;i<12;++i)o.push_back(mid[N]+dir(g+PI/2-PI*i/12)*r[N]); for(int i=N;i>=0;--i)o.push_back(rr[i]); d=mid[0]-mid[1];g=std::atan2(d.y,d.x);for(int i=1;i<12;++i)o.push_back(mid[0]+dir(g+PI/2-PI*i/12)*r[0]); return o;}
Poly leg(V hip,double a,double b,double l,double r0,double r1,double r2){V k=hip+dir(a)*l,f=k+dir(b)*l;return limb(hip,k,f,r0,r1,r2);}
Poly bar(V m,double a,double l,double w){V d=dir(a)*(l/2),n=side(dir(a))*(w/2);return {m-d-n,m+d-n,m+d+n,m-d+n};}
Poly disc(V m,double r,bool cw=false,int n=48){Poly o;for(int i=0;i<n;++i)o.push_back(m+dir((cw?-1:1)*2*PI*i/n)*r);return o;}
// rig_drawn at frame 40, as pld-ir gives it at 1024 moments of the frame, a window of the 1920x1080 picture
constexpr double OX=420,OY=560;
vector<Draw> rig(){ FILE*f=fopen("rig.txt","r");int n,d;if(!f||fscanf(f,"%d %d",&n,&d)!=2)return {};vector<Draw>o(d);vector<vector<int>>verbs(d);vector<int>np(d);
  for(int i=0;i<d;++i){int v;(void)!fscanf(f,"%f %f %f %d",&o[i].c[0],&o[i].c[1],&o[i].c[2],&v);verbs[i].resize(v);for(int&x:verbs[i])(void)!fscanf(f,"%d",&x);(void)!fscanf(f,"%d",&np[i]);}
  auto pts=std::make_shared<vector<vector<vector<V>>>>(d,vector<vector<V>>(n));
  for(int t=0;t<n;++t)for(int i=0;i<d;++i){auto&p=(*pts)[i][t];p.resize(np[i]);for(auto&q:p){(void)!fscanf(f,"%lf %lf",&q.x,&q.y);q.x-=OX;q.y-=OY;}} fclose(f);
  for(int i=0;i<d;++i)o[i].at=[=](double t){double u=t*n-.5;int k=std::clamp((int)std::floor(u),0,n-2);double w=u-k;auto&a=(*pts)[i][k];auto&b=(*pts)[i][k+1];auto P=[&](int j){return a[j]*(1-w)+b[j]*w;};
    Path r;int j=0;for(int v:verbs[i]){if(v==0){r.push_back({P(j++)});continue;}V p=r.back().back(),q=P(j),e=P(j+1),g=P(j+2);j+=3;for(int m=1;m<=16;++m){double h=m/16.,z=1-h;r.back().push_back(p*(z*z*z)+q*(3*z*z*h)+e*(3*z*h*h)+g*(h*h*h));}}return r;};
  return o;}
vector<Scene> scenes(){ vector<Scene>o; const float cream[3]={.953f,.902f,.812f};
  auto add=[&](const char*n,vector<Draw>d){Scene s{n,d,{cream[0],cream[1],cream[2]}};o.push_back(s);};
  add("limb",{{[](double t){return Path{leg({330,60},PI/2+.55-.75*t,PI/2+.9-1.2*t,125,24,20,14)};},{.153f,.188f,.31f}}});
  add("figure",{{[](double t){V h{250+110*t,150};return Path{leg(h,PI/2-.5+.9*t,PI/2+.1+.9*t,80,14,11,8)};},{.12f,.15f,.26f}},
    {[](double t){V h{250+110*t,150};return Path{limb(h,h+V{4,-50},h+V{8,-95},30,28,20)};},{.847f,.341f,.235f}},
    {[](double t){V h{250+110*t,150};return Path{leg(h,PI/2+.5-.9*t,PI/2+.9-.9*t,80,15,12,8)};},{.153f,.188f,.31f}},
    {[](double t){V h{258+110*t,60};return Path{leg(h,PI/2-.8+1.7*t,PI/2-1.4+1.9*t,50,10,8,6)};},{.7f,.25f,.17f}},
    {[](double t){return Path{disc({260+110*t,35},22)};},{.949f,.765f,.627f}}});
  add("thin line across",{{[](double t){return Path{bar({200+80*t,180},PI/2-.3,240,2)};},{.1f,.1f,.15f}}});
  add("thin line turning",{{[](double t){return Path{bar({320,180},.2+1.1*t,300,3)};},{.1f,.1f,.15f}}});
  add("bar across, 6 px, 20 a step",{{[](double t){return Path{bar({200+160*t,180},PI/2,240,6)};},{.1f,.1f,.15f}}});
  add("morph",{{[](double t){Poly p;for(int i=0;i<96;++i){double a=2*PI*i/96;V e=dir(a);double m=std::max(std::fabs(e.x),std::fabs(e.y));double r0=70+30*std::cos(5*a);p.push_back(V{300+60*t,180}+e*(r0*(1-t)+t*95/m));}return Path{p};},{.2f,.45f,.75f}}});
  add("ring, a hole",{{[](double t){V m{220+150*t,180};return Path{disc(m,40),disc(m,30,true)};},{.6f,.15f,.3f}}});
  add("one path that crosses itself",{{[](double t){V h{320,90};return Path{leg(h,PI/2+.7-1.4*t,PI/2+.7-1.4*t,100,14,12,10),leg(h,PI/2-.7+1.4*t,PI/2-.7+1.4*t,100,14,12,10)};},{.15f,.3f,.2f}}});
  add("two that touch",{{[](double t){double x=200+120*t;return Path{Poly{{x-120,60},{x,60},{x+30,300},{x-120,300}}};},{.847f,.341f,.235f}},{[](double t){double x=200+120*t;return Path{Poly{{x,60},{x+140,60},{x+140,300},{x+30,300}}};},{.8f,.33f,.22f}}});
  for(double v:{.03,.06,.12,.25,.5}){static char n[5][40];static int i=0;snprintf(n[i%5],40,"limb at %g",v);add(n[i++%5],{{[v](double t){t*=v;return Path{leg({330,60},PI/2+.55-.75*t,PI/2+.9-1.2*t,125,24,20,14)};},{.153f,.188f,.31f}}});}
  if(auto d=rig();!d.empty())add("rig_drawn",d);
  add("still edges under a moving line",{{[](double t){return Path{Poly{{100,100},{500,140},{480,300},{130,260}}};},{.2f,.45f,.75f}},{[](double t){return Path{bar({200+160*t,180},PI/2-.2,300,4)};},{.1f,.1f,.15f}}});
  return o;}
void ppm(const std::string&f,const Pic&a){FILE*o=fopen(f.c_str(),"wb");fprintf(o,"P6 %d %d 255\n",W,H);for(float v:a.l)fputc((int)std::clamp(enc(v)*255+.5,0.,255.),o);fclose(o);}
int main(int c,char**v){ const vector<Method>ms{{"8 moments",0,0},{"swept",1,0},{"by tile 1 px",2,1},{"by tile 2 px",2,2},{"swept, as light",4,0},{"points, 8 times",5,8},{"points, 4 times",5,4},{"points, to 4",7,4},{"points, to 8",7,8}};
  for(auto&s:scenes()){ if(c>1&&s.name.find(v[1])==std::string::npos)continue; Pic e; if(c>2){for(int i=0;i<512;++i){auto p=pose(s,(i+.5)/512);vector<Buf>cs(p.size(),Buf(W*H,0));Buf w(W*H);for(size_t d=0;d<p.size();++d)for(int g=0;g<64;++g){points(w,p[d],(rev(g)+.5)/64,(sob(g)+.5)/64);for(int z=0;z<W*H;++z)cs[d][z]+=cov(w[z],s.d[d].even)/64;}put(e,s,cs,1./512);}}else e=exact(s,2048); if(s.name=="rig_drawn"){Buf x(1920*1080*3);std::string h=getenv("HOME");FILE*f=fopen((h+"/.local/share/palladion-exact/80/rig_drawn/40-1920x1080-shutter/picture.f32").c_str(),"rb");if(f&&fread(x.data(),4,x.size(),f)==x.size()){double q=0,mx=0;for(int y=0;y<H;++y)for(int z=0;z<W;++z)for(int j=0;j<3;++j){double v=x[3*((y+(int)OY)*1920+z+(int)OX)+j],w=255*std::fabs(v-enc(e.l[3*(y*W+z)+j]));q+=w*w;mx=std::max(mx,w);e.l[3*(y*W+z)+j]=dec(v);}printf("mine against C9\x27s exact: rms %.3f largest %.2f\n",std::sqrt(q/(W*H*3)),mx);}} ppm("out/"+s.name+" exact.ppm",e); double base[3]={1,1,1};
    printf("%s\n",s.name.c_str()); for(auto&m:ms){Cost k;Pic p=render(s,m,k); ppm("out/"+s.name+" "+m.name+".ppm",p); double sq=0,mx=0;int n=0,over=0; for(int i=0;i<W*H;++i){double w=0;for(int j=0;j<3;++j)w=std::max(w,255*std::fabs(enc(std::max(0.f,p.l[3*i+j]))-enc(e.l[3*i+j])));bool in=false;for(int j=0;j<3;++j)in|=std::fabs(enc(e.l[3*i+j])-s.bg[j])>.002;if(in||w>.5){sq+=w*w;++n;mx=std::max(mx,w);over+=w>4;}}
      if(!m.kind)base[0]=k.segs,base[1]=k.mix,base[2]=k.bins; printf("  %-14s rms %5.2f  largest %5.1f  over 4: %4.1f%%   segments x%.1f  mixing x%.1f  binned x%.1f\n",m.name,std::sqrt(sq/n),mx,100.*over/n,k.segs/base[0],k.mix/base[1],k.bins/base[2]);} fflush(stdout);} }
