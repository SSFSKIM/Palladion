#pragma once
// After compact.h, time-resolve.h and parallax-tiny.h. One eight-pose
// exposure in dense local order. No operand is shared across frames.
#include <memory>

namespace room::scatter {
namespace film_detail {
namespace t=ink::transfer_detail;
using Id=std::uint16_t;

// One-based, address-stable slabs. An endpoint keeps its private slots
// for the exposure; no per-site heap allocation, compaction or owner lists.
template<class T> struct Pool {
    static constexpr size_t block=64;
    std::vector<std::unique_ptr<T[]>> pages;
    size_t used=0;
    T& get(Id id){return pages[(id-1)/block][(id-1)%block];}
    T& ensure(Id& id){
        if(!id){
            if(used%block==0)pages.push_back(std::make_unique<T[]>(block));
            id=Id(++used);
        }
        return get(id);
    }
    size_t bytes()const{
        return pages.capacity()*sizeof(pages[0])+pages.size()*block*sizeof(T);
    }
};

struct Slot {
    Id own=0,sum=0,prefix=0,alt=0;
    unsigned char start=0,key=0;
};
struct Sum {V rgb{};double weight=0;};
struct Alternate {V rgb{},prefix{};};

// The common all-clear state needs no storage. Freeze a small set of
// shared tuples on first use; collisions go to a mutable private tuple,
// never evict a key that's still open elsewhere. Compare *all* tap words.
struct Paint {
    std::array<ink::State,65> colors{};
    std::uint64_t valid=0;
    Pool<ink::State> spill;
    size_t clear=0,shared=0,probes=0,reads=0,writes=0,keyWrites=0;
    const ink::State& get(const Slot& s){
        ++reads;
        return s.key==65?spill.get(s.own):colors[s.key];
    }
    void open(Slot& s,const ink::State& state){
        ++keyWrites; // Every admission sets the key, including clear and shared hits.
        if(state==ink::State{}){s.key=0;++clear;return;}
        using Key=std::array<std::uint64_t,8>;
        auto bits=std::bit_cast<Key>(state);
        // Bucket only. Equality on admission retains even a signed zero
        // in the first paint of a run. Adjacent pooling uses State::==.
        auto x=bits[0]^std::rotl(bits[1],13)^std::rotl(bits[2],31)^std::rotl(bits[3],47);
        unsigned k=unsigned((x*0x9e3779b97f4a7c15ULL)>>58);
        auto bit=std::uint64_t(1)<<k;
        if(!(valid&bit)){
            valid|=bit;colors[k+1]=state;++writes;
        }else{
            ++probes;
            if(std::bit_cast<Key>(colors[k+1])!=bits){
                spill.ensure(s.own)=state;s.key=65;++writes;return;
            }
        }
        s.key=static_cast<unsigned char>(k+1);++shared;
    }
};
} // namespace film_detail

class Film {
    friend void filmControls();
    using Slot=film_detail::Slot;
    using Sum=film_detail::Sum;
    using Alternate=film_detail::Alternate;
    std::vector<Slot> slots;
    film_detail::Paint paint;
    film_detail::Pool<Sum> sums;
    film_detail::Pool<V> prefixes;
    film_detail::Pool<Alternate> edits;
    refine::Tiny<16> view;
    long bypass=0,bypassEdit=0;
    ink::TimeBill bill;
    size_t next=0,finished=0,waiting=0,after=0,encodes=0;
    long repeats=0,selfChecks=0;
    int pose=0;
    long opaqueSteps=0,opaqueHeld=0,skySkipped=0,singleRun=0,distinct=0;
    long submits=0,startWrites=0;
    long sumRead=0,sumWrite=0,prefixRead=0,prefixWrite=0,altRead=0,altWrite=0;

    // One logical slot visit per open, submit (even skipped sky) and
    // finish. Writes count only fields assigned, not a whole-slot store.
    size_t slotVisits()const{return bill.steps+submits+finished;}
    size_t idWrites()const{return sums.used+prefixes.used+edits.used+paint.spill.used;}
    size_t slotWriteBytes()const{
        return startWrites*sizeof(Slot::start)+(paint.keyWrites+finished)*sizeof(Slot::key)+
               idWrites()*sizeof(film_detail::Id);
    }

    V prefix(const Slot& s){
        if(!s.prefix)return {};
        ++prefixRead;
        return prefixes.get(s.prefix);
    }

