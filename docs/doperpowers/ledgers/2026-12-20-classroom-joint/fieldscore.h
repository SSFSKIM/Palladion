#pragma once
// The old and reduced high-order hybrids change only which steps
// condition on the field; they never change the packed Screen transfer.
namespace room::fields {
namespace md=motion_detail;
namespace jn=joint;
using std::array;
using std::vector;
using std::cout;
using pqfilm::Kind;

enum Method { Points,Whole,Reduced,OldHigh,ReducedHigh,FullCenter,Low,High,Count };
constexpr const char* names[]{"point4","whole","reduced","oldHigh","reducedHigh","fullCenter","low","high"};
struct Flags {
    unsigned old=0,partial=0,line=0,fresh=0,complex=0,uncertain=0,mixed=0,zeroConflict=0,unknown=0;
    bool valid()const{return !zeroConflict&&!unknown;}
    void note(int j,Kind k,bool certified,double alpha,bool known,bool positive,bool multi){
        unsigned bit=1u<<j;
        if(certified)old|=bit;
        if(alpha==1)return;
        if(!known)unknown|=bit;
        else if(!positive)zeroConflict|=bit;
        if(!certified&&alpha>0)partial|=bit;
        if(k==Kind::Line){
            line|=bit;
            if(!certified)fresh|=bit;
        }
        if(k==Kind::Complex)complex|=bit;
        if(k==Kind::Uncertain)uncertain|=bit;
        if(multi)mixed|=bit;
    }
};
struct Picture {
    Flags flags;
    array<ink::Value,Count> v{};
    ink::Result pair(int k)const{
        ink::Result r;
        r.value[0]=v[k];r.value[ink::Reference]=v[High];
        return r;
    }
};
struct Group {
    long total=0,n=0,zero=0,unknown=0;
    array<ink::Error,High> errors{};
    void add(Pixel p,const Picture& b,const Picture* a=nullptr){
        ++total;
        zero+=b.flags.zeroConflict||(a&&a->flags.zeroConflict);
        unknown+=b.flags.unknown||(a&&a->flags.unknown);
        if(!b.flags.valid()||(a&&!a->flags.valid()))return;
        ++n;
        for(int k=0;k<High;++k){
            auto left=a?a->pair(k):ink::Result{};
            errors[k].add(p,0,b.pair(k),a?&left:nullptr);
        }
    }
    void print(const std::string& name)const{
        cout<<"fieldGroup "<<name<<" total="<<total<<" valid="<<n
            <<" zeroConflict="<<zero<<" unknown="<<unknown<<'\n';
        if(n)for(int k=0;k<High;++k){
            cout<<"fieldScore "<<name<<" "<<names[k]<<" n="<<n;
            errors[k].print();
        }
    }
};
inline void witness(Pixel p,const Picture& a,const Picture& b){
    cout<<"fieldWitness p="<<p.first<<","<<p.second;
    for(auto f:{a.flags,b.flags})
        cout<<" "<<f.old<<","<<f.partial<<","<<f.line<<","<<f.fresh<<","
            <<f.complex<<","<<f.uncertain<<","<<f.mixed;
    auto rgb=[](V v){cout<<v.x<<","<<v.y<<","<<v.z;};
    for(int k=0;k<Count;++k)if(k!=Low){
        cout<<" "<<names[k]<<"=";
        rgb(md::rounded(b.v[k].base)-md::rounded(a.v[k].base));cout<<"/";
        rgb(md::rounded(b.v[k].edit)-md::rounded(a.v[k].edit));
    }
    cout<<'\n';
}
inline void compare(const vector<Pixel>& sites,const vector<Picture>& left,const vector<Picture>& right){
    std::map<std::string,Group> groups;
    for(size_t i=0;i<sites.size();++i){
        auto p=sites[i];auto& a=left[i];auto& b=right[i];
        groups["left"].add(p,a);groups["right"].add(p,b);
        auto add=[&](const char* slice){groups[slice].add(p,b,&a);};
        const auto& l=a.flags;const auto& r=b.flags;
        bool legacy=l.old||r.old;
        bool complex=l.complex||r.complex,uncertain=l.uncertain||r.uncertain;
        add("jump");add(legacy?"previousJump":"neverJump");
        if(l.partial||r.partial)add(legacy?"previousPartialJump":"neverPartialJump");
        if(l.fresh||r.fresh)add("newLineJump");
        if(l.mixed||r.mixed)add("mixedJump");
        if(complex)add(legacy?"previousComplexJump":"neverComplexJump");
        // Disjoint fallback breakdown, considering only steps whose
        // packed alpha allows any backdrop to reach the picture.
        if(uncertain)add("uncertainJump");
        else if(complex)add("complexJump");
        else if(l.line||r.line)add("reducibleJump");
        else add("constantJump");
    }
    for(auto& [s,g]:groups)g.print(s);
    Set examples;
    for(auto& e:groups.at("jump").errors)
        for(auto v:{e.base,e.coral,e.effect})if(v.hi>1e-6)examples.insert(v.at);
    for(auto p:examples){
        auto at=std::lower_bound(sites.begin(),sites.end(),p);
        check(at!=sites.end()&&*at==p,"missing field witness");
        size_t i=size_t(at-sites.begin());
        witness(p,left[i],right[i]);
    }
}

// Neither opaque paint with unknown geometry nor a failed line
// reduction with valid cells invalidates an exposure. Zero visible
// mass with a nonopaque packed record has no conditional mean.
inline void scoreControls(){
    Picture a,b;
    a.flags.note(0,Kind::Uncertain,false,1,false,false,false);
    b.flags.note(1,Kind::Uncertain,false,.5,true,true,false);
    a.v[OldHigh].base={10,0,0};b.v[OldHigh].base={12,0,0};
    Group g;g.add({},b,&a);
    b.flags.note(2,Kind::Zero,false,.999,true,false,false);
    g.add({},b,&a);
    a.flags.note(3,Kind::Uncertain,false,.25,false,false,false);
    g.add({},a);
    check(g.n==1&&g.total==3&&g.zero==1&&g.unknown==1&&g.errors[OldHigh].base.sse==4&&
          b.flags.zeroConflict==4&&a.flags.unknown==8,"field censorship or jump changed");
}
} // namespace room::fields
