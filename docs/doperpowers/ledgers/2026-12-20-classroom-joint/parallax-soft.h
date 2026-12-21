#pragma once
// Private cost/quality counterfactual, not the correlated I4 resolve.
// One base colour, analytical room sky. Keep the source's conditional
// per-step visibility. No other frame or version participates in a pixel.
namespace room::refine::soft {
using nearby::steps;
namespace t=ink::transfer_detail;

struct Sum {
    V rgb{};
    double w=0,n=0;
    void add(const Sum& b,double k){
        rgb+=b.rgb*k;
        w+=b.w*k;
        n+=b.n*k;
    }
};
struct Run {
    V paint;
    double alpha;
    Sum raw;
    double link;
    Sum left;
};
struct Bill {
    long views=0,runs=0,linked=0,buffered=0,chains=0,peakChain=0,staticPixels=0;
    double worst=0;
};
using States=array<ink::State,steps>;

// Product of link weights along the chronological path; an opaque
// sample contributes no light. The gain is a bandwidth experiment,
// not a fitted constant. Already-conditioned light uses spatial taps;
// don't put their discrete changes back into the temporal affinity.
inline double link(const ink::State& a,const ink::State& b,double gain){
    return max(0.,1-gain*max(abs(a.a-b.a),peak(a.o-b.o)));
}
inline V shade(const V& paint,double alpha,const Sum& s){
    if(alpha==1)return t::decode(paint);
    check(s.n>0,"missing soft backdrop");
    V back=t::sky()*(1-s.w/s.n);
    if(s.w>0)back+=t::film(s.rgb/s.w)*(s.w/s.n);
    return t::over({paint,alpha,{}},back);
}

// Independent quadratic pose-level oracle, with no run compression,
// prefix accumulation or component splitting.
inline V direct(const States& states,const nearby::Lights& lights,double gain){
    V result{};
    for(int i=0;i<steps;++i){
        Sum all;
        for(int j=0;j<steps;++j){
            double k=1-states[j].a;
            for(int h=min(i,j);h<max(i,j);++h)k*=link(states[h],states[h+1],gain);
            all.add({lights[j].base,t::weight(lights[j].alpha),1},k);
        }
        result+=shade(states[i].o,states[i].a,all)/steps;
    }
    return t::codes(result);
}

inline V scan(const States& states,const nearby::Lights& lights,double gain,Bill& bill){
    array<Run,steps> chain;
    int size=0;
    V result{};
    auto flush=[&]{
        if(size>1){
            bill.buffered+=size;
            bill.peakChain=max(bill.peakChain,long(size));
            ++bill.chains;
        }
        Sum right;
        for(int i=size-1;i>=0;--i){
            const auto& g=chain[i];
            Sum total=g.raw;
            if(size>1){
                Sum tail;
                tail.add(g.raw,1-g.alpha);
                if(i+1<size)tail.add(right,chain[i+1].link);
                right=tail;
                total=tail;
                if(i)total.add(chain[i-1].left,g.link);
            }
            bill.views+=g.alpha<1&&total.w>0;
            result+=shade(g.paint,g.alpha,total)*(g.raw.n/steps);
        }
        size=0;
    };
    int runs=0;
    for(int j=0;j<steps;++j){
        const auto& s=states[j];
        if(!j||!(s==states[j-1])){
            ++runs;
            const double k=j?link(s,states[j-1],gain):0;
            if(!k&&size)flush();
            if(size){
                auto& prior=chain[size-1];
                prior.left.add(prior.raw,1-prior.alpha);
                if(size>1)prior.left.add(chain[size-2].left,prior.link);
                ++bill.linked;
            }
            chain[size++]={s.o,s.a,{},k,{}};
        }
        auto& local=chain[size-1].raw;
        local.add({lights[j].base,t::weight(lights[j].alpha),1},1);
    }
    flush();
    bill.runs+=runs;
    bill.staticPixels+=runs==1;
    return t::codes(result);
}

inline void control(){
    States states{};
    nearby::Lights lights{};
    for(int j=0;j<steps;++j){
        lights[j].alpha=1;
        lights[j].base=j%5==0?V{30,6,4}:V{.1,.1,.1};
    }
    for(double a:{0.,.5,1.}){
        states.fill(ink::state({.3,.4,.7},1,a,0));
        ink::TimeRuns base(steps);
        ink::TimeBill stock;
        Bill b;
        for(int j=0;j<steps;++j)base.add(states[j],lights[j],stock);
        const auto expected=base.finish(stock);
        check(illumination_detail::same(expected.base,scan(states,lights,16,b))&&!b.linked,
              "bare or static motion changed");
    }
    // Sky, changing point masks, disconnected and partially linked runs.
    for(int j=0;j<steps;++j){
        states[j]=ink::state({.9,.2,.1},1,j==12?1:.02*(j%4),j%16);
        if(j%3==0)lights[j]={};
    }
    Bill b;
    check(peak(scan(states,lights,16,b)-direct(states,lights,16))<1e-9&&b.linked&&b.chains>1,
          "soft chain control");
    cout<<"softControls bare=1 static=1 opaque=1 sky=1 manyChains=1\n";
}

inline void estimate(const World& w,const filesystem::path& dir){
    control();
    vector<Pixel> sites;
    for(int i=0;i<sweep::count;++i)sites.push_back(pixel(i));
    const nearby::Sample a(w,sites,(dir/"69.995").string()),b(w,sites,(dir/"69.990").string());
    constexpr int focus=12*sweep::height+81;
    check(a.images[1].signal(focus).bytes.x==244&&b.images[1].signal(focus).bytes.x==233,
          "missing fixed edit");
    for(int gain:{64,16,4}){
        array<Bill,2> work{};
        array<quality::Score,2> drift{};
        quality::Score edit,stock;
        for(int f=0;f<2;++f)for(int i=0;i<sweep::count;++i){
            array<quality::Signal,2> out;
            for(int r=0;r<2;++r){
                const auto& sample=r?b:a;
                States states;
                for(int j=0;j<steps;++j)states[j]=sweep::read(sample.src.at(i,f,2*j+1)).screen;
                const auto& lights=sample.light[f][i];
                auto& bill=work[r];
                const auto n=bill.runs;
                const auto codes=scan(states,lights,gain,bill);
                const auto ref=direct(states,lights,gain);
                bill.worst=max(bill.worst,peak(codes-ref));
                check(bill.worst<1e-8,"soft scan drift");
                const auto original=sample.images[f].signal(i);
                if(bill.runs==n+1)check(illumination_detail::same(codes,original.rgb),"static drift");
                out[r]=quality::make(codes,ink::transfer_detail::decode(codes/255));
                drift[r].add(pixel(i),out[r]-original);
            }
            if(f&&i==focus)cout<<"softWitness gain="<<gain<<" oldR="<<out[0].rgb.x
                <<" newR="<<out[1].rgb.x<<" deltaR="<<out[1].rgb.x-out[0].rgb.x<<'\n';
            edit.add(pixel(i),out[1]-out[0]);
            stock.add(pixel(i),b.images[f].signal(i)-a.images[f].signal(i));
        }
        if(gain==64)stock.print("stockEdit");
        edit.print("softEdit gain="+to_string(gain));
        for(int r=0;r<2;++r){
            const auto& g=work[r];
            check(g.linked+g.chains==g.buffered,"soft accounting");
            cout<<"softCost gain="<<gain<<" version="<<r<<" runs="<<g.runs<<" views="<<g.views
                <<" tests="<<g.runs-2*sweep::count<<" links="<<g.linked<<" chains="<<g.chains
                <<" buffered="<<g.buffered<<" longest="<<g.peakChain<<" entry_B="<<sizeof(Run)
                <<" allocated_B="<<steps*sizeof(Run)<<" static="<<g.staticPixels
                <<" directMax="<<g.worst<<'\n';
            drift[r].print("softDeparture gain="+to_string(gain)+" version="+to_string(r));
        }
    }
}
} // namespace room::refine::soft
