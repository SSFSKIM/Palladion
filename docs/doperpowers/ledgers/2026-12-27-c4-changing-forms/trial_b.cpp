// The second trial: what a step hands on where the background is known later; fewer, longer steps; and the border between points and area.
#define main first_main
#include "trial.cpp"
#undef main
struct O4{float c[4];}; // premultiplied, encoded
using Layer=vector<O4>;
Layer lay(const Scene&s,const vector<Buf>&c){Layer o(W*H,O4{{0,0,0,0}});for(int p=0;p<W*H;++p)for(size_t d=0;d<c.size();++d){float a=c[d][p];for(int i=0;i<3;++i)o[p].c[i]+=s.d[d].c[i]*a-o[p].c[i]*a;o[p].c[3]+=a-o[p].c[3]*a;}return o;}
double shown(const O4&o,double bg,int i){return dec(std::clamp<double>(o.c[i]+(1-o.c[3])*bg,0,1));}
// n mixings of a step from a to b, times and places as in points()
vector<Layer> slices(const Scene&s,const vector<Path>&a,const vector<Path>&b,int n){vector<Layer>o;Buf w(W*H);const int each=64/n;for(int j=0;j<n;++j){vector<Buf>cs(a.size(),Buf(W*H,0));for(size_t d=0;d<a.size();++d)for(int i=j*each;i<(j+1)*each;++i){points(w,mix(a[d],b[d],(i+.5)/64),(rev(i)+.5)/64,(sob(i)+.5)/64);for(int p=0;p<W*H;++p)cs[d][p]+=cov(w[p],s.d[d].even)/each;}o.push_back(lay(s,cs));}return o;}
double diff(const O4&a,const O4&b){double d=0;for(int i=0;i<4;++i)d+=(a.c[i]-b.c[i])*(a.c[i]-b.c[i]);return d;}
// `k` pairs with shares of time that stand for the mixings: the first, then always the one farthest from those taken; each other goes to its nearest
void few(const vector<Layer>&l,int p,int k,vector<O4>&o,vector<double>&w){vector<int>seed{0};const int n=l.size();
  while((int)seed.size()<k){int best=-1;double far=1e-5;for(int j=0;j<n;++j){double m=1e9;for(int q:seed)m=std::min(m,diff(l[j][p],l[q][p]));if(m>far)far=m,best=j;}if(best<0)break;seed.push_back(best);}
  o.assign(seed.size(),O4{{0,0,0,0}});w.assign(seed.size(),0);for(int j=0;j<n;++j){size_t at=0;for(size_t q=1;q<seed.size();++q)if(diff(l[j][p],l[seed[q]][p])<diff(l[j][p],l[seed[at]][p]))at=q;for(int i=0;i<4;++i)o[at].c[i]+=l[j][p].c[i];w[at]++;}
  for(size_t q=0;q<o.size();++q){for(int i=0;i<4;++i)o[q].c[i]/=w[q];w[q]/=n;}}
