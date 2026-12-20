#pragma once
namespace residual {
struct Report {
    map<string,Compare> groups;
    FlagAudit audit;
    void pixel(int f,Pixel p,const Record& r,const Extra& x){
        Values value(r,x);
        auto add=[&](const char* key){groups[key].add(f,p,value);};
        if(r.group==transfer::Group::Neighbor){add("neighbor");return;}
        add("rim");
        if(!r.active()){add("miss");return;}
        add("cuts");
        if(r.added()){
            add("new");
            add(r.varying()?"newVary":"newStable");
            add(r.group==transfer::Group::Wave?"waveStop":"torusStop");
        }else add("clear");
        if(r.partial)add("partial");
        add(x.flags?"flagged":"unflagged");
        if(x.failed)add("fallback");
        if(r.varying())add(x.found?"hitMulti":"missMulti");
        else if(x.flags)add("stableFlagged");
        audit.site.add(x.flags,r.varying());
        audit.ordered.add(x.flags,r.eight.reordered()||r.dense.reordered());
    }
    void pair(Pixel p,const Record& a,const Record& b,const Extra& l,const Extra& r){
        Values u(a,l),v(b,r);
        auto add=[&](const char* key){groups[key].add(32,p,v,&u);};
        add("pairs");
        add(a.oldSafe&&b.oldSafe?"oldPairs":"lostPairs");
        if(a.added()||b.added())add("newPairs");
        if(a.partial||b.partial)add("partialPairs");
        if(!a.active()&&!b.active())add("fixedPairs");
        bool flagged=l.flags||r.flags;
        bool varying=a.varying()||b.varying();
        add(varying?"varyPairs":"stablePairs");
        if((a.active()&&a.varying())||(b.active()&&b.varying()))add("varyCutPairs");
        if(flagged)add("flagPairs");
        audit.pair.add(flagged,varying);
        if(!a.dense.masses.empty()&&!b.dense.masses.empty()){
            auto dominant=[](const transfer::Orders& q){
                return max_element(q.masses.begin(),q.masses.end(),[](const auto& x,const auto& y){
                    return x.second<y.second;
                })->first;
            };
            bool changed=dominant(a.dense)!=dominant(b.dense);
            if(changed)add("changePairs");
            audit.change.add(flagged,changed);
        }
    }
    void show(const transfer::Job& job,const array<Extras,2>& extras)const{
        audit.print();
        for(const auto& [k,g]:groups)g.print(k);
        set<Pixel> examples;
        for(Pixel p:{bowl,torus})if(job.sites.count(p))examples.insert(p);
        for(const char* k:{"cuts","newVary","newStable","partial","pairs","varyPairs","changePairs"}){
            auto it=groups.find(k);
            if(it==groups.end())continue;
            const auto& s=it->second;
            for(auto stat:{s.total[Quad],s.total[Adaptive],s.quad.harm,s.adaptive.harm,s.selector.harm})
                if(stat.high>0)examples.insert(stat.at);
        }
        for(auto p:examples)for(int i=0;i<2;++i){
            const Record& r=job.frames[i].rows.at(p);
            const Extra& x=extras[i].at(p);
            transfer::detail(31+i,p,r);
            Values value(r,x);
            cout<<"revision f="<<31+i<<" p="<<p.first<<","<<p.second<<" flags=";
            for(auto b:x.use)cout<<b;
            for(int k:{Quad,Adaptive}){
                auto e=value.rgb[k]-value.truth,b=value.back[k]-value.truthBack;
                cout<<" error"<<k<<"="<<e.x<<","<<e.y<<","<<e.z
                    <<" back"<<k<<"="<<b.x<<","<<b.y<<","<<b.z;
            }
            transfer::Histogram paths;
            for(int j=0;j<8;++j)for(int k=0;k<4;++k)if(!x.quad[j].suffix[k].empty())
                paths[x.quad[j].suffix[k]]+=x.wt[j][k]*(j?2.:1.)/15;
            cout<<" quadTransmitted=";
            for(const auto& [key,m]:paths){
                for(int id:key)cout<<id<<",";
                cout<<":"<<m<<";";
            }
            cout<<'\n';
        }
    }
};
} // namespace residual
