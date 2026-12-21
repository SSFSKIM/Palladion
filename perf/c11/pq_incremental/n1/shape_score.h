#pragma once
// Private falsification only. Observe both sealed images and actual
// opening picks, never the shape cache or the paths selected for reuse.
#include "holdout_score.h"
#include <bit>
#include <span>

namespace pqshape {
namespace score_detail {
using pqhold::RGB;
using pqhold::score_detail::Delta;
using pqhold::score_detail::require;
using Id=std::uint32_t;
using Image=std::span<const RGB>;
using Labels=std::span<const Id>;
constexpr int w=1920,h=1080,n=w*h;

// All populations are sites. Continuous change and actual byte change
// are separate tests: a tiny shift across a rounding boundary counts.
struct Counts {
    long nonzero=0,subHalf=0,subHalfRounded=0,rounded=0,over1=0,over4=0,over16=0;
    bool add(const Delta& e){
        double peak=0;
        int b=0;
        for(int k=0;k<3;++k){
            peak=std::max(peak,std::abs(e.code[k]));
            b=std::max(b,std::abs(e.byte[k]));
        }
        nonzero+=peak>0;
        subHalf+=peak>0&&peak<.5;
        subHalfRounded+=peak<.5&&b!=0;
        rounded+=b!=0;over1+=b>1;over4+=b>4;over16+=b>16;
        return b!=0;
    }
    void print(const char* field,const pqhold::score_detail::Stat& stats)const{
        require(rounded==stats.different&&over1==stats.over1,"shape byte census drift");
        std::cout<<"shapeDelta "<<field<<" n="<<stats.n<<" nonzero="<<nonzero
                 <<" subHalf="<<subHalf<<" subHalfRounded="<<subHalfRounded
                 <<" rounded="<<rounded<<" over1="<<over1<<" over4="<<over4
                 <<" over16="<<over16<<'\n';
    }
};

struct Opening {
    long bits=0,channels=0,lost=0,gained=0,retagged=0,noByte=0,noBits=0;
    int first=-1;
    void add(int i,const RGB& a,const RGB& b,Id actual,Id expected,bool rounded){
        int changed=0;
        for(int k=0;k<3;++k)
            changed+=std::bit_cast<std::uint64_t>(a[k])!=std::bit_cast<std::uint64_t>(b[k]);
        bits+=changed!=0;channels+=changed;
        if(actual==expected)return;
        if(first<0)first=i;
        if(!actual)++lost;
        else if(!expected)++gained;
        else ++retagged;
        noByte+=!rounded;noBits+=!changed;
    }
    void print(int frame)const{
        std::cout<<"shapeOutput frame="<<frame<<" bitChangedPixels="<<bits
                 <<" bitChangedChannels="<<channels<<" openingChecked="<<n
                 <<" wrongOpening="<<lost+gained+retagged<<" lost="<<lost<<" gained="<<gained
                 <<" retagged="<<retagged<<" wrongWithoutByteChange="<<noByte
                 <<" wrongWithoutBitChange="<<noBits<<'\n';
    }
};

inline void witness(const char* field,const char* why,int i,Image test,Image ref,Labels a,Labels b){
    if(i<0)return;
    std::cout<<"shapeWitness "<<field<<" "<<why<<" xy="<<i%w<<","<<i/w;
    for(int f=0;f<2;++f){
        const auto p=i+f*n;
        std::cout<<" f="<<116+f<<" test="<<test[p][0]<<","<<test[p][1]<<","<<test[p][2]
                 <<" ref="<<ref[p][0]<<","<<ref[p][1]<<","<<ref[p][2]
                 <<" opening="<<a[p]<<":"<<b[p];
    }
    std::cout<<'\n';
}

inline void controls(){
    using pqhold::score_detail::Sample;
    Opening picks;
    Counts endpoint,jump;
    auto step=[&](int i,RGB a,RGB b,Id x,Id y){
        Sample s(a,b);
        bool rounded=endpoint.add(s.error);
        picks.add(i,a,b,x,y,rounded);
        return s.error;
    };
    auto a=step(0,{4.49,0,0},{4.51,0,0},7,0);
    auto b=step(1,{4.51,0,0},{4.49,0,0},0,0);
    jump.add(b-a); // .04 continuous, two levels after endpoint rounding
    step(2,{-0.,0,0},{},0,7);
    step(3,{},{},7,8);
    step(4,{18,0,0},{},9,9);
    require(jump.subHalfRounded==1&&jump.over1==1&&endpoint.nonzero==3&&endpoint.over16==1&&
            picks.bits==4&&picks.channels==4&&picks.noByte==2&&picks.noBits==1&&
            picks.lost==1&&picks.gained==1&&picks.retagged==1,"shape controls");
}
} // namespace score_detail

inline void shapeControls(){
    pqhold::scoreControls();
    score_detail::controls();
    std::cout<<"shapeControls signedZero=1 endpointRounding=1 invisiblePick=1 outlier=1\n";
}

inline void scorePair(score_detail::Image candidate,score_detail::Image dense,
                      score_detail::Labels candidateOpening,score_detail::Labels denseOpening,
                      pqhold::RGB background){
    namespace d=score_detail;
    d::require(candidate.size()==2*d::n&&dense.size()==2*d::n&&
               candidateOpening.size()==2*d::n&&denseOpening.size()==2*d::n,"shape pair extent");
    pqhold::Score score;
    d::Counts change[3];
    d::Opening picks[2];
    pqhold::score_detail::Stat suppressed,introduced;
    for(int i=0;i<d::n;++i){
        score.add(i%d::w,i/d::w,candidate[i],candidate[i+d::n],dense[i],dense[i+d::n],background);
        const auto& site=score.at(i%d::w,i/d::w);
        for(int f=0;f<2;++f){
            int p=i+f*d::n;
            bool rounded=change[f].add(site.delta(f));
            picks[f].add(i,candidate[p],dense[p],candidateOpening[p],denseOpening[p],rounded);
        }
        const auto jump=site.delta(2);
        change[2].add(jump);
        bool moved=site.a.test!=site.b.test,expected=site.a.ref!=site.b.ref;
        if(expected&&!moved)suppressed.add(i%d::w,i/d::w,jump);
        if(!expected&&moved)introduced.add(i%d::w,i/d::w,jump);
    }
    score.finish("shape-stock");
    auto precision=std::cout.precision();
    std::cout<<std::setprecision(15);
    d::require(suppressed.n==score.missed&&introduced.n==score.spurious,"shape motion census drift");
    suppressed.print("shape-stock","jump","suppressed");
    introduced.print("shape-stock","jump","introduced");
    if(suppressed.n)d::witness("jump","suppressed",suppressed.by*d::w+suppressed.bx,
                               candidate,dense,candidateOpening,denseOpening);
    for(int f=0;f<3;++f){
        const auto& s=score.field[f].all;
        change[f].print(f==0?"116":f==1?"117":"jump",s);
        if(f<2)picks[f].print(116+f);
        auto show=[&](const char* type,int p){
            d::witness(f==2?"jump":f?"117":"116",type,p,candidate,dense,candidateOpening,denseOpening);
        };
        if(s.peak!=0)show("peak",s.y*d::w+s.x);
        if(s.bytePeak!=0&&(s.by!=s.y||s.bx!=s.x||s.peak==0))show("bytePeak",s.by*d::w+s.bx);
        if(f<2&&picks[f].first>=0)show("firstWrongOpening",picks[f].first);
    }
    std::cout.precision(precision);
}
} // namespace pqshape
