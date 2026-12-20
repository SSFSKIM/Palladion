#pragma once
namespace transfer {
struct Stat {
    double sum=0,high=0;
    int frame=0;
    Pixel at{};
    void take(int f,Pixel p,double e){
        if(e>high){high=e;frame=f;at=p;}
    }
    void add(int f,Pixel p,V e){
        insist(isfinite(dot2(e)),"invalid comparison");
        sum+=dot2(e);
        take(f,p,peak(e));
    }
    void where()const{cout<<high<<"@"<<frame<<":"<<at.first<<","<<at.second;}
    void print(const char* name)const{cout<<" "<<name<<"="<<sum<<"/";where();}
};

struct Scores {
    long n=0;
    array<Stat,4> total{},space{};
    Stat timing,wave,ball,background,fixedBackground,loss,vsUniform;
    long better=0,worse=0,won=0,lost=0;
    array<long,4> bytes{};
    void add(int f,Pixel p,const Record& r,const Record* a){
        ++n;
        auto diff=[&](int i,int k){
            V v=r.code[i]-r.code[k];
            return a?v-(a->code[i]-a->code[k]):v;
        };
        for(int i=Fixed;i<=Split;++i){
            total[i].add(f,p,diff(i,Goal));
            space[i].add(f,p,diff(i,Clip));
            if(!a)bytes[i]+=rim::bytePeak(r.code[i],r.code[Goal])>1;
        }
        timing.add(f,p,diff(Clip,Goal));
        auto term=[&](int i,V Energy::*field){
            auto residual=[&](const Record& q){return (q.energy[i].*field)-(q.energy[Clip].*field);};
            return a?residual(r)-residual(*a):residual(r);
        };
        wave.add(f,p,term(Split,&Energy::wave));ball.add(f,p,term(Split,&Energy::ball));
        background.add(f,p,term(Split,&Energy::suffix));
        fixedBackground.add(f,p,term(Fixed,&Energy::suffix));
        double result=peak(diff(Split,Goal));
        double d=result-peak(diff(Fixed,Goal)),u=result-peak(diff(Uniform,Goal));
        better+=d< -1e-6;worse+=d>1e-6;won+=u< -1e-6;lost+=u>1e-6;
        loss.take(f,p,d);vsUniform.take(f,p,u);
    }
    void print(const string& group)const{
        cout<<"stats "<<group<<" n="<<n;
        const char* all[]{"fixed","prior","uniform","split"};
        const char* at[]{"fixed8","prior8","uniform8","split8"};
        for(int i=0;i<4;++i)total[i].print(all[i]);
        for(int i=0;i<4;++i)space[i].print(at[i]);
        timing.print("clock");wave.print("wave");ball.print("ball");
        fixedBackground.print("fixedBack");background.print("back");
        cout<<" byteOver1="<<bytes[0]<<","<<bytes[1]<<","<<bytes[2]<<","<<bytes[3]
            <<" better="<<better<<" worse="<<worse<<" splitWon="<<won<<" splitLost="<<lost
            <<" loss=";loss.where();cout<<" lossVsUniform=";vsUniform.where();cout<<'\n';
    }
};

struct Report {
    map<string,Scores> groups;
    map<Order,array<double,2>> paths;
    long multi8=0,multi192=0,missing=0,minor=0,probes=0,partial=0,joint=0,fallbacks=0;
    long varying8=0,varying192=0,permutation=0;
    double outsideArea=0;
    void pixel(int f,Pixel p,const Record& r){
        auto add=[&](const char* k){groups[k].add(f,p,r,nullptr);};
        if(r.group==Group::Neighbor){add("neighbor");return;}
        add("rim");
        if(!r.active()){add("miss");return;}
        add("cuts");
        if(r.added()){
            add("new");add(r.group==Group::Wave?"waveStop":"torusStop");
            add(r.varying()?"newVary":"newStable");
            for(const auto& [path,m]:r.eight.masses)paths[path][0]+=m;
            for(const auto& [path,m]:r.dense.masses)paths[path][1]+=m;
        }else add("clear");
        add(r.partial?"partial":r.switchOnly()?"toggle":r.full?"wet":"dry");
        if(r.jointCuts)add("jointCuts");
        if(r.fallbacks)add("fallback");
        if(r.eight.multi||r.dense.multi)add("multiSuffix");
        if(r.eight.nondominant)add("minority");
        multi8+=r.eight.multi;multi192+=r.dense.multi;
        varying8+=r.eight.varies();varying192+=r.dense.varies();
        permutation+=r.eight.reordered()||r.dense.reordered();
        missing+=r.eight.outside;minor+=r.eight.nondominant;probes+=r.eight.probes;
        outsideArea+=r.eight.outsideArea;partial+=r.partial;joint+=r.jointCuts;
        fallbacks+=r.fallbacks;
    }
    void pair(Pixel p,const Record& a,const Record& b){
        auto add=[&](const char* k){groups[k].add(32,p,b,&a);};
        add("pairs");
        add(a.oldSafe&&b.oldSafe?"oldPairs":"lostPairs");
        if(a.added()||b.added())add("newPairs");
        if(a.partial||b.partial)add("partialPairs");
        if(a.varying()||b.varying())add("varyPairs");
        if(!a.active()&&!b.active())add("fixedPairs");
        if(!a.dense.masses.empty()&&!b.dense.masses.empty()){
            auto dominant=[](const Orders& q){
                return max_element(q.masses.begin(),q.masses.end(),[](const auto& u,const auto& v){
                    return u.second<v.second;
                })->first;
            };
            if(dominant(a.dense)!=dominant(b.dense))add("changePairs");
        }
    }
    void print()const{
        for(const auto& [name,score]:groups)score.print(name);
        for(const auto& [path,m]:paths){
            cout<<"newSuffix order=";
            for(int id:path)cout<<id<<",";
            cout<<" area8="<<m[0]<<" area192="<<m[1]<<'\n';
        }
        cout<<"orders multiPoses8="<<multi8<<" multiPoses192="<<multi192
            <<" varyingSites8="<<varying8<<" varyingSites192="<<varying192
            <<" orderOrSideOnly="<<permutation<<" probes="<<probes
            <<" notPresent="<<missing<<" notLargest="<<minor<<" otherMass="<<outsideArea
            <<" partialPoses="<<partial<<" jointPoses="<<joint<<" fallbackPoses="<<fallbacks<<'\n';
    }
};

inline void detail(int f,Pixel p,const Record& r){
    cout<<"detail f="<<f<<" p="<<p.first<<","<<p.second<<" class="<<int(r.group)
        <<" partial="<<r.partial<<" joint="<<r.jointCuts<<" full="<<r.full<<" fallback="<<r.fallbacks
        <<" fractions="<<r.four<<","<<r.area<<","<<r.goalMass;
    for(int k:{Fixed,Uniform,Split,Clip}){
        auto e=r.code[k]-r.code[Goal];
        cout<<" e"<<k<<"="<<e.x<<","<<e.y<<","<<e.z;
    }
    auto orders=[](const char* key,const Orders& q){
        cout<<" "<<key<<"=";
        for(const auto& [path,m]:q.masses){
            for(int id:path)cout<<id<<",";
            cout<<":"<<m<<";";
        }
    };
    orders("suffix8",r.eight);orders("suffix192",r.dense);
    cout<<" paid=";
    for(const auto& s:r.samples){
        for(int id:s.suffix)cout<<id<<",";
        cout<<";";
    }
    cout<<'\n';
}
} // namespace transfer
