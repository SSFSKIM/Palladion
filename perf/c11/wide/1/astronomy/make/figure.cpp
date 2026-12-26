// The astronaut and her camera, sculpted as distance fields and turned into meshes (surface nets, then onto the surface).
// Units are centimetres. Head: x forward, y to her left, z up, the ear canals at the origin. ./figure out_dir
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <vector>
#include <string>
#include <thread>
#include <functional>
#include <algorithm>
using namespace std;typedef float F;
struct V{F x,y,z;V(F a=0,F b=0,F c=0):x(a),y(b),z(c){}};
static V operator+(V a,V b){return{a.x+b.x,a.y+b.y,a.z+b.z};}static V operator-(V a,V b){return{a.x-b.x,a.y-b.y,a.z-b.z};}
static V operator*(V a,F s){return{a.x*s,a.y*s,a.z*s};}static F dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
static F len(V a){return sqrtf(dot(a,a));}static V norm(V a){return a*(1/max(len(a),1e-9f));}
static F sat(F x){return x<0?0:x>1?1:x;}static F mix(F a,F b,F t){return a+(b-a)*t;}static V mixv(V a,V b,F t){return a+(b-a)*t;}
static F ss(F a,F b,F x){F t=sat((x-a)/(b-a));return t*t*(3-2*t);}
static F smin(F a,F b,F k){F h=max(k-fabsf(a-b),0.f)/k;return min(a,b)-h*h*h*k/6;}
static F smax(F a,F b,F k){return -smin(-a,-b,k);}
static F ell(V p,V c,V r){V q=p-c;V a{q.x/r.x,q.y/r.y,q.z/r.z};V b{a.x/r.x,a.y/r.y,a.z/r.z};F k0=len(a),k1=len(b);return k1<1e-6f?-min(r.x,min(r.y,r.z)):k0*(k0-1)/k1;}
static F cap(V p,V a,V b,F ra,F rb){V pa=p-a,ba=b-a;F h=sat(dot(pa,ba)/dot(ba,ba));return len(pa-ba*h)-mix(ra,rb,h);}
static F rbox(V p,V c,V h,F r){V q=p-c;q={fabsf(q.x)-h.x+r,fabsf(q.y)-h.y+r,fabsf(q.z)-h.z+r};V m{max(q.x,0.f),max(q.y,0.f),max(q.z,0.f)};return len(m)+min(max(q.x,max(q.y,q.z)),0.f)-r;}
static F cylx(V p,F x0,F x1,F r,F e){F d=sqrtf(p.y*p.y+p.z*p.z)-r+e,h=fabsf(p.x-(x0+x1)/2)-(x1-x0)/2+e;return sqrtf(max(d,0.f)*max(d,0.f)+max(h,0.f)*max(h,0.f))+min(max(d,h),0.f)-e;}
static uint32_t hs(int x,int y,int z,uint32_t s){uint32_t h=x*0x8da6b343u^y*0xd8163841u^z*0xcb1ab31fu^s*0x9e3779b9u;h^=h>>15;h*=0x2c1b3c6du;h^=h>>12;h*=0x297a2d39u;h^=h>>15;return h;}
static F noise(V p,uint32_t s){int ix=floorf(p.x),iy=floorf(p.y),iz=floorf(p.z);F x=p.x-ix,y=p.y-iy,z=p.z-iz;auto f=[](F t){return t*t*t*(t*(t*6-15)+10);};F a[8];
 static const F g[12][3]={{1,1,0},{-1,1,0},{1,-1,0},{-1,-1,0},{1,0,1},{-1,0,1},{1,0,-1},{-1,0,-1},{0,1,1},{0,-1,1},{0,1,-1},{0,-1,-1}};
 for(int k=0;k<8;k++){int dx=k&1,dy=k>>1&1,dz=k>>2;const F*q=g[hs(ix+dx,iy+dy,iz+dz,s)%12];a[k]=q[0]*(x-dx)+q[1]*(y-dy)+q[2]*(z-dz);}
 F u=f(x),v=f(y),w=f(z);return mix(mix(mix(a[0],a[1],u),mix(a[2],a[3],u),v),mix(mix(a[4],a[5],u),mix(a[6],a[7],u),v),w);}
