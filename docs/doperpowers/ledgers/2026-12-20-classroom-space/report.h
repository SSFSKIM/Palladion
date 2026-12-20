#pragma once
namespace room::space {
// Raw SSE, peak, rounded outliers and worst regression at matched sites.
// Total and spatial share the sample; time has no dependence on the table.
struct Match {
    long n=0;
    array<md::Errors,Strategies> total{},spatial{};
    md::Errors time;
    array<timing::Change,3> change{};
    void add(Pixel p,size_t i,const Exposure& end,const Exposure* start=nullptr){
        ++n;
        double residual[Strategies][3]{};
        for(int k=0;k<Strategies;++k){
            const auto& b=end.rows[k][i];
            const auto* a=start?&start->rows[k][i]:nullptr;
            total[k].add(p,b,a,md::Eight,md::Dense);
            spatial[k].add(p,b,a,md::Eight,md::Area8);
            if(k==Fixed)time.add(p,b,a,md::Area8,md::Dense);
            for(int q=0;q<3;++q){
                auto err=[&](const md::Row& row){
                    auto field=[&](const md::Value& v){return q==0?v.base:q==1?v.edit:v.effect();};
                    return field(row[md::Eight])-field(row[md::Dense]);
                };
                residual[k][q]=peak(a?err(b)-err(*a):err(b));
            }
        }
        for(int q=0;q<3;++q)change[q].add(p,residual[Net][q]-residual[Fixed][q]);
    }
    void print(const std::string& group)const{
        auto show=[&](const char* name,const char* kind,const md::Errors& e){
            cout<<"score "<<group<<" "<<name<<" "<<kind<<" n="<<n;
            e.print();
        };
        for(int k=0;k<Strategies;++k){
            show(names[k],"total",total[k]);
            show(names[k],"space",spatial[k]);
        }
        show("shared","time",time);
        cout<<"change "<<group<<" netVsFixed n="<<n;
        change[0].print("base");change[1].print("coral");change[2].print("effect");cout<<'\n';
    }
    void examples(Set& keys)const{
        for(auto& e:total)for(auto r:{e.base,e.edit,e.effect})if(r.hi>0)keys.insert(r.at);
        for(auto& e:spatial)if(e.effect.hi>0)keys.insert(e.effect.at);
        for(auto& c:change)if(c.loss>0)keys.insert(c.where);
    }
};

inline void witness(int f,Pixel p,size_t i,const Exposure& e){
    const auto& r=e.rows[Fixed][i];
    cout<<"witness f="<<f<<" p="<<p.first<<","<<p.second<<" firstLast="<<r.first<<","<<r.last;
    auto show=[](const char* name,const md::Value& v){
        auto rgb=[](V a){cout<<"/"<<a.x<<","<<a.y<<","<<a.z;};
        cout<<" "<<name<<"="<<v.l.target;
        rgb(v.base);rgb(v.edit);rgb(v.bytes());
    };
    show("M192",r[md::Dense]);show("area",r[md::Area8]);
    for(int k=0;k<Strategies;++k)show(names[k],e.rows[k][i][md::Eight]);
    cout<<'\n';
}

inline void reach(int f,const md::Window& window,const Exposure& e,Set& examples){
    for(int k=0;k<Strategies;++k){
        timing::Reach s;
        for(size_t i=0;i<window.sites.size();++i)s.add(window.sites[i],e.rows[k][i]);
        cout<<"reach f="<<f<<" "<<names[k]<<" hits="<<s.seen<<" mass="<<s.mass<<" changed="<<s.changed
            <<" missed="<<s.miss<<" missedMass="<<s.lossMass<<" extra="<<s.extra
            <<" noAreaAtNodes="<<s.hidden<<" lostEdit="<<s.lost<<" falseEdit="<<s.falseEdit
            <<" lostPeak="<<s.largest<<"@"<<s.site.first<<","<<s.site.second<<'\n';
        if(s.lost)examples.insert(s.site);
    }
}

inline void report(Pin pin,const md::Window& window,const Exposure& a,const Exposure& b,const Work& bill){
    std::map<std::string,Match> groups;
    md::Errors spatial,phase;
    long outside[Strategies]{};
    for(size_t i=0;i<window.sites.size();++i){
        Pixel p=window.sites[i];
        const auto& l=a.rows[Fixed][i];const auto& r=b.rows[Fixed][i];
        groups["left"].add(p,i,a);groups["right"].add(p,i,b);
        groups["jump"].add(p,i,b,&a);
        if(a.selected[i]||b.selected[i])groups["targetJump"].add(p,i,b,&a);
        else for(int k=0;k<Strategies;++k)
            outside[k]+=a.rows[k][i][md::Eight].l.target>0||b.rows[k][i][md::Eight].l.target>0;
        if(!l.visible()&&r.visible())groups["emergence"].add(p,i,b,&a);
        if(r.first>7./8)groups["late"].add(p,i,b);
        for(auto v:{&l,&r}){
            spatial.add(p,*v,nullptr,md::Low,md::Dense);
            phase.add(p,*v,nullptr,md::Even,md::Odd);
        }
    }
    const auto& target=groups["targetJump"];
    if(int(window.sites.size())==pin.sites)
        pin.verify(target.total[Fixed],target.spatial[Fixed],target.time,target.n,
                   bill.cost[Fixed].response.packedMismatch);
    cout<<"outsideTargetJump fixed="<<outside[Fixed]<<" net="<<outside[Net]<<'\n';
    Set examples;
    reach(pin.f,window,a,examples);reach(pin.f+1,window,b,examples);
    cout<<"referenceSensitivity spatial n="<<2*window.sites.size();spatial.print();
    cout<<"referenceSensitivity interleaved96 n="<<2*window.sites.size();phase.print();
    for(auto& [name,s]:groups)if(s.n)s.print(name);
    target.examples(examples);groups.at("jump").examples(examples);
    for(auto p:examples){
        auto it=std::lower_bound(window.sites.begin(),window.sites.end(),p);
        check(it!=window.sites.end()&&*it==p,"missing witness");
        size_t i=it-window.sites.begin();
        witness(pin.f,p,i,a);witness(pin.f+1,p,i,b);
    }
}
} // namespace room::space
