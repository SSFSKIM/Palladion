#pragma once
// Private progressive Screen experiment. The selector sees exactly
// one pilot, never the other frame, dense controls or a rendered error.
#include "holdout_score.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace pqrefine {
namespace metric {
using pqhold::score_detail::require;
using pqhold::score_detail::Stat;
using pqhold::score_detail::Sample;
using pqhold::RGB;
using Image=std::span<const RGB>;
using Flags=std::span<const std::uint8_t>;
constexpr int width=1920,height=1080,count=width*height,blocks=count/16;
inline int block(int x,int y){return (y/4)*(width/4)+x/4;}

struct Policy {
    std::size_t queries=0,rawReads=0,selected=0,wide=0;
    template<class Pilot>
    bool changed(const Pilot& p,std::size_t i){
        ++queries;
        // OR of the seven adjacent exact change flags is equivalent to
        // any packed tuple differing from the first, even on a return.
        if constexpr(requires{p.varied(i);})return p.varied(i);
        else{
            auto first=p.raw(0,i);
            ++rawReads;
            for(int j=1;j<8;++j){
                ++rawReads;
                if(p.raw(j,i)!=first)return true;
            }
            return false;
        }
    }
    template<int W,int H>
    void select(const auto& p,std::span<std::uint8_t> mask){
        static_assert(W%64==0&&H%4==0);
        require(mask.size()==W*H/16,"wrong progressive mask extent");
        for(int y=0;y<H;y+=4)for(int tile=0;tile<W;tile+=64){
            bool touched=false;
            for(int x=tile;x<tile+64;x+=4){
                bool active=false;
                for(int dy=0;dy<4&&!active;++dy)for(int dx=0;dx<4;++dx)
                    if(changed(p,std::size_t(y+dy)*W+x+dx)){active=true;break;}
                mask[(y/4)*(W/4)+x/4]=std::uint8_t(active);
                touched|=active;selected+=active;
            }
            wide+=touched;
        }
    }
};

// The same spatial and temporal cohorts for all three policies. An
// endpoint seam is a neighbour pair across a mask boundary. A jump
// seam is the union of those pairs in either endpoint, counted once.
struct Regions {
    Stat jump[4],x[3],y[3];
    void add(const pqhold::Score& s,int i,int j,int state,Flags mask){
        const auto& here=s.at(i,j);
        jump[state].add(i,j,here.delta(2));
        auto edge=[&](int a,int b,Stat* axis){
            auto m=block(a,b);
            int diff=state^(2*mask[m]+mask[blocks+m]);
            if(!diff)return;
            const auto& prev=s.at(a,b);
            for(int k=0;k<3;++k)
                if(k==2||(diff&(2>>k)))axis[k].add(a,b,here.delta(k)-prev.delta(k));
        };
        if(i&&i%4==0)edge(i-1,j,x);
        if(j&&j%4==0)edge(i,j-1,y);
    }
    void print(const char* label)const{
        const char* group[]{"low-low","low-high","high-low","high-high"};
        long total=0;
        for(int k=0;k<4;++k){jump[k].print(label,"jump",group[k]);total+=jump[k].n;}
        require(total==count,"incomplete progressive jump cohorts");
        const char* term[]{"first","second","jump"};
        for(int k=0;k<3;++k){
            x[k].print(label,term[k],"seamX");
            y[k].print(label,term[k],"seamY");
        }
    }
};

inline void compare(const char* label,Image image,Image ref,Flags mask,RGB bg){
    pqhold::Score s;
    Regions r;
    for(int i=0;i<count;++i){
        int x=i%width,y=i/width,k=block(x,y);
        s.add(x,y,image[i],image[i+count],ref[i],ref[i+count],bg);
        r.add(s,x,y,2*mask[k]+mask[k+blocks],mask);
    }
    s.finish(label);
    r.print(label);
}

// Isolate the cost of leaving sites at pilot rate from the error of
// uniform 24mid itself. Score the mixed-vs-uniform jump directly: two
// omitted corrections can cancel, so their RMS values cannot be added.
struct Switches {
    long transitions=0,introduced=0,erased=0,stableRef=0;
    Stat low[2],mixedGap,switchedGap;
    // pilotJump = later vs earlier, first and last = mixed vs 24mid.
    void add(int x,int y,bool a,bool b,const Sample& pilotJump,const Sample& first,
             const Sample& last,bool staticReference){
        if(!a)low[0].add(x,y,first.error);
        if(!b)low[1].add(x,y,last.error);
        const auto gap=last.error-first.error;
        mixedGap.add(x,y,gap);
        if(a==b)return;
        ++transitions;switchedGap.add(x,y,gap);
        bool p=pilotJump.test!=pilotJump.ref;
        bool q=first.ref!=last.ref;
        bool m=first.test!=last.test;
        introduced+=!p&&!q&&m;
        erased+=p&&q&&!m;
        stableRef+=!p&&!q&&m&&staticReference;
    }
};
// Diagnostic only, after every arm is sealed. Model adding one 4x4
// ring to the pilot mask without consulting any reference to select it.
// This is an error and sample-count comparison, not replay work.
inline bool neighbour(Flags mask,int x,int y){
    for(int j=std::max(0,y-1);j<=std::min(height/4-1,y+1);++j)
        for(int i=std::max(0,x-1);i<=std::min(width/4-1,x+1);++i)
            if(mask[j*(width/4)+i])return true;
    return false;
}

inline void halo(Image pilot,Image full24,Image reference,Flags flags){
    Stat gap[3],error[3];
    std::array<std::size_t,2> selected{},added{};
    Switches switches;
    for(int y=0;y<height;y+=4)for(int x=0;x<width;x+=4){
        bool high[2];
        for(int f=0;f<2;++f){
            auto mask=flags.subspan(f*blocks,blocks);
            high[f]=neighbour(mask,x/4,y/4);
            require(!mask[block(x,y)]||high[f],"lost refinement seed");
            selected[f]+=high[f];
            added[f]+=high[f]&&!mask[block(x,y)];
        }
        for(int j=y;j<y+4;++j)for(int i=x;i<x+4;++i){
            const int p=j*width+i,q=p+count;
            const auto& a=high[0]?full24[p]:pilot[p];
            const auto& b=high[1]?full24[q]:pilot[q];
            const Sample ga(a,full24[p]),gb(b,full24[q]);
            const Sample ea(a,reference[p]),eb(b,reference[q]);
            gap[0].add(i,j,ga.error);gap[1].add(i,j,gb.error);
            gap[2].add(i,j,gb.error-ga.error);
            error[0].add(i,j,ea.error);error[1].add(i,j,eb.error);
            error[2].add(i,j,eb.error-ea.error);
            switches.add(i,j,high[0],high[1],{pilot[q],pilot[p]},ga,gb,ea.ref==eb.ref);
        }
    }
    std::cout<<"refineHalo model=1 blocks="<<selected[0]+selected[1]
             <<" added="<<added[0]+added[1]<<" switches="<<switches.transitions
             <<" introducedStatic="<<switches.stableRef<<" erased="<<switches.erased<<'\n';
    const char* field[]{"first","second","jump"};
    for(int k=0;k<3;++k){
        gap[k].print("halo-24mid",field[k],"full");
        error[k].print("halo",field[k],"full");
    }
}
} // namespace metric

