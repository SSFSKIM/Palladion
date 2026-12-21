#pragma once
// Private post-render diagnostic, after parallax-soft.h. Nothing here
// selects a bandwidth or supplies a sample to either measured picture.
#include <bit>

namespace room::refine {
namespace island_detail {

// Disjoint classes of POSITIVE links across distinct stock runs.
// Use the actual decoded fields. Equal paint and area imply a point-only
// cut (even at alpha zero). A change in both kinds is not point-only.
// With gain 64, any linked change touching zero has the other alpha
// strictly below 1/64. Faint extends this to two positive faint ends.
// These are properties of the packed states, not of unobserved coverage.
constexpr unsigned point=1,clear=2,faint=4,other=8,all=15;
constexpr const char* names[]={"pointOnly","clearEdge","bothFaint","other"};
inline unsigned classify(const ink::State& a,const ink::State& b){
    if(a.a==b.a&&!peak(a.o-b.o))return point;
    if(!a.a||!b.a)return clear;
    return max(a.a,b.a)<=1./64?faint:other;
}

struct Exposure {
    const soft::States& states;
    array<soft::Sum,nearby::steps> raw{};
    array<int,nearby::steps> start{};
    array<double,nearby::steps> weight{};
    array<unsigned,nearby::steps> kind{};
    unsigned active=0;
    int n=0;

    Exposure(const soft::States& s,const nearby::Lights& lights):states(s){
        for(int j=0;j<nearby::steps;++j){
            if(!j||!(s[j]==s[j-1])){
                start[n]=j;
                if(j && (weight[n]=soft::link(s[j],s[j-1],64))>0){
                    kind[n]=classify(s[j-1],s[j]);
                    active|=kind[n];
                }
                ++n;
            }
            const auto& x=lights[j];
            raw[n-1].add({x.base,soft::t::weight(x.alpha),1},1);
        }
    }

    // Change only the conductance across existing run boundaries.
    // Never merge states or change the destination paint, duration,
    // taps, conditioned light, or order of poses within any run.
    // As in scan, finish components chronologically, inside each in
    // reverse order. Preserve the unscaled singleton path exactly.
    V fold(unsigned mask,int sever=-1)const{
        V result{};
        array<soft::Sum,nearby::steps> left{};
        for(int a=0,b;a<n;a=b){
            b=a+1;
            while(b<n && (kind[b]&mask) && b!=sever)++b;
            for(int i=a;i<b-1;++i){
                left[i].add(raw[i],1-states[start[i]].a);
                if(i>a)left[i].add(left[i-1],weight[i]);
            }
            soft::Sum right;
            for(int i=b-1;i>=a;--i){
                const auto& s=states[start[i]];
                auto mix=raw[i];
                if(b>a+1){
                    soft::Sum tail;
                    tail.add(raw[i],1-s.a);
                    if(i+1<b)tail.add(right,weight[i+1]);
                    right=tail;
                    mix=tail;
                    if(i>a)mix.add(left[i-1],weight[i]);
                }
                result+=soft::shade(s.o,s.a,mix)*(raw[i].n/nearby::steps);
            }
        }
        return soft::t::codes(result);
    }
};

inline bool changed(V a,V b){
    return peak(motion_detail::rounded(a)-motion_detail::rounded(b))>0;
}

inline void controls(){
    soft::States s{};
    nearby::Lights l{};
    // Same paint+area, only taps change; then a simultaneous paint,
    // alpha and tap change, then two more small area steps. Hard cut
    // to a hidden run. An opaque run may not supply light.
    for(int j=0;j<nearby::steps;++j){
        const double a=j<8?0.:j<12?1./256:j<16?3./256:j<20?5./256:1.;
        s[j]=ink::state({1,.25,.5},1,a,j<4?0:j<8?1:2);
        if(a!=1&&j!=13){
            l[j].alpha=1;
            l[j].base=j<4?V{24,1,4}:V{.125,.25,.375};
        }
    }
    Exposure e(s,l);
    check(e.n==6&&e.active==all&&e.kind[1]==point&&e.kind[2]==clear&&
          e.kind[3]==faint&&e.kind[4]==other&&!e.kind[5],"island classification");
    ink::TimeRuns stock(nearby::steps);
    ink::TimeBill cost;
    for(int j=0;j<nearby::steps;++j)stock.add(s[j],l[j],cost);
    soft::Bill b;
    check(same(e.fold(0),stock.finish(cost).base)&&same(e.fold(all),soft::scan(s,l,64,b)),
          "island endpoint drift");
    check(same(e.fold(all,1),e.fold(all^point))&&peak(e.fold(point)-e.fold(0))>1,
          "point-only cut did not isolate changing light");

    // Independent chronological pair products for every intervention,
    // without run grouping or either directional recurrence.
    for(unsigned mask=0;mask<=all;++mask){
        V sum{};
        for(int i=0;i<nearby::steps;++i){
            soft::Sum mix;
            for(int j=0;j<nearby::steps;++j){
                double w=1-s[j].a;
                for(int h=min(i,j);h<max(i,j);++h){
                    const int to=h+1;
                    if(to%4==0 && !(mask&(1u<<(to/4-1))))w=0;
                    w*=soft::link(s[h],s[h+1],64);
                }
                mix.add({l[j].base,soft::t::weight(l[j].alpha),1},w);
            }
            sum+=soft::shade(s[i].o,s[i].a,mix)/nearby::steps;
        }
        check(peak(soft::t::codes(sum)-e.fold(mask))<1e-8,"island masked pair sum");
    }
    check(changed({2.49,0,0},{2.51,0,0}),"island byte rounding");
    cout<<"islandControls masks=16 endpoints=2 point=1 simultaneous=1 sky=1 opaque=1 rounding=1\n";
}

struct Loss {
    double sse=0;
    int pixels=0;
    void add(const Loss& b){sse+=b.sse; pixels+=b.pixels;}
};
struct Cause {
    int links=0,sites=0,restored=0;
    Loss alone,without;
    double share=0,pixelShare=0;
};
struct Panel {
    array<Cause,4> cause{};
    Loss total,noFaint;
    int linked=0,mixed=0,over=0,worst=-1,channel=0;
    double largest=0,largestByte=0;