typedef function<F(V)> Field;typedef function<V(V,V)> Paint;

static void mesh(const string&path,V lo,V hi,F h,Field f,Paint paint){
  int nx=(hi.x-lo.x)/h+2,ny=(hi.y-lo.y)/h+2,nz=(hi.z-lo.z)/h+2;vector<F> d((size_t)nx*ny*nz,1e3f);
  auto id=[&](int i,int j,int k){return ((size_t)k*ny+j)*nx+i;};const int B=6;
  vector<thread> t;for(int w=0;w<12;w++)t.emplace_back([&,w]{for(int k=w*B;k<nz;k+=12*B)for(int j=0;j<ny;j+=B)for(int i=0;i<nx;i+=B){
    V c=lo+V{i+B*.5f,j+B*.5f,k+B*.5f}*h;F v=f(c);if(fabsf(v)>B*h*1.9f){for(int kk=k;kk<min(k+B,nz);kk++)for(int jj=j;jj<min(j+B,ny);jj++)for(int ii=i;ii<min(i+B,nx);ii++)d[id(ii,jj,kk)]=v;continue;}
    for(int kk=k;kk<min(k+B,nz);kk++)for(int jj=j;jj<min(j+B,ny);jj++)for(int ii=i;ii<min(i+B,nx);ii++)d[id(ii,jj,kk)]=f(lo+V{(F)ii,(F)jj,(F)kk}*h);}});
  for(auto&x:t)x.join();
  vector<int> at(d.size(),-1);vector<V> P;
  for(int k=0;k<nz-1;k++)for(int j=0;j<ny-1;j++)for(int i=0;i<nx-1;i++){F c[8];int m=0;for(int q=0;q<8;q++){c[q]=d[id(i+(q&1),j+(q>>1&1),k+(q>>2))];if(c[q]<0)m|=1<<q;}
    if(m==0||m==255)continue;V s;int n=0;for(int a=0;a<8;a++)for(int e=0;e<3;e++){int b=a|1<<e;if(b==a)continue;if((c[a]<0)!=(c[b]<0)){F u=c[a]/(c[a]-c[b]);V A{(F)(a&1),(F)(a>>1&1),(F)(a>>2)},Bv{(F)(b&1),(F)(b>>1&1),(F)(b>>2)};s=s+mixv(A,Bv,u);n++;}}
    s=s*(1.f/n);at[id(i,j,k)]=P.size();P.push_back(lo+(V{(F)i,(F)j,(F)k}+s)*h);}
  vector<uint32_t> I;auto quad=[&](int a,int b,int c,int e,bool fl){if(a<0||b<0||c<0||e<0)return;if(fl)swap(b,e);for(int v:{a,b,c,a,c,e})I.push_back(v);};
  for(int k=1;k<nz-1;k++)for(int j=1;j<ny-1;j++)for(int i=1;i<nx-1;i++){bool s=d[id(i,j,k)]<0;
    if(s!=(d[id(i+1,j,k)]<0))quad(at[id(i,j-1,k-1)],at[id(i,j,k-1)],at[id(i,j,k)],at[id(i,j-1,k)],!s);
    if(s!=(d[id(i,j+1,k)]<0))quad(at[id(i-1,j,k-1)],at[id(i-1,j,k)],at[id(i,j,k)],at[id(i,j,k-1)],!s);
    if(s!=(d[id(i,j,k+1)]<0))quad(at[id(i-1,j-1,k)],at[id(i,j-1,k)],at[id(i,j,k)],at[id(i-1,j,k)],!s);}
  vector<F> o(P.size()*9);vector<thread> u;for(int w=0;w<12;w++)u.emplace_back([&,w]{for(size_t n=w;n<P.size();n+=12){V p=P[n];F e=h*.35f;V g;
    auto G=[&](V p){return V{f(p+V{e,0,0})-f(p-V{e,0,0}),f(p+V{0,e,0})-f(p-V{0,e,0}),f(p+V{0,0,e})-f(p-V{0,0,e})}*(1/(2*e));};
    for(int s=0;s<3;s++){g=G(p);F v=f(p);F st=v/max(dot(g,g),.2f);st=clamp(st,-h*.6f,h*.6f);p=p-g*st;}g=norm(G(p));V c=paint(p,g);F r[9]={p.x,p.y,p.z,g.x,g.y,g.z,c.x,c.y,c.z};copy(r,r+9,&o[n*9]);}});
  for(auto&x:u)x.join();
  FILE*q=fopen(path.c_str(),"wb");uint32_t a[2]={(uint32_t)P.size(),(uint32_t)I.size()/3};fwrite(a,4,2,q);fwrite(o.data(),4,o.size(),q);fwrite(I.data(),4,I.size(),q);fclose(q);
  fprintf(stderr,"%s: %u points, %u triangles\n",path.c_str(),a[0],a[1]);
}
static V my(V p){return{p.x,fabsf(p.y),p.z};} // both sides alike

