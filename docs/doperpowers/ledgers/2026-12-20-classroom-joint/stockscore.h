#pragma once
namespace room::recorded {
namespace md=motion_detail;
namespace jn=joint;
using std::array;
using std::vector;
using std::cout;
using jn::Point;
using jn::Patch;
using jn::Area;
using jn::Move;
using jn::Low;
using jn::Reference;
constexpr jn::Arm paid[]{Point,Patch,Area,Move};
constexpr jn::Arm arms[]{Point,Patch,Area,Move,Low,Reference};

// Certified status, geometric line and entity are not part of the
// packed run key. The same state can carry different light at each pose.
struct Picture {
    jn::Result display;
    unsigned certified=0,visible=0,mixed=0,unknownPartial=0,sliver=0;
    unsigned target=0,unseen=0;
    bool sameKeySwitch=false;
};
struct Group {
    long n=0;
    array<ink::Error,jn::Count> error{};
    void add(Pixel p,const Picture& b,const Picture* a=nullptr){
        ++n;
        for(auto k:arms)if(k!=Reference){
            auto earlier=a?a->display.pair(k):ink::Result{};
            error[k].add(p,0,b.display.pair(k),a?&earlier:nullptr);
        }
    }
    void print(const std::string& name)const{
        for(auto k:arms)if(k!=Reference){
            cout<<"stockScore "<<name<<" "<<jn::names[k]<<" n="<<n;
            error[k].print();
        }
    }
};
inline void witness(Pixel p,const Picture& a,const Picture& b){
    cout<<"stockWitness p="<<p.first<<","<<p.second;
    auto masks=[](const Picture& v){
        cout<<" "<<v.certified<<","<<v.visible<<","<<v.mixed<<","<<v.unknownPartial;
    };
    masks(a);masks(b);
    auto rgb=[](V x){cout<<x.x<<","<<x.y<<","<<x.z;};
    for(auto k:arms)if(k!=Low){
        auto& l=a.display.v[k];auto& r=b.display.v[k];
        cout<<" "<<jn::names[k]<<"=";
        rgb(md::rounded(r.base)-md::rounded(l.base));cout<<"/";
        rgb(md::rounded(r.edit)-md::rounded(l.edit));cout<<"/";
        rgb(r.bytes()-l.bytes());
    }
    cout<<'\n';
}
inline void compare(const vector<Pixel>& sites,const vector<Picture>& a,const vector<Picture>& b){
    std::map<std::string,Group> groups;
    for(size_t i=0;i<sites.size();++i){
        Pixel p=sites[i];auto& l=a[i];auto& r=b[i];
        groups["left"].add(p,l);groups["right"].add(p,r);
        auto add=[&](const char* name){groups[name].add(p,r,&l);};
        add("jump");
        check(l.certified||r.certified,"site outside certified union");
        if(l.visible||r.visible)add("visibleJump");
        if(l.mixed||r.mixed)add("mixedJump");
        if(l.unseen||r.unseen)add("unseenJump");
        if(l.target||r.target)add("targetJump");
        if(l.sliver||r.sliver)add("sliverJump");
        if(l.unknownPartial||r.unknownPartial)add("unknownPartialJump");
        if(l.certified==255&&r.certified==255)add("allCertifiedJump");
        else add("handoffJump");
        if(l.sameKeySwitch||r.sameKeySwitch)add("sameKeySwitchJump");
    }
    for(auto& [name,g]:groups)g.print(name);
    Set examples;
    for(auto k:paid){
        auto& e=groups.at("jump").error[k];
        for(auto v:{e.base,e.coral,e.effect})if(v.hi>1e-6)examples.insert(v.at);
    }
    for(auto p:examples){
        auto at=std::lower_bound(sites.begin(),sites.end(),p);
        check(at!=sites.end()&&*at==p,"missing stock witness");
        auto i=size_t(at-sites.begin());
        witness(p,a[i],b[i]);
    }
}

// Hand-calculated rounded display changes. A still per-frame bias
// cancels in a jump; an edit jump is not the jump of the edited image.
inline void scoreControl(){
    Picture a,b;
    a.display.v[Reference]={{10,20,30},{12,20,30}};
    b.display.v[Reference]={{12,20,30},{11,20,30}};
    a.display.v[Point]={{11,20,30},{13,20,30}};
    b.display.v[Point]={{13,20,30},{14,20,30}};
    Group g;g.add({1,1},b,&a);
    auto& e=g.error[Point];
    check(e.base.hi==0&&e.coral.hi==2&&e.effect.hi==2&&e.effect.over==1&&
          e.changedBase==0&&e.changedCoral==1&&e.changedEffect==1,"signed jump comparison");
}
} // namespace room::recorded