    void add(int i,const Exposure& e,V stock,V alternative){
        // Each pixel supplies all potential outcomes; only evaluate
        // distinct interventions. No previous version participates.
        array<Loss,16> loss{};
        for(unsigned m=0;m<=all;++m){
            if((m&e.active)!=m){loss[m]=loss[m&e.active];continue;}
            const V y=e.fold(m);
            if(!m)check(same(y,stock),"islands disconnected != stock");
            if(m==e.active)check(same(y,alternative),"islands connected != gain64");
            loss[m]={dot2(y-stock),int(changed(y,stock))};
        }
        total.add(loss[all]);
        noFaint.add(loss[all^(clear|faint)]);
        const auto diff=alternative-stock;
        const double bytes=peak(motion_detail::rounded(alternative)-motion_detail::rounded(stock));
        largestByte=max(largestByte,bytes);
        over+=bytes>1;
        for(int k=0;k<3;++k)if(abs(diff[k])>largest){
            largest=abs(diff[k]);worst=i;channel=k;
        }
        linked+=e.active!=0;
        mixed+=popcount(e.active)>1;
        for(int j=1;j<e.n;++j)if(e.kind[j])++cause[countr_zero(e.kind[j])].links;
        for(unsigned k=0;k<4;++k){
            auto& c=cause[k];
            const unsigned bit=1u<<k;
            c.sites+=bool(e.active&bit);
            c.alone.add(loss[bit]);
            c.without.add(loss[all^bit]);
            c.restored+=loss[all].pixels && !loss[all^bit].pixels;
            // Average marginal change over the 24 possible orders of
            // enabling the FOUR CLASSES, not the pose order. Interactions
            // are shared; a negative share means cancellation. Include
            // classes with no effect (their marginal is exactly zero).
            if(!(e.active&bit))continue;
            for(unsigned m=0;m<=all;++m)if(!(m&bit)){
                const auto& a=loss[m];
                const auto& b=loss[m|bit];
                const int n=popcount(m);
                const double w=(n==0||n==3)?1./4:1./12;
                c.share+=w*(b.sse-a.sse);
                c.pixelShare+=w*(b.pixels-a.pixels);
            }
        }
    }