static F skull(V p){return smin(ell(p,{-.2f,0,4.5f},{9.1f,7.35f,8.1f}),ell(p,{3.0f,0,4.6f},{6.3f,6.1f,5.9f}),2.f);}
static F ear(V p){ // of the side y>0
  V q=p-V{-.9f,7.0f,.9f};F a=-.22f;F x=q.x*cosf(a)-q.z*sinf(a),z=q.x*sinf(a)+q.z*cosf(a),y=q.y-.35f*(-x)*.55f; // leans back, stands off behind
  V e{x,y,z};F zz=z>0?z/3.0f:z/2.9f,xx=x/1.75f*mix(1.25f,1,ss(-1.2f,1.2f,z));F rr=sqrtf(xx*xx+zz*zz);
  F disc=max(ell(e,{0,0,0},{1.8f,.6f,3.1f}),-1e3f);
  F ring=sqrtf(powf((rr-.88f)*1.8f,2)+powf(y-.45f,2))-.30f; ring+=.5f*ss(.6f,1.2f,x)*ss(1.4f,-.2f,z);
  F lobe=ell(e,{.1f,.2f,-2.5f},{.75f,.42f,.8f});
  F anti=sqrtf(powf((rr-.52f)*1.6f,2)+powf(y-.38f,2))-.22f;anti+=.6f*max(x,0.f);
  F d=smin(smin(disc,ring,.35f),lobe,.4f);d=smin(d,anti,.3f);
  d=smax(d,-ell(e,{.35f,.75f,-.3f},{.75f,.75f,1.1f}),.35f);
  d=smin(d,ell(e,{1.25f,.35f,-.5f},{.35f,.4f,.55f}),.3f); return d*.8f;}
static F face(V p0){V p=my(p0);
  F d=skull(p);
  d=smin(d,ell(p,{3.0f,0,-2.6f},{6.2f,5.5f,6.9f}),2.4f);
  d=smin(d,cap(p,{.6f,4.7f,-4.6f},{7.0f,1.3f,-7.9f},1.15f,1.40f),3.4f);
  d=smin(d,ell(p,{8.15f,0,-8.0f},{1.75f,1.9f,1.6f}),1.8f);
  d=smin(d,ell(p,{5.6f,3.95f,-1.2f},{2.6f,1.6f,1.8f}),3.2f);
  d=smin(d,cap(p,{8.35f,.9f,3.35f},{6.7f,4.5f,3.2f},.85f,.8f),1.3f);
  d=smin(d,ell(p,{7.7f,0,-4.7f},{2.35f,2.9f,2.5f}),1.6f);
  d=smax(d,-ell(p,{9.7f,3.15f,1.75f},{1.75f,1.75f,1.15f}),1.3f);
  F eye=len(p-V{7.55f,3.15f,1.65f})-1.43f;d=smin(d,eye,.55f);
  d=smin(d,cap(p,{8.75f,2.1f,2.25f},{8.0f,4.45f,2.0f},.16f,.13f),.3f);            // the fold of the lid
  d=smax(d,-ell(p,{8.3f,3.50f,1.58f},{1.25f,1.55f,.52f}),.10f);                 // open: the ball is a solid of its own (scene.py)
  d=smin(d,ell(p,{7.7f,1.9f,-1.7f},{1.75f,1.8f,2.2f}),1.4f);                     // what lies beside the nose
  F n=cap(p,{8.75f,0,2.3f},{10.65f,0,-1.45f},.62f,.78f);n=smin(n,cap(p,{8.1f,.25f,1.6f},{9.3f,.75f,-1.8f},.85f,1.15f),.7f);n=smin(n,ell(p,{10.85f,0,-1.75f},{.92f,.85f,.78f}),.5f);n=smin(n,ell(p,{9.75f,1.05f,-2.25f},{.95f,.62f,.68f}),.6f);n=smin(n,cap(p,{9.2f,0,-2.2f},{10.55f,0,-2.3f},.55f,.4f),.5f);
  d=smin(d,n,.75f);d=smax(d,-ell(p,{10.2f,.55f,-2.95f},{.55f,.3f,.35f}),.2f);
  F up=ell(p,{9.30f,.45f,-4.35f},{.95f,1.75f,.52f});F lo=ell(p,{9.15f,0,-5.55f},{.95f,1.85f,.60f});
  d=smin(d,up,.5f);d=smin(d,lo,.55f);d=smax(d,-cap(p,{10.3f,0,-4.95f},{9.35f,2.1f,-5.02f},.08f,.03f),.3f);
  d=smax(d,-cap(p,{10.45f,0,-3.2f},{10.5f,0,-4.0f},.14f,.18f),.3f);
  F neck=cap(p,{-1.9f,0,-3.f},{-4.1f,0,-14.5f},5.0f,5.0f);neck=smin(neck,cap(p,{-2.6f,5.0f,-2.5f},{-.4f,1.6f,-14.5f},1.25f,1.0f),1.8f);
  d=smin(d,neck,2.2f);d=smin(d,ear(p),.35f);return d;}
