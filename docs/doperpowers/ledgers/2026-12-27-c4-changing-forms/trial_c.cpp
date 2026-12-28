// The third trial: more moments in the tiles that need them. What passes the cap, tiles of different counts side by side and one
// after another, and what a step hands on where the background is known later.
#define THIRD
#include "trial_b.cpp"
#undef main
constexpr int TW=W/T,TH=(H+T-1)/T;
struct Way{double px;int cap;bool smear;};  // no border more than px apart; at most cap moments a step; past the cap a cover averaged along the way
Buf smeared(const Path&a,const Path&b,double t0,double t1,bool even,int K=8){Buf w(W*H,0);for(int i=0;i<K;++i)wind(w,mix(a,b,t0+(t1-t0)*(i+.5)/K),1.f/K);for(auto&v:w)v=cov(v,even);return w;}
// the frame [f, f+1) of a scene; `n`: the moments of each tile, the most of its steps
Pic drawn(const Scene&s,double f,Way way,vector<int>*most=nullptr){Pic o;vector<double>far,x,y;if(most)most->assign(TW*TH,1);
  for(int k=0;k<STEPS;++k){auto a=pose(s,f+double(k)/STEPS),b=pose(s,f+double(k+1)/STEPS);survey(a,b,far,x,y);vector<int>n(far.size(),1),at(far.size(),0);int top=1;
    for(size_t t=0;t<n.size();++t){while(n[t]<way.cap&&far[t]>way.px*n[t])n[t]*=2;top=std::max(top,n[t]);at[t]=2*n[t]+(way.smear&&far[t]>way.px*n[t]);if(most)(*most)[t]=std::max((*most)[t],n[t]);}
    for(int q=1;q<=top;q*=2)for(int past=0;past<2;++past){if(std::find(at.begin(),at.end(),2*q+past)==at.end())continue;
      for(int j=0;j<q;++j){vector<Buf>cs;if(past)for(size_t d=0;d<a.size();++d)cs.push_back(smeared(a[d],b[d],double(j)/q,double(j+1)/q,s.d[d].even));
        else{vector<Path>p;for(size_t d=0;d<a.size();++d)p.push_back(mix(a[d],b[d],(j+.5)/q));cs=covers(s,p);}
        put(o,s,cs,1./STEPS/q,&at,2*q+past);}}}
  return o;}
