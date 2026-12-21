#pragma once
// Private six-frame Screen comparison. Keep two previous pictures
// per schedule, not six. Input is the widened float output of Fold.
#include "holdout_score.h"
#include <bit>
#include <limits>
#include <memory>
#include <span>

namespace pqcadence {
namespace detail {
using pqhold::RGB;
using pqhold::score_detail::Delta;
using pqhold::score_detail::Stat;
using pqhold::score_detail::require;
using Image=std::span<const RGB>;
using Picture=std::array<std::array<float,3>,3>; // 8mid, 24mid, 64mid
constexpr const char* arm[]{"8mid","24mid"};
constexpr int frames=6;

struct History {
    Picture previous[2]{};
    // Five bits per arm and channel. Bit j means the signed error
    // changed sign from endpoint j to j+1, with neither endpoint zero.
    std::uint32_t flips=0;
};
inline float store(double x){
    require(x>=0&&x<=255,"cadence needs finite display codes");
    float v=float(x);
    require(std::bit_cast<std::uint64_t>(double(v))==std::bit_cast<std::uint64_t>(x),
            "cadence input does not round-trip as float");
    return v;
}
struct Reading {
    const Picture& code;
    int byte[3][3];
    explicit Reading(const Picture& p):code(p){
        for(int a=0;a<3;++a)for(int c=0;c<3;++c)
            byte[a][c]=int(std::floor(p[a][c]+.5f));
    }
    Delta error(int a)const{
        Delta d;
        for(int c=0;c<3;++c){
            d.code[c]=double(code[a][c])-code[2][c];
            d.byte[c]=byte[a][c]-byte[2][c];
        }
        return d;
    }
};
template<class T> inline T relief(T l,T m,T r){
    if(m>l&&m>r)return m-std::max(l,r);
    if(m<l&&m<r)return m-std::min(l,r);
    return 0;
}
inline int magnitude(const Delta& d){
    return std::max({std::abs(d.byte[0]),std::abs(d.byte[1]),std::abs(d.byte[2])});
}

// Turns are channel observations, not pixels. A genuine peak in both
// streams is not spurious, even when its amplitude is not quite right.
struct Turns {
    long ref=0,same=0,missing=0,extra=0,opposite=0,flatExtra=0,extraOver1=0,missingOver1=0;
    void add(int actual,int truth,bool flat){
        ref+=truth!=0;
        if(truth&&actual){
            same+=truth*actual>0;opposite+=truth*actual<0;
        }else if(actual){
            ++extra;flatExtra+=flat;extraOver1+=std::abs(actual)>1;
        }else if(truth){
            ++missing;missingOver1+=std::abs(truth)>1;
        }
    }
    void print(int a,int centre)const{
        require(ref==same+missing+opposite,"cadence turn partition");
        std::cout<<"cadenceTurns "<<arm[a]<<" centre="<<centre<<" ref="<<ref
                 <<" same="<<same<<" missing="<<missing<<" missingOver1="<<missingOver1
                 <<" extra="<<extra<<" extraOver1="<<extraOver1<<" flatExtra="<<flatExtra
                 <<" opposite="<<opposite<<'\n';
    }
};

enum Metric { Value,Jump,Second,Contrast,Dx,Dy,Metrics };
constexpr const char* name[]{"value","jump","second","contrast","secondDx","secondDy"};
struct Window {
    Stat stat[Metrics];
    Turns turns;
    // Raw three-frame signal at the largest continuous second residual.
    // Retain both candidates so the peak's other arm is observable too.
    std::array<Picture,3> witness{};
};
struct Repeat {
    long channels=0,any=0,multiple=0,alternating=0,allFive=0;
    void add(unsigned bits){
        ++channels;any+=bits!=0;multiple+=std::popcount(bits)>=2;
        alternating+=(bits&(bits>>1))!=0;allFive+=bits==31;
    }
};
struct Change {
    long better=0,worse=0,tie=0;
    int regression=0,x=0,y=0;
    void add(int i,int j,int lo,int hi){
        better+=hi<lo;worse+=hi>lo;tie+=hi==lo;
        if(hi-lo>regression){regression=hi-lo;x=i;y=j;}
    }
};

inline void print(int a,Metric k,int id,const Stat& s,int peakId,int byteId){
    require(s.n>0,"empty cadence measurement");
    std::cout<<"cadenceScore "<<arm[a]<<" "<<name[k]<<" id=";
    if(id<0)std::cout<<"all";else std::cout<<id;
    std::cout<<" n="<<s.n<<" sse="<<s.sse<<" rms="<<std::sqrt(s.sse/(3*s.n))
             <<" peak="<<std::abs(s.peak)<<" signed="<<s.peak
             <<" at="<<(s.peak==0?-1:peakId)<<","<<s.x<<","<<s.y<<","<<"RGB"[s.channel]
             <<" different="<<s.different<<" over1="<<s.over1
             <<" rmsByte="<<std::sqrt(s.byteSse/(3*s.n))<<" signedByte="<<s.bytePeak
             <<" atByte="<<(s.bytePeak==0?-1:byteId)<<","<<s.bx<<","<<s.by<<","<<"RGB"[s.bchannel]<<'\n';
}

template<int W,int H> class Stream {
    static_assert(W>1&&H>1);
    static constexpr int pixels=W*H;
    using Row=std::array<Delta,2>;
    static constexpr std::size_t payload=sizeof(History)*pixels+sizeof(Row)*W;
    static_assert(payload<152u*1024*1024);
    std::unique_ptr<History[]> history=std::make_unique<History[]>(pixels);
    std::unique_ptr<Row[]> above=std::make_unique<Row[]>(W);
    int first=0,used=0;
    Window data[2][frames]{};
    Change comparison[frames]{};
    Repeat recurrence[2]{};
    friend void test();

    void collect(int i,int j,History& h,const Reading& l,const Reading& m,const Reading& r,
                 Row& left){
        int mag[2]{};
        for(int a=0;a<2;++a){
            auto& current=data[a][used];
            auto e=r.error(a);
            current.stat[Value].add(i,j,e);
            if(!used)continue;
            auto prev=m.error(a);
            auto velocity=e-prev;
            current.stat[Jump].add(i,j,velocity);
            for(int c=0;c<3;++c){
                int shift=5*(3*a+c);
                if(prev.byte[c]*e.byte[c]<0)h.flips|=1u<<(shift+used-1);
                if(used==frames-1)recurrence[a].add((h.flips>>shift)&31u);
            }
            if(used<2)continue;
            auto& centre=data[a][used-1];
            // Differentiate the signed residual, not the candidate
            // alone or the magnitude of its first difference.
            auto second=velocity-(prev-l.error(a));
            mag[a]=magnitude(second);
            auto& stat=centre.stat[Second];
            double before=stat.peak;
            stat.add(i,j,second);
            if(stat.peak!=before)centre.witness={l.code,m.code,r.code};
            if(i)centre.stat[Dx].add(i-1,j,second-left[a]);
            if(j)centre.stat[Dy].add(i,j-1,second-above[i][a]);
            left[a]=above[i][a]=second;
            Delta contrast;
            for(int c=0;c<3;++c){
                auto continuous=[&](int t){
                    return relief<double>(l.code[t][c],m.code[t][c],r.code[t][c]);
                };
                int actual=relief(l.byte[a][c],m.byte[a][c],r.byte[a][c]);
                int truth=relief(l.byte[2][c],m.byte[2][c],r.byte[2][c]);
                centre.turns.add(actual,truth,l.byte[2][c]==m.byte[2][c]&&m.byte[2][c]==r.byte[2][c]);
                contrast.code[c]=continuous(a)-continuous(2);
                contrast.byte[c]=actual-truth;
            }
            centre.stat[Contrast].add(i,j,contrast);
        }
        if(used>=2)comparison[used-1].add(i,j,mag[0],mag[1]);
    }
public:
    void frame(int id,Image low,Image high,Image reference){
        require(id>=0&&id<=std::numeric_limits<int>::max()-frames&&used<frames&&
                (!used||id==first+used),"cadence expects six consecutive frame IDs");
        require(low.size()==pixels&&high.size()==pixels&&reference.size()==pixels,
                "cadence frame extent");
        if(!used)first=id;
        for(int y=0;y<H;++y){
            Row left{};
            for(int x=0;x<W;++x){
                int p=y*W+x;
                Picture now;
                for(int c=0;c<3;++c){
                    now[0][c]=store(low[p][c]);now[1][c]=store(high[p][c]);
                    now[2][c]=store(reference[p][c]);
                }
                auto& h=history[p];
                auto& older=h.previous[used%2];
                collect(x,y,h,Reading(older),Reading(h.previous[1-used%2]),Reading(now),left);
                older=now;
            }
        }
        ++used;
    }

    void report()const{
        require(used==frames,"cadence sequence incomplete");
        auto precision=std::cout.precision();
        std::cout<<std::setprecision(15)<<"cadenceWindow first="<<first<<" frames="<<frames
                 <<" retained_B="<<payload+sizeof(*this)<<" sites="<<pixels<<'\n';
        for(int a=0;a<2;++a){
            for(auto k:{Value,Jump,Second,Contrast,Dx,Dy}){
                Stat sum;
                int peakId=-1,byteId=-1;
                int start=k==Value?0:1,end=(k==Value||k==Jump)?frames:frames-1;
                for(int t=start;t<end;++t){
                    const auto& s=data[a][t].stat[k];
                    require(s.n==(W-int(k==Dx))*(H-int(k==Dy)),"cadence stencil count");
                    print(a,k,first+t,s,first+t,first+t);
                    sum.n+=s.n;sum.different+=s.different;sum.over1+=s.over1;
                    sum.sse+=s.sse;sum.byteSse+=s.byteSse;
                    if(std::abs(s.peak)>std::abs(sum.peak)){
                        sum.peak=s.peak;peakId=first+t;
                        sum.x=s.x;sum.y=s.y;sum.channel=s.channel;
                    }
                    if(std::abs(s.bytePeak)>std::abs(sum.bytePeak)){
                        sum.bytePeak=s.bytePeak;byteId=first+t;
                        sum.bx=s.bx;sum.by=s.by;sum.bchannel=s.bchannel;
                    }
                }
                print(a,k,-1,sum,peakId,byteId);
            }
            for(int t=1;t<frames-1;++t){
                const auto& w=data[a][t];
                w.turns.print(a,first+t);
                const auto& s=w.stat[Second];
                if(s.peak==0)continue;
                std::cout<<"cadenceWitness "<<arm[a]<<" centre="<<first+t
                         <<" at="<<s.x<<","<<s.y<<","<<"RGB"[s.channel]<<" signed="<<s.peak;
                for(int k=0;k<3;++k)
                    std::cout<<" "<<(k==2?"64mid":arm[k])<<"="<<w.witness[0][k][s.channel]
                             <<","<<w.witness[1][k][s.channel]<<","<<w.witness[2][k][s.channel];
                std::cout<<'\n';
            }
            auto& r=recurrence[a];
            require(r.channels==3*pixels,"incomplete cadence sign history");
            std::cout<<"cadenceRepeat "<<arm[a]<<" channels="<<r.channels<<" any="<<r.any
                     <<" multiple="<<r.multiple<<" consecutive="<<r.alternating
                     <<" allFive="<<r.allFive<<'\n';
        }
        for(int t=1;t<frames-1;++t){
            auto& c=comparison[t];
            require(c.better+c.tie+c.worse==pixels,"cadence change count");
            std::cout<<"cadenceCompare centre="<<first+t<<" better="<<c.better
                     <<" tie="<<c.tie<<" worse="<<c.worse<<" maxRegression="<<c.regression
                     <<" xy="<<c.x<<","<<c.y<<'\n';
        }
        std::cout.precision(precision);
    }
};

inline void test(){
    Stream<3,2> s;
    auto rejects=[](auto op){
        try{op();}catch(const std::runtime_error&){return true;}
        return false;
    };
    require(rejects([]{store(1.000000000000001);})&&rejects([&]{s.report();}),
            "accepted lossy storage or incomplete sequence");
    for(int f=0;f<6;++f){
        std::array<RGB,6> ref{};
        ref[0][0]=100;ref[1][1]=100+f*f;ref[2][2]=f==2?104:100;
        ref[3][0]=80.49f;
        ref[4][2]=f%2?0:255; // large genuine reversals, no candidate error
        auto lo=ref,hi=ref;
        lo[0][0]+=f%2?-2:2;
        lo[1][1]+=f; // constant velocity error, no curvature error
        lo[2][2]=100;hi[2][2]=f==2?96:100;
        if(f%2)hi[3][0]=80.5f;
        if(f==1)require(rejects([&]{s.frame(102,lo,hi,ref);}),"accepted skipped frame");
        s.frame(100+f,lo,hi,ref);
    }
    auto& a=s.data[0][1];auto& b=s.data[1][2];
    require(a.stat[Second].peak==8&&a.stat[Second].sse==80&&a.stat[Dx].peak==-8&&
            a.stat[Dy].peak==-8&&a.stat[Contrast].peak==-4&&a.turns.extra==1&&
            a.turns.flatExtra==1&&a.turns.same==1&&s.data[0][2].turns.missing==1&&
            b.stat[Second].peak==16&&b.stat[Second].byteSse==260&&b.turns.opposite==1&&
            b.witness[1][1][2]==96&&s.recurrence[0].allFive==1&&s.recurrence[1].any==0&&
            s.comparison[2].better==1&&s.comparison[2].worse==2,"cadence signal controls");
}
} // namespace detail

using Sequence=detail::Stream<1920,1080>;
static_assert(sizeof(Sequence)+1920u*(1080u*sizeof(detail::History)+2*sizeof(detail::Delta))<160u*1024*1024);
inline void controls(){
    detail::test();
    std::cout<<"cadenceControls precision=1 missing=1 acceleration=1 signed=1 reversal=1"
             <<" rounding=1 spatial=1 repeat=1 regression=1\n";
}
} // namespace pqcadence
