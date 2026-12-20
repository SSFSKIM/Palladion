#pragma once
namespace room::joint {
struct Result {
    array<ink::Value,Count> v{};
    unsigned edge=0,patch=0,fused=0,missedOwner=0,overlap=0,hidden=0,sliver=0,returns=0;
    // Adapt one pair to ink's unchanged signed and rounded error metric.
    ink::Result pair(int arm)const{
        ink::Result r;
        r.value[0]=v[arm];r.value[ink::Reference]=v[Reference];
        return r;
    }
};
struct Scores {
    long n=0;
    array<ink::Error,Reference> errors{};
    void add(Pixel p,const Result& b,const Result* a=nullptr){
        ++n;
        for(int k=0;k<Reference;++k){
            auto left=a?a->pair(k):ink::Result{};
            errors[k].add(p,0,b.pair(k),a?&left:nullptr);
        }
    }
    void print(const std::string& name)const{
        for(int k=0;k<Reference;++k){
            cout<<"jointScore "<<name<<" "<<names[k]<<" n="<<n;
            errors[k].print();
        }
    }
};
inline void witness(Pixel p,int f,const Result& r){
    cout<<"jointWitness f="<<f<<" p="<<p.first<<","<<p.second<<" edge="<<r.edge
        <<" patch="<<r.patch<<" fused="<<r.fused<<" unseen="<<r.missedOwner<<" overlap="<<r.overlap
        <<" sliver="<<r.sliver<<" hidden="<<r.hidden;
    for(auto k:{Point,Patch,Area,Overlap,Move,Reference}){
        auto bytes=r.v[k].bytes();
        cout<<" "<<names[k]<<"="<<bytes.x<<","<<bytes.y<<","<<bytes.z;
    }
    cout<<'\n';
}
using Crop=vector<Result>;
inline void compare(const vector<Pixel>& sites,const Crop& a,const Crop& b){
    std::map<std::string,Scores> groups;
    for(size_t i=0;i<sites.size();++i){
        auto p=sites[i];const auto& l=a[i];const auto& r=b[i];
        check(l.edge==r.edge&&l.sliver==r.sliver&&l.returns==r.returns,"fixed Screen changed");
        groups["left"].add(p,l);groups["right"].add(p,r);
        groups["jump"].add(p,r,&l);
        if(r.edge)groups["edgeJump"].add(p,r,&l);
        if(l.patch||r.patch)groups["patchJump"].add(p,r,&l);
        if(l.fused||r.fused)groups["fusedJump"].add(p,r,&l);
        if((l.patch&~l.fused)||(r.patch&~r.fused))groups["sparseOnlyJump"].add(p,r,&l);
        if((l.fused&~l.patch)||(r.fused&~r.patch))groups["fusedOnlyJump"].add(p,r,&l);
        if(l.missedOwner||r.missedOwner)groups["unseenJump"].add(p,r,&l);
        if(l.overlap||r.overlap)groups["overlapJump"].add(p,r,&l);
        if(l.hidden||r.hidden)groups["hiddenJump"].add(p,r,&l);
        if(r.sliver)groups["sliverJump"].add(p,r,&l);
        if(r.returns)groups["returnJump"].add(p,r,&l);
    }
    for(auto& [name,g]:groups)g.print(name);
    Set examples;
    for(auto& e:groups.at("edgeJump").errors)if(e.effect.hi>1e-6)examples.insert(e.effect.at);
    for(auto p:examples){
        auto i=size_t(std::lower_bound(sites.begin(),sites.end(),p)-sites.begin());
        check(i<sites.size()&&sites[i]==p,"missing joint witness");
        witness(p,59,a[i]);witness(p,60,b[i]);
    }
}
} // namespace room::joint