Pic truth(const Scene&s,double f,int N){Pic o;for(int i=0;i<N;++i)put(o,s,covers(s,pose(s,f+(i+.5)/N)),1./N);return o;}
int main(int c,char**v){std::string what=v[1];auto all=scenes();auto find=[&](const char*n)->Scene{for(auto&s:all)if(s.name==n)return s;abort();};
  auto dark=[](Scene s,float up){s.bg[0]=s.bg[1]=.02f;s.bg[2]=.03f;for(auto&d:s.d)for(float&x:d.c)x=1-(1-x)*(1-up);return s;};
  if(what=="cap"){Scene plank{"bar, 60 px a step",{{[](double t){return Path{bar({80+480*t,180},PI/2,240,18)};},{.95f,.95f,.95f}}},{.02f,.02f,.03f}};Scene thin=plank;thin.name="the same, 4 px wide";thin.d[0].at=[](double t){return Path{bar({80+480*t,180},PI/2-.3,240,4)};};
    Scene spoke{"a spoke, to 100 px a step",{{[](double t){return Path{bar({320,180},3.9*t,340,6)};},{.95f,.95f,.95f}}},{.02f,.02f,.03f}};Scene two=dark(find("two that touch"),0);two.name="two that touch, on dark";for(auto&d:two.d){auto g=d.at;d.at=[g](double t){return g(-.6+3*t);};}
    printf("past the cap: moments, and moments whose cover is averaged along the way left. rms / largest / %% over 4\n%-28s %-22s %-22s %-22s %-22s\n","","to 64","to 64, averaged","to 128","to 128, averaged");
    for(Scene s:{plank,thin,spoke,dark(find("figure"),.65f),two}){Pic e=truth(s,0,4096);printf("%-28s",s.name.c_str());for(int cap:{8,16})for(bool m:{false,true}){Err r=error(drawn(s,0,{.5,cap,m}),e,s);printf(" %5.2f /%5.1f /%5.1f  ",r.rms,r.most,r.over);}printf("\n");fflush(stdout);}}
  if(what=="seam"){ // one long edge that turns about its lower end: tiles of every count beside one another, frame after frame faster
    Scene s{"edge",{{[](double t){double g=-.5+.0007*t*t*t*.35+.004*t;V o{320,350},d{std::sin(g),-std::cos(g)},u=side(d)*-1.;return Path{Poly{o-d*30,o+d*600,o+d*600+u*-900,o-d*30+u*-900}};},{.95f,.95f,.95f}}},{.02f,.02f,.03f}};
    Way way{.5,16,false};Pic last,lastE;bool had=false;printf("an edge that turns, faster from frame to frame. rms / largest from the truth in the edge's pixels; across the borders of tiles of different counts, how much the error differs between the two pixels there, and between neighbours inside a tile; and by how much a pixel's error changes to the next frame\nframe  px a step   counts            error          at such borders   inside tiles     from the frame before\n");
    for(int f=0;f<16;++f){vector<int>n;Pic p=drawn(s,f,way,&n),e=truth(s,f,1024);std::vector<double>er(W*H);double sq=0,mx=0;int cnt=0;std::string counts;for(int q=1;q<=16;q*=2)if(std::count(n.begin(),n.end(),q)&&q>1)counts+=std::to_string(8*q)+" ";
      auto edge=[&](int i){double t=enc(e.l[3*i]);return std::fabs(t-.95)>.004&&std::fabs(t-.02)>.004;};
      for(int i=0;i<W*H;++i){er[i]=255*(enc(p.l[3*i])-enc(e.l[3*i]));if(edge(i)){sq+=er[i]*er[i];mx=std::max(mx,std::fabs(er[i]));++cnt;}}
      double sb=0,mb=0,si=0,mi=0;int nb=0,ni=0;for(int y=1;y<H;++y)for(int x=1;x<W;++x)for(int dir=0;dir<2;++dir){int i=y*W+x,j=dir?i-W:i-1;if(!edge(i)||!edge(j))continue;int ti=y/T*TW+x/T,tj=dir?(y-1)/T*TW+x/T:y/T*TW+(x-1)/T;double d=std::fabs(er[i]-er[j]);if(ti==tj)si+=d*d,mi=std::max(mi,d),++ni;else if(n[ti]!=n[tj])sb+=d*d,mb=std::max(mb,d),++nb;}
      auto r=[](double q,int k){return k?std::sqrt(q/k):0.;};double g=.0007*.35*3*(f+.5)*(f+.5)+.004;printf("%4d  %5.2f     %-16s %5.2f /%5.1f    %5.2f /%5.1f    %5.2f /%5.1f    ",f,g*330/8,counts.c_str(),r(sq,cnt),mx,r(sb,nb),mb,r(si,ni),mi);printf("\n");fflush(stdout);}
    // the same speed held while the count changes: an edge that goes `v` px a step, straight, with v from frame to frame a little more
    printf("\nan edge at a slant, its speed up by a twentieth from frame to frame: mean error (signed, codes) and rms in the edge's pixels\n");
    for(int f=0;f<44;f+=1){double u=.2*std::pow(1.05,f*2);if(u>9)break;Scene q{"e",{{[=](double t){double x=200+8*u*t*std::sqrt(1+.37*.37);return Path{Poly{{0,-10},{x,-10},{x+.37*(H+20),H+10.},{0,H+10.}}};},{.95f,.95f,.95f}}},{.02f,.02f,.03f}};vector<int>n;Pic p=drawn(q,0,way,&n),e=truth(q,0,1024);double m=0,sq=0,mx=0;int k=0;for(int i=0;i<W*H;++i){double t=enc(e.l[3*i]);if(std::fabs(t-.95)<.004||std::fabs(t-.02)<.004)continue;double d=255*(enc(p.l[3*i])-t);m+=d;sq+=d*d;mx=std::max(mx,std::fabs(d));++k;}printf("%6.2f px a step, %3d moments: %6.2f  %5.2f /%5.1f\n",u,8**std::max_element(n.begin(),n.end()),m/k,std::sqrt(sq/k),mx);} }
  if(what=="handover"){printf("what a step of 16 moments hands on, over a background known later: rms / largest / %% over 4\n%-24s %-10s %-22s %-22s %-22s %-22s\n","","behind","1 pair","2 and a share of 8ths","3","all 16");
    Scene cross{"two limbs that cross",{{[](double t){V h{300,90};return Path{leg(h,PI/2+.6-1.2*t,PI/2+.6-1.3*t,100,14,12,10)};},{.153f,.188f,.31f}},{[](double t){V h{345,90};return Path{leg(h,PI/2-.6+1.2*t,PI/2-.6+1.3*t,100,14,12,10)};},{.847f,.341f,.235f}}},{0,0,0}};
    const float bgs[3][3]={{.95f,.95f,.93f},{.03f,.03f,.05f},{.3f,.55f,.25f}};const char*bn[3]={"bright","dark","green"};
    for(Scene s:{find("limb"),cross,find("figure"),find("thin line turning")}){vector<Pic>o(12);for(int k=0;k<STEPS;++k){auto a=pose(s,double(k)/STEPS),b=pose(s,double(k+1)/STEPS);vector<Layer>l;for(int j=0;j<16;++j){vector<Path>p;for(size_t d=0;d<a.size();++d)p.push_back(mix(a[d],b[d],(j+.5)/16));l.push_back(lay(s,covers(s,p)));}
        vector<O4>q;vector<double>w;for(int p=0;p<W*H;++p)for(int m=0;m<4;++m){few(l,p,m==3?16:m+1,q,w);if(m==1&&w.size()==2){w[0]=std::clamp(std::round(8*w[0]),1.,7.)/8;w[1]=1-w[0];}for(int b=0;b<3;++b)for(size_t z=0;z<q.size();++z)for(int i=0;i<3;++i)o[4*b+m].l[3*p+i]+=w[z]*shown(q[z],bgs[b][i],i)/STEPS;}}
      for(int b=0;b<3;++b){for(int i=0;i<3;++i)s.bg[i]=bgs[b][i];Pic e=truth(s,0,2048);printf("%-24s %-10s",b?"":s.name.c_str(),bn[b]);for(int m=0;m<4;++m){Err r=error(o[4*b+m],e,s);printf(" %5.2f /%5.1f /%5.1f  ",r.rms,r.most,r.over);}printf("\n");fflush(stdout);}}}
}
