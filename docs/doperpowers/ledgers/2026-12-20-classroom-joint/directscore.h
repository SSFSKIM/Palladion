#pragma once
// Score both endpoints and signed jumps without conditioning the
// candidate population or the work counters on any reference labels.
namespace room::beam_trial {
namespace md=motion_detail;
namespace bd=boundary;
namespace jn=joint;
using std::array;
using std::vector;
using std::cout;
enum Arm { Whole,Guarded,All,Low,High=ink::Reference };
constexpr Arm paths[]{Whole,Guarded,All};
constexpr Arm scores[]{Whole,Guarded,All,Low};
constexpr const char* names[]{"whole","guarded","all","low","unused","high"};

struct Rendered {
    array<ink::Value,3> value{};
    unsigned boundary=0,repair=0,zero=0;
};
struct Truth {
    ink::Value high,low;
    unsigned selected=0,hard=0,mixed=0,target=0,missing=0,zero=0;
};
struct Row {
    ink::Result result;
    bool zero=false,unknown=false;
    Row(const Rendered& r,const Truth& t){
        for(auto k:paths)result.value[k]=r.value[k];
        result.value[High]=t.high;result.value[Low]=t.low;
        zero=r.zero||t.zero;unknown=t.missing;
    }
};
struct Group {
    long n=0,total=0,zero=0,unknown=0;
    array<ink::Error,4> errors{};
    void add(Pixel p,const Row& b,const Row* a=nullptr){
        ++total;
        bool z=b.zero||(a&&a->zero),u=b.unknown||(a&&a->unknown);
        zero+=z;unknown+=u;
        if(z||u)return;
        ++n;
        for(auto k:scores)errors[k].add(p,k,b.result,a?&a->result:nullptr);
    }
    void print(const std::string& slice)const{
        cout<<"directGroup "<<slice<<" total="<<total<<" valid="<<n
            <<" zeroConflict="<<zero<<" unknown="<<unknown<<'\n';
        if(n)for(auto k:scores){
            cout<<"directScore "<<slice<<" "<<names[k]<<" n="<<n;
            errors[k].print();
        }
    }
};
using Pictures=array<vector<Rendered>,2>;
using References=array<vector<Truth>,2>;
inline void witness(Pixel p,size_t i,const Pictures& frames,const References& refs){
    auto& a=frames[0][i];auto& b=frames[1][i];
    auto& l=refs[0][i];auto& r=refs[1][i];
    cout<<"directWitness p="<<p.first<<","<<p.second;
    for(int f=0;f<2;++f){
        auto& x=frames[f][i];auto& t=refs[f][i];
        cout<<" "<<x.boundary<<","<<x.repair<<","<<t.hard<<","<<t.mixed<<","<<t.target;
    }
    auto rgb=[](V v){cout<<v.x<<","<<v.y<<","<<v.z;};
    auto jump=[&](const char* label,const ink::Value& x,const ink::Value& y){
        cout<<" "<<label<<"=";
        rgb(md::rounded(y.base)-md::rounded(x.base));cout<<"/";
        rgb(md::rounded(y.edit)-md::rounded(x.edit));cout<<"/";
        rgb(y.bytes()-x.bytes());
    };
    for(auto k:paths)jump(names[k],a.value[k],b.value[k]);
    jump("high",l.high,r.high);
    cout<<'\n';
}
inline void compare(const vector<Pixel>& sites,const Pictures& frames,const References& refs){
    std::map<std::string,Group> groups;
    for(size_t i=0;i<sites.size();++i){
        auto p=sites[i];
        auto& a=frames[0][i];auto& b=frames[1][i];
        auto& l=refs[0][i];auto& r=refs[1][i];
        Row x{a,l},y{b,r};
        groups["left"].add(p,x);groups["right"].add(p,y);
        auto add=[&](const char* name){groups[name].add(p,y,&x);};
        add("jump");add(l.selected||r.selected?"retainedJump":"outsideJump");
        if(a.boundary||b.boundary){
            add("boundaryJump");
            if((a.boundary&l.mixed)||(b.boundary&r.mixed))add("mixedBoundaryJump");
            else add("singleBoundaryJump");
            if(a.repair||b.repair)add("guardedJump");
        }else add("noBoundaryJump");
        if(l.hard||r.hard)add("hardJump");
        if(l.target||r.target)add("targetJump");
    }
    Set examples;
    for(auto& [name,g]:groups){
        g.print(name);
        if(name!="jump"&&name!="retainedJump")continue;
        for(auto k:paths){
            auto& e=g.errors[k];
            for(auto v:{e.base,e.coral,e.effect})if(v.hi>1e-6)examples.insert(v.at);
        }
    }
    for(auto p:examples){
        auto at=std::lower_bound(sites.begin(),sites.end(),p);
        check(at!=sites.end()&&*at==p,"missing beam witness");
        witness(p,size_t(at-sites.begin()),frames,refs);
    }
}
inline void scoreControl(){
    Rendered a,b;Truth l,r;
    l.high.base={1,1,1};r.high.base={4,1,1};
    a.value[All].base={2,1,1};b.value[All].base={5,1,1};
    Row left{a,l},right{b,r};
    Group g;g.add({},right,&left);
    b.zero=4;g.add({},Row{b,r},&left);
    r.missing=2;g.add({},Row{a,r});
    check(g.total==3&&g.n==1&&g.zero==1&&g.unknown==1&&g.errors[All].base.hi==0&&
          g.errors[Whole].base.hi==3&&g.errors[Whole].effect.over==1,"direct score control");
}
} // namespace room::beam_trial
