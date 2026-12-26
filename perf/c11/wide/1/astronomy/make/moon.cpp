// Builds the far side of a moon: heights, soils, sunlight and shadows, on a Lambert azimuthal equal-area map about the
// point under the viewer. c++ -O3 -std=c++20 moon.cpp -o moon && ./moon N out.bin
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <algorithm>
#include <random>
#include <thread>
#include <functional>
#include <cstdint>
#include <array>
using namespace std;
typedef float F;
struct V{F x,y,z;};
static V operator+(V a,V b){return{a.x+b.x,a.y+b.y,a.z+b.z};}
static V operator-(V a,V b){return{a.x-b.x,a.y-b.y,a.z-b.z};}
static V operator*(V a,F s){return{a.x*s,a.y*s,a.z*s};}
static F dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
static V cross(V a,V b){return{a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
static V norm(V a){return a*(1/sqrtf(dot(a,a)));}
static const F KM=1737.4f, PI=3.14159265f;
static F RMAX=2*sinf(52.5f*PI/180);
static int N;
static F sat(F x){return x<0?0:x>1?1:x;}
static F mix(F a,F b,F t){return a+(b-a)*t;}
static F ss(F a,F b,F x){F t=sat((x-a)/(b-a));return t*t*(3-2*t);}
static uint32_t hsh(int x,int y,int z,uint32_t s){uint32_t h=x*0x8da6b343u^y*0xd8163841u^z*0xcb1ab31fu^s*0x9e3779b9u;h^=h>>15;h*=0x2c1b3c6du;h^=h>>12;h*=0x297a2d39u;h^=h>>15;return h;}
static F grad(uint32_t h,F x,F y,F z){ // gradient noise
  static const F g[12][3]={{1,1,0},{-1,1,0},{1,-1,0},{-1,-1,0},{1,0,1},{-1,0,1},{1,0,-1},{-1,0,-1},{0,1,1},{0,-1,1},{0,1,-1},{0,-1,-1}};
  const F*q=g[h%12];return q[0]*x+q[1]*y+q[2]*z;}
static F noise(V p,uint32_t s){
  int ix=(int)floorf(p.x),iy=(int)floorf(p.y),iz=(int)floorf(p.z);F x=p.x-ix,y=p.y-iy,z=p.z-iz;
  auto f=[](F t){return t*t*t*(t*(t*6-15)+10);};F u=f(x),v=f(y),w=f(z);
  F a[8];for(int k=0;k<8;k++){int dx=k&1,dy=k>>1&1,dz=k>>2;a[k]=grad(hsh(ix+dx,iy+dy,iz+dz,s),x-dx,y-dy,z-dz);}
  F l=mix(mix(a[0],a[1],u),mix(a[2],a[3],u),v),h=mix(mix(a[4],a[5],u),mix(a[6],a[7],u),v);return mix(l,h,w);}
static F fbm(V p,F f,int oct,F gain,uint32_t s){F a=1,t=0;for(int i=0;i<oct;i++){t+=a*noise(p*f+V{i*17.3f,i*9.1f,i*5.7f},s+i);f*=2.03f;a*=gain;}return t;}
static V unproj(F X,F Y){F r=sqrtf(X*X+Y*Y);if(r<1e-7f)return{0,0,1};F c=2*asinf(min(r/2,1.f));F s=sinf(c)/r;return{X*s,Y*s,cosf(c)};}
static void proj(V p,F&X,F&Y){F k=sqrtf(2/(1+max(p.z,-.99f)));X=p.x*k;Y=p.y*k;}
static F tox(F X){return (X/RMAX+1)*.5f*N-.5f;}
static F toy(F Y){return (1-Y/RMAX)*.5f*N-.5f;}
static V at(int i,int j){return unproj(((j+.5f)/N*2-1)*RMAX,(1-(i+.5f)/N*2)*RMAX);}
static vector<F> H,A,M; // km; albedo; mare share
static F bil(const vector<F>&T,F x,F y){x=clamp(x,0.f,N-1.001f);y=clamp(y,0.f,N-1.001f);int a=(int)x,b=(int)y;F u=x-a,v=y-b;const F*p=&T[(size_t)b*N+a];return mix(mix(p[0],p[1],u),mix(p[N],p[N+1],u),v);}
static F hat(V p){F X,Y;proj(p,X,Y);return bil(H,tox(X),toy(Y));}
static void rows(function<void(int)> f){int T=12;vector<thread> t;for(int k=0;k<T;k++)t.emplace_back([=]{for(int i=k;i<N;i+=T)f(i);});for(auto&x:t)x.join();}
struct Cr{V c;F D,age;uint32_t s;bool ray;};
static void frame(V c,V&a,V&b){a=norm(cross(fabsf(c.y)<.9f?V{0,1,0}:V{1,0,0},c));b=cross(c,a);}
static void over(V c,F ang,function<void(size_t,V,F)> f){ // texels nearer than ang, with their distance in km
  F X,Y;proj(c,X,Y);F cc=acosf(clamp(c.z,-1.f,1.f));F far=min(cc+ang,2.2f);F s=1/cosf(far/2);
  F R=ang*s*1.02f/RMAX*.5f*N+1.5f;F x=tox(X),y=toy(Y);
  int x0=max(0,(int)(x-R)),x1=min(N-1,(int)(x+R)+1),y0=max(0,(int)(y-R)),y1=min(N-1,(int)(y+R)+1);
  F lim=2*sinf(min(ang,PI)/2);lim*=lim;
  for(int i=y0;i<=y1;i++)for(int j=x0;j<=x1;j++){V p=at(i,j);V d=p-c;F q=dot(d,d);if(q<lim)f((size_t)i*N+j,p,2*asinf(min(1.f,sqrtf(q)/2))*KM);}}
static void crater(const Cr&k){
  F D=k.D,R=D/2,g=k.age;bool cx=D>17;
  F d=cx?1.04f*powf(D,.30f):.196f*D, hr=cx?.236f*powf(D,.40f):.036f*D;
  F fl=cx?min(.19f*powf(D,.25f),.8f):.12f;
  d*=mix(1,.28f,g);hr*=mix(1.05f,.25f,g);
  V a,b;frame(k.c,a,b);
  // the ground it fell on: a plane through its rim
  F h0=0,ga=0,gb=0;const int m=16;
  for(int t=0;t<m;t++){F th=2*PI*t/m;V q=norm(k.c+(a*cosf(th)+b*sinf(th))*(R*1.02f/KM));F h=hat(q);h0+=h/m;ga+=2*h*cosf(th)/m;gb+=2*h*sinf(th)/m;}
  if(D<6){ga*=.9f;gb*=.9f;}
  F reach=D>8?3.2f:2.2f,warp=D>25?.10f:.07f,fr=1.3f+(D>40)*1.2f+(D>120)*1.5f;
  bool peaks=D>32;F ph=peaks?.75f*.032f*powf(D,.9f)*mix(1,.5f,g):0;
  over(k.c,R*reach/KM,[&](size_t n,V p,F r){
    V e=p-k.c;F ca=dot(e,a),cb=dot(e,b),l=sqrtf(ca*ca+cb*cb)+1e-9f;ca/=l;cb/=l;
    F rr=r/R;V dir{ca*fr,cb*fr,k.s*.013f+r/R*1.7f};
    if(D>5)rr/=1+warp*(noise(dir,k.s)*1.1f+.5f*noise(dir*2.7f,k.s+1)+(D>40?.35f*noise(dir*6.5f,k.s+2):0));
    F base=h0+(ga*ca+gb*cb)*min(rr,1.2f),z;
    if(rr<1){
      if(!cx){F t=powf(rr,2.1f);z=-d+(d+hr)*t;F soft=.16f+.25f*g;if(rr>1-soft){F u=(rr-1+soft)/soft;z-=hr*.35f*u*u;}}
      else{
        F s=sat((rr-fl)/(1-fl));F w=mix(s*s*(3-2*s),s,.55f);
        if(D>40){F st=4;F u=w*st+.6f*noise(dir*3,k.s+5);F q=floorf(u);F tr=(q+ss(.25f,.85f,u-q))/st;w=mix(w,sat(tr),(1-g)*.55f*(1-s)*4*s*.9f);}
        z=-d+(d+hr)*w;
        F f=1-ss(fl*.7f,fl*1.05f,rr);
        z+=f*d*(.035f*fbm(p,KM/(D*.09f),3,.6f,k.s+9)); // hummocks
        if(peaks){F off=.05f*(noise(V{k.s*.37f,1,2},3));F q=rr-off;F pk;
          if(D>230){F u=(rr-.36f)/.085f;pk=expf(-u*u)*.8f;}else pk=expf(-q*q/(.013f+.004f*noise(dir,k.s+4)));
          z+=ph*pk*sat(.62f+1.5f*fbm(p,KM/(D*.12f),3,.55f,k.s+7));}
      }
      F w=1-.45f*g*ss(.4f,1,rr);
      H[n]=mix(H[n],base+z,w);
    }else{
      F f=powf(rr,-3.1f);F o=hr*f*(D>12?1+.55f*noise(V{ca*7,cb*7,rr*1.2f},k.s+11):1);
      F edge=1-ss(reach*.72f,reach,rr);
      F fill=(D>12?.35f:.15f)*(1-g)*f*edge;
      F soft=hr*.35f*ss(1.25f,1,rr)*(cx?0:1);
      H[n]=mix(H[n],base,fill)+(o-soft)*edge*(1-.2f*g);
    }
  });
}
static F lerpt(const vector<pair<F,F>>&t,F x){if(x<=t[0].first)return t[0].second;for(size_t i=1;i<t.size();i++)if(x<t[i].first){F u=(x-t[i-1].first)/(t[i].first-t[i-1].first);u=u*u*(3-2*u);return mix(t[i-1].second,t[i].second,u);}return t.back().second;}
static V place(F x,F y){return norm(V{x,y,sqrtf(max(0.f,1-x*x-y*y))});}
int main(int c,char**v){
  N=atoi(v[1]);size_t n2=(size_t)N*N;H.assign(n2,0);A.assign(n2,0);M.assign(n2,0);
  F texel=2*RMAX/N*KM;fprintf(stderr,"texel %.2f km\n",texel);
  mt19937 rng(20260406);uniform_real_distribution<F> U(0,1);
  auto rnd=[&]{ // even over the cap
    F zmin=cosf(104*PI/180);F z=mix(zmin,1,U(rng)),t=2*PI*U(rng),s=sqrtf(1-z*z);return V{s*cosf(t),s*sinf(t),z};};
  F cap=2*PI*(1-cosf(104*PI/180))*KM*KM;
  rows([&](int i){for(int j=0;j<N;j++){V p=at(i,j);H[(size_t)i*N+j]=2.6f*fbm(p,1.7f,4,.55f,1)+.55f*fbm(p,14,5,.56f,40)+.5f*powf(1-min(1.f,2*fabsf(fbm(p,9,4,.5f,70))),3);}});
  auto field=[&](F dens,F Dmin,F Dmax,F old,F young){vector<Cr> k;F Dlow=Dmin;
    // N(>D)=dens*D^-2 below 60 km, steeper above
    F tot=dens/(Dlow*Dlow)*cap;long m=(long)tot;for(long i=0;i<m;i++){F u=U(rng);F D=Dlow/sqrtf(max(u,1e-9f));if(D>90)D=90*powf(D/90,.75f);if(D>Dmax)continue;
      F g=mix(young,old,powf(U(rng),.6f));if(D>70)g=max(g,.35f*U(rng)+.3f);k.push_back({rnd(),D,g,(uint32_t)rng(),false});}
    stable_sort(k.begin(),k.end(),[](const Cr&a,const Cr&b){return a.D*(1)>b.D*(1);});
    return k;};
  auto stamp=[&](vector<Cr>&k){ // big ones first, a little mixed: small ones that a later big one wipes out
    vector<pair<F,int>> o;for(size_t i=0;i<k.size();i++)o.push_back({-logf(k[i].D)+.9f*U(rng),(int)i});sort(o.begin(),o.end());
    for(auto&x:o)crater(k[x.second]);fprintf(stderr,"%zu craters\n",k.size());};
  // 1. the old highlands
  auto old=field(.11f,max(2.6f*texel,3.f),300,1,.12f);stamp(old);
  {vector<Cr> k;for(int i=0;i<260;i++){F D=42/powf(1-.93f*U(rng),.55f);k.push_back({rnd(),min(D,190.f),.15f+.75f*U(rng),(uint32_t)rng(),false});}stamp(k);auto fill=field(.03f,max(2.6f*texel,3.f),40,1,.1f);stamp(fill);}
  // an old two-ringed basin, worn
  V hz=place(-.18f,.52f);
  over(hz,480/KM,[&](size_t n,V p,F r){F w=1+.22f*fbm(p,7,3,.5f,300);r*=1+.05f*noise(p*6,301);
    F z=lerpt({{0,-1.5f},{110,-1.3f},{140,.0f},{165,-.9f},{240,-.8f},{282,1.1f},{330,.5f},{480,0}},r)*w;H[n]=mix(H[n],H[n]*.55f+z,1-ss(300,480,r));});
  // 2. the basin of the three rings
  V oc=place(.30f,.235f);V oa,ob;frame(oc,oa,ob);
  over(oc,1300/KM,[&](size_t n,V p,F r){
    V e=p-oc;F ca=dot(e,oa),cb=dot(e,ob),l=sqrtf(ca*ca+cb*cb)+1e-9f;ca/=l;cb/=l;
    F q=r*(1+.075f*noise(V{ca*1.6f,cb*1.6f,1},310)+.05f*noise(V{ca*4.3f,cb*4.3f,r*.003f},311)+.035f*noise(V{ca*10,cb*10,r*.008f},312)+.022f*fbm(p,60,3,.6f,313));
    auto ring=[&](F at,F in,F out){F u=q-at;return u<0?expf(-u*u/(in*in)):expf(-u*u/(out*out));};
    F gap=sat(.55f+1.3f*noise(V{ca*3.1f,cb*3.1f,q*.002f},322)); // a ring is broken here and there
    F knob=sat(.42f+1.7f*fbm(p,36,5,.66f,320))*mix(.6f,1.15f,gap),knob2=sat(.66f+1.2f*fbm(p,30,5,.64f,330))*mix(.6f,1.1f,gap);
    F z=lerpt({{0,-3.5f},{150,-3.2f},{215,-2.2f},{300,-1.9f},{400,-1.1f},{448,-.9f},{492,.8f},{640,.7f},{900,.1f},{1300,0}},q);
    z+=3.5f*ring(238,24,30)*knob+4.6f*ring(318,26,42)*knob+4.9f*ring(472,20,80)*knob2;
    z+=.95f*fbm(p,40,6,.66f,340)*ss(140,220,q)*(1-ss(440,480,q)); // broken ground between the rings
    F bend=ca*.10f*fbm(p,9,3,.5f,352);F gx=ca+bend,gy=cb-bend;
    F groove=noise(V{gx*15,gy*15,q*.0035f},350)+.8f*noise(V{gx*31,gy*31,q*.006f},351)+.5f*noise(V{gx*62,gy*62,q*.011f},353);
    z+=.60f*groove*sat(.35f+1.3f*fbm(p,11,3,.5f,354))*ss(480,600,q)*(1-ss(640,1150,q))+.55f*fbm(p,38,5,.66f,355)*ss(480,560,q)*(1-ss(800,1200,q));
    F w=q<470?.975f:mix(.80f,0,ss(480,1050,q));
    H[n]=mix(H[n],z,w)+(q>=470?(1-w)*z*.35f:0);
  });
  // 3. a crater with a dark floor, and others somewhat young
  Cr ts{place(-.42f,.10f),188,.12f,991,false};crater(ts);
  Cr big[]={{place(.02f,-.12f),142,.2f,12,false},{place(.62f,-.10f),118,.25f,13,false},{place(.12f,.74f),126,.2f,14,false},{place(-.62f,.45f),104,.15f,15,false},{place(-.02f,.33f),86,.1f,16,false},{place(.66f,.52f),96,.1f,17,false},{place(.33f,-.22f),92,.12f,18,false},{place(-.25f,-.10f),110,.3f,19,false},{place(.47f,.72f),74,.1f,20,false}};
  for(auto&b:big)crater(b);
  // 4. lava: it floods what lies low
  auto flood=[&](V c,F reach,F level,uint32_t s,F tilt){over(c,reach/KM,[&](size_t n,V p,F r){
      F lv=level+.10f*fbm(p,60,3,.5f,s)+.9f*fbm(p,13,4,.6f,s+1)-tilt*ss(reach*.45f,reach,r)*3;F dz=lv-H[n];
      if(dz>-.45f){F w=ss(-.02f,.12f,dz);H[n]=mix(H[n],lv+.03f*fbm(p,150,2,.5f,s+3),w);M[n]=max(M[n],sat(ss(-.40f,.45f,dz+.25f*fbm(p,70,4,.6f,s+5))*(.86f+.35f*fbm(p,24,4,.6f,s+6))));}});};
  flood(oc,235,-2.55f,400,1);
  {V d=norm(oc+oa*(285*.80f/KM)+ob*(285*.62f/KM));flood(d,115,-1.62f,410,1);V e=norm(oc+oa*(392*.93f/KM)+ob*(392*.30f/KM));flood(e,95,-1.05f,420,1);V f=norm(oc+oa*(392*.55f/KM)+ob*(392*.8f/KM));flood(f,80,-1.0f,430,1);}
  over(ts.c,80/KM,[&](size_t,V,F){});
  {F fl=1e9;over(ts.c,30/KM,[&](size_t n,V,F){fl=min(fl,H[n]);});flood(ts.c,74,fl+.85f,440,.6f);}
  // the near side's plains, seen edge on past the limb
  {V b=norm(V{.80f,.60f,-.02f});over(b,900/KM,[&](size_t n,V p,F r){F w=ss(.0f,.25f,.55f-r/900+.55f*fbm(p,4,5,.55f,500));F lv=-1.4f;H[n]=mix(H[n],lv+.05f*fbm(p,40,3,.5f,501),w*.97f);M[n]=max(M[n],w);});}
  {V b=place(-.70f,-.12f);over(b,240/KM,[&](size_t n,V p,F r){F w=ss(0,.2f,.35f-r/240*.8f+.6f*fbm(p,8,5,.55f,520));F lv=-1.2f;H[n]=mix(H[n],min(H[n],lv+.05f*fbm(p,40,3,.5f,521)),w);M[n]=max(M[n],w*.8f);});}
  // 5. what fell since
  auto yng=field(.012f,max(2.4f*texel,2.4f),70,.75f,0);stamp(yng);
  // the grain of the ground below the smallest crater
  rows([&](int i){for(int j=0;j<N;j++){size_t n=(size_t)i*N+j;V p=at(i,j);F q=fbm(p,170,4,.62f,60);H[n]+=.10f*q*(1-.75f*M[n]);}});
  // soils
  rows([&](int i){for(int j=0;j<N;j++){size_t n=(size_t)i*N+j;V p=at(i,j);F hi=.150f*(1+.34f*fbm(p,3.1f,6,.62f,80)+.16f*fbm(p,34,5,.66f,90));F lo=.079f*(1+.25f*fbm(p,6,5,.6f,100));A[n]=mix(hi,lo,M[n]);}});
  // bright young craters, some with rays
  {uniform_real_distribution<F> u(0,1);
   auto fresh=[&](V c,F D,F reach,F gain,uint32_t s,bool ray){F R=D/2;V a,b;frame(c,a,b);
     over(c,R*reach/KM,[&](size_t n,V p,F r){V e=p-c;F ca=dot(e,a),cb=dot(e,b),l=sqrtf(ca*ca+cb*cb)+1e-9f;ca/=l;cb/=l;F rr=r/R;
       F halo=expf(-max(rr-.9f,0.f)*(ray?.9f:1.3f))*(1+.5f*noise(V{ca*5,cb*5,rr*.6f},s));F v=halo;
       if(ray&&rr>1){F wob=.22f*fbm(p,16,3,.5f,s+2);F x=ca+wob*cb,y=cb-wob*ca;
         F lf=1-ss(reach*.15f,reach,rr*(1+.75f*noise(V{ca*2.6f,cb*2.6f,1},s+9)));
         F k1=noise(V{x*3.1f,y*3.1f,2+rr*.02f},s+1),k2=noise(V{x*8,y*8,rr*.05f},s+3),k3=noise(V{x*19,y*19,rr*.09f},s+5);
         F st=sat(.34f+.95f*k1+.70f*k2+.45f*k3);st=st*st*(3-2*st)*1.25f;st*=sat(.42f+1.7f*fbm(p,48,4,.62f,s+4));v+=1.9f*st*lf*powf(rr,-.42f);}
       A[n]*=1+gain*v;});};
   int m=5200;for(int i=0;i<m;i++){F D=max(2.2f*texel,2.2f)/sqrtf(max(u(rng),.006f));V c=rnd();Cr k{c,D,0,(uint32_t)rng(),true};crater(k);fresh(c,D,5,.25f+.55f*u(rng),k.s,false);}
   struct R{F x,y,D,reach,g;};R rr[]={{-.33f,.80f,52,26,.62f},{.56f,.42f,30,30,.60f},{-.58f,.22f,34,24,.5f},{.10f,.52f,22,34,.62f},{.80f,.30f,40,20,.55f},{-.10f,.10f,19,26,.6f},{.38f,.86f,28,26,.6f},{-.80f,.30f,26,24,.6f},{.50f,-.02f,17,22,.6f},{.20f,-.30f,30,22,.5f},{-.45f,-.35f,48,24,.5f}};
   for(auto&r:rr){Cr k{place(r.x,r.y),r.D,0,(uint32_t)rng(),true};crater(k);fresh(k.c,r.D,r.reach,r.g,k.s,true);}}
  // light
  F al=atof(v[3])*PI/180,az=atof(v[4])*PI/180,ex=c>5?atof(v[5]):1;V S{cosf(az)*sinf(al),sinf(az)*sinf(al),cosf(al)};
  vector<uint16_t> out(n2*4);
  rows([&](int i){for(int j=0;j<N;j++){size_t n=(size_t)i*N+j;F X=((j+.5f)/N*2-1)*RMAX,Y=(1-(i+.5f)/N*2)*RMAX;if(X*X+Y*Y>RMAX*RMAX){continue;}
    V p=at(i,j);int i0=max(i-1,0),i1=min(i+1,N-1),j0=max(j-1,0),j1=min(j+1,N-1);
    auto P=[&](int a,int b){return at(a,b)*(1+ex*H[(size_t)a*N+b]/KM);};
    V nn=norm(cross(P(i,j1)-P(i,j0),P(i0,j)-P(i1,j)));if(dot(nn,p)<0)nn=nn*-1;
    F mu0=dot(nn,S),el=dot(p,S),lit=0;
    if(mu0>0&&el>-.12f){lit=1;V o=p*(1+ex*(H[n]+.02f)/KM);F t=1.3f*texel;
      for(int s=0;s<400;s++){V q=o+S*(t/KM);F r=sqrtf(dot(q,q));F hr=(r-1)*KM;if(hr>ex*9.f)break;V u=q*(1/r);if(u.z<-.25f)break;F h=ex*hat(u);
        lit=min(lit,sat((hr-h)/t/.0093f+.5f));if(lit<=0)break;t+=max(texel*.8f,min(.035f*t,3.f+.01f*t));}}
    F mu=max(dot(nn,V{0,0,1}),.06f);F m0=max(mu0,0.f);F L=.62f;
    F I=A[n]*lit*(L*2*m0/(m0+mu)+(1-L)*m0);
    F sl=1-sat(dot(nn,p));I*=1+2.2f*sl*(1-M[n]); // steep ground is fresher, so brighter
    F mm=M[n];
    auto enc=[](F x){x=max(x,0.f);return (uint16_t)(65535*sat(x<=.0031308f?12.92f*x:1.055f*powf(x,1/2.4f)-.055f));};
    out[n*4]=enc(I*3.2f*mix(1.0f,.985f,mm));out[n*4+1]=enc(I*3.2f*mix(.95f,.935f,mm));out[n*4+2]=enc(I*3.2f*mix(.90f,.915f,mm));
    out[n*4+3]=(uint16_t)(65535*sat((H[n]+10)/20));}});
  FILE*f=fopen(v[2],"wb");fwrite(out.data(),2,n2*4,f);fclose(f);
  vector<F> a(n2);for(size_t i=0;i<n2;i++)a[i]=A[i];f=fopen((string(v[2])+".alb").c_str(),"wb");fwrite(a.data(),4,n2,f);fclose(f);
}
