#pragma once
// Japanese Classroom by NovaZeeke, Mitsuba adaptation by Benedikt Bitterli,
// CC BY 3.0. Preserve 01fd2283d:perf/c11/library/classroom/LICENSE.txt.
// Private R15 feasibility audit only. No geometry, colour or material ID
// is used to choose the representation. Include after response.h.
#include <bit>
#include <cstdint>
#include <limits>
#include <vector>

namespace room::space {
namespace exact_detail {
using Word=std::uint64_t;
using Bytes=std::vector<std::uint8_t>;
static_assert(sizeof(double)==8&&std::numeric_limits<double>::is_iec559);
constexpr Word fraction=(Word{1}<<52)-1;
inline Word bits(double x){return std::bit_cast<Word>(x);}
inline double number(Word x){return std::bit_cast<double>(x);}

inline void put(Bytes& b,Word n,int count){
    for(int i=0;i<count;++i){b.push_back(std::uint8_t(n));n>>=8;}
    check(n==0,"short response field");
}
inline Word get(const Bytes& b,std::size_t start,int count){
    Word n=0;
    for(int i=0;i<count;++i)n|=Word(b.at(start+i))<<(8*i);
    return n;
}

// Exact real mass is k/60. Four .25 lanes sum exactly within each
// pose. Along any term's path there is one rounded clock weight, one
// multiply and at most seven nontrivial additions. All terms are
// nonnegative. Relative error <= gamma_9; including the final k/60
// division in the predictor, a signed 5-bit ULP residual suffices.
// Verify rather than silently round if the summation contract changes.
struct Mass {
    int k,offset;
    explicit Mass(double m):k(int(std::lround(60*m))),offset(0){
        check(k>=1&&k<=60,"not positive R15 support");
        Word a=bits(m),b=bits(k/60.);
        check(a>=b-16&&a<=b+15,"outside R15 mass bound");
        offset=a>=b?int(a-b):-int(b-a);
    }
    static double recover(int k,int d){
        check(k>=1&&k<=60,"bad response numerator");
        Word b=bits(k/60.);
        return number(d>=0?b+Word(d):b-Word(-d));
    }
};
struct Value {double m,g;};

// Plain baseline: 11 mass bits in two bytes, 64 gain bits verbatim.
inline void plain(Bytes& out,Mass m,double g){
    put(out,Word(m.k)|Word(m.offset+16)<<6,2);
    put(out,bits(g),8);
}
inline Value readPlain(const Bytes& b,std::size_t at){
    Word code=get(b,at,2);
    return {Mass::recover(int(code&63),int(code>>6)-16),number(get(b,at+2,8))};
}

// Common word: gain significand 52 | numerator 6 | mass offset 3 |
// relative exponent 3. Zero means no direct light. Seven escapes to
// two more bytes for arbitrary exponent (including subnormal) and
// the wide offset. No exponent prediction table or exception map.
inline void compact(Bytes& out,Mass m,double g){
    Word u=bits(g);
    check(std::isfinite(g)&&!(u>>63),"invalid gain bits");
    int exponent=int(u>>52);
    int diff=int(bits(m.k/60.)>>52)-exponent;
    bool shortCode=m.offset>=-4&&m.offset<=3&&(u==0||(diff>=1&&diff<=6));
    Word header=(u&fraction)|(Word(m.k)<<52);
    if(shortCode){
        header|=Word(m.offset+4)<<58;
        if(u)header|=Word(diff)<<61;
        put(out,header,8);
    }else{
        put(out,header|(Word{7}<<61),8);
        put(out,Word(exponent)|(Word(m.offset+16)<<11),2);
    }
}
inline Value readCompact(const Bytes& b,std::size_t& at){
    Word header=get(b,at,8);
    at+=8;
    int k=int((header>>52)&63),tag=int(header>>61);
    int d=int((header>>58)&7)-4,exponent=0;
    if(tag==7){
        Word tail=get(b,at,2);
        at+=2;
        d=int(tail>>11)-16;
        exponent=int(tail&2047);
    }else if(tag){
        exponent=int(bits(k/60.)>>52)-tag;
    }
    return {Mass::recover(k,d),number((header&fraction)|(Word(exponent)<<52))};
}
inline bool same(Value a,Value b){return bits(a.m)==bits(b.m)&&bits(a.g)==bits(b.g);}
inline bool controls(){
    // Exercise zero, the short path, exponent underflow, both ends of
    // the offset range and a record after escapes without a side index.
    const Value cases[]={{1,0},{.5,.0625},{1./60,std::numeric_limits<double>::denorm_min()},
                         {number(bits(.5)-16),.1},{number(bits(.5)+15),.1},
                         {number(bits(1.)-1),.123}};
    Bytes packed,raw;
    for(auto v:cases){
        Mass m(v.m);
        compact(packed,m,v.g);plain(raw,m,v.g);
    }
    std::size_t i=0,j=0;
    for(auto v:cases){
        check(same(v,readCompact(packed,i))&&same(v,readPlain(raw,j)),"response fixture");
        j+=10;
    }
    check(i==packed.size()&&i==54&&j==raw.size(),"escape framing");
    return true;
}
} // namespace exact_detail

struct ExactBill {
    exact_detail::Bytes mask,packed,raw;
    long pixels=0,updates=0,noncanonical=0,zeroGain=0,escapes=0;
    long mismatch=0;
    double scene=0,film=0;