static F hairline(V p){ // where hair grows: negative inside
  V a=my(p);F front=mix(7.6f,2.9f,ss(9.2f,4.0f,a.z)); // forehead, then the temple
  front=mix(front,-1.6f,ss(3.2f,.8f,a.z));front=mix(front,-2.9f,ss(-1.5f,-4.5f,a.z));
  return a.x-front+1.1f*ss(4.f,6.5f,a.y)*ss(3.f,6.f,a.z)*.6f;}
static F hair(V p){V a=my(p);
  F d=smin(skull(p),ell(p,{-4.6f,0,.4f},{4.85f,5.15f,5.05f}),2.2f)-.34f;
  d=smin(d,ell(p,{-9.2f,0,5.6f},{1.3f,1.1f,1.1f}),1.4f); // gathered at the back
  d+=.10f*noise({p.x*.35f,p.y*3.1f,p.z*1.9f},5);
  d=smax(d,hairline(p)+.75f,.6f);return smax(d,-ell(a,{.2f,7.4f,1.8f},{2.7f,2.6f,2.7f}),.3f);} // and none on the ear

static F folds(V p,F s,uint32_t k){V q=p+V{noise(p*.11f,k),noise(p*.11f,k+1),noise(p*.11f,k+2)}*3.f;F a=1-fabsf(noise(V{q.x*s,q.y*s*.7f,q.z*s*.55f},k+3))*2;return a*a;}
// The body, in a frame of its own: x forward, y to her left, z up, the base of the neck at the origin
static F body(V p0){V p=my(p0);
  F d=cap(p,{-1.f,2.f,-3.f},{-1.6f,14.f,-5.2f},4.5f,4.7f);           // yoke of the shoulders
  d=smin(d,cap(p,{-1.f,1.f,1.2f},{-1.4f,9.5f,-2.2f},4.9f,4.0f),3.5f);        // trapezius
  d=smin(d,cap(p,{.6f,0,-6.f},{2.6f,8.f,-9.5f},6.6f,6.4f),4.f);           // the chest under the collar
  d=smin(d,ell(p,{1.5f,0,-20.f},{11.5f,16.f,17.f}),6.f);
  d=smin(d,ell(p,{-1.f,16.f,-8.5f},{5.6f,5.4f,6.4f}),3.f);              // deltoid
  F w=folds(p0,.11f,20)*.42f+folds(p0,.21f,30)*.20f+folds(p0,.50f,40)*.05f;
  {F rr=sqrtf(p.x*p.x+p.y*p.y);w*=.25f+.75f*ss(8.f,14.f,rr);}d-=w*.85f-.30f;
  {F rr=sqrtf(powf((p.x+.2f)/1.10f,2)+p.y*p.y),z=p0.z-1.1f-.16f*p0.x;F c=max(fabsf(rr-(6.15f+.05f*z+.16f*noise(p0*.35f,60)))-.36f,max(z-3.2f,-z-3.4f+.62f*max(p0.x-.5f,0.f)));d=smin(d,c-.12f,1.5f);}
  F yoke=fabsf(p0.x+4.2f+.0f)-.0f;d+=.10f*ss(.22f,.0f,fabsf(p0.z+9.5f+.25f*p0.x))*(p0.x<0); // a seam over the back
  (void)yoke;return d*.85f;}
