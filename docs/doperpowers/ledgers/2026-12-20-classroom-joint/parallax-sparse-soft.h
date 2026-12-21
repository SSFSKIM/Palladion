#pragma once
// Private after parallax-soft.h. NovaZeeke's Japanese Classroom via
// Benedikt Bitterli (CC BY 3.0); keep the conversion and AgX notices.
// An optional gain-64 pass over an already available stock 24mid image.
namespace room::refine {
namespace sparse_soft_detail {
using nearby::steps;
using Raw=decltype(pqbeam::Record::raw);
using Output=std::array<V,sweep::count>;
using Mask=std::uint32_t;
constexpr int width=32,pages=sweep::count/width;
static_assert(steps==24&&sweep::count==pages*width&&sweep::count<=UINT16_MAX);
using Window=std::array<Raw,width>;
using Batch=std::array<std::uint16_t,width>;

struct Cost {long reads=0,pairs=0,unequal=0,deltas=0,tapChecks=0;};

// Finite binary16 inputs as in sweep::read. Equal decoded states
// cannot cut a run; the only duplicate numeric encoding is +/- zero.
// A difference >= 1/64 on any RGB or area channel disconnects the
// pair. Point words can create a cut but cannot disconnect one.
inline bool linked(const Raw& a,const Raw& b,Cost& cost){
    ++cost.pairs;
    if(a==b)return false;
    ++cost.unequal;
    bool distinct=false;
    for(int k:{3,0,1,2})if(a[k]!=b[k]){
        ++cost.deltas;
        const double d=double(std::bit_cast<_Float16>(a[k]))-double(std::bit_cast<_Float16>(b[k]));
        if(std::abs(d)>=1./64)return false;
        distinct|=d!=0;
    }
    if(distinct)return true;
    for(int k=4;k<8;++k){
        ++cost.tapChecks;
        if(a[k]!=b[k]&&((a[k]|b[k])&0x7fff))return true;
    }
    return false;
}

// A page is 32 consecutive x-major sites, not necessarily a rectangle.
// Visit one pose at a time within the page. Retire a lane on its first
// witness; keep only the page mask when moving to the next page.
struct Plan {
    std::array<Mask,pages> masks{};
    Cost cost;
    int selected=0,touched=0,batches=0;
    explicit Plan(const auto& load){
        Window prev;
        for(int p=0;p<pages;++p){
            auto& mask=masks[p];
            for(int j=0;j<steps&&mask!=UINT32_MAX;++j){
                for(Mask todo=~mask;todo;todo&=todo-1){
                    const int l=std::countr_zero(todo);
                    const Raw now=load(p*width+l,j);
                    ++cost.reads;
                    if(j&&linked(prev[l],now,cost))mask|=Mask{1}<<l;
                    else prev[l]=now;
                }
            }
            selected+=std::popcount(mask);
            touched+=mask!=0;
        }
    }
    bool has(int i)const{return (masks[i/width]>>(i%width))&1u;}