struct Err{double rms,most;double over;}; Err error(const Pic&p,const Pic&e,const Scene&s){double sq=0,mx=0;int n=0,ov=0;for(int i=0;i<W*H;++i){double w=0;bool in=false;for(int j=0;j<3;++j){double t=enc(e.l[3*i+j]);w=std::max(w,255*std::fabs(enc(std::max(0.f,p.l[3*i+j]))-t));in|=std::fabs(t-s.bg[j])>.002;}if(in||w>.5){++n;sq+=w*w;mx=std::max(mx,w);ov+=w>4;}}return{std::sqrt(sq/std::max(n,1)),mx,100.*ov/std::max(n,1)};}
int main(int c,char**v){ std::string what=v[1]; auto all=scenes();
  auto find=[&](const char*n)->Scene{for(auto&s:all)if(s.name==n)return s;abort();};
  Scene cross{"two limbs that cross",{{[](double t){V h{300,90};return Path{leg(h,PI/2+.6-1.2*t,PI/2+.6-1.3*t,100,14,12,10)};},{.153f,.188f,.31f}},{[](double t){V h{345,90};return Path{leg(h,PI/2-.6+1.2*t,PI/2-.6+1.3*t,100,14,12,10)};},{.847f,.341f,.235f}}},{0,0,0}};
  if(what=="handover"){ printf("what a step hands on, over a background known later: rms / largest / %% over 4 codes\n%-24s %-10s %-20s %-20s %-20s %-20s\n","","behind","1 pair","2 pairs","3 pairs","all 8 mixings");
    const float bgs[3][3]={{.95f,.95f,.93f},{.03f,.03f,.05f},{.3f,.55f,.25f}};const char*bn[3]={"bright","dark","green"};
    for(Scene s:{find("limb"),cross,find("figure"),find("thin line turning"),find("limb at 0.12")}){ vector<Pic>o(12); for(int k=0;k<STEPS;++k){auto l=slices(s,pose(s,double(k)/STEPS),pose(s,double(k+1)/STEPS),8);vector<O4>q;vector<double>w;
        for(int p=0;p<W*H;++p)for(int m=0;m<4;++m){few(l,p,m==3?8:m+1,q,w);for(int b=0;b<3;++b)for(size_t z=0;z<q.size();++z)for(int i=0;i<3;++i)o[4*b+m].l[3*p+i]+=w[z]*shown(q[z],bgs[b][i],i)/STEPS;}}
      for(int b=0;b<3;++b){for(int i=0;i<3;++i)s.bg[i]=bgs[b][i];Pic e=exact(s,1024);printf("%-24s %-10s",b?"":s.name.c_str(),bn[b]);for(int m=0;m<4;++m){Err r=error(o[4*b+m],e,s);printf(" %5.2f /%5.1f /%4.1f %%  ",r.rms,r.most,r.over);}printf("\n");fflush(stdout);} } }
  if(what=="longer"){ printf("the same points in fewer, longer steps (whole picture): rms / largest\n%-34s","");for(const char*n:{"8 x 8","8 x 4","4 x 8","4 x 4","2 x 8","2 x 16","1 x 16"})printf("%-14s",n);printf("\n");
    for(const char*n:{"limb","figure","thin line across","thin line turning","bar across, 6 px, 20 a step","morph","ring, a hole","two that touch","limb at 0.25","limb at 0.5"}){Scene s=find(n);Pic e=exact(s,1024);printf("%-34s",n);for(auto [S,M]:{std::pair{8,8},{8,4},{4,8},{4,4},{2,8},{2,16},{1,16}}){Pic o;for(int k=0;k<S;++k){auto l=slices(s,pose(s,double(k)/S),pose(s,double(k+1)/S),M);for(auto&y:l)for(int p=0;p<W*H;++p)for(int i=0;i<3;++i)o.l[3*p+i]+=shown(y[p],s.bg[i],i)/S/M;}Err r=error(o,e,s);printf("%5.2f /%5.1f  ",r.rms,r.most);fflush(stdout);}printf("\n");} }
  if(what=="turning"){ // one long edge that turns about its lower end, 0 to `top` px a step at the other: each pixel by its own edge's speed
    printf("an edge that turns, by speed along it: rms / largest from the truth in the edge's pixels\n%-10s%-16s%-16s%-22s%-22s\n","px a step","area","points","switched at .5","mixed from .4 to .8");
    const double top=2,len=340,turn=8*top/len; vector<vector<double>>sq(4,vector<double>(20)),mx=sq;vector<double>cnt(20);
    for(int f=0;f<6;++f){Scene s{"e",{{[=](double t){double g=-.35+f*.11+turn*(t-.5);V o{320,350},d{std::sin(g),-std::cos(g)};V u=side(d)*-1.;return Path{Poly{o-d*30,o+d*600,o+d*600+u*-900,o-d*30+u*-900}};},{.153f,.188f,.31f}}},{.953f,.902f,.812f}};
      Pic e=exact(s,1024),a,q;for(int k=0;k<STEPS;++k){put(a,s,covers(s,pose(s,(k+.5)/STEPS)),1./STEPS);auto l2=slices(s,pose(s,double(k)/STEPS),pose(s,double(k+1)/STEPS),2);for(auto&y:l2)for(int p=0;p<W*H;++p)for(int i=0;i<3;++i)q.l[3*p+i]+=shown(y[p],s.bg[i],i)/STEPS/2;}
      for(int y=8;y<340;++y)for(int x=8;x<W-8;++x){int i=y*W+x;double t=enc(e.l[3*i]);if(std::fabs(t-.953)<.002||std::fabs(t-.153)<.002)continue;V r{x+.5-320,y+.5-350};double sp=std::sqrt(dot(r,r))*turn/8;int b=std::min(19,(int)(sp*8));++cnt[b];
        double sm=std::clamp((sp-.4)/.4,0.,1.);for(int m=0;m<4;++m){double w=0;for(int j=0;j<3;++j){double A=a.l[3*i+j],Q=q.l[3*i+j],g=m==0?A:m==1?Q:m==2?(sp>.5?Q:A):A+(Q-A)*sm;w=std::max(w,255*std::fabs(enc(g)-enc(e.l[3*i+j])));}sq[m][b]+=w*w;mx[m][b]=std::max(mx[m][b],w);}}}
    for(int b=0;b<17;++b)if(cnt[b]>50){printf("%.2f-%.2f ",b/8.,(b+1)/8.);for(int m=0;m<4;++m)printf("%5.2f /%5.1f    ",std::sqrt(sq[m][b]/cnt[b]),mx[m][b]);printf("\n");} }
  if(what=="border"){ // a straight edge at a slant, of `v` px a step across itself: by area at 8 moments, by points 2 mixings; the largest and mean difference of the two, and how each strays from the truth
    printf("an edge by area at 8 moments and by points in 2 mixings: rms / largest from the truth, and between the two\n");
    for(double sl:{.03,.37,1.}){for(double sp:{0.,.25,.5,1.,1.5,2.,3.}){Scene s{"e",{{[=](double t){double x=250+8*sp*t*std::sqrt(1+sl*sl);return Path{Poly{{0,-10},{x,-10},{x+sl*(H+20),H+10.},{0,H+10.}}};},{.153f,.188f,.31f}}},{.953f,.902f,.812f}};Pic e=exact(s,1024),a,q;
      for(int k=0;k<STEPS;++k){put(a,s,covers(s,pose(s,(k+.5)/STEPS)),1./STEPS);for(auto&y:slices(s,pose(s,double(k)/STEPS),pose(s,double(k+1)/STEPS),2))for(int p=0;p<W*H;++p)for(int i=0;i<3;++i)q.l[3*p+i]+=shown(y[p],s.bg[i],i)/STEPS/2;}
      Err x=error(a,e,s),y=error(q,e,s);double sq=0,mx=0;int n=0;for(int yy=20;yy<H-20;++yy)for(int xx=100;xx<W-4;++xx){int i=yy*W+xx;double t=enc(e.l[3*i]);if(std::fabs(t-.953)<.002||std::fabs(t-.153)<.002)continue;double w=0;for(int j=0;j<3;++j)w=std::max(w,255*std::fabs(enc(a.l[3*i+j])-enc(q.l[3*i+j])));sq+=w*w;++n;mx=std::max(mx,w);}
      // in the pixels of the edge alone
      auto edge=[&](const Pic&g){double sq=0,mx=0;int n=0;for(int yy=20;yy<H-20;++yy)for(int xx=100;xx<W-4;++xx){int i=yy*W+xx;double t=enc(e.l[3*i]);if(std::fabs(t-.953)<.002||std::fabs(t-.153)<.002)continue;double w=0;for(int j=0;j<3;++j)w=std::max(w,255*std::fabs(enc(g.l[3*i+j])-enc(e.l[3*i+j])));sq+=w*w;++n;mx=std::max(mx,w);}return std::pair{std::sqrt(sq/std::max(1,n)),mx};};
      auto A=edge(a),B=edge(q);printf("slant %.2f, %.2f px a step: area %5.2f /%5.1f   points %5.2f /%5.1f   between %5.2f /%5.1f\n",sl,sp,A.first,A.second,B.first,B.second,std::sqrt(sq/std::max(1,n)),mx);fflush(stdout);}} }
}
