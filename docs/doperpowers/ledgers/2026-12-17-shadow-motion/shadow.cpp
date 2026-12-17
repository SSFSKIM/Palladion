// SHUTTER1. No history: a site, time, arm and replicate fix the result.
#include "../2026-12-17-light-flux/integral.h"
namespace motion {
constexpr int frames=96,sites=10,reps=32,arms=6,poses=8;
constexpr double pitch=2*R/8,duty=.023/.148;
double width(int i){return i==2?.82:duty;}
struct Exposure {double phase,travel;};
Exposure at(int f){
    double speed=f<16?0:f<64?.006:.125;
    return {.137+.006*clamp(f-15.5,0.,48.)+.125*max(0.,f-63.5),.5*speed};
}
double when(Exposure e,int t,int n=poses){return e.phase+e.travel*((t+.5)/n-.5);}
Site site(int i){
    return {{-.41+i%5*.205,i<5?-.20:.28,0},{0,0,1},{.10,.16,.27},i<5?.16:.065};
}
V code(V s){return Film{s,1}.code();}
V bytes(V v){return each(v,[](double a){return floor(a+.5);});}
double peak(V v){return max({abs(v.x),abs(v.y),abs(v.z)});}
double coord(double x,const Site& s){return (x+R+s.p.x)/pitch;}
bool occluded(V l,const Site& s,double phase){
    double a=coord(l.x,s)-phase;
    int i=int(floor(a));assert(i>=-16&&i<=16);
    return a-i<width(i);
}
// At z=H/2, x_hit = (x + p.x)/2. Separate triangle-ray test.
Mesh meshAt(double phase){
    Mesh m;
    for(int i=-16;i<=16;i++)m.quad({(-R+(i+phase)*pitch)*.5,-2,H*.5},
                                     {width(i)*pitch*.5,0,0},{0,4,0});
    m.finish();return m;
}
// Exact exposure fraction at a fixed point of the light, no point-time
// integration. Travel < one open interval, but sum all possible crossings.
double open(double x,const Site& s,Exposure e){
    V l{x,0,H};
    if(!e.travel)return !occluded(l,s,e.phase);
    double q=coord(x,s),lo=e.phase-e.travel*.5,hi=e.phase+e.travel*.5;
    double hidden=0;
    for(int i=int(floor(q-hi));i<=int(floor(q-lo));i++)
        hidden+=max(0.,min(hi,q-i)-max(lo,q-i-width(i)));
    return clamp(1-hidden/e.travel,0.,1.);
}
// Split at projected slat edges at both shutter endpoints. The open
// fraction is affine inside each interval. Composite eight-point Gauss
// for the product with the earlier pilot's actual GGX radiance density.
V integrate(const Site& s,Exposure e,double scale,long& count){
    vector<double> cut{-R,R};
    for(int i=-16;i<=16;i++)for(double sign:{-.5,.5})for(double edge:{0.,width(i)}){
        double a=pitch*(i+edge+e.phase+sign*e.travel)-R-s.p.x;
        if(-R<a&&a<R)cut.push_back(a);
    }
    sort(cut.begin(),cut.end());
    constexpr double x[]={.1834346424956498,.525532409916329,.7966664774136267,.9602898564975363};
    constexpr double w[]={.362683783378362,.3137066458778873,.2223810344533745,.1012285362903763};
    auto gauss=[&](double a,double b,auto fn){
        int n=max(1,int(ceil((b-a)/(scale*s.alpha*H))));
        double h=(b-a)/(2*n);
        for(int k=0;k<n;k++)for(int j=0;j<4;j++)for(int sign:{-1,1})
            fn(a+h*(2*k+1+sign*x[j]),h*w[j]);
    };
    V rgb{};
    for(size_t i=1;i<cut.size();i++)if(cut[i]>cut[i-1])
        gauss(cut[i-1],cut[i],[&](double a,double wx){
            double visible=open(a,s,e);
            if(visible>0)gauss(-R,R,[&](double b,double wy){
                rgb=rgb+s.density(V{a,b,H}-s.p)*(visible*wx*wy);++count;
            });
        });
    return rgb;
}
struct CostSim {long rays=0,lit=0;};
V estimate(const Site& s,Exposure e,int f,int id,int r,int arm,CostSim& m){
    // Permuting all replicates each frame holds the entire marginal
    // error distribution fixed. No selection of a low-error scramble.
    int scheme=arm/2;
    int step=scheme==0?4:13;
    if(arm%2)r=(r+step*f)%reps;
    uint32_t seed=uint32_t((id*reps+r)*128+301);
    double fixed=(r+rand01(773+id))/reps;
    V result{};
    for(int t=0;t<poses;t++)for(int c=0;c<8;c++){
        int rank=8*((t+2*c)%8)+c;
        double phase=scheme==0?fixed:scheme==1?rand01(seed+8*t+c):scramble(rank,64,mix(seed+64));
        double v=scramble(t,8,mix(seed+72+c));
        V l{-R+pitch*(c+phase),R*(2*v-1),H};
        ++m.rays;
        if(occluded(l,s,when(e,t)))continue;
        result=result+s.density(l-s.p);++m.lit;
    }
    return result*(sq(2*R)/64);
}
struct Stats {
    long n=0,pairs=0,packedBad=0,improve=0,trade=0;
    double linear=0,still=0,dm=0,pack=0,change=0,largest=0,stepPeak=0;
    array<V,sites*reps> mean{};
    void add(V lin,V e,V b,V d,V db,V refStep,int k,bool pair,V other,V otherStep){
        linear+=dot(lin,lin);still+=dot(e,e);pack+=dot(b,b);
        largest=max(largest,peak(e));mean[k]=mean[k]+e;
        ++n;packedBad+=peak(b)>1;
        if(!pair)return;
        ++pairs;dm+=dot(d,d);change+=dot(db,db);stepPeak=max(stepPeak,peak(d));
        if(dot(e,e)<dot(other,other)){++improve;trade+=dot(d,d)>dot(otherStep,otherStep);}
        assert(isfinite(dot(refStep,refStep)));
    }
    void print(const char* name)const{
        double bias=0;
        for(auto v:mean)bias+=dot(v,v);
        cout<<name<<" linear "<<sqrt(linear/(3*n))<<" code "<<sqrt(still/(3*n))
            <<" delta "<<sqrt(dm/(3*pairs))<<" bias "<<sqrt(bias*sites*reps/(3.*n*n))
            <<" peak "<<largest<<" deltaPeak "<<stepPeak<<" byte "<<sqrt(pack/(3*n))
            <<" byteDelta "<<sqrt(change/(3*pairs))<<" gt1 "<<packedBad
            <<" better "<<improve<<" butWorseDelta "<<trade<<endl;
    }
};
struct History {V err[arms]{},packed[arms]{};};
void run(){
    const char* names[]={"grid","gridLock","jitter","jitterCycle","phase","phaseCycle"};
    array<CostSim,arms> cost{};
    array<History,sites*reps> last{};
    array<V,sites> prev{};
    long fine=0,coarse=0,cross=0,probes=0;
    double delta=0,bvh=0,time=0;
    for(auto [start,end]:array<pair<int,int>,3>{{{0,16},{16,64},{64,96}}}){
        array<Stats,arms> stats{};
        double signal=0;
        for(int f=start;f<end;f++){
            auto e=at(f);
            for(int i=0;i<sites;i++){
                Site s=site(i);
                V target=integrate(s,e,.7,fine),truth=code(target);
                delta=max(delta,peak(truth-code(integrate(s,e,1.4,coarse))));
                if(i%5==2&&(f==0||f==31||f==69||f==91)){
                    V avg{};
                    for(int t=0;t<8;t++){
                        auto ph=when(e,t);
                        auto m=meshAt(ph);
                        V instant=integrate(s,{ph,0},.7,cross);avg=avg+instant/8;
                        if(t==3)bvh=max(bvh,peak(code(instant)-code(reference(m,s,4096))));
                        Cost cost;
                        for(unsigned j=0;j<512;j++){
                            V l{R*(2*rand01(2*j)-1),R*(2*rand01(2*j+1)-1),H};
                            assert(m.blocked(s.p,l-s.p,cost)==occluded(l,s,ph));++probes;
                        }
                    }
                    time=max(time,peak(truth-code(avg)));
                }
                auto refStep=truth-prev[i];if(f>start)signal+=dot(refStep,refStep);
                prev[i]=truth;
                array<double,arms> marg{};
                for(int r=0;r<reps;r++){
                    int k=i*reps+r;
                    auto& p=last[k];
                    V err[arms],b[arms],d[arms],db[arms],lin[arms];
                    for(int a=0;a<arms;a++){
                        auto y=estimate(s,e,f,i,r,a,cost[a]);
                        V z=code(y);
                        err[a]=z-truth;b[a]=bytes(z)-bytes(truth);
                        d[a]=err[a]-p.err[a];db[a]=b[a]-p.packed[a];lin[a]=y-target;
                        p.err[a]=err[a];p.packed[a]=b[a];
                        marg[a]+=dot(err[a],err[a]);
                    }
                    for(int a=0;a<arms;a++)stats[a].add(lin[a],err[a],b[a],d[a],db[a],refStep,k,f>start,err[2],d[2]);
                }
                for(int j=0;j<arms;j+=2)assert(abs(marg[j]-marg[j+1])<=1e-12*(1+marg[j]));
            }
        }
        cout<<"frames "<<start<<":"<<end<<" observations "<<stats[0].n<<" transitions "<<stats[0].pairs
            <<" trueDelta "<<sqrt(signal/(3*(end-start-1)*sites))<<endl;
        for(int i=0;i<arms;i++)stats[i].print(names[i]);
    }
    cout<<"reference fine "<<fine<<" coarse "<<coarse<<" codePeak "<<delta<<" slicePeak "<<bvh
        <<" midpoint8Peak "<<time<<" classifications "<<probes<<endl;
    for(int i=0;i<arms;i++){
        assert(cost[i].rays==long(frames)*sites*reps*64);
        cout<<names[i]<<" queries "<<cost[i].rays<<" positive "<<cost[i].lit<<endl;
    }
    assert(delta<.001&&bvh<.005);
}
} // namespace motion
int main(int argc,char** argv){
    if(argc!=2||string(argv[1])!="shadow")return 2;
    cout<<setprecision(9);
    motion::run();
}
