// The fourth trial: what a step hands on over a background known later, as two colours and a share or as three sums: the step's mean light
// over a background of 0, .2 and 1 (encoded), from which its light over any other follows. A pixel is 2x2 of the trial's, as the four places of
// its 3D samples, so a border of the background may go through it.
#define THIRD
#include "trial_b.cpp"
#undef main
constexpr int PW=W/2,PH=H/2,M=16;
struct Moment{double c[3],a,at[4];};
int main(){
  Scene cross{"two limbs that cross",{{[](double t){V h{300,90};return Path{leg(h,PI/2+.6-1.2*t,PI/2+.6-1.3*t,100,14,12,10)};},{.153f,.188f,.31f}},{[](double t){V h{345,90};return Path{leg(h,PI/2-.6+1.2*t,PI/2-.6+1.3*t,100,14,12,10)};},{.847f,.341f,.235f}}},{0,0,0}};
  auto all=scenes();auto find=[&](const char*n)->Scene{for(auto&s:all)if(s.name==n)return s;abort();};
  struct Ground{const char*name;float l[3],r[3];};  // left and right of a border inside each pixel
  const Ground gs[]={{"bright",{.95f,.95f,.93f},{.95f,.95f,.93f}},{"dark",{.03f,.03f,.05f},{.03f,.03f,.05f}},{"green",{.3f,.55f,.25f},{.3f,.55f,.25f}},{"dim",{.08f,.1f,.14f},{.08f,.1f,.14f}},{"dark | bright",{.03f,.03f,.05f},{.95f,.9f,.8f}},{"dark | above white",{.03f,.03f,.05f},{1.6f,1.5f,1.3f}}};
  printf("rms / largest / %% over 4 codes, in the pixels the drawing reaches\n%-22s%-20s%-22s%-22s%-22s%-22s\n","","behind","one pair","two and a share","three sums","all 16");
  for(Scene s:{find("limb"),cross,find("figure"),find("thin line turning")}){vector<vector<Moment>>m(STEPS*M,vector<Moment>(PW*PH));vector<Layer>ls;
    for(int k=0;k<STEPS;++k){auto a=pose(s,double(k)/STEPS),b=pose(s,double(k+1)/STEPS);for(int j=0;j<M;++j){vector<Path>p;for(size_t d=0;d<a.size();++d)p.push_back(mix(a[d],b[d],(j+.5)/M));ls.push_back(lay(s,covers(s,p)));
        for(int y=0;y<PH;++y)for(int x=0;x<PW;++x){Moment&o=m[k*M+j][y*PW+x];o={};for(int z=0;z<4;++z){const O4&q=ls.back()[(2*y+z/2)*W+2*x+z%2];for(int i=0;i<3;++i)o.c[i]+=q.c[i]/4;o.a+=q.c[3]/4;o.at[z]=q.c[3];}}}}
    for(const Ground&g:gs){double sq[4]={},mx[4]={};int over[4]={},n=0;
      for(int p=0;p<PW*PH;++p){bool in=false;for(auto&l:m)in|=l[p].a>.002;if(!in)continue;++n;double got[4][3]={},want[3]={};
        auto one=[&](const double*c,double a,const double*at,int i){double r=0;for(int z=0;z<4;++z){double s=a>1e-6?at[z]/a:0,b=z%2?g.r[i]:g.l[i];r+=dec(std::max(0.,c[i]*s+(1-at[z])*b))/4;}return r;};
        for(int k=0;k<STEPS;++k){
          for(int j=0;j<M;++j){const Moment&q=m[k*M+j][p];const Layer&l=ls[k*M+j];for(int i=0;i<3;++i){got[3][i]+=one(q.c,q.a,q.at,i)/M/STEPS;for(int z=0;z<4;++z){const O4&f=l[(2*(p/PW)+z/2)*W+2*(p%PW)+z%2];want[i]+=dec(f.c[i]+(1-f.c[3])*(z%2?g.r[i]:g.l[i]))/4/M/STEPS;}}}
          for(int kind=0;kind<2;++kind){vector<int>seed{0};if(kind){int best=0;double far=1e-5;for(int j=0;j<M;++j){const Moment&u=m[k*M+j][p],&v=m[k*M][p];double d=(u.a-v.a)*(u.a-v.a);for(int i=0;i<3;++i)d+=(u.c[i]-v.c[i])*(u.c[i]-v.c[i]);if(d>far)far=d,best=j;}if(best)seed.push_back(best);}
            vector<Moment>o(seed.size(),Moment{});vector<double>w(seed.size());for(int j=0;j<M;++j){const Moment&u=m[k*M+j][p];size_t at=0;double near=1e9;for(size_t q=0;q<seed.size();++q){const Moment&v=m[k*M+seed[q]][p];double d=(u.a-v.a)*(u.a-v.a);for(int i=0;i<3;++i)d+=(u.c[i]-v.c[i])*(u.c[i]-v.c[i]);if(d<near)near=d,at=q;}for(int i=0;i<3;++i)o[at].c[i]+=u.c[i];o[at].a+=u.a;for(int z=0;z<4;++z)o[at].at[z]+=u.at[z];++w[at];}
            for(size_t q=0;q<o.size();++q){for(double&v:o[q].c)v/=w[q];o[q].a/=w[q];for(double&v:o[q].at)v/=w[q];w[q]/=M;}if(w.size()==2)w[0]=std::clamp(std::round(8*w[0]),1.,7.)/8,w[1]=1-w[0];
            for(size_t q=0;q<o.size();++q)for(int i=0;i<3;++i)got[kind][i]+=w[q]*one(o[q].c,o[q].a,o[q].at,i)/STEPS;}
          double at[4]={},a=0;for(int j=0;j<M;++j)for(int z=0;z<4;++z){double u=1-dec(1-m[k*M+j][p].at[z]);at[z]+=u/M,a+=u/M/4;}
          for(int i=0;i<3;++i){double v[3]={};const double node[3]={0,.2,1};for(int j=0;j<M;++j){const Moment&u=m[k*M+j][p];for(int q=0;q<3;++q)for(int z=0;z<4;++z)v[q]+=dec(std::max(0.,(u.a>1e-6?u.c[i]*u.at[z]/u.a:0)+(1-u.at[z])*node[q]))/M/4;}
            // a + b x + c dec(x) through the three
            const double d2=dec(.2),det=.2-d2,B=((v[1]-v[0])-d2*(v[2]-v[0]))/det,C=v[2]-v[0]-B;double sum=0;for(int z=0;z<4;++z){double b=z%2?g.r[i]:g.l[i],bare=dec(b),f=v[0]+B*b+C*bare;sum+=(a>1e-6?bare+at[z]/a*(f-bare):bare)/4;}got[2][i]+=std::max(0.,sum)/STEPS;}}
        for(int q=0;q<4;++q){double w=0;for(int i=0;i<3;++i)w=std::max(w,255*std::fabs(enc(got[q][i])-enc(want[i])));sq[q]+=w*w;mx[q]=std::max(mx[q],w);over[q]+=w>4;}}
      printf("%-22s%-20s",&g==gs?s.name.c_str():"",g.name);for(int q=0;q<4;++q)printf("%5.2f /%5.1f /%5.1f   ",std::sqrt(sq[q]/n),mx[q],100.*over[q]/n);printf("\n");fflush(stdout);}}
}
