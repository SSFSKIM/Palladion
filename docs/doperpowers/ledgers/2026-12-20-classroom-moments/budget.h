#pragma once
// Visibility first; no colour, target label or oracle statistics in the decision.
namespace room::moments {
using std::array;
using std::vector;
using std::cout;
namespace md=room::motion_detail;
struct Choice {
    array<bool,8> use{};
    int calls=32;
};
using Sizes=array<int,8>;
constexpr Choice admit(const Sizes&);

constexpr bool budgetChecks(){
    constexpr Sizes empty{},full{0,1,2,3,4,5,6,7},large{0,22,1,1,1,1,1,1};
    // Four poses each save one. One refusal uses its four. Of two
    // six-shade poses both fit; of two sevens only one would fit.
    auto a=admit({0,6,3,0,3,6,3,3}),b=admit({0,7,3,0,3,7,3,3});
    auto c=admit({0,8,3,0,3,5,3,3});
    return admit(empty).calls==32&&admit(full).calls==32&&admit(full).use[7]&&
           admit(large).use[1]&&a.calls==32&&!a.use[0]&&!a.use[3]&&a.use[1]&&a.use[5]&&
           b.calls==31&&b.use[1]&&!b.use[5]&&c.calls==29&&!c.use[1]&&c.use[5];
}

// Start with four fixed lanes reserved for every pose. Buy the most
// solved poses from the savings of cheap poses. Break ties by time.
constexpr Choice admit(const Sizes& size){
    Choice pick;
    for(int k=1;k<=22;++k)for(int j=1;j<8;++j){
        if(size[j]!=k||pick.calls+k-4>32)continue;
        pick.calls+=k-4;pick.use[j]=true;
    }
    return pick;
}
static_assert(budgetChecks());

inline Camera pose(int f,int j){
    auto n=timing::node(timing::Anchored,j);
    return Camera(f+double(n.ticks)/timing::length);
}
struct Plan {
    array<Parts,8> cells;
    Choice pick;
};
struct Planner {
    Geometry geometry;
    long solves=0,refused=0,overflow=0,banked=0,owners=0,mixed=0;
    long planned=0,sites=0,hidden=0,overFour=0;
    int maxCalls=0,maxOwners=0;
    size_t peakBytes=0,peakSite=0;

    vector<Plan> discover(const World& w,const md::Window& window,int f){
        vector<Plan> plans(window.sites.size());
        for(int j=1;j<8;++j){
            auto c=pose(f,j);
            for(size_t i=0;i<plans.size();++i){
                auto parts=solve(w,c,window.sites[i],geometry);
                ++solves;
                maxOwners=std::max(maxOwners,int(parts.size()));
                overFour+=parts.size()>4;
                if(parts.empty())++refused;
                else if(parts.size()>22)++overflow; // six other poses cost at least one each
                else plans[i].cells[j]=std::move(parts);
            }
        }
        size_t bytes=0;
        for(auto& plan:plans){
            Sizes sizes{};
            size_t storage=sizeof(Plan);
            for(int j=1;j<8;++j){
                sizes[j]=int(plan.cells[j].size());
                storage+=plan.cells[j].capacity()*sizeof(Part);
            }
            bytes+=storage;peakSite=std::max(peakSite,storage);
            plan.pick=admit(sizes);
            ++sites;planned+=plan.pick.calls;maxCalls=std::max(maxCalls,plan.pick.calls);
            for(int j=1;j<8;++j){
                if(!plan.pick.use[j]){overflow+=sizes[j]>0;continue;}
                banked+=sizes[j]>4;mixed+=sizes[j]>1;owners+=sizes[j];
                for(auto& part:plan.cells[j])hidden+=part.hidden;
            }
        }
        peakBytes=std::max(peakBytes,bytes);
        return plans;
    }
    void print()const{
        check(solves==7*sites&&planned==4*(sites+refused+overflow)+owners&&maxCalls<=32,
              "moment plan accounting");
        cout<<"plan sites="<<sites<<" solves="<<solves<<" refused="<<refused
            <<" budgetFallback="<<overflow<<" overFour="<<overFour<<" rescued="<<banked
            <<" acceptedMixed="<<mixed<<" maxOwners="<<maxOwners<<" owners="<<owners
            <<" taggedHidden="<<hidden<<" planned="<<planned<<" maxCalls="<<maxCalls
            <<" partBytes="<<sizeof(Part)<<" peakPlanBytes="<<peakBytes
            <<" peakSiteBytes="<<peakSite<<'\n';
        geometry.print();
    }
};
} // namespace room::moments
