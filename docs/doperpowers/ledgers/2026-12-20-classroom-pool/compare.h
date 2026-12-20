#pragma once
namespace room::pool {
struct Scores {
    space::Match paired;
    md::Errors prior;
    timing::Change change[3];
    struct Term {const char* name;int a,b;md::Errors error{};};
    Term terms[6]{
        {"opening",ideal,md::Area8},
        {"centroids",full,ideal},
        {"oldFallback",old,full},
        {"fallback",selected,full},
        {"same",coalesced,selected},
        {"views",md::Eight,coalesced}
    };
    void add(Pixel p,size_t i,const Endpoint& end,const Endpoint* start=nullptr){
        paired.add(p,i,end.data,start?&start->data:nullptr);
        const auto& r=end.data.rows[Pool][i];
        const auto* l=start?&start->data.rows[Pool][i]:nullptr;
        prior.add(p,r,l,old,md::Dense);
        for(auto& t:terms)t.error.add(p,r,l,t.a,t.b);
        for(int q=0;q<3;++q){
            auto norm=[&](int k){
                auto error=[&](const md::Row& exposure){
                    auto get=[&](const md::Value& v){return q==0?v.base:q==1?v.edit:v.effect();};
                    return get(exposure[k])-get(exposure[md::Dense]);
                };
                return peak(l?error(r)-error(*l):error(r));
            };
            change[q].add(p,norm(md::Eight)-norm(old));
        }
    }
    void print(const std::string& group,bool details)const{
        if(!paired.n)return;
        auto show=[&](const char* name,const char* kind,const md::Errors& err){
            cout<<"score "<<group<<" "<<name<<" "<<kind<<" n="<<paired.n;
            err.print();
        };
        show("R15","total",paired.total[Fixed]);
        show("R15mom","total",prior);
        show("R15pool","total",paired.total[Pool]);
        show("R15pool","space",paired.spatial[Pool]);
        show("shared","time",paired.time);
        auto showChange=[&](const char* name,const auto& delta){
            cout<<"change "<<group<<" "<<name<<" n="<<paired.n;
            delta[0].print("base");delta[1].print("coral");delta[2].print("effect");cout<<'\n';
        };
        showChange("poolVsFixed",paired.change);
        showChange("poolVsMom",change);
        if(details)for(auto& t:terms)show("R15pool",t.name,t.error);
    }
    void examples(Set& dest)const{
        paired.examples(dest);
        for(auto x:{prior.base,prior.edit,prior.effect})if(x.hi>0)dest.insert(x.at);
        for(auto& c:change)if(c.loss>0)dest.insert(c.where);
        for(auto& term:terms)if(term.error.effect.hi>1e-12)dest.insert(term.error.effect.at);
    }
};
inline void witness(int f,Pixel p,size_t i,const Endpoint& end){
    const auto& r=end.data.rows[Pool][i];
    auto m=end.flags[i];
    cout<<"witness f="<<f<<" p="<<p.first<<","<<p.second<<" calls="<<m.calls
        <<" priorBits="<<m.prior<<" fallbackBits="<<m.mask<<" approximate="<<m.approx;
    auto show=[](const char* name,const md::Value& v){
        auto rgb=[](V a){cout<<"/"<<a.x<<","<<a.y<<","<<a.z;};
        cout<<" "<<name<<"="<<v.l.target;
        rgb(v.base);rgb(v.edit);rgb(v.bytes());
    };
    show("M192",r[md::Dense]);show("area",r[md::Area8]);
    show("R15",end.data.rows[Fixed][i][md::Eight]);
    show("R15mom",r[old]);show("full",r[full]);show("R15pool",r[md::Eight]);
    cout<<'\n';
}
inline void reach(int f,const md::Window& win,const Endpoint& end,Set& examples){
    timing::Reach arms[3]{};
    for(size_t i=0;i<win.sites.size();++i){
        Pixel p=win.sites[i];
        arms[0].add(p,end.data.rows[Fixed][i]);
        auto r=end.data.rows[Pool][i];
        arms[2].add(p,r);
        r.val[md::Eight]=r[old];arms[1].add(p,r);
    }
    const char* names[]{"R15","R15mom","R15pool"};
    for(int k=0;k<3;++k){
        const auto& s=arms[k];
        cout<<"reach f="<<f<<" "<<names[k]<<" hits="<<s.seen<<" mass="<<s.mass<<" changed="<<s.changed
            <<" missed="<<s.miss<<" missedMass="<<s.lossMass<<" extra="<<s.extra
            <<" noAreaAtNodes="<<s.hidden<<" lostEdit="<<s.lost<<" falseEdit="<<s.falseEdit
            <<" lostPeak="<<s.largest<<"@"<<s.site.first<<","<<s.site.second<<'\n';
        if(s.lost)examples.insert(s.site);
    }
    cout<<"sensitivity f="<<f<<" low n="<<win.sites.size();end.low.print();
    cout<<"sensitivity f="<<f<<" interleaved96 n="<<win.sites.size();end.phase.print();
}
inline void compare(space::Pin pin,const md::Window& win,const Endpoint& a,const Endpoint& b,const Work& bill){
    std::map<std::string,Scores> sets;
    long outside=0;
    for(size_t i=0;i<win.sites.size();++i){
        Pixel p=win.sites[i];
        auto& l=a.data.rows[Pool][i];auto& r=b.data.rows[Pool][i];
        sets["left"].add(p,i,a);sets["right"].add(p,i,b);
        sets["jump"].add(p,i,b,&a);
        if(a.data.selected[i]||b.data.selected[i])sets["targetJump"].add(p,i,b,&a);
        else outside+=l[md::Eight].l.target>0||r[md::Eight].l.target>0;
        if(!l.visible()&&r.visible())sets["emergence"].add(p,i,b,&a);
        if(r.first>7./8)sets["late"].add(p,i,b);
        auto x=a.flags[i],y=b.flags[i];
        if(x.prior||y.prior)sets["oldFallbackJump"].add(p,i,b,&a);
        if(x.mask||y.mask)sets["fallbackJump"].add(p,i,b,&a);
        if(x.approx||y.approx)sets["approxJump"].add(p,i,b,&a);
    }
    auto& target=sets["targetJump"];
    if(int(win.sites.size())==pin.sites){
        auto& t=target.paired;
        pin.verify(t.total[Fixed],t.spatial[Fixed],t.time,t.n,bill.fixedResponse.packedMismatch);
        previous(pin.f,bill.priorCalls,bill.priorFallback,target.prior);
    }
    cout<<"outsideTargetJump pool="<<outside<<'\n';
    Set examples;
    reach(pin.f,win,a,examples);reach(pin.f+1,win,b,examples);
    for(auto& [name,s]:sets)s.print(name,name=="jump"||name=="targetJump"||name=="approxJump");
    target.examples(examples);sets.at("jump").examples(examples);
    for(auto p:examples){
        auto it=std::lower_bound(win.sites.begin(),win.sites.end(),p);
        check(it!=win.sites.end()&&*it==p,"missing pooled witness");
        size_t i=it-win.sites.begin();
        witness(pin.f,p,i,a);witness(pin.f+1,p,i,b);
    }
}
} // namespace room::pool