inline void selectMask(const auto& p,std::span<std::uint8_t> mask){
    metric::Policy work;
    work.select<metric::width,metric::height>(p,mask);
    std::cout<<"refineMask blocks="<<mask.size()<<" selected="<<work.selected
             <<" pixels="<<16*work.selected<<" wideTiles="<<work.wide
             <<" testedPixels="<<work.queries<<" rawReads="<<work.rawReads
             <<" variedQueries="<<(work.rawReads?0:work.queries)
             <<" maskWrite_B="<<mask.size()<<'\n';
}

inline void score(metric::Image pilot,metric::Image mixed,metric::Image full24,metric::Image ref64,
                  metric::Flags maskPair,pqhold::RGB background){
    namespace m=metric;
    constexpr int n=m::count,b=m::blocks;
    m::require(pilot.size()==2*n&&mixed.size()==2*n&&full24.size()==2*n&&
               ref64.size()==2*n&&maskPair.size()==2*b,"progressive score pair extent");
    for(auto v:maskPair)m::require(v<=1,"nonbinary rate mask");
    auto precision=std::cout.precision();
    std::cout<<std::setprecision(15);
    m::compare("8mid",pilot,ref64,maskPair,background);
    m::compare("mixed",mixed,ref64,maskPair,background);
    m::compare("24mid",full24,ref64,maskPair,background);
    m::Switches s;
    for(int i=0;i<n;++i){
        int x=i%m::width,y=i/m::width,k=m::block(x,y);
        s.add(x,y,maskPair[k],maskPair[k+b],{pilot[i+n],pilot[i]},
              {mixed[i],full24[i]},{mixed[i+n],full24[i+n]},
              pqhold::score_detail::p6(ref64[i])==pqhold::score_detail::p6(ref64[i+n]));
    }
    s.low[0].print("mixed-24mid","first","unselected");
    s.low[1].print("mixed-24mid","second","unselected");
    s.mixedGap.print("mixed-24mid","jump","full");
    s.switchedGap.print("mixed-24mid","jump","switch");
    std::cout<<"refineSwitch pixels="<<s.transitions<<" blocks="<<s.transitions/16
             <<" movingOnlyMixed="<<s.introduced<<" movingOnlyMixedStatic64="<<s.stableRef
             <<" staticOnlyMixed="<<s.erased<<'\n';
    m::halo(pilot,full24,ref64,maskPair);
    std::cout.precision(precision);
}

