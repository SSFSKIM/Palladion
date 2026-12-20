#pragma once
// Uses the in-tree classroom adaptation of NovaZeeke's Japanese Classroom,
// via Benedikt Bitterli (CC BY 3.0); retain 01fd2283d's LICENSE.txt.
namespace room::timing {
constexpr int length=705600000/30;
enum Rule { Left,Mid,Anchored,Count };
inline constexpr const char* names[]{"U8","Mid8","R15"};
struct NodeTime {int ticks,numerator,denominator;};
inline NodeTime node(int k,int j){
    if(k==Left)return {j*length/8,1,8};
    if(k==Mid)return {(2*j+1)*length/16,1,8};
    return {2*j*length/15,j?2:1,15};
}

inline void controls(){
    for(int k=0;k<Count;++k){
        double cdf=0,discrepancy=0,mean=0;
        int last=-1;
        for(int j=0;j<8;++j){
            auto t=node(k,j);
            check(t.ticks>last&&t.ticks<length&&t.numerator>0,"invalid clock");
            if(!j)check((t.ticks==0)==(k!=Mid),"wrong opening clock");
            double u=double(t.ticks)/length,w=double(t.numerator)/t.denominator;
            discrepancy=std::max({discrepancy,std::abs(u-cdf),std::abs(u-cdf-w)});
            cdf+=w;mean+=u*w;last=t.ticks;
        }
        // The spatial moving-wall fixture has exact instantaneous
        // area u. A step at each sample realizes either CDF residual.
        const double expected[]={.4375,.5,112./225},bound[]={.125,.0625,1./15};
        check(std::abs(cdf-1)<1e-14&&std::abs(mean-expected[k])<1e-14&&
              std::abs(discrepancy-bound[k])<1e-14,"moving wall or step error");
        std::cout<<"clock "<<names[k]<<" last="<<last<<" cdf="<<discrepancy<<" mean="<<mean<<'\n';
    }
}

// Original c3b875fc5 exposure and both matched unions. Repeated frame
// 59 is deliberate for transitions; do not count it twice as a frame.
inline void pin(int f,long count,long target,const motion_detail::Errors& jump){
    bool first=f==58;
    check(count==(first?938:905)&&target==(first?28:276),"wrong old pair population");
    auto near=[](double a,double b){return std::abs(a-b)<1e-5;};
    check(near(jump.base.sse,first?513.646445407514:4222.41846545974)
          &&near(jump.edit.sse,first?701.918445301447:9521.73796547411)
          &&near(jump.effect.sse,first?522.03952516626:10085.8014295103)
          &&near(jump.effect.hi,first?6.04260814011116:12.2837959241578),
          "lost opening-clock reference");
}
} // namespace room::timing