// Upper arm and forearm sleeve: along a capsule with folds across it
static F sleeve(V p,V a,V b,F ra,F rb,uint32_t k){V ba=b-a;F L=len(ba);F t=dot(p-a,ba)/(L*L);F d=cap(p,a,b,ra,rb);F u=t*L;V q{u*.42f+.9f*noise(p*.16f,k),0,0};
  F w=noise(V{q.x*1.f,p.y*.12f,p.z*.05f},k+1)*.9f+noise(V{u*.95f,p.y*.2f,p.x*.2f},k+2)*.42f;return (d-w*.75f)*.8f;}

// The camera: x the way it looks, y to its left, z up, the middle of its body at the origin
static F lens(V p){F r=sqrtf(p.y*p.y+p.z*p.z),an=atan2f(p.y,p.z);
  F d=cylx(p,2.5f,8.f,4.1f,.25f);d=min(d,cylx(p,7.6f,12.6f,4.65f-.10f*(.5f+.5f*cosf(an*46))*ss(4.3f,4.5f,r),.2f));d=min(d,cylx(p,12.6f,15.6f,4.35f,.15f));
  d=min(d,cylx(p,15.6f,20.4f,4.75f-.10f*(.5f+.5f*cosf(an*52)),.2f));d=min(d,cylx(p,20.4f,22.2f,4.45f,.15f));
  F hood=max(cylx(p,22.0f,28.6f,5.15f+.03f*(p.x-22),.18f),-cylx(p,22.7f,30.f,4.8f+.03f*(p.x-22),.1f));return min(d,hood);}
static F cambody(V p){
  F d=rbox(p,{0,0,-.6f},{2.9f,7.0f,4.9f},.9f);d=smin(d,rbox(p,{1.9f,-6.0f,-.9f},{3.3f,1.9f,4.7f},1.3f),.8f);
  F pr=rbox(p,{.2f,.3f,5.0f},{3.2f,2.9f,1.7f},.7f);pr=smax(pr,(p.z-6.5f+.35f*fabsf(p.x))*.9f,.4f);d=smin(d,pr,.7f);
  d=min(d,rbox(p,{-3.5f,.3f,4.7f},{.9f,1.9f,1.35f},.4f));d=min(d,rbox(p,{.3f,.3f,6.35f},{1.4f,1.1f,.28f},.12f)); // eyecup, shoe
  {V q=p-V{1.2f,-6.2f,4.6f};F c=max(sqrtf(q.x*q.x+q.y*q.y)-1.05f,fabsf(q.z)-.55f)-.08f;d=min(d,c);}
  {V q=p-V{-.8f,5.2f,4.7f};F c=max(sqrtf(q.x*q.x+q.y*q.y)-1.6f,fabsf(q.z)-.7f)-.08f;d=min(d,c);}
  d=min(d,rbox(p,{-3.0f,.6f,-1.4f},{.35f,4.0f,2.9f},.2f));return min(d,lens(p));}
static F finger(V p,initializer_list<V> j,F r0,F r1){F d=1e3;int n=j.size()-1,i=0;auto it=j.begin();for(;i<n;i++,it++){d=smin(d,cap(p,*it,*(it+1),mix(r0,r1,(F)i/n),mix(r0,r1,(F)(i+1)/n)),.35f);}
  auto jt=j.begin()+1;for(i=1;i<n;i++,jt++)d=smin(d,len(p-*jt)-mix(r0,r1,(F)i/n)*1.03f,.4f);return d;}