    // Fork the material sums BEFORE the first differing addition, not
    // by applying a correction to a rounded sum. Keep the fork across cuts.
    void accumulate(Slot& s,const Light& x){
        namespace t=ink::transfer_detail;
        const double weight=t::weight(x.alpha);
        bool different=!revision::same(x.base,x.edit);
        distinct+=different;
        if(!s.sum&&!weight&&!different&&revision::same(x.base,V{})){
            ++skySkipped;return;
        }
        const bool resume=s.sum&&pose!=s.start;
        Sum& sum=sums.ensure(s.sum);
        if(!resume)sum={};
        else ++sumRead;
        if(different&&!s.alt){
            edits.ensure(s.alt)={sum.rgb+x.edit,prefix(s)};
            altWrite+=2;
        }else if(s.alt){
            auto& e=edits.get(s.alt);
            if(!resume)e.rgb={};
            else ++altRead;
            e.rgb+=x.edit;++altWrite;
        }
        sum.weight+=weight;sum.rgb+=x.base;++sumWrite;
    }

    ink::Value close(Slot& s,const ink::State& state){
        namespace t=ink::transfer_detail;
        const int length=pose-s.start;
        ++bill.runs;
        bill.longest=std::max(bill.longest,long(length));
        bill.singletons+=length==1;
        bill.opaque+=state.a==1;bill.clear+=state.a==0;
        V a,b;
        if(state.a==1)a=b=t::decode(state.o);
        else{
            Sum sum;
            if(s.sum){sum=sums.get(s.sum);++sumRead;}
            const double w=sum.weight;
            V back=t::sky()*(1-w/length),other=back;
            if(w>0){
                ++bill.views;
                // Tiny requires the immediate second call, even when
                // the auxiliary colour has never diverged.
                V base=sum.rgb/w;
                V edit=s.alt?edits.get(s.alt).rgb/w:base;
                altRead+=bool(s.alt);
                // One cold decision per exposure, not a scene hint.
                // After four tablefuls with zero reuse, stop probing.
                if(bill.views>64&&!view.matches()){
                    ++bypass;
                    const auto value=t::film(base);
                    back+=value*(w/length);
                    if(revision::same(base,edit))other=back;
                    else{other+=t::film(edit)*(w/length);++bypassEdit;}
                }else{
                    back+=view(base)*(w/length);
                    other+=view(edit)*(w/length);
                }
            }
            a=t::over(state,back);
            b=s.alt?t::over(state,other):a;
        }
        V base=prefix(s),edit=base;
        if(s.alt){edit=edits.get(s.alt).prefix;++altRead;}
        base+=a*(length/8.);
        if(s.alt)edit+=b*(length/8.);
        else edit=base;
        if(pose<8){
            prefixes.ensure(s.prefix)=base;++prefixWrite;
            if(s.alt){edits.get(s.alt).prefix=edit;++altWrite;}
        }
        return {base,edit};
    }

public:
    explicit Film(size_t n):slots(n){check(n<=UINT16_MAX,"scatter film capacity");}
    // Accept one state per actual raw change. A null pointer proves
    // the entire preceding tuple repeats, not that its light repeats.
    double open(size_t i,const ink::State* change){
        check(pose<8&&i==next&&i<slots.size(),"scatter film pose order");
        Slot& s=slots[i];
        if(!pose){
            check(change,"missing first paint");
            paint.open(s,*change);
        }else{
            const auto& prev=paint.get(s);
            if(!change){
                ++repeats;
                change=&prev;
                // At the first hold only, prove reflexivity. A NaN
                // point tap would split even a bit-identical tuple.
                selfChecks+=pose==s.start+1;
                if(pose==s.start+1&&!(prev==prev)){
                    close(s,prev);
                    s.start=static_cast<unsigned char>(pose);++startWrites;
                }else opaqueHeld+=prev.a==1;
            }else{
                ++bill.comparisons;
                if(!(*change==prev)){
                    close(s,prev);
                    s.start=static_cast<unsigned char>(pose);++startWrites;
                    paint.open(s,*change);
                }else opaqueHeld+=prev.a==1;
            }
        }
        if(change->a==1)++opaqueSteps;
        else ++waiting;
        ++bill.steps;++next;
        return change->a;
    }
    void submit(size_t i,const Light& x){
        check(waiting&&i>=after&&i<next,"unexpected light");
        ++submits;
        accumulate(slots[i],x);
        --waiting;after=i+1;
    }
    void endPose(){
        check(next==slots.size()&&!waiting&&pose<8,"incomplete mixed pose");
        next=after=0;++pose;
    }
    void add(size_t i,const ink::State& state,const Light& x){
        if(open(i,&state)<1)submit(i,x);
        if(next==slots.size())endPose();
    }
    ink::Value finishLinear(size_t i){
        check(pose==8&&i<slots.size()&&slots[i].key!=255,"missing or finished scatter film");
        Slot& s=slots[i];
        auto linear=close(s,paint.get(s));
        singleRun+=!s.start;
        s.key=255;++finished;++bill.pixels;bill.expected+=8;
        return linear;
    }
    revision::Frame finish(size_t i){
        const auto linear=finishLinear(i);
        const auto& s=slots[i];
        encodes+=1+bool(s.alt);
        auto base=ink::transfer_detail::codes(linear.base);
        auto edit=s.alt?ink::transfer_detail::codes(linear.edit):base;
        return {{base,edit},linear,{}};
    }
    size_t bytes()const{
        return sizeof(*this)+slots.capacity()*sizeof(Slot)+paint.spill.bytes()+
               sums.bytes()+prefixes.bytes()+edits.bytes();
    }
    void print(const char* label,int f)const{
        check(finished==slots.size()&&bill.steps==8*bill.pixels&&
              submits+opaqueSteps==bill.steps&&sumWrite+skySkipped==submits&&
              startWrites==prefixWrite&&prefixWrite+bill.pixels==bill.runs,
              "incomplete scatter film");
        std::cout<<"scatterFilm stage="<<label<<" frame="<<200+f<<" sites="<<finished
            <<" singleRun="<<singleRun<<" opaqueSteps="<<opaqueSteps<<" opaqueHeld="<<opaqueHeld
            <<" skySkipped="<<skySkipped<<" splitSteps="<<distinct<<" forkSites="<<edits.used
            <<" selfChecks="<<selfChecks<<" finalEncodes="<<encodes<<" clearKeys="<<paint.clear
            <<" sharedKeys="<<paint.shared<<" privateSites="<<paint.spill.used
            <<" sums="<<sums.used<<" prefixes="<<prefixes.used<<" slot_B="<<sizeof(Slot)
            <<" total_B="<<bytes()<<" stockRuns_B="<<finished*sizeof(ink::Runs)<<'\n';
        // Named logical payload operations only. No claim about cache
        // lines, pointer reads, initialization, allocator or stack.
        std::cout<<"scatterFilmAccess stage="<<label<<" frame="<<200+f
            <<" openVisits="<<bill.steps<<" submitVisits="<<submits<<" finishVisits="<<finished
            <<" slotVisit_B="<<slotVisits()*sizeof(Slot)
            <<" startWrites="<<startWrites<<" keyWrites="<<paint.keyWrites
            <<" idWrites="<<idWrites()<<" finishMarkers="<<finished<<" slotWrite_B="<<slotWriteBytes()
            <<" paintProbes="<<paint.probes<<" paintRead_B="<<(paint.reads+paint.probes)*sizeof(ink::State)
            <<" paintWrite_B="<<paint.writes*sizeof(ink::State)
            <<" sumRead_B="<<sumRead*sizeof(Sum)<<" sumWrite_B="<<sumWrite*sizeof(Sum)
            <<" prefixRead_B="<<prefixRead*sizeof(V)<<" prefixWrite_B="<<prefixWrite*sizeof(V)
            <<" editRead_B="<<altRead*sizeof(V)<<" editWrite_B="<<altWrite*sizeof(V)<<'\n';
        bill.print(label,repeats);
        ink::TimeBill probed=bill;
        probed.views-=bypass;
        view.report(-1,f,8,probed,label);
        std::cout<<"scatterView stage="<<label<<" frame="<<200+f
                 <<" total="<<bill.views<<" probed="<<probed.views<<" bypass="<<bypass
                 <<" bypassEdit="<<bypassEdit<<" baseFresh="<<bill.views-view.matches()<<'\n';
    }
};

inline void filmControls(){
    // More distinct paints than the shared table and one private slab.
    // Include a point-only split, returning state, opaque occlusion,
    // all-sky run and a late fork after a shared prefix and partial sum.
    constexpr int n=136;
    Film film(n);
    std::array<ink::Runs,n> stock{};
    ink::RunBill bill;
    for(int j=0;j<8;++j)for(int i=0;i<n;++i){
        ink::State s{};
        Light x;
        if(i>2)s=ink::state({i/256.,.5,.75},1,i==3||j==5?1:.5,j==1?3:0);
        if(i&&j!=6){
            x.alpha=j==0?.25:1;
            x.base=x.edit={.125,.25,j%2?.5:8.};
            if(i==4&&j==4)x.edit={.5,.875,.25};
        }
        film.add(i,s,x);
        stock[i].add(s,x,bill);
    }
    for(int i=n-1;i>=0;--i){
        auto expected=stock[i].finish(bill);
        auto got=film.finish(i);
        check(revision::same(got.codes,expected)&&
              revision::same(got.linear,{stock[i].closedBase,stock[i].closedEdit}),
              "scatter film differs from stock");
        if(i==4)check(!revision::same(expected.base,expected.edit),"lost material control");
    }
    check(film.paint.spill.used>64&&film.edits.used==1&&film.bill.runs==bill.runs&&
          film.bill.views==bill.views&&film.bill.opaque==bill.opaque,"scatter film controls");
    check(film.skySkipped==8&&film.slotVisits()==size_t(17*n-film.opaqueSteps),
          "scatter slot visits skipped sky or included hidden light");
    // Entirely hidden at pose 2, then one visible slot, then both.
    // Identical paint does not license reuse of the preceding light.
    Film pair(2);
    std::array<ink::Runs,2> ref{};
    ink::RunBill rb;
    for(int j=0;j<8;++j){
        std::array<Light,2> values;
        std::array<ink::State,2> states;
        for(int k=0;k<2;++k){
            auto& s=states[k];
            if(j==2||(j==3&&k==0))s=ink::state({.5,.5,.25},1,1,15);
            else if(j>=5)s.b[1]=1; // point-only transition
            auto& x=values[k];
            x.alpha=1;x.base=x.edit={.25*j,.5*k,.125};
            if(j==1&&k==1)x.edit.z=1;
            ref[k].add(s,x,rb);
            const bool start=j==0||j==2||j==4-k||j==5;
            check(pair.open(k,start?&s:nullptr)==s.a,"mixed alpha drift");
        }
        for(int k=0;k<2;++k)if(states[k].a<1)pair.submit(k,values[k]);
        pair.endPose();
    }
    for(int k=0;k<2;++k){
        auto expected=ref[k].finish(rb);
        check(revision::same(pair.finish(k).codes,expected),"mixed pose drift");
    }
    check(pair.bill.runs==rb.runs&&pair.bill.comparisons==6,"mixed raw transition work");
    // A held NaN point word is unequal to itself, even though the
    // visible colour and the raw words do not change.
    Film held(1);
    ink::State nan{};
    nan.b[3]=std::numeric_limits<double>::quiet_NaN();
    ink::Runs stockNan;
    ink::RunBill nanCounts;
    for(int j=0;j<8;++j){
        Light x;
        x.alpha=1;x.base=x.edit={double(j),0,.25};
        held.open(0,j?nullptr:&nan);
        held.submit(0,x);
        held.endPose();
        stockNan.add(nan,x,nanCounts);
    }
    (void)stockNan.finish(nanCounts);
    check(revision::same(held.finishLinear(0).base,stockNan.closedBase)&&
          held.bill.runs==8,"held nonreflexive state merged");
    // One admission, seven new starts, sum and prefix ids, one finish marker.
    check(held.paint.keyWrites==1&&held.startWrites==7&&
          held.slotWriteBytes()==1+7+2*sizeof(film_detail::Id)+1,"held slot writes");
    // Exercise the unprobed material fork, even on a workload where
    // the pilot is unique but every subsequent base is a repeat.
    Film misses(n);
    for(int j=0;j<8;++j)for(int i=0;i<n;++i){
        Light x;
        x.alpha=1;
        x.base=x.edit={double(i%64),.5,.25};
        if(i==64)x.edit.y=.75;
        misses.add(i,{},x);
    }
    for(int i=0;i<n;++i){
        auto frame=misses.finish(i);
        check(revision::same(frame.linear.base,ink::transfer_detail::film({double(i%64),.5,.25}))&&
              revision::same(frame.linear.edit,ink::transfer_detail::film({double(i%64),i==64?.75:.5,.25})),
              "view bypass drift");
    }
    check(misses.bypass==n-64&&misses.bypassEdit==1&&!misses.view.matches(),"view probe cutoff");
    std::cout<<"scatterFilmControls mixed=1 nanTap=1 bypass=1 sites="<<n<<" pointSplit=1 spill=1 lateFork=1 reverseFinish=1\n";
}
} // namespace room::scatter
