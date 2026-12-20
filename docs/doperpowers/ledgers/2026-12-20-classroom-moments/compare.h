#pragma once
namespace room::moments {
struct Scores {
    space::Match paired;
    // In this order the first five residuals telescope to spatial
    // error as signed vectors, not as squared norms. Last is a negative.
    struct Term {const char* name;int a,b;md::Errors error{};};
    Term terms[6]{
        {"opening",openBias,md::Area8},
        {"fallback",withFallback,openBias},
        {"litVisible",highHidden,withFallback},
        {"litHidden",refCenters,highHidden},
        {"geometry",md::Eight,refCenters},
        {"misassign",wrongOwner,md::Eight}
    };
    void add(Pixel p,size_t i,const Endpoint& end,const Endpoint* start=nullptr){
        paired.add(p,i,end.data,start?&start->data:nullptr);
        const auto& r=end.data.rows[Centroid][i];
        const auto* l=start?&start->data.rows[Centroid][i]:nullptr;
        for(auto& term:terms)term.error.add(p,r,l,term.a,term.b);
    }
    void print(const std::string& group,bool details)const{
        if(!paired.n)return;
        auto show=[&](const char* name,const char* kind,const md::Errors& err){
            cout<<"score "<<group<<" "<<name<<" "<<kind<<" n="<<paired.n;
            err.print();
        };
        for(int k=0;k<Arms;++k){
            show(label[k],"total",paired.total[k]);
            show(label[k],"space",paired.spatial[k]);
        }
        show("shared","time",paired.time);
        cout<<"change "<<group<<" momentsVsFixed n="<<paired.n;
        paired.change[0].print("base");paired.change[1].print("coral");paired.change[2].print("effect");
        cout<<'\n';
        if(details)for(auto& term:terms)show(label[Centroid],term.name,term.error);
    }
};
inline void witness(int f,Pixel p,size_t i,const Endpoint& end){
    auto& r=end.data.rows[Centroid][i];
    auto& m=end.marks[i];
    cout<<"witness f="<<f<<" p="<<p.first<<","<<p.second<<" calls="<<m.calls
        <<" fallbackBits="<<m.fallbackBits<<" hiddenBits="<<m.hiddenBits<<" rescued="<<m.rescued;
    auto show=[](const char* name,const md::Value& v){
        auto rgb=[](V a){cout<<"/"<<a.x<<","<<a.y<<","<<a.z;};
        cout<<" "<<name<<"="<<v.l.target;
        rgb(v.base);rgb(v.edit);rgb(v.bytes());
    };
    show("M192",r[md::Dense]);show("area",r[md::Area8]);
    show(label[Stencil],end.data.rows[Stencil][i][md::Eight]);
    show(label[Centroid],r[md::Eight]);
    if(m.hidden)show("wrong",r[wrongOwner]);
    cout<<'\n';
}
inline void reach(int f,const md::Window& win,const Endpoint& e,Set& examples){
    for(int k=0;k<Arms;++k){
        timing::Reach s;
        for(size_t i=0;i<win.sites.size();++i)s.add(win.sites[i],e.data.rows[k][i]);
        cout<<"reach f="<<f<<" "<<label[k]<<" hits="<<s.seen<<" mass="<<s.mass<<" changed="<<s.changed
            <<" missed="<<s.miss<<" missedMass="<<s.lossMass<<" extra="<<s.extra
            <<" noAreaAtNodes="<<s.hidden<<" lostEdit="<<s.lost<<" falseEdit="<<s.falseEdit
            <<" lostPeak="<<s.largest<<"@"<<s.site.first<<","<<s.site.second<<'\n';
        if(s.lost)examples.insert(s.site);
    }
    cout<<"sensitivity f="<<f<<" low n="<<win.sites.size();e.sensitivity.print();
    cout<<"sensitivity f="<<f<<" interleaved96 n="<<win.sites.size();e.phase.print();
}
inline void compare(space::Pin pin,const md::Window& win,const Endpoint& a,const Endpoint& b,const Bill& bill){
    std::map<std::string,Scores> groups;
    long outside[Arms]{};
    for(size_t i=0;i<win.sites.size();++i){
        Pixel p=win.sites[i];
        auto& l=a.data.rows[Stencil][i];auto& r=b.data.rows[Stencil][i];
        groups["left"].add(p,i,a);groups["right"].add(p,i,b);
        groups["jump"].add(p,i,b,&a);
        if(a.data.selected[i]||b.data.selected[i])groups["targetJump"].add(p,i,b,&a);
        else for(int k=0;k<Arms;++k)
            outside[k]+=a.data.rows[k][i][md::Eight].l.target>0||b.data.rows[k][i][md::Eight].l.target>0;
        if(!l.visible()&&r.visible())groups["emergence"].add(p,i,b,&a);
        if(r.first>7./8)groups["late"].add(p,i,b);
        const Marks& x=a.marks[i];const Marks& y=b.marks[i];
        if(x.hidden||y.hidden)groups["hiddenJump"].add(p,i,b,&a);
        if(x.fallback||y.fallback)groups["fallbackJump"].add(p,i,b,&a);
        if(x.rescued||y.rescued)groups["bankedJump"].add(p,i,b,&a);
    }
    auto& target=groups["targetJump"].paired;
    if(int(win.sites.size())==pin.sites)
        pin.verify(target.total[Stencil],target.spatial[Stencil],target.time,target.n,
                   bill.fixedReplay.packedMismatch);
    cout<<"outsideTargetJump fixed="<<outside[0]<<" moments="<<outside[1]<<'\n';
    Set examples;
    reach(pin.f,win,a,examples);reach(pin.f+1,win,b,examples);
    for(auto& [name,s]:groups)s.print(name,name=="targetJump"||name=="jump"||name=="hiddenJump");
    target.examples(examples);
    const auto& jump=groups.at("jump");
    jump.paired.examples(examples);
    for(auto& term:jump.terms)
        for(auto e:{term.error.base,term.error.edit,term.error.effect})if(e.hi>1e-6)examples.insert(e.at);
    if(bill.audit.wrongPeak>0)examples.insert(bill.audit.at);
    for(auto p:examples){
        auto it=std::lower_bound(win.sites.begin(),win.sites.end(),p);
        check(it!=win.sites.end()&&*it==p,"missing witness");
        size_t i=it-win.sites.begin();
        witness(pin.f,p,i,a);witness(pin.f+1,p,i,b);
    }
}
} // namespace room::moments
