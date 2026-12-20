#pragma once
namespace room::timing {
// The same exposure records back all comparisons. Do not let a clock
// change its population by observing more or less than another clock.
struct Change {
    long better=0,worse=0;
    double loss=0;
    Pixel where{};
    void add(Pixel p,double diff){
        better+=diff< -1e-6;worse+=diff>1e-6;
        if(diff>loss){loss=diff;where=p;}
    }
    void print(const char* k)const{
        cout<<" "<<k<<"="<<better<<","<<worse<<","<<loss<<"@"<<where.first<<","<<where.second;
    }
};
struct Match {
    long n=0;
    array<array<md::Errors,3>,Count> err{};
    array<array<Change,3>,3> change{};
    void add(Pixel p,size_t i,const Exposure& b,const Exposure* a=nullptr){
        ++n;
        double peakError[Count][3]{};
        for(int k=0;k<Count;++k){
            const auto& r=b.rows[k][i];
            const auto* prev=a?&a->rows[k][i]:nullptr;
            err[k][0].add(p,r,prev,md::Eight,md::Dense);
            err[k][1].add(p,r,prev,md::Eight,md::Area8);
            err[k][2].add(p,r,prev,md::Area8,md::Dense);
            auto diff=[&](const md::Row& s,int q){
                auto value=[&](const md::Value& v){return q==0?v.base:q==1?v.edit:v.effect();};
                return value(s[md::Eight])-value(s[md::Dense]);
            };
            for(int q=0;q<3;++q){
                V d=diff(r,q);
                if(prev)d=d-diff(*prev,q);
                peakError[k][q]=peak(d);
            }
        }
        for(int q=0;q<3;++q){
            change[0][q].add(p,peakError[Mid][q]-peakError[Left][q]);
            change[1][q].add(p,peakError[Anchored][q]-peakError[Left][q]);
            change[2][q].add(p,peakError[Anchored][q]-peakError[Mid][q]);
        }
    }
    void print(const std::string& label)const{
        const char* kind[]{"total","space","time"};
        const char* pair[]{"midVsU","anchoredVsU","anchoredVsMid"};
        for(int k=0;k<Count;++k)for(int t=0;t<3;++t){
            cout<<"score "<<label<<" "<<names[k]<<" "<<kind[t]<<" n="<<n;
            err[k][t].print();
        }
        for(int j=0;j<3;++j){
            cout<<"change "<<label<<" "<<pair[j]<<" n="<<n;
            change[j][0].print("base");change[j][1].print("coral");change[j][2].print("effect");
            cout<<'\n';
        }
    }
};

struct Reach {
    long seen=0,changed=0,miss=0,extra=0,falseEdit=0,lost=0,hidden=0;
    double mass=0,lossMass=0,largest=0;
    Pixel site{};
    void add(Pixel p,const md::Row& r){
        const auto& sample=r[md::Eight];const auto& truth=r[md::Dense];
        bool hit=sample.l.target>md::eps;
        bool value=peak(sample.bytes())>0,visible=peak(truth.bytes())>0;
        mass+=sample.l.target;seen+=hit;changed+=value;
        if(!hit&&r.visible()){++miss;lossMass+=truth.l.target;}
        extra+=hit&&!r.visible();falseEdit+=value&&!visible;
        hidden+=r[md::Area8].l.target<=md::eps&&r.visible();
        if(!value&&visible){
            ++lost;
            if(peak(truth.effect())>largest){largest=peak(truth.effect());site=p;}
        }
    }
    void print(int f,int k)const{
        cout<<"reach f="<<f<<" "<<names[k]<<" hits="<<seen<<" mass="<<mass<<" changed="<<changed
            <<" missed="<<miss<<" missedMass="<<lossMass<<" extra="<<extra<<" noAreaAtNodes="<<hidden
            <<" lostEdit="<<lost<<" falseEdit="<<falseEdit<<" lostPeak="<<largest
            <<"@"<<site.first<<","<<site.second<<'\n';
    }
};
inline void witness(int f,Pixel p,size_t i,const Exposure& x){
    const auto& ref=x.rows[Left][i];
    cout<<"witness f="<<f<<" p="<<p.first<<","<<p.second<<" firstLast="<<ref.first<<","<<ref.last<<'\n';
    auto show=[](const char* name,const md::Value& v,const md::Value& area){
        auto rgb=[](const char* key,V q){cout<<" "<<key<<"="<<q.x<<","<<q.y<<","<<q.z;};
        cout<<"film "<<name<<" mass="<<v.l.target<<" area="<<area.l.target;
        rgb("base",v.base);rgb("coral",v.edit);rgb("editBytes",v.bytes());rgb("areaEffect",area.effect());
        cout<<'\n';
    };
    show("m192",ref[md::Dense],ref[md::Dense]);
    for(int k=0;k<Count;++k)show(names[k],x.rows[k][i][md::Eight],x.rows[k][i][md::Area8]);
}

inline void compare(const Frame& a,const Frame& b,const md::Window& window,
                    const Exposure& left,const Exposure& right,bool complete){
    std::map<std::string,Match> groups;
    array<array<Reach,Count>,2> reach{};
    array<md::Exposure,2> baseline{};
    md::Errors spatial,phase;
    for(size_t i=0;i<window.sites.size();++i){
        Pixel p=window.sites[i];
        auto& l=left.rows[Left][i];auto& r=right.rows[Left][i];
        groups["left"].add(p,i,left);
        groups["right"].add(p,i,right);
        groups["jump"].add(p,i,right,&left);
        if(l.observed()||r.observed())groups["targetJump"].add(p,i,right,&left);
        if(!l.visible()&&r.visible())groups["emergence"].add(p,i,right,&left);
        if(r.first>7./8)groups["late"].add(p,i,right);
        for(int t=0;t<2;++t){
            const auto& e=t?right:left;
            const auto& v=e.rows[Left][i];
            for(int k=0;k<Count;++k)reach[t][k].add(p,e.rows[k][i]);
            baseline[t].add(p,v);
            spatial.add(p,v,nullptr,md::Low,md::Dense);
            phase.add(p,v,nullptr,md::Even,md::Odd);
        }
    }
    const auto& target=groups["targetJump"];
    if(complete&&(a.f==58||a.f==59))pin(a.f,long(window.sites.size()),target.n,target.err[Left][0]);
    Set examples;
    for(int t=0;t<2;++t){
        int f=t?b.f:a.f;
        baseline[t].print(f);
        for(int k=0;k<Count;++k){
            const auto& s=reach[t][k];
            s.print(f,k);
            if(s.lost)examples.insert(s.site);
        }
    }
    cout<<"referenceSensitivity spatial n="<<2*window.sites.size();spatial.print();
    cout<<"referenceSensitivity interleaved96 n="<<2*window.sites.size();phase.print();
    for(auto& [name,s]:groups)if(s.n)s.print(name);
    if(target.n){
        for(auto& e:target.err)if(e[0].effect.hi>0)examples.insert(e[0].effect.at);
        for(auto& q:target.change)if(q[2].loss>0)examples.insert(q[2].where);
    }
    for(auto p:examples){
        size_t i=std::lower_bound(window.sites.begin(),window.sites.end(),p)-window.sites.begin();
        witness(a.f,p,i,left);witness(b.f,p,i,right);
    }
}
} // namespace room::timing