    void add(const World& world,const Light& l){
        static const bool tested=exact_detail::controls();
        check(tested,"response framing control");
        // One support bit per key in the tested pair's known slice order.
        // No dependence on whether THIS colour happens to change a byte.
        int bit=int(pixels++%8);
        if(bit==0)mask.push_back(0);
        if(l.target==0){
            check(l.gain==0&&peak(l.base-l.edit)==0,"missing response support");
            return;
        }
        mask.back()|=std::uint8_t(1u<<bit);
        ++updates;
        exact_detail::Mass mass(l.target);
        noncanonical+=mass.offset!=0;zeroGain+=l.gain==0;
        auto start=packed.size(),pos=start;
        exact_detail::plain(raw,mass,l.gain);
        exact_detail::compact(packed,mass,l.gain);
        exact_detail::Value original{l.target,l.gain},v=exact_detail::readCompact(packed,pos);
        escapes+=pos-start==10;
        check(pos==packed.size()&&exact_detail::same(v,original)&&
              exact_detail::same(exact_detail::readPlain(raw,raw.size()-10),original),
              "changed response bits");
        Light copy=l;
        copy.target=v.m;copy.gain=v.g;
        V recomposed=relit(world,copy);
        scene=std::max(scene,peak(recomposed-l.edit));
        V a=display(recomposed,l.alpha),b=display(l.edit,l.alpha);
        film=std::max(film,peak(a-b));
        mismatch+=lighting::differs(a,b);
    }
    void print(const char* name)const{
        std::size_t at=0;
        long count=0;
        for(long i=0;i<pixels;++i)if(mask.at(i/8)&(1u<<(i%8))){
            auto q=exact_detail::readCompact(packed,at);
            check(exact_detail::same(q,exact_detail::readPlain(raw,10*count)),"misaligned responses");
            ++count;
        }
        check(count==updates&&at==packed.size()&&long(raw.size())==10*updates&&
              long(at)==8*updates+2*escapes,"response byte accounting");
        std::cout<<"lossless "<<name<<" pixels="<<pixels<<" updates="<<updates
                 <<" offGridBits="<<noncanonical<<" zeroGain="<<zeroGain
                 <<" escapes="<<escapes<<" escapeRate="<<(updates?double(escapes)/updates:0.)
                 <<" maskBytes="<<mask.size()<<" compactBytes="<<packed.size()
                 <<" plainBytes="<<raw.size()<<" doubleMaskBits="<<8*(16*updates+mask.size())
                 <<" plainMaskBits="<<8*(raw.size()+mask.size())
                 <<" plainTightMaskBits="<<8*((75*updates+7)/8+mask.size())
                 <<" compactMaskBits="<<8*(packed.size()+mask.size())
                 <<" compactAddressBits="<<8*(packed.size()+3*updates)
                 <<" scene="<<scene<<" film="<<film<<" mismatch8="<<mismatch<<'\n';
    }
};
} // namespace room::space
