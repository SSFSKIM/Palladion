#pragma once
namespace room::temporal {
// Pre-film, pre-exposed linear RGB; the display background isn't scene light.
inline double y(V x){return dot(x,{.2126,.7152,.0722});}
inline double readY(const md::Value& v,int q){
    return y(q==0?v.l.base:q==1?v.l.edit:v.l.edit-v.l.base);
}
inline V readRGB(const md::Value& v,int q){return q==0?v.base:q==1?v.edit:v.effect();}
struct Scalar {
    double sse=0,hi=0;Pixel at{};
    void add(Pixel p,double a){
        sse+=a*a;
        if(std::abs(a)>hi){hi=std::abs(a);at=p;}
    }
};
struct Score {
    long n=0;
    struct Record {
        md::Errors total,time,space,even,odd;
        array<Scalar,3> linear{};
        array<timing::Change,3> loss{};
        Scalar yLoss;
        long yBetter=0,yWorse=0;
    };
    array<Record,Count> records{};
    void add(Pixel p,size_t i,const Endpoint& end,const Endpoint* start=nullptr){
        ++n;
        array<double,3> anchor{};
        double anchorY=0;
        for(int k=0;k<Count;++k){
            auto& d=records[k];
            const auto& b=end.rows[k][i];const auto* a=start?&start->rows[k][i]:nullptr;
            d.total.add(p,b,a,md::Eight,md::Dense);
            d.time.add(p,b,a,md::Area8,md::Dense);
            d.space.add(p,b,a,md::Eight,md::Area8);
            d.even.add(p,b,a,md::Eight,md::Even);
            d.odd.add(p,b,a,md::Eight,md::Odd);
            for(int q=0;q<3;++q){
                auto error=[&](const md::Row& row,auto read){
                    return read(row[md::Eight],q)-read(row[md::Dense],q);
                };
                double lum=error(b,readY);V rgb=error(b,readRGB);
                if(a){lum-=error(*a,readY);rgb=rgb-error(*a,readRGB);}
                d.linear[q].add(p,lum);
                if(k==R15){
                    anchor[q]=peak(rgb);
                    if(!q)anchorY=std::abs(lum);
                }else{
                    d.loss[q].add(p,peak(rgb)-anchor[q]);
                    if(!q){
                        double v=std::abs(lum)-anchorY;
                        d.yLoss.add(p,std::max(0.,v));
                        d.yBetter+=v< -1e-10;d.yWorse+=v>1e-10;
                    }
                }
            }
        }
    }
    void print(const std::string& name)const{
        if(!n)return;
        for(int k=0;k<Count;++k){
            const auto& d=records[k];
            auto show=[&](const char* which,const md::Errors& error){
                cout<<"timeScore "<<name<<" "<<names[k]<<" "<<which<<" n="<<n;
                error.print();
            };
            show("total",d.total);
            if(name=="jump"||name=="targetJump"){
                show("time",d.time);show("space",d.space);
                show("againstEven",d.even);show("againstOdd",d.odd);
            }
            cout<<"linearY "<<name<<" "<<names[k]<<" n="<<n;
            for(auto& part:d.linear)cout<<" "<<part.sse<<"/"<<part.hi<<"@"<<part.at.first<<","<<part.at.second;
            cout<<'\n';
            if(k==R15)continue;
            cout<<"vsR15 "<<name<<" "<<names[k]<<" n="<<n;
            d.loss[0].print("base");d.loss[1].print("coral");d.loss[2].print("effect");
            cout<<" baseY="<<d.yBetter<<","<<d.yWorse<<","<<d.yLoss.hi<<"@"
                <<d.yLoss.at.first<<","<<d.yLoss.at.second<<'\n';
        }
    }
    void examples(Set& dest)const{
        for(auto& d:records){
            for(auto v:{d.total.base,d.total.edit,d.total.effect})if(v.hi>0)dest.insert(v.at);
            if(d.yLoss.hi>0)dest.insert(d.yLoss.at);
            for(auto& v:d.loss)if(v.loss>0)dest.insert(v.where);
        }
    }
};
inline void witness(int f,Pixel p,size_t i,const Endpoint& e){
    auto& ref=e.rows[R15][i];
    cout<<"timeWitness f="<<f<<" p="<<p.first<<","<<p.second<<" firstLast="<<ref.first<<","<<ref.last;
    auto show=[](const char* name,const md::Value& v){
        auto rgb=[](V a){cout<<"/"<<a.x<<","<<a.y<<","<<a.z;};
        cout<<" "<<name<<"="<<v.l.target<<"/"<<readY(v,0)<<","<<readY(v,1);
        rgb(v.base);rgb(v.edit);rgb(v.bytes());
    };
    show("M192",ref[md::Dense]);
    for(int k=0;k<Count;++k)show(names[k],e.rows[k][i][md::Eight]);
    cout<<'\n';
}

inline void reach(int f,const md::Window& win,const Endpoint& e,Set& examples){
    for(int k=0;k<Count;++k){
        timing::Reach s;
        for(size_t i=0;i<win.sites.size();++i)s.add(win.sites[i],e.rows[k][i]);
        cout<<"reach f="<<f<<" "<<names[k]<<" hits="<<s.seen<<" mass="<<s.mass<<" changed="<<s.changed
            <<" missed="<<s.miss<<" missedMass="<<s.lossMass<<" extra="<<s.extra<<" noAreaAtNodes="<<s.hidden
            <<" lostEdit="<<s.lost<<" falseEdit="<<s.falseEdit<<" lostPeak="<<s.largest
            <<"@"<<s.site.first<<","<<s.site.second<<'\n';
        if(s.lost)examples.insert(s.site);
    }
    cout<<"sensitivity f="<<f<<" low n="<<win.sites.size();e.low.print();
    cout<<"sensitivity f="<<f<<" interleaved96 n="<<win.sites.size();e.phase.print();
}

inline void compare(space::Pin pin,const md::Window& win,const Endpoint& a,const Endpoint& b,const Bill& bill){
    std::map<std::string,Score> sets;
    long outside[Count]{};
    for(size_t i=0;i<win.sites.size();++i){
        Pixel p=win.sites[i];auto& l=a.rows[R15][i];auto& r=b.rows[R15][i];
        sets["left"].add(p,i,a);sets["right"].add(p,i,b);
        sets["jump"].add(p,i,b,&a);
        if(a.eligible[i]||b.eligible[i])sets["targetJump"].add(p,i,b,&a);
        else for(int k=0;k<Count;++k)
            outside[k]+=a.rows[k][i][md::Eight].l.target>0||b.rows[k][i][md::Eight].l.target>0;
        if(!l.visible()&&r.visible())sets["emergence"].add(p,i,b,&a);
        if(r.first>7./8)sets["late"].add(p,i,b);
        bool approximate=false;
        for(int k=0;k<Count;++k)approximate|=a.merged[k][i]||b.merged[k][i];
        if(approximate)sets["anyMergedJump"].add(p,i,b,&a);
    }
    auto& target=sets["targetJump"];
    if(int(win.sites.size())==pin.sites)
        verify(pin.f,bill.arms[R15].shades.calls,target.n,target.records[R15].total,target.records[Mid].time);
    cout<<"outsideTargetJump "<<outside[0]<<","<<outside[1]<<","<<outside[2]<<'\n';
    Set examples;
    reach(pin.f,win,a,examples);reach(pin.f+1,win,b,examples);
    for(auto& [name,s]:sets)s.print(name);
    target.examples(examples);sets.at("jump").examples(examples);
    for(auto p:examples){
        auto it=std::lower_bound(win.sites.begin(),win.sites.end(),p);
        check(it!=win.sites.end()&&*it==p,"missing clock witness");
        auto i=size_t(it-win.sites.begin());
        witness(pin.f,p,i,a);witness(pin.f+1,p,i,b);
    }
}
} // namespace room::temporal
