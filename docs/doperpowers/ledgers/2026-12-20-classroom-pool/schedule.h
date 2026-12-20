#pragma once
#include "controls.h"
namespace room::pool {
using BatchRows=array<vector<mm::Parts>,8>;
using Cameras=vector<Camera>;
using Lanes=array<Hit,4>;
using Loss=array<double,8>;

struct Group {
    Key key;
    int j,face;
    V ray;
    double mass; // in units of 2/15 of an exposure
    V sum;
    int count;
    bool reduced=false;
    void absorb(const Group& b){mass+=b.mass;sum+=b.sum;count+=b.count;}
    V direction()const{return reduced?normalize(sum):ray;}
    bool shares(const Group& b)const{
        if(!(key==b.key))return false;
        if(key.constant())return true;
        V u=normalize(ray),v=normalize(b.ray);
        return u.x==v.x&&u.y==v.y&&u.z==v.z;
    }
};
using Groups=vector<Group>;
inline Group member(Key k,int j,int face,V ray,double area){
    double weight=j?area:.5*area;
    return {k,j,face,ray,weight,normalize(ray)*weight,1};
}

struct Prices {
    long keys=0,probes=0,exactJoins=0,litJoins=0,pairs=0,distances=0,moves=0;
    long masks=0,maskTests=0,faceTests=0,overflow=0,pivots=0;
    long compulsory=0,reverted=0,full=0,exact=0,fullOver=0,exactOver=0,approxSites=0;
    int maxFull=0,maxExact=0,maxMin=0,maxPaid=0;
    size_t peakStore=0,peakScratch=0;
    double distortion=0,unrepresented=0;

    unsigned select(const vector<unsigned>& used,unsigned forced,const Loss& loss,int slots=28){
        check(!(forced&1u),"opening cannot revert");
        unsigned best=254;
        double least=1e100;
        for(unsigned m=forced;m<=254;m+=2){
            if((m&forced)!=forced)continue;
            ++masks;
            int price=4*std::popcount(m);
            for(unsigned key:used){
                ++maskTests;
                price+=(key&~m)!=0;
                if(price>slots)break;
            }
            if(price>slots)continue;
            double penalty=0;
            for(int j=1;j<8;++j)if(m&(1u<<j))penalty+=loss[j];
            if(penalty<least||(penalty==least&&std::popcount(m)<std::popcount(best))){
                least=penalty;best=m;
            }
        }
        check(least<1e100,"cannot fit mandatory opening owners");
        unrepresented+=least;
        return best;
    }

    // Ward increase in chordal SSE; the unnormalized cluster mean
    // is the sufficient statistic for choosing a pair, not the shade.
    void reduce(Groups& g,int slots){
        while(int(g.size())>slots){
            size_t a=0,b=0;
            double least=1e100;
            for(size_t i=0;i<g.size();++i)for(size_t k=i+1;k<g.size();++k){
                ++pairs;
                const auto& x=g[i];const auto& y=g[k];
                if(!(x.key==y.key))continue;
                ++distances;
                double inc=x.mass*y.mass/(x.mass+y.mass)*dot2(x.sum/x.mass-y.sum/y.mass);
                if(inc<least){least=inc;a=i;b=k;}
            }
            check(b>a,"impossible response budget");
            ++litJoins;distortion+=least;
            g[a].absorb(g[b]);g[a].reduced=true;moves+=long(g.size()-b-1);
            g.erase(g.begin()+b);
        }
    }
    void print()const{
        cout<<"poolWork keys="<<keys<<" keyTests="<<probes<<" exactJoins="<<exactJoins
            <<" litJoins="<<litJoins<<" pairTests="<<pairs<<" distances="<<distances
            <<" moved="<<moves<<" masks="<<masks<<" maskTests="<<maskTests
            <<" tvTests="<<faceTests<<" sideReversals="<<pivots<<" chordSSE="<<distortion
            <<" unrepresented="<<unrepresented<<'\n';
        cout<<"poolDemand full="<<full<<" exact="<<exact<<" fullOver="<<fullOver
            <<" exactOver="<<exactOver<<" approxSites="<<approxSites<<" classOver="<<overflow
            <<" compulsory="<<compulsory<<" reverted="<<reverted<<" maxFull="<<maxFull
            <<" maxExact="<<maxExact<<" maxMin="<<maxMin<<" maxPaid="<<maxPaid
            <<" groupBytes="<<sizeof(Group)<<" peakStore="<<peakStore
            <<" peakScratch="<<peakScratch<<'\n';
    }
};

inline void scheduleControls(){
    Prices checkOnly;
    testMasks([&](const vector<unsigned>& u,unsigned m,const Loss& e){return checkOnly.select(u,m,e);});
    testMeans<Groups>([&](Groups& g,int limit){checkOnly.reduce(g,limit);});
}
inline Lanes trace(const World& w,const Camera& c,Pixel p,RayBill& bill){
    Lanes hit{};
    for(int s=0;s<4;++s)hit[s]=nearest(w,c,md::rayAt(c,p,md::lanes[s]),bill);
    return hit;
}

// For a dropped pose measure total variation of per-face area vs
// four lanes, including lane owners absent from the positive-area set.
inline double disagreement(const mm::Parts& parts,const Lanes& lanes,Prices& bill){
    double common=0;
    for(auto& v:parts){
        int n=0;
        for(auto h:lanes){++bill.faceTests;n+=h.face==v.face;}
        common+=std::min(v.mass,n*.25);
    }
    return std::max(0.,1-common);
}

struct Schedule {
    array<Lanes,8> hits{};
    Groups exact,paid;
    unsigned fallback=0;
    int calls=0;
    bool approx=false;

