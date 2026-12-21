#pragma once
// Private exact eight-step Screen resolve for endpoints the source
// certified fully opaque. The caller still selects the opening pick.
namespace room::scatter {
class OpaqueFilm {
    friend void opaqueControls();
    using Word=std::uint64_t;
    struct Entry {Word key;double value;};
    std::array<Entry,256> table{};
    size_t endpoints=0,starts=0,runs=0,single=0,merged=0;
    size_t selfChecks=0,extraAdds=0;
    size_t linear=0,hits=0,fresh=0,evictions=0;

    // Decoding is separable. Share across channels, not just identical
    // RGB triples. Leave the cheap linear branch (including -0) alone.
    double channel(double x){
        namespace t=ink::transfer_detail;
        if(x<=.04045){++linear;return t::decode({x,0,0}).x;}
        // Expanded binary16: mix the high bits. Zero is an impossible
        // nonlinear key. A collision only replaces a memoized operand.
        const Word key=std::bit_cast<Word>(x);
        auto& e=table[((key>>42)*0x9e3779b97f4a7c15ULL)>>56];
        if(e.key==key){++hits;return e.value;}
        evictions+=e.key!=0;++fresh;
        e={key,t::decode({x,0,0}).x};
        return e.value;
    }

public:
    ink::Value resolve(const Source& src,size_t i,int f){
        unsigned mask=src.rawStarts(i,f);
        check((mask&1)&&mask<256,"invalid opaque run starts");
        auto read=[&](int j){
            ++starts;
            auto s=src.read(i,f,j).screen;
            check(s.a==1,"visible pose in opaque film");
            return s;
        };
        ink::State state=read(0);
        int begin=0;
        const size_t before=runs;
        V sum{};
        auto close=[&](int end){
            V rgb{channel(state.o.x),channel(state.o.y),channel(state.o.z)};
            int length=end-begin;
            // Alpha validation alone doesn't rule out a NaN point tap.
            // Such an identical held record starts a new stock run on
            // every visit. Share its decode, not its ordered additions.
            selfChecks+=length>1;
            if(length>1&&!(state==state)){
                runs+=length;extraAdds+=length-1;
                for(int j=0;j<length;++j)sum+=rgb*(1./8);
            }else{
                ++runs;
                sum+=rgb*(length/8.);
            }
        };
        // Keep the first paint on numeric equality (signed zero), but split even when
        // ONLY point alphas changed: regrouping alters rounded sums.
        for(mask&=~1u;mask;mask&=mask-1){
            int j=std::countr_zero(mask);
            const auto next=read(j);
            if(next==state){++merged;continue;}
            close(j);
            begin=j;state=next;
        }
        close(8);
        single+=runs==before+1;++endpoints;
        return {sum,sum};
    }

    void print(const char* label)const{
        check(starts+extraAdds==runs+merged&&starts<=8*endpoints&&runs>=endpoints&&
              linear+fresh+hits==3*(runs-extraAdds),"opaque film accounting");
        std::cout<<"opaqueFilm stage="<<label<<" endpoints="<<endpoints
            <<" steps="<<8*endpoints<<" reads="<<starts<<" comparisons="<<starts-endpoints
            <<" selfChecks="<<selfChecks<<" extraAdds="<<extraAdds
            <<" merged="<<merged<<" runs="<<runs<<" single="<<single
            <<" linearChannels="<<linear<<" powerHits="<<hits<<" powerFresh="<<fresh
            <<" evictions="<<evictions<<" table_B="<<sizeof(table)<<" total_B="<<sizeof(*this)
            <<" keyRead_B="<<(hits+fresh)*sizeof(Word)<<" valueRead_B="<<hits*sizeof(double)
            <<" write_B="<<fresh*sizeof(Entry)<<" encodes=0\n";
    }
};

inline void opaqueControls(){
    pqbeam::Site site{};
    for(auto& r:site.steps)r.raw={0x3800,0x3800,0x8000,0x3c00,0,0,0,0};
    site.steps[0].raw[2]=0; // raw change at 1 must NOT split
    for(int j:{2,3})site.steps[j].raw[7]=0x3c00; // split then return
    for(int j=6;j<16;++j)site.steps[j].raw[0]=0x3801;
    site.steps[8].owner=7; // same raw as 7; force new exposure
    site.steps[9].type=pqbeam::Type::Boundary;
    site.steps[9].edges={{{1,0},{1,1},.5}};
    Source src;
    src.reserve(3);src.put(site,0,0xffff);
    site.y=1;
    for(int j=0;j<8;++j)site.steps[j].raw[1]=std::uint16_t(0x3400+j);
    site.steps[15].raw[3]=0x3bff; // one visible pose at the very end
    src.put(site,1,0xffff);
    site.y=2;
    for(auto& r:site.steps)r.raw={0x3800,0x3801,0x3400,0x3c00,0,0,0,0x7e00};
    src.put(site,2,0xffff);
    OpaqueFilm film;
    ink::RunBill bill;
    auto compare=[&](size_t i,int f){
        ink::Runs stock;
        for(int j=0;j<8;++j)stock.add(src.read(i,f,j).screen,{},bill);
        (void)stock.finish(bill);
        auto got=film.resolve(src,i,f);
        check(revision::same(got.base,stock.closedBase)&&revision::same(got.edit,stock.closedEdit),
              "opaque linear drift");
    };
    compare(0,0);compare(0,1);compare(1,0);compare(2,0);
    check(film.runs==size_t(bill.runs)&&film.merged==1&&film.single==1&&film.hits&&
          film.extraAdds==7&&revision::same(film.channel(-0.),-0.),"opaque split or cache drift");
    bool rejected=false;
    try{(void)OpaqueFilm{}.resolve(src,1,1);}catch(const std::runtime_error&){rejected=true;}
    check(rejected,"opaque film accepted a visible pose");
    // More distinct nonlinear inputs than slots, all valid half words.
    for(unsigned j=0;j<=256;++j){
        const double x=double(std::bit_cast<_Float16>(std::uint16_t(0x3800+j)));
        check(revision::same(film.channel(x),ink::transfer_detail::decode({x,x,x}).x),
              "opaque decode collision");
    }
    check(film.evictions>0,"opaque collision control missed");
    std::cout<<"opaqueControls pointSplit=1 signedZero=1 nanTap=1 carry=1 allStarts=1 visibleRejected=1 collision=1\n";
}
} // namespace room::scatter