static F hands(V p){
  // her right hand on the grip
  F d=finger(p,{{-2.2f,-9.4f,3.3f},{1.9f,-9.9f,4.4f},{4.3f,-8.6f,5.0f},{5.0f,-6.7f,4.9f}},.98f,.74f);
  F zs[3]={1.65f,-.25f,-2.0f};F ex[3]={5.55f,5.0f,3.9f};for(int i=0;i<3;i++){F z=zs[i],s=i==2?.84f:i==1?.95f:1,e=ex[i];d=smin(d,finger(p,{{-2.5f+.15f*i-.35f*(i==2),-9.6f+.1f*i,z},{e*.40f,-10.35f+.15f*i,z+.28f},{e*.92f,-9.3f+.1f*i,z+.12f},{e*1.03f,-6.8f,z}},1.0f*s,.72f*s),.22f);}
  F palm=smin(cap(p,{-2.6f,-9.1f,3.0f},{-7.4f,-9.6f,-.6f},1.35f,1.9f),cap(p,{-2.2f,-9.2f,-1.7f},{-7.6f,-9.7f,-2.6f},1.45f,2.0f),1.8f);palm=smin(palm,cap(p,{-2.4f,-9.1f,.8f},{-7.4f,-9.6f,-1.6f},1.4f,2.0f),1.8f);
  d=smin(d,palm,.9f);d=smin(d,finger(p,{{-6.6f,-8.4f,.4f},{-5.3f,-6.6f,2.0f},{-4.4f,-4.6f,2.6f},{-4.1f,-2.9f,2.5f}},1.25f,.85f),.9f);
  d=smin(d,cap(p,{-7.2f,-9.6f,-1.6f},{-11.5f,-11.0f,-6.5f},2.05f,2.5f),1.6f);
  // her left hand under the lens
  F xs[4]={10.2f,12.2f,14.1f,15.9f};for(int i=0;i<4;i++){F x=xs[i],s=i==3?.86f:1;V tip{x+.5f,-5.7f,-1.1f+.5f*(i==1)-.6f*(i==3)};F fd=finger(p,{{x-.6f,2.4f,-6.3f},{x+.1f,-2.7f,-6.3f+.2f*i},{x+.5f,-5.6f,-3.6f},tip},1.0f*s,.74f*s);d=min(d,fd);}
  d=smin(d,cap(p,{5.4f,1.4f,-6.3f},{10.2f,1.6f,-6.0f},1.35f,1.45f),.8f); // the heel of the hand carries the lens
  d=smin(d,cap(p,{6.2f,-1.2f,-5.5f},{15.6f,-1.2f,-5.4f},1.3f,1.2f),.5f);
  F pl=smin(cap(p,{10.f,2.2f,-6.9f},{7.6f,4.6f,-9.4f},1.6f,2.1f),cap(p,{15.2f,2.2f,-6.9f},{9.0f,5.4f,-9.8f},1.5f,2.1f),2.f);d=smin(d,pl,.7f);
  d=smin(d,finger(p,{{8.6f,5.0f,-8.0f},{9.2f,6.3f,-4.4f},{10.4f,5.9f,-1.4f},{11.2f,5.3f,.8f}},1.2f,.85f),.8f);
  d=smin(d,cap(p,{8.3f,5.2f,-9.9f},{5.6f,8.f,-15.f},2.05f,2.5f),1.5f);return d;}
static V RE{-9.f,-17.f,-31.f},LE{-3.f,14.f,-34.f},RS{-20.8f,-11.f,-18.5f},LS{-20.8f,18.f,-18.5f}; // elbows and shoulders, in the camera's frame
static F cuffs(V p){F d=sleeve(p,{-10.7f,-10.8f,-5.6f},RE,3.5f,5.4f,70);d=min(d,sleeve(p,{6.0f,7.7f,-14.f},LE,3.5f,5.4f,80));
  V a{-10.7f,-10.8f,-5.6f},u=norm(RE-a);F t=dot(p-a,u);d=smax(d,-(t-.0f),.5f);V b{6.0f,7.7f,-14.f},w=norm(LE-b);(void)w;(void)b;return d;}

