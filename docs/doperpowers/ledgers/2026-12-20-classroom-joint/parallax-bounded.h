#pragma once
// Private CPU counterfactual after parallax-soft.h. Exactly gain 64,
// not the stock shutter resolve. Caller owns this pixel's immutable
// inputs for the duration of scan; no adjacent pixel is a donor.
namespace room::refine {
class Bounded {
    static constexpr int capacity=4;
    static constexpr int steps=nearby::steps;
    static constexpr double gain=64;
    static_assert(capacity>=2);

    // Each slot's left is the inclusive prefix through the PREVIOUS
    // run. Thus even the oldest surviving slot can be emitted after
    // its predecessor has been overwritten.
    struct Work {
        std::array<soft::Run,capacity> ring;
        soft::Sum right,total;
        V result;
        double suffixLink;
        int size,begin;

        void open(const ink::State& s,double k){
            auto& g=ring[size%capacity];
            g={s.o,s.a,{},k,{}};
            if(size){
                const auto& prior=ring[(size-1)%capacity];
                g.left.add(prior.raw,1-prior.alpha);
                if(size>1)g.left.add(prior.left,prior.link);
            }
            ++size;
        }
        void append(const Light& x){
            ring[(size-1)%capacity].raw.add({x.base,soft::t::weight(x.alpha),1},1);
        }
    };

    Work work{};
    soft::Bill bill;
    long pixels=0,spills=0,passes=0,revisits=0,rebuilt=0,replayPrefixAdds=0,worstRepeat=0;
    friend void boundedControls();

    // Negative means the same run. Zero means a break in affinity,
    // not just a new run. Only equality includes the four taps.
    static double transition(const ink::State& s,const ink::State& prior){
        return s==prior?-1.:soft::link(s,prior,gain);
    }

    void emit(const soft::Run& g,const soft::Sum& total){
        bill.views+=g.alpha<1&&total.w>0;
        work.result+=soft::shade(g.paint,g.alpha,total)*(g.raw.n/steps);
    }

    void flush(const soft::States& states,const nearby::Lights& lights,int end){
        auto& w=work;
        if(w.size==1){
            // No multiplication by (1-alpha) in a disconnected run.
            emit(w.ring[0],w.ring[0].raw);
        }else{
            ++bill.chains;bill.buffered+=w.size;bill.linked+=w.size-1;
            bill.peakChain=std::max(bill.peakChain,long(w.size));
            spills+=w.size>capacity;
            int stop=end;
            w.suffixLink=0;
            for(;;){
                const int remaining=std::max(0,w.size-capacity);
                for(int i=w.size-1;i>=remaining;--i){
                    const auto& g=w.ring[i%capacity];
                    w.total={};
                    w.total.add(g.raw,1-g.alpha);
                    if(w.suffixLink)w.total.add(w.right,w.suffixLink);
                    w.right=w.total; // before adding the left contribution
                    w.suffixLink=g.link;
                    if(i)w.total.add(g.left,g.link);
                    emit(g,w.total);
                    stop-=int(g.raw.n);
                }
                if(!remaining)break;
                // Keep the suffix including its crossing link. Rebuild
                // just the unconsumed prefix, in forward source order.
                // Even a one-run remainder is STILL part of this chain.
                ++passes;
                revisits+=stop-w.begin;
                rebuilt+=remaining;
                replayPrefixAdds+=remaining-1+std::max(0,remaining-2);
                w.size=0;
                for(int j=w.begin;j<stop;++j){
                    const auto& s=states[j];
                    double k=j==w.begin?0.:transition(s,states[j-1]);
                    if(k>=0)w.open(s,k);
                    w.append(lights[j]);
                }
                check(w.size==remaining,"bounded prefix length drift");
            }
            check(stop==w.begin,"bounded replay lost steps");
        }
        w.size=0;w.begin=end;
    }

public:
    V scan(const soft::States& states,const nearby::Lights& lights){
        work.size=0;work.begin=0;work.result={};
        const long prior=bill.runs,old=revisits;
        for(int j=0;j<steps;++j){
            const auto& s=states[j];
            double k=j?transition(s,states[j-1]):0.;
            if(k>=0){
                if(!k&&j)flush(states,lights,j);
                work.open(s,k);
                ++bill.runs;
            }
            work.append(lights[j]);
        }
        flush(states,lights,steps);
        ++pixels;
        bill.staticPixels+=bill.runs==prior+1;
        worstRepeat=std::max(worstRepeat,revisits-old);
        return soft::t::codes(work.result);
    }

