// GLINT-SEAM1. One fully visible opaque face, no coverage change.
#include "../2026-12-17-shot-ggx/film.h"
#include <bit>
#include "half.inc"

constexpr double alpha=.5625;
constexpr double sweep=2*kPi*1.5*(.5/60.);
const V tangent=normalize(cross(sun,{0,0,1}));
double unpack(uint16_t x){
    int e=(x>>10)&31;
    assert(x<0x7c00);
    return e?ldexp(double(1024+(x&1023)),e-25):ldexp(double(x),-24);
}
V packed(V v){return each(v,[](double x){return unpack(half_bits(float(x)));});}
double encode(double x){return x<=.0031308?12.92*x:1.055*pow(x,1/2.4)-.055;}
double decode(double x){return x<=.04045?x/12.92:pow((x+.055)/1.055,2.4);}
uint16_t red(double t){
    // Tie at t=.5 rounds to even: the lower value.
    return half_bits(float(0x1p-5+0x1p-16+(.5-t)*0x1p-16));
}
struct Spin{
    double rough,base,crossing;
    V light(double t)const{
        double a=(t-crossing)*sweep;
        V n=sun*cos(a)+tangent*sin(a);
        assert(dot(n,sun)>.996);
        return shade({{base,base,base},{},1,rough},n,sun).total();
    }
};
struct Result{
    double joined,split;
    double gap()const{return joined-split;}
    int quant()const{return int(round(joined)-round(split));}
};
Result resolve(V a,V b){
    // All four lanes identical and opaque. Green overlay contribution
    // is zero, transmittance 7/16, both records. Only run topology changes.
    static const View agx;
    auto layer=[](V s){return decode((1-alpha)*encode(agx(s).y));};
    return {255*encode(layer((a+b)*.5)),255*encode(.5*(layer(a)+layer(b)))};
}
Result left(const Spin& s,bool pack){
    V part[2]{};
    int splits=0;
    uint16_t prev=0;
    for(int i=0;i<8;i++){
        double t=i/8.;
        uint16_t r=red(t);
        assert(r==(i<4?0x2801:0x2800));
        splits+=(i>0&&r!=prev);prev=r;
        auto y=s.light(t);
        part[splits]=part[splits]+(pack?packed(y):y)*.25;
    }
    assert(splits==1);
    return resolve(part[0],part[1]);
}
Result exposureIntegral(const Spin& s,int n){
    // Independently integrate each half before the nonlinear transform.
    auto half=[&](int k){
        V sum{};
        for(int i=0;i<=n;i++){
            double w=(i==0||i==n)?1:(i%2?4:2);
            sum=sum+s.light(.5*(k+double(i)/n))*w;
        }
        return sum/(3*n);
    };
    V a=half(0),b=half(1);
    if(s.crossing==.5)assert(peak(a-b)<1e-9);
    return resolve(a,b);
}
void row(const char* label,Result q){
    cout<<" "<<label<<" "<<q.joined<<"/"<<q.split<<" gap "<<q.gap()<<" rounded "<<q.quant();
}
void run(double r,double base){
    cout<<"material "<<r<<" base "<<base<<endl;
    double high=-1,phase=0,low=1e9,delta=0,rate=0,pack=0,offset=0,peakU=0;
    int n=0,m=0;
    for(int i=0;i<=64;i++){
        Spin s{r,base,i/64.};
        auto u=left(s,true),d=left(s,false),a=exposureIntegral(s,1024),b=exposureIntegral(s,8192);
        delta=max({delta,abs(a.joined-b.joined),abs(a.split-b.split)});
        rate=max(rate,abs(d.gap()-b.gap()));
        pack=max(pack,abs(u.gap()-d.gap()));
        if(abs(b.gap())>high){high=abs(b.gap());phase=s.crossing;}
        low=min(low,b.gap());n+=abs(b.quant())>=8;m+=abs(u.quant())>=8;
        if(abs(u.gap())>peakU){peakU=abs(u.gap());offset=s.crossing;}
        if(i==8||i==12||i==28||i==32||i==56){
            cout<<"phase "<<s.crossing<<" redL "<<s.light(0).x<<"/"<<s.light(.5).x<<"/"<<s.light(1).x;
            row("U8",u);row("continuous",b);cout<<endl;
        }
        if(i==28)assert(abs(u.gap())<1e-8); // symmetry of the eight left times
        if(i==32)assert(abs(b.gap())<1e-8);
    }
    cout<<"maxGap "<<high<<" phase "<<phase<<" minSigned "<<low<<" rounded8 "<<n
        <<" U8max "<<peakU<<" phase "<<offset<<" U8rounded8 "<<m
        <<" refine "<<delta<<" leftGapError "<<rate<<" packGapError "<<pack<<endl;
    assert(delta<1e-6);
}
int main(int argc,char** argv){
    if(argc!=2||string(argv[1])!="seam")return 2;
    cout<<setprecision(10)<<"sweep "<<sweep<<" alpha "<<alpha
        <<" encodedRedDelta "<<255*(unpack(red(0))-unpack(red(1)))<<endl;
    for(double t:{0.,.125,.5,.875,1.}){
        auto y=Spin{.06,.02,.125}.light(t);
        assert(!resolve(y,y).gap());
    }
    auto step=resolve({},{12,12,12});
    row("step",step);cout<<endl;
    assert(step.gap()>10);
    run(.35,.02);
    run(.06,.02);
    run(.06,.18);
}