inline void scoreControls(){
    pqhold::scoreControls();
    std::vector<uint8_t> edge(metric::blocks);
    edge[0]=1;
    edge.back()=1;
    metric::require(metric::neighbour(edge,1,1)&&!metric::neighbour(edge,2,0)&&
                    !metric::neighbour(edge,479,0)&&metric::neighbour(edge,478,268),
                    "halo boundary or recursive expansion");
    namespace m=metric;
    // The last lane of a 4x4 cell changes only point alpha and returns;
    // another across a 64-column boundary changes at the final sample.
    struct Pilot {
        std::array<std::uint16_t,8> raw(int j,std::size_t i)const{
            std::array<std::uint16_t,8> r{};
            r[3]=0x3c00;
            if(i==3*128+63&&j==2)r[7]=0x3c00;
            if(i==4*128+64&&j==7)r[0]=0x3800;
            return r;
        }
    };
    std::array<std::uint8_t,64> mask;
    mask.fill(2);
    m::Policy p;
    p.select<128,8>(Pilot{},mask);
    for(int k=0;k<64;++k)m::require(mask[k]==(k==15||k==48),"rate block or halo drift");
    m::require(p.selected==2&&p.wide==2,"rate count drift");
    struct Indexed {
        bool varied(std::size_t i)const{return i==3*128+63||i==4*128+64;}
    };
    std::array<std::uint8_t,64> other{};
    m::Policy indexed;
    indexed.select<128,8>(Indexed{},other);
    m::require(mask==other&&indexed.rawReads==0&&indexed.queries==p.queries,
               "indexed policy changed support");
    m::Switches s;
    pqhold::RGB a{10,0,0},b{12,0,0};
    s.add(0,0,false,true,{a,a},{a,b},{b,b},true);
    s.add(4,0,true,false,{a,b},{a,a},{a,b},false);
    m::require(s.transitions==2&&s.introduced==1&&s.stableRef==1&&s.erased==1&&
               s.switchedGap.different==2&&s.switchedGap.sse==8,"switched motion control");
    std::cout<<"refineScoreControls pointOnly=1 return=1 last=1 boundary=1 switch=1\n";
}
} // namespace pqrefine