    void print(int r)const{
        // Each reverse page consumes at least capacity source steps
        // before a replay. Even the all-distinct chain rereads <=60.
        long limit=0;
        for(int j=steps-capacity;j>0;j-=capacity)limit+=j;
        check(bill.buffered==bill.linked+bill.chains&&spills<=passes&&worstRepeat<=limit&&
              passes<=rebuilt&&rebuilt<=revisits&&bill.views<=bill.runs,"bounded accounting");
        // One state and one light visit per step, plus the previous
        // state for each adjacent comparison. These are logical reads,
        // not traffic measured at any particular cache or memory level.
        std::cout<<"boundedScan version="<<r<<" gain=64 pixels="<<pixels
            <<" runs="<<bill.runs<<" views="<<bill.views<<" static="<<bill.staticPixels
            <<" links="<<bill.linked<<" chains="<<bill.chains<<" linkedRuns="<<bill.buffered
            <<" longest="<<bill.peakChain<<" slots="<<capacity<<" ring_B="<<sizeof(work.ring)
            <<" work_B="<<sizeof(work)<<" withCounters_B="<<sizeof(*this)
            <<" spillChains="<<spills<<" replayPasses="<<passes
            <<" initialSteps="<<pixels*steps<<" initialAdjacent="<<pixels*(steps-1)
            <<" initialLinkTests="<<bill.runs-pixels
            <<" initialPrefixAdds="<<2*bill.linked-bill.chains
            <<" replayStateVisits="<<revisits<<" replayLightVisits="<<revisits
            <<" replayAdjacent="<<revisits-passes<<" replayRuns="<<rebuilt
            <<" replayLinkTests="<<rebuilt-passes<<" replayPrefixAdds="<<replayPrefixAdds
            <<" worstRepeatSteps="<<worstRepeat
            <<" totalRawAdds="<<pixels*steps+revisits<<'\n';
    }
};

inline void boundedControls(){
    soft::States s{};
    nearby::Lights lights{};
    Bounded b;
    soft::Bill ref;
    auto audit=[&]{
        V expected=soft::scan(s,lights,64,ref);
        V actual=b.scan(s,lights);
        const auto& t=b.bill;
        check(illumination_detail::same(expected,actual)&&ref.runs==t.runs&&ref.views==t.views&&
              ref.chains==t.chains&&ref.linked==t.linked&&ref.buffered==t.buffered&&
              ref.peakChain==t.peakChain&&ref.staticPixels==t.staticPixels,"bounded scan control");
    };
    audit(); // all sky
    s.fill(ink::state({.1,.5,.7},1,1,15));
    audit(); // all opaque
    for(int j=0;j<nearby::steps;++j){
        if(j%5==1)continue;
        double w=j%3?.75:1.;
        lights[j].base=V{j%4?.07:12.,.2*j,.003}*w;
        lights[j].alpha=w;
    }
    s.fill({});
    audit(); // one long clear run
    const V color{.8,.35,.125};
    for(int j=0;j<nearby::steps;++j)
        s[j]=ink::state(color,1,.25+(j%7)/512.,j%16);
    audit(); // all 24 runs linked with non-unit crossing weights
    check(b.spills==1&&b.passes==5&&b.revisits==60&&b.rebuilt==60,
          "bounded long-chain replay bill");
    // Point-only splits at unit affinity. The second block begins at
    // alpha difference exactly 1/64, so it must flush. Unequal run
    // lengths and five runs leave one prefix run after the first spill.
    for(int j=0;j<nearby::steps;++j){
        unsigned mask=j<9?unsigned(j/2):unsigned((j-9)/3);
        s[j]=ink::state(color,1,j<9?.25:.265625,mask);
    }
    audit();
    check(b.spills==3&&b.passes==7&&b.revisits==65&&b.rebuilt==62,
          "bounded variable-run replay bill");
    // Opaque members can still link both neighbours; they make no
    // weighted light contribution. Reuse this same scanner afterwards.
    for(int j=0;j<nearby::steps;++j){
        s[j]=ink::state(color,1,j%3?1.:.9921875,j%16);
        if(s[j].a==1)lights[j]={};
    }
    audit();
    s.fill({});lights.fill({});
    audit();
    std::cout<<"boundedControls pixels="<<b.pixels<<" spillChains="<<b.spills
             <<" passes="<<b.passes<<" rereadSteps="<<b.revisits
             <<" opaque=1 sky=1 unitLink=1 threshold=1 fullChain=1 exact=1\n";
}
} // namespace room::refine
