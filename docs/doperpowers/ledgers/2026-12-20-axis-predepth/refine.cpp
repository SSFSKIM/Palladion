// The pinned joint driver through its namespace close, not its main.
// Reuse plan, compare, lane and quadrature controls; change only admission.
#include <bit>
#include "joint_base.inc"
#include "refine.h"

namespace refinement {
using joint::Entry;
using joint::Set;
using joint::Rows;
using joint::Fixed;
using joint::Lit;
using barlight::check;
using axis::Pixel;

struct Selection {
    Set packet,refined;
};
Selection select(const World& world,int width,int f,const axis::Frame& g){
    auto coarse=exclusion::packet(world,width,f,g);
    Camera a(world,width,f),z(world,width,f+.5);
    sweep::Gate gate(a,z);
    Work mask;
    auto refined=split(gate,g,coarse,mask);
    // Two independent scalar bills. Never feed either answer to split.
    sweep::Bill retry,all;
    for(const auto& [p,states]:g.cells){
        auto [x,y]=p;
        bool perPixel=gate.clear(x,y,x+1,y+1,all);
        bool onlyRejected=coarse.count(p)||gate.clear(x,y,x+1,y+1,retry);
        check(perPixel==onlyRejected&&perPixel==refined.count(p),"refinement differs from scalar");
        check(!perPixel||barlight::valid(states),"invalid recovered area");
    }
    constexpr int expected[2][3]={{280,280,285},{6490,6506,6496}};
    check(int(refined.size())==expected[width==1920][f-50],"scalar count changed");
    check(mask.scalarBoxes==retry.nodes&&mask.sites==retry.queries&&mask.refused==retry.ambiguous&&
          mask.corners==retry.groundCorners&&!retry.failedDomain,"mask did not reproduce scalar traversal");
    cout<<"scalarRejected";retry.print();
    cout<<"scalarAll";all.print();
    return {std::move(coarse),std::move(refined)};
}

// Same denominator for both estimators. A declined member has the
// original four-ray colour, not zero and not a one-shade approximation.
V error(const Entry& r,bool packet){
    return r.rgb[(packet?r.legacy:r.active)?Lit:Fixed]-r.truth;
}
struct Score {
    double sum=0,high=0;
    int frame=0;
    Pixel where{};
    void add(int f,Pixel p,V delta){
        check(isfinite(dot2(delta)),"nonfinite residual");
        sum+=dot2(delta);
        if(peak(delta)>high){high=peak(delta);where=p;frame=f;}
    }
    void print(const char* label,long n)const{
        cout<<" "<<label<<"Rms="<<sqrt(sum/(3*n))<<" peak="<<high<<"@"<<frame<<":"<<where.first<<","<<where.second;
    }
};
struct Paired {
    long n=0,better=0,worse=0,overOld=0,overNew=0;
    Score old,now;
    double loss=0;
    int harmFrame=0;
    Pixel harm{};
    void add(int f,Pixel p,const Entry& r,const Entry* prev=nullptr){
        V a=error(r,true),b=error(r,false);
        if(prev){
            a=a-error(*prev,true);
            b=b-error(*prev,false);
        }else{
            overOld+=barlight::bytePeak(r.rgb[r.legacy?Lit:Fixed],r.truth)>1;
            overNew+=barlight::bytePeak(r.rgb[Lit],r.truth)>1;
        }
        ++n;old.add(f,p,a);now.add(f,p,b);
        double d=peak(b)-peak(a);
        better+=d< -1e-6;worse+=d>1e-6;
        if(d>loss){loss=d;harm=p;harmFrame=f;}
    }
    void print(const char* label,bool adjacent=false)const{
        cout<<label<<" n="<<n;
        if(n){
            old.print("packet",n);now.print("refined",n);
            cout<<" better="<<better<<" worse="<<worse
                <<" maxLoss="<<loss<<"@"<<harmFrame<<":"<<harm.first<<","<<harm.second;
            if(!adjacent)cout<<" byteOver1="<<overOld<<"->"<<overNew;
        }
        cout<<'\n';
    }
};
struct Exposure {
    long addSites=0,baseCalls=0,addedCalls=0,anchorCalls=0,unlit=0,invalid=0;
    long missTop=0,missFloor=0;
    double top=0,ground=0,unseenTop=0,unseenGround=0;
    void add(const Entry& r){
        ++addSites;
        top+=r.goal.top;ground+=r.goal.ground;
        if(r.goal.top>barlight::eps&&r.base.top<=barlight::eps){++missTop;unseenTop+=r.goal.top;}
        if(r.goal.ground>barlight::eps&&r.base.ground<=barlight::eps){++missFloor;unseenGround+=r.goal.ground;}
        unlit+=r.refused;invalid+=r.bad;
        auto account=[&](double base,double lit){
            if(base>barlight::eps)++baseCalls;
            else if(lit>barlight::eps)++addedCalls;
        };
        account(r.base.top,r.lit.top);account(r.base.ground,r.lit.ground);
        anchorCalls+=2;
    }
    void print()const{
        cout<<"recovered n="<<addSites<<" refTop="<<top<<" refFloor="<<ground
            <<" absent8Top="<<missTop<<":"<<unseenTop<<" absent8Floor="<<missFloor<<":"<<unseenGround
            <<" anchor="<<baseCalls<<" additional="<<addedCalls<<" budgetUnlit="<<unlit
            <<" invalid="<<invalid<<" extraOracleOnly="<<anchorCalls<<'\n';
    }
};
struct Transitions {
    long attempted=0,commonMissing=0,newMissing=0,switchOld=0,switchNow=0;
    Paired common,changed,added,all,switches;
    bool sawPeak=false;
    Entry worstStart{},worstEnd{};
    void add(int width,int f,const Selection& left,const Selection& right,const Rows& prev,const Rows& rows){
        Set candidates=left.refined;
        candidates.insert(right.refined.begin(),right.refined.end());
        long oldSkip=0,newSkip=0,oldScore=0,newScore=0;
        for(auto p:candidates){
            ++attempted;
            bool original=left.packet.count(p)||right.packet.count(p);
            auto i=prev.find(p),j=rows.find(p);
            if(i==prev.end()||j==rows.end()){
                ++(original?oldSkip:newSkip);
                continue; // no isolated-reference claim here
            }
            const auto& a=i->second;
            const auto& b=j->second;
            check(a.active||b.active,"pair without selection");
            all.add(f,p,b,&a);
            if(original){
                ++oldScore;
                common.add(f,p,b,&a);
                switchOld+=a.legacy!=b.legacy;
                if(a.legacy!=a.active||b.legacy!=b.active)changed.add(f,p,b,&a);
            }else{
                ++newScore;
                added.add(f,p,b,&a);
            }
            if(a.active!=b.active){
                ++switchNow;
                const auto prior=switches.now.high;
                switches.add(f,p,b,&a);
                if(switches.now.high>prior){worstStart=a;worstEnd=b;}
            }
            if(f==52&&p==(width==320?Pixel{151,133}:Pixel{922,785})){
                check(a.legacy&&!b.legacy&&b.active,"prior peak not recovered");
                double prior=peak(error(b,true)-error(a,true));
                check(abs(prior-(width==320?7.345587261:1.517310463))<1e-6,"prior peak drift");
                cout<<"priorPeak "<<p.first<<","<<p.second<<" jump="<<prior
                    <<" refined="<<peak(error(b,false)-error(a,false))<<" f52Fixed="<<peak(error(b,true))
                    <<" f52Lit="<<peak(error(b,false))<<" topFloor="<<b.goal.top<<","<<b.goal.ground<<'\n';
                sawPeak=true;
            }
        }
        commonMissing+=oldSkip;newMissing+=newSkip;
        cout<<"toFrame="<<f<<" commonScored="<<oldScore<<" commonUnscored="<<oldSkip
            <<" extendedScored="<<newScore<<" extendedUnscored="<<newSkip<<'\n';
    }
    void print(int width)const{
        check(sawPeak&&common.n==(width==320?738:20585)&&commonMissing==(width==320?0:30),
              "lost original comparison pairs");
        check(all.n+commonMissing+newMissing==attempted&&common.n+added.n==all.n,"pair accounting");
        check(abs(sqrt(common.old.sum/(3*common.n))-(width==320?.3887283437:.05816419202))<1e-7,
              "old jump RMS changed");
        cout<<"pairs attempted="<<attempted<<" priorUnscored="<<commonMissing<<" additionalUnscored="<<newMissing
            <<" originalSwitches="<<switchOld<<" expandedSwitches="<<switchNow<<'\n';
        common.print("samePairs",true);changed.print("samePairsChanged",true);
        added.print("addedPairs",true);all.print("expandedPairs",true);switches.print("remainingSwitches",true);
        if(switches.now.high>0)for(const auto* r:{&worstStart,&worstEnd}){
            auto e=error(*r,false);
            cout<<"worstSwitch active="<<r->active<<" packet="<<r->legacy<<" refTopFloor="
                <<r->goal.top<<","<<r->goal.ground<<" signed="<<e.x<<","<<e.y<<","<<e.z<<'\n';
        }
    }
};

void study(const World& world,int width){
    vector<axis::Frame> frames;
    array<Selection,3> chosen;
    for(int t=0;t<3;++t){
        frames.emplace_back(50+t,width);
        chosen[t]=select(world,width,50+t,frames.back());
    }
    Rows previous;
    Transitions pairs;
    Paired all,recovered;
    joint::Summary unchanged,added,expanded;
    Exposure exposure;
    long actualCallCount=0,updates=0,oldUnavailable=0,extraUnavailable=0;
    for(int t=0;t<3;++t){
        int f=50+t;
        const auto& g=frames[t];
        const auto& sel=chosen[t];
        Rows rows;
        joint::Costs costs;
        for(auto p:sel.refined){
            auto& r=rows[p];r.active=true;r.legacy=sel.packet.count(p);
            const auto& a=g.cells.at(p);
            for(int j=0;j<8;++j)
                r.base+=tempo::Mass{a[j].top*barlight::weight(j),a[j].floor*barlight::weight(j)};
        }
        tempo::Poses poses;
        for(int j=0;j<8;++j)poses[j]=axis::detail::project(f,width,j);
        tempo::Work work;
        tempo::integrate(poses,true,rows,work);
        for(auto& item:rows)joint::plan(item.second,costs);
        check(work.edges==64,"sweep topology");
        updates+=work.used;

        // Fixed-only neighbours never enlarge a packet or feed integration.
        Camera a(world,width,f),z(world,width,f+.5);
        sweep::Gate gate(a,z);
        sweep::Bill neighbor;
        Set wanted,prior;
        for(int k:{t-1,t+1})if(k>=0&&k<3){
            for(auto p:chosen[k].packet)if(!sel.packet.count(p))prior.insert(p);
            for(auto p:chosen[k].refined)if(!sel.refined.count(p))wanted.insert(p);
        }
        long oldSkip=0,moreSkip=0;
        for(auto p:wanted){
            auto [x,y]=p;
            if(gate.clear(x,y,x+1,y+1,neighbor)){
                check(!g.cells.count(p),"missed scalar-admissible discovered site");
                rows.try_emplace(p);
            }else ++(prior.count(p)?oldSkip:moreSkip);
        }
        oldUnavailable+=oldSkip;extraUnavailable+=moreSkip;
        cout<<"frame="<<f<<" width="<<width<<" packet="<<sel.packet.size()<<" refined="<<sel.refined.size()
            <<" neighborWanted="<<wanted.size()<<" acceptedNeighbors="<<rows.size()-sel.refined.size()
            <<" priorUnavailable="<<oldSkip<<" extraUnavailable="<<moreSkip<<'\n';
        cout<<"neighborAudit";neighbor.print();work.print("sweep");
        joint::compare(world,width,f,g,rows,costs);
        costs.print();
        actualCallCount+=costs.anchor+costs.newTop+costs.newGround;
        check(costs.fixed.shades==32*long(sel.refined.size()),"fixed audit undercount");
        for(const auto& [p,r]:rows)if(r.active){
            all.add(f,p,r);expanded.add(f,p,r);
            if(r.legacy)unchanged.add(f,p,r);
            else{
                recovered.add(f,p,r);added.add(f,p,r);exposure.add(r);
            }
        }
        if(t)pairs.add(width,f,chosen[t-1],sel,previous,rows);
        previous=std::move(rows);
    }
    const bool small=width==320;
    check(unchanged.n==(small?795:19376)&&added.n==(small?50:116),"population drift");
    check(abs(unchanged.rms(Lit)-(small?.0662866332:.04545616041))<1e-7,"packet lit drift");
    check(actualCallCount-exposure.baseCalls-exposure.addedCalls==(small?1400:26332),"anchor accounting");
    check(oldUnavailable==(small?0:30),"prior neighbour loss changed");
    cout<<"unscoredPixelFrames prior="<<oldUnavailable<<" extra="<<extraUnavailable<<'\n';
    cout<<"summary width="<<width<<" shadeCalls="<<actualCallCount<<" sharedDark=3 extraUpdates="
        <<updates-(small?4777+4931+4647:34864+35376+34984)<<'\n';
    exposure.print();
    recovered.print("newPixels");all.print("allRefinedPixels");
    added.print("newCohort");expanded.print("expandedCohort");
    pairs.print(width);
}
} // namespace refinement

int main()try{
    cout<<setprecision(10);
    tempo::controls();axis::check();
    const World world;
    for(int width:{320,1920})refinement::study(world,width);
    cout<<"PASS refined packet controls; compare matched and expanded pairs separately\n";
}catch(const std::exception& e){
    cerr<<"FAIL refinement: "<<e.what()<<'\n';
    return 1;
}