int main(int c,char**v){string o=v[1];F q=c>2?atof(v[2]):1;
  V skin{.60f,.49f,.43f},lip{.50f,.31f,.29f};
  mesh(o+"/face.bin",{-11,-9.5f,-17},{13,9.5f,14.5f},.16f*q,face,[=](V p0,V){V p=my(p0);V k=skin*(1+.05f*noise(p*1.1f,3));
    F l=1-ss(.0f,.5f,min(ell(p,{9.45f,.45f,-4.4f},{1.f,1.7f,.57f}),ell(p,{9.25f,0,-5.55f},{1.f,1.9f,.63f})));k=mixv(k,lip,l*.8f);
    F bz=3.30f+.42f*ss(1.2f,3.7f,p.y)-.75f*ss(3.7f,5.4f,p.y),bw=.36f*ss(.9f,1.7f,p.y)*(1-.6f*ss(3.8f,5.6f,p.y));F b=p.x>4.5f?(1-ss(bw*.6f,bw+.12f,fabsf(p.z-bz+.08f*noise(p*4.f,8))))*ss(.8f,1.4f,p.y)*(1-ss(5.3f,5.8f,p.y)):0;k=mixv(k,{.10f,.07f,.05f},b*.85f);
    F e=1-ss(.02f,.13f,fabsf(ell(p,{8.3f,3.50f,1.58f},{1.25f,1.55f,.52f})));k=mixv(k,p.z>1.6f?V{.06f,.04f,.04f}:V{.34f,.20f,.18f},e*.8f);return k;});
  mesh(o+"/hair.bin",{-12.5f,-9.5f,-8},{9,9.5f,15},.20f*q,hair,[=](V p,V){return V{.055f,.04f,.033f};});
  mesh(o+"/body.bin",{-14,-25,-34},{17,25,9},.34f*q,body,[=](V p,V){F w=noise(p*5.f,9)*.03f;return V{.17f+w,.23f+w,.36f+w};});
  mesh(o+"/hands.bin",{-17,-15,-18},{18,9,8},.13f*q,hands,[=](V p,V){V k=skin*(1+.07f*noise(p*1.3f,4)+.05f*noise(p*4.1f,5));F xs[4]={10.7f,12.7f,14.6f,16.4f},rd=0;
    for(int i=0;i<4;i++){V q=p-V{xs[i],-5.7f,-1.1f+.5f*(i==1)-.6f*(i==3)};F r=powf(q.x/.48f,2)+powf((q.z+.12f)/.78f,4);if(q.y<-.2f){k=mixv(k,V{.42f,.30f,.26f},ss(1.5f,1.05f,r)*.7f);k=mixv(k,V{.70f,.57f,.51f},ss(1.05f,.75f,r));}rd=max(rd,ss(1.6f,.4f,len(p-V{xs[i],-6.3f,-3.6f})));}
    for(F z:{1.9f,.0f,-1.75f})rd=max(rd,ss(1.8f,.5f,len(p-V{1.9f,-11.2f,z})));return mixv(k,V{k.x*1.01f,k.y*.90f,k.z*.89f},rd*.6f);});
  mesh(o+"/cuffs.bin",{-24,-23,-34},{11,22,-3},.28f*q,cuffs,[=](V p,V){F w=noise(p*5.f,9)*.03f;return V{.17f+w,.23f+w,.36f+w};});
  mesh(o+"/upper.bin",{-28,-26,-41},{6,26,-11},.45f*q,[](V p){return smin(sleeve(p,RS,RE,6.2f,5.3f,90),sleeve(p,LS,LE,6.2f,5.3f,95),.1f);},[=](V p,V){F w=noise(p*5.f,9)*.03f;return V{.17f+w,.23f+w,.36f+w};});
  mesh(o+"/camera.bin",{-6,-9.5f,-7},{29.5f,8.5f,8},.135f*q,cambody,[=](V p,V){V k{.055f,.055f,.06f};F r=sqrtf(p.y*p.y+p.z*p.z);if(p.x>21.3f&&p.x<21.9f&&r>4.3f)k={.75f,.55f,.2f};if(p.x>12.9f&&p.x<13.1f&&r>4.2f)k={.8f,.8f,.8f};return k;});
}
