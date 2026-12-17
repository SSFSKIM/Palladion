// CARD1. No screen overlay, so exactly one class. Geometry is supplied;
// only the radiometric interpretation and the information retained vary.
#include "../2026-12-17-shot-ggx/film.h"
#include <bit>
#include "half.inc"

const View agx;
constexpr V ink{.03125,.0625,.125};
// Same pre-exposure for all lit surfaces, not for display paint.
V scene(V base,double rough,V n){return shade({base,{},1,rough},n,sun).total()/16;}
const V paper=scene(ink,1,sun);
V code(V v){
    return each(v,[](double x){
        x=clamp(x,0.,1.);
        return 255*(x<=.0031308?12.92*x:1.055*pow(x,1/2.4)-.055);
    });
}
V byteRGB(V v){return each(v,[](double x){return round(x);});}
V halfRGB(V v){
    return each(v,[](double x){
        auto h=half_bits(float(x));
        int e=(h>>10)&31;
        assert(h<0x7c00);
        return e?ldexp(double(1024+(h&1023)),e-25):ldexp(double(h),-24);
    });
}
struct Ray {double a;V l;};
using Exposure=array<array<Ray,4>,8>;
struct Triple {
    V o{},s{};
    double w=0;
    void add(Triple x,double k){o=o+x.o*k;s=s+x.s*k;w+=x.w*k;}
    V view()const{return o+(w?agx(s/w)*w:V{});}
};
double diff(Triple a,Triple b){return max({peak(a.o-b.o),peak(a.s-b.s),abs(a.w-b.w)});}
struct Data {
    Triple whole,step[8],lane[4],lit,packed,litPacked;
    V sample{},raw{},mapped{},weighted{},sourceMean{},perLane{},perStep{};
    explicit Data(const Exposure& v){
        for(int k=0;k<8;k++)for(int j=0;j<4;j++){
            auto [a,l]=v[k][j];
            double w=1-a;
            Triple d{ink*a,l*w,w};
            step[k].add(d,.25);lane[j].add(d,.125);whole.add(d,1./32);
            // Lit paper always lies over opaque scene: all weight is scene.
            lit.add({{},paper*a+l*w,1},1./32);
            // Quantize premultiplied card and opaque hit before the stack,
            // then round the lane result; a and w are exactly dyadic here.
            packed.add({halfRGB(ink*a),halfRGB(halfRGB(l)*w),w},1./32);
            litPacked.add({{},halfRGB(halfRGB(paper*a)+halfRGB(l)*w),1},1./32);
            sample=sample+(ink*a+agx(l)*w)/32;
            raw=raw+l/32;mapped=mapped+agx(l)/32;
            weighted=weighted+l*(w/32);sourceMean=sourceMean+paper*(a/32);
        }
        for(auto p:step)perStep=perStep+p.view()/8;
        for(auto p:lane)perLane=perLane+p.view()/4;
        assert(peak(physical()-lit.view())<1e-10);
        assert(peak(sourceMean-paper*(1-whole.w))<1e-10);
        assert(peak(whole.s-weighted)<1e-10);
    }
    V physical()const{return agx(sourceMean+weighted);}
    V independent()const{return whole.o+agx(raw)*whole.w;}
    V missingBlack()const{return whole.o+agx(whole.s)*whole.w;}
    V separateDisplay()const{return whole.o+mapped*whole.w;}
    V calibrated()const{return agx(paper)*(1-whole.w)+agx(whole.s/whole.w)*whole.w;}
};
void rgb(V v){cout<<v.x<<","<<v.y<<","<<v.z;}
void ambiguity(){
    // Front two strips are in front of the card. Exchange the rough
    // light distribution, not the order, coverage, or source histogram.
    Exposure x{},y{};
    for(int k=0;k<8;k++)for(int j=0;j<4;j++){
        double a=j<2?0:.75;
        const double values[]={0,8,4,4};
        auto grey=[](double l){return V{l,l,l};};
        x[k][j]={a,grey(values[j])};y[k][j]={a,grey(values[j^2])};
    }
    Data a(x),b(y);
    for(int k=0;k<8;k++)assert(!diff(a.step[k],b.step[k]));
    assert(!diff(a.packed,b.packed)&&!diff(a.whole,b.whole)&&!peak(a.raw-b.raw));
    assert(peak(a.mapped-b.mapped)<1e-14&&peak(a.physical()-b.physical())<1e-12);
    assert(peak(a.perLane-a.sample)<1e-14&&peak(b.perLane-b.sample)<1e-14);
    double gap=peak(code(a.sample)-code(b.sample));
    cout<<"sameTriple w "<<a.whole.w<<" o ";rgb(a.whole.o);
    cout<<" s ";rgb(a.whole.s);cout<<" pooled ";rgb(code(a.whole.view()));
    cout<<" sampleA ";rgb(code(a.sample));cout<<" sampleB ";rgb(code(b.sample));
    cout<<" physical ";rgb(code(a.physical()));
    cout<<" halfGap "<<.5*gap<<endl;
    assert(gap>1);
}
// One moving stroke boundary in a world plane. Its exact pixel area
// coverage is supplied; constant in y, the card is behind strips 0,1.
Exposure track(double q,bool uniform=false){
    Exposure v{};
    V u=normalize(cross(sun,V{0,0,1}));
    for(int k=0;k<8;k++)for(int j=0;j<4;j++){
        double a=j<2?0:.75*clamp(q-k*.25,0.,1.);
        double theta=j<2?.12:.010*(k-(j==2?1.25:4.5));
        V n=sun*cos(theta)+u*sin(theta);
        V l=scene({.02,.02,.02},.08,n);
        v[k][j]={a,uniform?paper:l};
    }
    return v;
}
struct Delta {
    double high=0,sum=0,edit=0;
    int n=0,bad=0;
    void record(V x,V target,V baseError){
        V p=code(x),r=code(target),e=p-r;
        ++n;sum+=dot2(e);bad+=peak(byteRGB(p)-byteRGB(r))>1;
        high=max(high,peak(e));edit=max(edit,peak(e-baseError));
    }
    void print(const char* name)const{
        cout<<name<<" n "<<n<<" rms "<<sqrt(sum/(3*n))<<" peak "<<high<<" gt1 "<<bad<<" editPeak "<<edit<<endl;
    }
};
int main(int argc,char** argv){
    if(argc!=2||string(argv[1])!="card")return 2;
    cout<<setprecision(9)<<"ink ";rgb(ink);cout<<" lit ";rgb(paper);cout<<" litDisplay ";rgb(agx(paper));cout<<endl;
    ambiguity();
    Data base(track(0));
    V noCard=code(base.whole.view())-code(base.sample);
    cout<<"noCard pooled ";rgb(code(base.whole.view()));cout<<" sample ";rgb(code(base.sample));cout<<endl;
    Delta pool,lane,step,independent,black,displayOnly,physical,cal,packD,packP;
    double check=0,largest=0;
    for(int i=0;i<=12;i++){
        double q=i*.25;
        Data d(track(q)),c(track(q,true));
        auto& t=d.whole;
        assert(peak(c.sample-c.whole.view())<1e-10&&peak(c.physical()-c.calibrated())<1e-10);
        check=max(check,peak(c.sample-c.whole.view()));
        V error=code(t.view())-code(d.sample);
        cout<<"q "<<q<<" W "<<t.w<<" coveredLight ";rgb(d.raw-t.s);
        cout<<" pool ";rgb(code(t.view()));cout<<" sample ";rgb(code(d.sample));
        cout<<" scene ";rgb(code(d.physical()));
        cout<<" poolGap "<<peak(error)<<" editGap "<<peak(error-noCard)
            <<" ignoreCov "<<peak(code(d.independent())-code(t.view()))
            <<" fillBlack "<<peak(code(d.missingBlack())-code(t.view()))
            <<" hideInk "<<peak(code(d.physical())-code(agx(t.s)))<<endl;
        if(!i)continue;
        pool.record(t.view(),d.sample,noCard);
        lane.record(d.perLane,d.sample,code(base.perLane)-code(base.sample));
        step.record(d.perStep,d.sample,code(base.perStep)-code(base.sample));
        displayOnly.record(d.separateDisplay(),d.sample,{});
        independent.record(d.independent(),t.view(),{});
        black.record(d.missingBlack(),t.view(),{});
        physical.record(t.view(),d.physical(),{});
        cal.record(d.calibrated(),d.physical(),{});
        packD.record(d.packed.view(),t.view(),{});
        packP.record(d.litPacked.view(),d.physical(),{});
        largest=max(largest,peak(code(d.physical())-code(agx(t.s))));
    }
    cout<<"flatControl "<<check<<" physicalBlackPeak "<<largest<<endl;
    pool.print("poolVsDisplay");lane.print("laneVsDisplay");step.print("stepVsDisplay");
    displayOnly.print("uncorrelatedVsDisplay");
    independent.print("uncorrelatedVsPool");black.print("zeroFillVsPool");
    physical.print("poolVsPaper");cal.print("calibratedVsPaper");
    packD.print("displayHalf");packP.print("paperHalf");
}
