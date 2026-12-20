#pragma once
// No score classes are available to the producer, geometry or integrator.
namespace room::edge_trial {
namespace md=room::motion_detail;
namespace jn=room::joint;
namespace bd=room::boundary;
using std::array;
using std::vector;
using std::cout;
using pqfilm::Kind;
enum Method { Reduced,Guarded,All,Low,High=ink::Reference,Count=ink::Methods };
constexpr Method methods[]{Reduced,Guarded,All,Low,High};
constexpr const char* names[]{"reduced","guarded","all","low","unused","high"};

struct Picture {
    fields::Flags flags;
    unsigned hard=0,guarded=0;
    ink::Result out;
    bool mixedHard()const{return (hard&flags.mixed)!=0;}
};
struct Group {
    long total=0,n=0,zero=0,unknown=0;
    array<ink::Error,Count> errors{};
    void add(Pixel p,const Picture& b,const Picture* a=nullptr){
        ++total;
        zero+=b.flags.zeroConflict||(a&&a->flags.zeroConflict);
        unknown+=b.flags.unknown||(a&&a->flags.unknown);
        if(!b.flags.valid()||(a&&!a->flags.valid()))return;
        ++n;
        for(auto k:methods)if(k!=High)errors[k].add(p,k,b.out,a?&a->out:nullptr);
    }
    void print(const std::string& name)const{
        cout<<"boundaryGroup "<<name<<" total="<<total<<" valid="<<n
            <<" zeroConflict="<<zero<<" unknown="<<unknown<<'\n';
        if(n)for(auto k:methods)if(k!=High){
            cout<<"boundaryScore "<<name<<" "<<names[k]<<" n="<<n;
            errors[k].print();
        }
    }
};
inline void witness(Pixel p,const Picture& a,const Picture& b){
    cout<<"boundaryWitness p="<<p.first<<","<<p.second;
    for(auto* r:{&a,&b})cout<<" "<<r->hard<<","<<r->guarded<<","<<r->flags.mixed
                          <<","<<r->flags.old<<","<<r->flags.uncertain;
    auto rgb=[](V v){cout<<v.x<<","<<v.y<<","<<v.z;};
    for(auto k:{Reduced,Guarded,All,High}){
        auto& x=a.out.value[k];auto& y=b.out.value[k];
        cout<<" "<<names[k]<<"=";
        rgb(md::rounded(y.base)-md::rounded(x.base));cout<<"/";
        rgb(md::rounded(y.edit)-md::rounded(x.edit));
    }
    cout<<'\n';
}
inline void compare(const vector<Pixel>& sites,const vector<Picture>& left,const vector<Picture>& right){
    std::map<std::string,Group> groups;
    for(size_t i=0;i<sites.size();++i){
        Pixel p=sites[i];auto& a=left[i];auto& b=right[i];
        groups["left"].add(p,a);groups["right"].add(p,b);
        auto add=[&](const char* key){groups[key].add(p,b,&a);};
        add("jump");
        bool previous=a.flags.old||b.flags.old;
        add(previous?"previousJump":"neverJump");
        if(a.hard||b.hard){
            add("hardJump");add(previous?"previousHardJump":"neverHardJump");
            if(a.guarded||b.guarded)add("guardedJump");
            if(a.mixedHard()||b.mixedHard())add("mixedHardJump");
            else add("singleHardJump");
        }else add("noHardJump");
        if(a.flags.uncertain||b.flags.uncertain)add("uncertainJump");
        else if(a.flags.complex||b.flags.complex)add("complexJump");
    }
    Set examples;
    for(auto& [key,g]:groups){
        g.print(key);
        if(key!="jump"&&key!="hardJump")continue;
        for(auto k:{Reduced,Guarded,All}){
            auto& e=g.errors[k];
            for(auto v:{e.base,e.coral,e.effect})if(v.hi>1e-6)examples.insert(v.at);
        }
    }
    for(auto p:examples){
        auto it=std::lower_bound(sites.begin(),sites.end(),p);
        check(it!=sites.end()&&*it==p,"missing boundary witness");
        size_t i=size_t(it-sites.begin());
        witness(p,left[i],right[i]);
    }
}

// Deliberately disjoint hard and mixed masks:
// a multi-owner pixel at another pose does not make a hard step mixed.
inline void scoreControls(){
    Picture a,b;
    a.hard=1;a.flags.mixed=2;b.hard=b.flags.mixed=2;
    check(!a.mixedHard()&&b.mixedHard(),"cross-pose attribution");
    a.out.value[High].base={4,0,0};b.out.value[High].base={7,0,0};
    a.out.value[Guarded].base={1,0,0};b.out.value[Guarded].base={4,0,0};
    Group g;g.add({},b,&a);
    check(g.errors[Reduced].base.hi==3&&g.errors[Guarded].base.hi==0&&
          g.errors[All].base.over==1,"boundary score or reference index");
}
} // namespace room::edge_trial