    void report(int r,int f)const{
        double s=0,p=0;
        for(const auto& c:cause){s+=c.share;p+=c.pixelShare;}
        check(abs(s-total.sse)<1e-10*max(1.,total.sse)&&abs(p-total.pixels)<1e-9,
              "island shares do not sum to panel departure");
        cout<<"islandPanel r="<<r<<" frame="<<200+f<<" sites="<<sweep::count
            <<" linked="<<linked<<" mixed="<<mixed<<" gain=64 sse="<<total.sse
            <<" changed="<<total.pixels<<" over1="<<over<<" peak="<<largest
            <<" peakByte="<<largestByte<<" noFaintSSE="<<noFaint.sse
            <<" noFaintChanged="<<noFaint.pixels<<'\n';
        for(int k=0;k<4;++k){
            const auto& c=cause[k];
            cout<<"islandCause r="<<r<<" frame="<<200+f<<" kind="<<names[k]
                <<" links="<<c.links<<" sites="<<c.sites
                <<" aloneSSE="<<c.alone.sse<<" aloneChanged="<<c.alone.pixels
                <<" withoutSSE="<<c.without.sse<<" withoutChanged="<<c.without.pixels
                <<" restored="<<c.restored<<" shareSSE="<<c.share
                <<" shareChanged="<<c.pixelShare<<'\n';
        }
    }
};

// At the largest continuous departure, isolate the single positive
// link whose removal most changes that channel. Report neighbouring
// pre-view sums and covered masses (sum/mass is the isolated run's
// film input when visible). Do not infer that the largest effect adds
// linearly to effects at other cuts.
inline void witness(int r,int f,int i,int k,const Exposure& e,const nearby::Sample& sample,V alt){
    int cut=0;
    double effect=-1,without=0;
    for(int j=1;j<e.n;++j)if(e.kind[j]){
        const double y=e.fold(all,j)[k];
        if(abs(y-alt[k])>effect){cut=j;effect=abs(y-alt[k]);without=y;}
    }
    check(cut>0,"departure without a soft link");
    const auto [x,y]=pixel(i);
    const int j=e.start[cut];
    const auto& a=e.states[j-1];const auto& b=e.states[j];
    const auto& l=e.raw[cut-1];const auto& h=e.raw[cut];
    // A rounded clear state can still carry a spatial transmission
    // boundary. Inspect that fact only after choosing the witness.
    auto boundaryAt=[&](int index){
        return sample.src.at(i,f,2*index+1).type==pqbeam::Type::Boundary;
    };
    cout<<"islandWitness r="<<r<<" frame="<<200+f<<" at="<<x<<','<<y<<','<<"RGB"[k]
        <<" stock="<<sample.images[f].signal(i).rgb[k]<<" soft="<<alt[k]<<" severed="<<without
        <<" beforeStep="<<j<<" kind="<<names[countr_zero(e.kind[cut])]
        <<" link="<<e.weight[cut]<<" alpha="<<a.a<<','<<b.a
        <<" paintStep="<<peak(a.o-b.o)<<" tapsChanged="<<(a.b!=b.b)
        <<" boundary="<<boundaryAt(j-1)<<','<<boundaryAt(j)
        <<" lengths="<<l.n<<','<<h.n<<" radianceSum="<<l.rgb[k]<<','<<h.rgb[k]
        <<" coveredMass="<<l.w<<','<<h.w<<'\n';
}
} // namespace island_detail

inline void islands(int r,int f,const nearby::Sample& sample,const std::vector<V>& alternative){
    namespace d=island_detail;
    static const bool tested=[] {island_detail::controls();return true;}();
    check(tested&&f>=0&&f<2&&alternative.size()==sweep::count&&
          sample.light[f].size()==sweep::count,"island panel extent");
    auto statesAt=[&](int i){
        soft::States s;
        for(int j=0;j<nearby::steps;++j)s[j]=sweep::read(sample.src.at(i,f,2*j+1)).screen;
        return s;
    };
    d::Panel panel;
    for(int i=0;i<sweep::count;++i){
        const auto states=statesAt(i);
        const d::Exposure e(states,sample.light[f][i]);
        panel.add(i,e,sample.images[f].signal(i).rgb,alternative[i]);
    }
    panel.report(r,f);
    if(panel.worst>=0){
        const int i=panel.worst;
        const auto states=statesAt(i);
        d::witness(r,f,i,panel.channel,d::Exposure(states,sample.light[f][i]),sample,alternative[i]);
    }
}
} // namespace room::refine