    // Compact across pages, with no site padding in the last call.
    void dispatch(const auto& visit){
        Batch ids;
        int n=0;
        auto flush=[&]{
            ++batches;
            for(int k=0;k<n;++k)visit(int(ids[k]));
            n=0;
        };
        for(int p=0;p<pages;++p)for(Mask m=masks[p];m;m&=m-1){
            ids[n++]=std::uint16_t(p*width+std::countr_zero(m));
            if(n==width)flush();
        }
        if(n)flush();
        check(batches==(selected+width-1)/width,"soft batch extent");
    }
};

// Post-publication controls exercise the actual classifier and queue.
// At 0.5 the half spacing is 2^-11: 32 ulps is the excluded endpoint.
inline void controls(){
    Raw a{0x3800,0x3800,0x3800,0x3a00};
    Cost b;
    for(int k=0;k<4;++k){
        auto z=a;
        z[k]+=32;
        check(!linked(a,z,b)&&!linked(z,a,b),"soft band endpoint admitted");
        --z[k];
        check(linked(a,z,b)&&linked(z,a,b),"soft band interior lost");
    }
    auto z=a;
    z[4]=0x8000;
    check(!linked(z,a,b),"signed zero created a run");
    z[7]=0x3c00;
    check(linked(a,z,b),"point-only split missing");
    z[2]+=33;
    check(!linked(a,z,b),"point split bypassed paint barrier");

    // Cross page and batch boundaries. Put the last positive link at
    // the last pair, and put a disconnected A/B/A in the other lanes.
    Plan p([&](int i,int j){
        auto x=a;
        if(i<32||i==sweep::count-1){
            if(j==(i<32?1:steps-1))x[7]=0x3c00;
        }else if(j==1)x[3]+=32;
        return x;
    });
    int n=0;
    p.dispatch([&](int i){
        check(i==(n<32?n:sweep::count-1),"soft lane overwritten or reordered");
        ++n;
    });
    check(n==33&&p.selected==33&&p.batches==2&&p.touched==2&&!p.has(32),
          "soft tail or disconnected return");
    check(p.cost.reads==32*2+(sweep::count-32)*steps,"soft retired lanes reread");
    std::cout<<"sparseSoftControls endpoint=1 inside=1 point=1 zero=1 return=1 tail=1\n";
}

// All dense reads and reference comparisons below are audit only.
// Check the set independently, not just RGB: some links are invisible.
inline void verify(int r,int f,const nearby::Sample& s,const Plan& plan,
                   const soft::Bill& bill,const Output& out,const std::vector<V>& expected){
    check(expected.size()==out.size(),"soft reference extent");
    long linkedPairs=0,changed=0;
    for(int i=0;i<sweep::count;++i){
        auto prev=sweep::read(s.src.at(i,f,1)).screen;
        int links=0;
        for(int j=1;j<steps;++j){
            const auto next=sweep::read(s.src.at(i,f,2*j+1)).screen;
            links+=!(next==prev)&&soft::link(next,prev,64)>0;
            prev=next;
        }
        linkedPairs+=links;
        check(plan.has(i)==(links>0),"soft dispatch not exact");
        const auto stock=s.images[f].data[i].codes.base;
        changed+=!illumination_detail::same(stock,expected[i]);
        if(!illumination_detail::same(out[i],expected[i])){
            std::cerr<<"sparseSoftMismatch r="<<r<<" frame="<<200+f<<" site="<<i
                     <<" links="<<links<<std::endl;
            throw std::runtime_error("sparse soft base code bits");
        }
    }
    check(linkedPairs==bill.linked&&changed<=plan.selected,"soft link census");
    std::cout<<"sparseSoftExact r="<<r<<" frame="<<200+f<<" checked="<<out.size()
             <<" stockExact="<<sweep::count-plan.selected<<" changedFromStock="<<changed
             <<" links="<<linkedPairs<<" mismatches=0\n";
}

// Logical field payload, not cache traffic. Stock resolve is already
// paid by the caller; the soft replay below is additional, not free.
// CPU calls scan serially. Page and all-lane reservations model a
// concurrent allocation of its fixed arrays, not measured stack/RSS.
inline void report(int r,int f,const nearby::Sample& s,const Plan& p,const soft::Bill& b){
    const auto& d=p.cost;
    const int skipped=sweep::count-p.selected;
    constexpr size_t chain=steps*sizeof(soft::Run),lane=sizeof(soft::States)+chain;
    constexpr size_t fixed=sizeof(Plan)+sizeof(soft::Bill);
    constexpr size_t light=sizeof(V)+sizeof(double);
    constexpr int full=sweep::count*steps;
    const int replay=p.selected*steps;
    size_t resident=sizeof(s)-sizeof(s.src)+s.src.bytes();
    for(int g=0;g<2;++g)
        resident+=s.light[g].capacity()*sizeof(nearby::Lights)+s.images[g].data.capacity()*sizeof(Image::Site);
    std::cout<<"sparseSoftRoute r="<<r<<" frame="<<200+f<<" gain=64 reads="<<d.reads
             <<" input_B="<<d.reads*sizeof(Raw)<<" recordStride_B="<<sizeof(pqbeam::Record)
             <<" pairs="<<d.pairs<<" unequal="<<d.unequal<<" channelDeltas="<<d.deltas
             <<" tapChecks="<<d.tapChecks<<" mask_B="<<sizeof(p.masks)
             <<" listWritten_B="<<p.selected*sizeof(std::uint16_t)
             <<" selected="<<p.selected<<" stock="<<skipped<<" pageWidth="<<width
             <<" pages="<<pages<<" occupied="<<p.touched<<" compact="<<p.batches
             <<" compactSlots="<<p.batches*width<<" blanketSlots="<<sweep::count<<'\n';
    std::cout<<"sparseSoftReplay r="<<r<<" frame="<<200+f<<" steps="<<replay
             <<" raw_B="<<replay*sizeof(Raw)<<" light_B="<<replay*light<<" stock_B="<<skipped*sizeof(V)
             <<" output_B="<<sizeof(Output)<<" fullSteps="<<full<<" fullRaw_B="<<full*sizeof(Raw)
             <<" fullLight_B="<<full*light<<" runs="<<b.runs<<" views="<<b.views
             <<" linked="<<b.linked<<" chains="<<b.chains<<" buffered="<<b.buffered
             <<" longest="<<b.peakChain<<'\n';
    std::cout<<"sparseSoftStorage r="<<r<<" frame="<<200+f<<" twoFrameSample_B="<<resident
             <<" window_B="<<sizeof(Window)<<" queue_B="<<sizeof(Batch)<<" fixed_B="<<fixed
             <<" states_B="<<sizeof(soft::States)<<" chain_B="<<chain
             <<" serialBulk_B="<<fixed+std::max(sizeof(Window),sizeof(Batch)+(p.selected?lane:0))
             <<" occupiedChain_B="<<p.touched*width*chain<<" compactChain_B="<<p.batches*width*chain
             <<" fullChain_B="<<sweep::count*chain<<" compactLaneArrays_B="<<p.batches*width*lane
             <<" fullLaneArrays_B="<<sweep::count*lane<<'\n';
}
} // namespace sparse_soft_detail

inline void sparseSoft(int r,int f,const nearby::Sample& sample,const std::vector<V>& expected){
    using namespace sparse_soft_detail;
    check(f==0||f==1,"soft frame");
    Plan plan([&](int i,int j){return sample.src.at(i,f,2*j+1).raw;});

    // With no positive run boundary, scan flushes singleton chains
    // in chronological order. Raw adds scale by exactly one, n is
    // the exact integer length <=24, and shade uses TimeRuns' same
    // transfer and duration. Opaque runs ignore light in both. Thus
    // even A/B/A is stock here, not merely close after quantization.
    Output out;
    for(int i=0;i<sweep::count;++i)
        if(!plan.has(i))out[i]=sample.images[f].data[i].codes.base;
    soft::Bill bill;
    plan.dispatch([&](int i){
        soft::States states;
        for(int j=0;j<steps;++j)states[j]=sweep::read(sample.src.at(i,f,2*j+1)).screen;
        out[i]=soft::scan(states,sample.light[f][i],64,bill);
    });
    report(r,f,sample,plan,bill);

    // No reference input participates in routing, gathering or output.
    if(!r&&!f)sparse_soft_detail::controls();
    sparse_soft_detail::verify(r,f,sample,plan,bill,out,expected);
}
} // namespace room::refine
