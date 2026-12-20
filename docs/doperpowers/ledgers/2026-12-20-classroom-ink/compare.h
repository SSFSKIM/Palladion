#pragma once
namespace room::ink {
struct Error {
    md::Residual base,coral,effect;
    long changedBase=0,changedCoral=0,changedEffect=0,missed=0,falseEdit=0;
    void add(Pixel p,int k,const Result& b,const Result* a){
        auto difference=[&](auto read){
            auto error=[&](const Result& r){return read(r.value[k])-read(r.value[Reference]);};
            return a?error(b)-error(*a):error(b);
        };
        auto eb=difference([](const Value& v){return md::rounded(v.base);});
        auto ec=difference([](const Value& v){return md::rounded(v.edit);});
        auto ee=difference([](const Value& v){return v.bytes();});
        base.add(p,difference([](const Value& v){return v.base;}),eb);
        coral.add(p,difference([](const Value& v){return v.edit;}),ec);
        effect.add(p,difference([](const Value& v){return v.effect();}),ee);
        changedBase+=peak(eb)>0;changedCoral+=peak(ec)>0;changedEffect+=peak(ee)>0;
        auto active=[&](int t){
            V codes=b.value[t].bytes();
            if(a)codes=codes-a->value[t].bytes();
            return peak(codes)>0;
        };
        missed+=active(Reference)&&!active(k);falseEdit+=active(k)&&!active(Reference);
    }
    void print()const{
        base.print("base");coral.print("coral");effect.print("effect");
        cout<<" different="<<changedBase<<","<<changedCoral<<","<<changedEffect
            <<" lost="<<missed<<" false="<<falseEdit<<'\n';
    }
};
struct Group {
    long n=0;
    array<Error,Reference> error{};
    void add(Pixel p,const Result& b,const Result* a=nullptr){
        ++n;
        for(int k=0;k<Reference;++k)error[k].add(p,k,b,a);
    }
    void print(const std::string& kind)const{
        for(int k=0;k<Reference;++k){
            cout<<"inkScore "<<kind<<" "<<methods[k]<<" n="<<n;
            error[k].print();
        }
    }
};
inline void witness(Pixel p,int f,const Result& r){
    cout<<"inkWitness f="<<f<<" p="<<p.first<<","<<p.second<<" runs="<<r.runs
        <<" edge="<<r.edge<<" sliver="<<r.sliver<<" overlap="<<r.overlap
        <<" hidden="<<r.hidden<<" partialReturn="<<r.partialReturn;
    auto rgb=[](V v){cout<<v.x<<","<<v.y<<","<<v.z;};
    for(auto k:{Point4,Independent,Conditional,Reference}){
        auto& v=r.value[k];
        cout<<" "<<methods[k]<<"=";rgb(v.base);cout<<"/";rgb(v.edit);cout<<"/";rgb(v.bytes());
    }
    cout<<'\n';
}
inline void compare(const md::Window& win,const Crop& left,const Crop& right){
    for(int d=0;d<normals;++d)for(int k=0;k<styles;++k){
        cout<<"inkPair";label(d,k);cout<<'\n';
        const auto& a=left[d][k];const auto& b=right[d][k];
        std::map<std::string,Group> groups;
        for(size_t i=0;i<win.sites.size();++i){
            Pixel p=win.sites[i];auto& l=a[i];auto& r=b[i];
            check(l.edge==r.edge&&l.runs==r.runs&&l.sliver==r.sliver&&l.partialReturn==r.partialReturn,
                  "same overlay trajectory changed by backdrop");
            groups["left"].add(p,l);groups["right"].add(p,r);
            groups["jump"].add(p,r,&l);
            if(r.edge)groups["edgeJump"].add(p,r,&l);
            if(l.overlap||r.overlap)groups["overlapJump"].add(p,r,&l);
            if(l.hidden||r.hidden)groups["hiddenJump"].add(p,r,&l);
            if(r.sliver)groups["sliverJump"].add(p,r,&l);
            if(r.partialReturn)groups["returnJump"].add(p,r,&l);
        }
        for(auto& [name,g]:groups)g.print(name);
        Set examples;
        for(auto& [name,g]:groups){
            if(name!="overlapJump"&&name!="sliverJump"&&name!="edgeJump"&&name!="hiddenJump")continue;
            for(int arm=0;arm<=Independent;++arm){
                auto& e=g.error[arm];
                if(e.effect.hi>1e-6)examples.insert(e.effect.at);
                if(name=="edgeJump"&&e.coral.hi>1e-6)examples.insert(e.coral.at);
            }
        }
        for(auto p:examples){
            auto it=std::lower_bound(win.sites.begin(),win.sites.end(),p);
            check(it!=win.sites.end()&&*it==p,"missing ink witness");
            auto i=size_t(it-win.sites.begin());
            witness(p,59,a[i]);witness(p,60,b[i]);
        }
    }
}
} // namespace room::ink
