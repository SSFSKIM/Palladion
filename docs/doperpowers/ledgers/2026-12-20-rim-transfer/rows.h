#pragma once
namespace transfer {
constexpr double eps=1e-9;
enum class Group { Neighbor,Miss,Clear,Wave,Torus };
struct Orders {
    Histogram masses;
    int multi=0,outside=0,nondominant=0,probes=0;
    double outsideArea=0;
    void observe(const Reference& q,double w,const Order* paid){
        long kinds=0;
        double largest=0,chosen=0;
        for(const auto& [order,mass]:q.suffix){
            if(mass<=eps)continue;
            ++kinds;
            masses[order]+=w*mass;
            largest=max(largest,mass);
            if(paid&&*paid==order)chosen=mass;
        }
        multi+=kinds>1;
        if(paid&&!paid->empty()){
            ++probes;
            if(!chosen)++outside;
            nondominant+=chosen+eps<largest;
            outsideArea+=w*max(0.,1-q.mask.sphere.a-chosen);
        }
    }
    bool varies()const{return masses.size()>1;}
    // A change of ordered/oriented path without a change of the
    // draw multiset is distinct from adding or losing layers.
    bool reordered()const{
        set<Order> sets;
        for(const auto& [path,m]:masses){
            auto ids=path;
            for(int& id:ids)id=abs(id);
            sort(ids.begin(),ids.end());
            if(!sets.insert(std::move(ids)).second)return true;
        }
        return false;
    }
};
enum Arm { Fixed,Prior,Uniform,Split,Clip,Goal,N };
struct Record {
    Group group=Group::Neighbor;
    bool oldSafe=false;
    array<Mask,8> masks{};
    array<Sample,8> samples{};
    int partial=0,full=0,fallbacks=0,jointCuts=0;
    double four=0,area=0,goalMass=0;
    array<Energy,N> energy{};
    array<V,N> code{};
    Energy low8{},low192{};
    Orders eight,dense;
    bool active()const{return group!=Group::Neighbor&&group!=Group::Miss;}
    bool added()const{return group==Group::Wave||group==Group::Torus;}
    bool varying()const{return eight.varies()||dense.varies();}
    bool switchOnly()const{return !partial&&full>0&&full<8;}
    void choose(int j,double w){
        const Sample& v=samples[j];
        const Mask& m=masks[j];
        Energy fixed{v.fixedWave,v.fixedBall,v.fixedBackground};
        Energy region{v.wave,v.ball,v.background};
        insist(peak(fixed.total()-v.fixed)<1e-10&&peak(region.total()-v.candidate)<1e-10,
               "lost light terms");
        insist(active()||peak(v.fixed-v.candidate)==0,"inactive correction");
        if(group==Group::Clear)insist(m.phase()==0,"wave on prior-clear site");
        four+=w*v.four;
        fallbacks+=v.fallback;
        full+=m.phase()==2;partial+=m.partial();
        jointCuts+=m.partial()&&m.sphere.a>eps&&m.sphere.a<1-eps;
        energy[Fixed].add(fixed,w);
        energy[Prior].add(group==Group::Clear?region:fixed,w);
        energy[Uniform].add(m.partial()?fixed:region,w);
        energy[Split].add(region,w);
    }
    void finish(){
        for(int i=0;i<N;++i)code[i]=ballLight::display(energy[i].total());
        if(!partial)insist(peak(code[Uniform]-code[Split])==0,"split changed uniform poses");
    }
};
using Rows=map<Pixel,Record>;
struct Audit {
    mixed::oracle::Cost work;
    double lane=0,area=0,wet=0,joint=0,mass=0,low8=0,low192=0;
    void add(Record& r,const Reference& q,int j,bool sparse,double w){
        if(sparse){
            const auto& mask=r.masks[j];
            if(r.active()){
                area=max(area,gap(q.mask.sphere,mask.sphere));
                wet=max(wet,gap(q.mask.wet,mask.wet));
                joint=max(joint,gap(q.mask.joint,mask.joint));
            }
            r.area+=w*q.mask.sphere.a;
            r.energy[Clip].add(q.high,w);r.low8.add(q.low,w);
            r.eight.observe(q,w,&r.samples[j].suffix);
        }else{
            r.goalMass+=w*q.mask.sphere.a;
            r.energy[Goal].add(q.high,w);r.low192.add(q.low,w);
            r.dense.observe(q,w,nullptr);
        }
    }
    void verify(int f,Pixel p,Record& r,rim::Mass m){
        r.finish();
        mass=max({mass,abs(r.four-m.lane),abs(r.area-m.area),abs(r.goalMass-m.goal)});
        low8=max(low8,peak(r.code[Clip]-ballLight::display(r.low8.total())));
        low192=max(low192,peak(r.code[Goal]-ballLight::display(r.low192.total())));
        if(f==31&&p==mixed::focus){
            mixed::checkFocus(r.four,r.area,r.goalMass);
            insist(r.full==8&&abs(peak(r.code[Fixed]-r.code[Goal])-13.86387878)<1e-4&&
                   abs(peak(r.code[Split]-r.code[Goal])-.03564637961)<1e-4,"patch result drift");
        }
    }
    void print()const{
        work.print();
        cout<<"checks lanes="<<lane<<" sphere="<<area<<" wet="<<wet<<" joint="<<joint
            <<" census="<<mass<<" sensitivity8="<<low8<<" sensitivity192="<<low192<<'\n';
        insist(lane<1e-7&&max({area,wet,joint,mass})<1e-8&&work.removed<1e-5,
               "independent ordered reference disagrees");
    }
};
} // namespace transfer