    // With a separate pick bill, j=0 contributes area to colour;
    // the four ordered pick rays are never inputs to that schedule.
    void build(const World& w,const Cameras& cam,Pixel p,const BatchRows& rows,size_t i,
               Prices& bill,RayBill& rays,RayBill* picks=nullptr){
        Groups raw;
        vector<unsigned> masks;
        int fixed=picks?0:4;
        int full=fixed;
        for(int j=picks?0:1;j<8;++j){
            const auto& parts=rows[j][i];
            if(!j)check(!parts.empty(),"no measured opening");
            if(parts.empty()){fallback|=1u<<j;full+=4;continue;}
            for(const auto& part:parts){
                ++full;++bill.keys;
                V r=md::rayAt(cam[j],p,part.center);
                Group g=member(key(w,part.face,r),j,part.face,r,part.mass);
                raw.push_back(g);
                size_t k=0;
                for(;k<exact.size();++k){
                    ++bill.probes;
                    if(exact[k].shares(g))break;
                }
                if(k==exact.size()){exact.push_back(g);masks.push_back(0);}
                else{exact[k].absorb(g);++bill.exactJoins;}
                masks[k]|=1u<<j;
            }
        }
        const int forced=std::popcount(fallback);
        int demand=fixed+forced*4+int(exact.size());
        bill.compulsory+=forced;bill.full+=full;bill.exact+=demand;
        bill.fullOver+=full>32;bill.exactOver+=demand>32;
        bill.maxFull=std::max(bill.maxFull,full);bill.maxExact=std::max(bill.maxExact,demand);
        // One mask per distinct key, even if several different views.
        if(demand>32){
            for(size_t a=0;a<exact.size();++a)if(masks[a])
                for(size_t b=a+1;b<exact.size();++b){
                    ++bill.probes;
                    if(exact[a].key==exact[b].key){masks[a]|=masks[b];masks[b]=0;}
                }
        }
        int minSlots=fixed+4*forced+int(std::count_if(masks.begin(),masks.end(),[](auto v){return v!=0;}));
        // The minimum is only evaluated on actual overflows.
        if(demand>32)bill.maxMin=std::max(bill.maxMin,minSlots);
        const bool excess=minSlots>32;
        Loss loss{};
        for(int j=0;j<8;++j)if(!j||excess||(fallback&(1u<<j))){
            hits[j]=trace(w,cam[j],p,!j&&picks?*picks:rays);
            if(j&&!(fallback&(1u<<j)))loss[j]=disagreement(rows[j][i],hits[j],bill);
        }
        if(excess){
            ++bill.overflow;
            fallback=bill.select(masks,fallback,loss,32-fixed);
            // Restore exact sums for retained members only.
            exact.clear();
            for(const auto& g:raw)if(!(fallback&(1u<<g.j))){
                auto it=std::find_if(exact.begin(),exact.end(),[&](auto& x){
                    ++bill.probes;
                    return x.shares(g);
                });
                if(it==exact.end())exact.push_back(g);else it->absorb(g);
            }
        }
        int reserved=fixed+4*std::popcount(fallback);
        bill.reverted+=std::popcount(fallback)-forced;
        paid=exact;
        approx=int(paid.size())+reserved>32;
        bill.approxSites+=approx;
        bill.reduce(paid,32-reserved);
        calls=reserved+int(paid.size());bill.maxPaid=std::max(bill.maxPaid,calls);
        size_t scratch=sizeof(Schedule)+sizeof(raw)+sizeof(masks)+sizeof(loss)
            +(raw.capacity()+exact.capacity()+paid.capacity())*sizeof(Group)
            +masks.capacity()*sizeof(unsigned);
        bill.peakScratch=std::max(bill.peakScratch,scratch);
    }
};
} // namespace room::pool
