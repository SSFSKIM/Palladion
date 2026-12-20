#pragma once
namespace room::opening {
struct Score {
    long n=0;
    struct Term {const char* name;int a,b;md::Errors e{};};
    Term terms[11]{
        {"pool",prior,md::Dense},
        {"hybrid",hybrid,md::Dense},
        {"area",md::Eight,md::Dense},
        {"time",md::Area8,md::Dense},
        {"space",md::Eight,md::Area8},
        {"openingChange",hybrid,prior},
        {"vsHybrid",md::Eight,hybrid},
        {"centroids",owners,md::Area8},
        {"fallback",selected,owners},
        {"same",same,selected},
        {"views",md::Eight,same}
    };
    timing::Change change[3];
    void add(Pixel p,const md::Row& r,const md::Row* l=nullptr){
        ++n;
        for(auto& t:terms)t.e.add(p,r,l,t.a,t.b);
        for(int q=0;q<3;++q){
            auto norm=[&](int k){
                auto error=[&](const md::Row& v){
                    auto get=[&](const md::Value& x){return q==0?x.base:q==1?x.edit:x.effect();};
                    return get(v[k])-get(v[md::Dense]);
                };
                return peak(l?error(r)-error(*l):error(r));
            };
            change[q].add(p,norm(md::Eight)-norm(prior));
        }
    }
    void print(const std::string& name)const{
        if(!n)return;
        for(auto& t:terms){
            cout<<"openingScore "<<name<<" "<<t.name<<" n="<<n;
            t.e.print();
            if(t.a==md::Eight&&t.b==md::Area8&&name!="targetJump"&&name!="jump")break;
        }
        cout<<"change "<<name<<" areaVsPool n="<<n;
        change[0].print("base");change[1].print("coral");change[2].print("effect");cout<<'\n';
    }
    void examples(Set& keys)const{
        for(auto& t:terms)for(auto x:{t.e.base,t.e.edit,t.e.effect})if(x.hi>1e-6)keys.insert(x.at);
        for(auto& c:change)if(c.loss>1e-6)keys.insert(c.where);
    }
};

inline void reach(int f,const md::Window& win,const Endpoint& e,Set& examples){
    pool::reach(f,win,e.before,examples);
    timing::Reach s;
    for(size_t i=0;i<win.sites.size();++i)s.add(win.sites[i],e.rows[i]);
    cout<<"reach f="<<f<<" R15area hits="<<s.seen<<" mass="<<s.mass<<" changed="<<s.changed
        <<" missed="<<s.miss<<" missedMass="<<s.lossMass<<" extra="<<s.extra
        <<" noAreaAtNodes="<<s.hidden<<" lostEdit="<<s.lost<<" falseEdit="<<s.falseEdit
        <<" lostPeak="<<s.largest<<"@"<<s.site.first<<","<<s.site.second<<'\n';
    if(s.lost)examples.insert(s.site);
}
inline void witness(int f,Pixel p,size_t i,const Endpoint& e){
    auto& r=e.rows[i];auto& m=e.flags[i];auto& b=e.before.flags[i];
    cout<<"witness f="<<f<<" p="<<p.first<<","<<p.second<<" calls="<<b.calls<<","<<m.calls
        <<" fallbackBits="<<b.mask<<","<<m.fallback<<" approximate="<<b.approx<<","<<m.approx
        <<" pickMiss="<<m.miss;
    auto show=[](const char* name,const md::Value& v){
        auto rgb=[](V a){cout<<"/"<<a.x<<","<<a.y<<","<<a.z;};
        cout<<" "<<name<<"="<<v.l.target;
        rgb(v.base);rgb(v.edit);rgb(v.bytes());
    };
    show("M192",r[md::Dense]);show("clipped",r[md::Area8]);
    show("pool",r[prior]);show("hybrid",r[hybrid]);show("area",r[md::Eight]);
    cout<<'\n';
}
inline void compare(space::Pin pin,const md::Window& win,const Endpoint& a,const Endpoint& b,const Bill& bill){
    std::map<std::string,Score> groups;
    pool::Scores priorControl;
    long outside=0;
    for(size_t i=0;i<win.sites.size();++i){
        auto p=win.sites[i];
        const auto& l=a.rows[i];const auto& r=b.rows[i];
        groups["left"].add(p,l);groups["right"].add(p,r);groups["jump"].add(p,r,&l);
        if(a.before.data.selected[i]||b.before.data.selected[i]){
            groups["targetJump"].add(p,r,&l);
            priorControl.add(p,i,b.before,&a.before);
        }else outside+=l[md::Eight].l.target>0||r[md::Eight].l.target>0;
        if(!l.visible()&&r.visible())groups["emergence"].add(p,r,&l);
        if(r.first>7./8)groups["late"].add(p,r);
        if(a.flags[i].approx||b.flags[i].approx)groups["approxJump"].add(p,r,&l);
        if(a.flags[i].miss||b.flags[i].miss)groups["pickMissJump"].add(p,r,&l);
        if(a.flags[i].fallback||b.flags[i].fallback)groups["fallbackJump"].add(p,r,&l);
    }
    const auto& target=groups["targetJump"];
    if(int(win.sites.size())==pin.sites){
        const auto& m=priorControl.paired;
        const auto& replay=bill.replay;
        pin.verify(m.total[pool::Fixed],m.spatial[pool::Fixed],m.time,m.n,replay.fixedResponse.packedMismatch);
        pool::previous(pin.f,replay.priorCalls,replay.priorFallback,priorControl.prior);
        pinPrior(pin.f,replay.expected,replay.price.approxSites,target.terms[0].e);
    }
    cout<<"outsideTargetJump area="<<outside<<'\n';
    Set examples;
    reach(pin.f,win,a,examples);reach(pin.f+1,win,b,examples);
    for(auto& [name,t]:groups)t.print(name);
    target.examples(examples);groups.at("jump").examples(examples);
    for(auto p:examples){
        auto it=std::lower_bound(win.sites.begin(),win.sites.end(),p);
        check(it!=win.sites.end()&&*it==p,"missing opening witness");
        auto i=size_t(it-win.sites.begin());
        witness(pin.f,p,i,a);witness(pin.f+1,p,i,b);
    }
}
} // namespace room::opening
