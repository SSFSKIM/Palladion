#pragma once
// Fixed AgX view, one frame and one rate. The key is the exact input to
// film AFTER the ordered weighted sum and division. No persistent donor.
namespace room::refine {
template<unsigned N> class Tiny {
    static_assert(N>0&&N<=64&&std::has_single_bit(N));
    using Key=std::array<uint64_t,3>;
    static_assert(sizeof(V)==sizeof(Key));
    struct Entry {Key input;V result;};
    std::array<Entry,N> table;
    uint64_t valid=0;
    size_t calls=0,hits=0,collisions=0,differentEdit=0;
    unsigned last=0;

    // Adjacent representable means are distinct; mixing the low bits
    // matters even for the same material. A collision just costs a view.
    static unsigned slot(const Key& k){
        const auto x=k[0]^std::rotl(k[1],21)^std::rotl(k[2],42);
        if constexpr(N==1)return 0;
        else return unsigned((x*0x9e3779b97f4a7c15ULL)>>(64-std::countr_zero(N)));
    }
    friend void tinyControls();
public:
    size_t matches()const{return hits;}
    V operator()(V input){
        const auto key=std::bit_cast<Key>(input);
        // TimeRuns invokes in pairs, base then auxiliary material.
        // Do not let the second (audit) colour populate the table.
        if((calls++)&1){
            if(table[last].input==key)return table[last].result;
            ++differentEdit;
            return ink::transfer_detail::film(input);
        }
        last=slot(key);
        Entry& e=table[last];
        const auto bit=uint64_t{1}<<last;
        if(valid&bit){
            if(e.input==key){++hits;return e.result;}
            ++collisions;
        }
        valid|=bit;
        e={key,ink::transfer_detail::film(input)};
        return e.result;
    }
    void report(int r,int f,int n,const ink::TimeBill& bill,const char* path)const{
        const size_t total=calls/2,miss=total-hits;
        check(calls==2*size_t(bill.views)&&miss==collisions+std::popcount(valid),
              "tiny film accounting");
        std::cout<<"tinyView path="<<path<<" r="<<r<<" frame="<<200+f<<" n="<<n
                 <<" slots="<<N<<" storage_B="<<sizeof(*this)<<" base="<<total
                 <<" hits="<<hits<<" fresh="<<miss<<" evictions="<<collisions
                 <<" keyCompare_B="<<(hits+collisions)*sizeof(Key)
                 <<" write_B="<<miss*sizeof(Entry)<<" hitValue_B="<<hits*sizeof(V)
                 <<" auxiliaryFresh="<<differentEdit<<" audit8PerColour="<<bill.audit8.views<<'\n';
    }
};

inline void tinyControls(){
    Tiny<1> t;
    const V a{.15,3.,.0625},b{.15,std::nextafter(3.,4.),.0625};
    auto apply=[&](V x){
        check(illumination_detail::same(t(x),ink::transfer_detail::film(x)),"tiny value drift");
    };
    for(V x:{a,b,a,a,b,b,a,a})apply(x);
    check(t.hits==1&&t.differentEdit==1&&t.collisions==2,"tiny ULP or auxiliary alias");
    std::cout<<"tinyControls oneSlot=1 forcedCollisions=2 nextafter=1 alternate=1\n";
}
} // namespace room::refine
