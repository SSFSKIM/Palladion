#pragma once
namespace events {
// Keep the measured refined policy as the paired baseline (Entry::legacy).
// Both policies use the original fixed colour on their inactive endpoint.
struct Match:refinement::Paired {
    double rms()const{return n?sqrt(old.sum/(3*n)):0;}
    void report(const char* label,bool pixels=false)const{
        cout<<label<<" n="<<n;
        if(n){
            old.print("before",n);now.print("events",n);
            cout<<" better="<<better<<" worse="<<worse<<" maxLoss="<<loss
                <<"@"<<harmFrame<<":"<<harm.first<<","<<harm.second;
            if(pixels)cout<<" byteOver1="<<overOld<<"->"<<overNew;
        }
        cout<<'\n';
    }
};
struct Dwell {
    struct Difference {
        double sum=0,high=0;
        long wrongSign=0;
        void add(double base,double paid,double goal){
            sum+=sq(paid-goal);
            high=max(high,abs(paid-goal));
            wrongSign+=abs(goal-base)>joint::eps&&abs(paid-base)>joint::eps
                       &&((goal>base)!=(paid>base));
        }
    };
    long n=0,uniform=0,noChange=0;
    Difference top,floor;
    void add(const joint::Entry& r){
        ++n;
        top.add(r.base.top,r.lit.top,r.goal.top);
        floor.add(r.base.ground,r.lit.ground,r.goal.ground);
        uniform+=max({r.base.top,r.base.ground,1-r.base.top-r.base.ground})>1-joint::eps;
        noChange+=max(abs(r.lit.top-r.base.top),abs(r.lit.ground-r.base.ground))<=joint::eps;
    }
    void print(const char* label)const{
        cout<<"dwell "<<label<<" n="<<n<<" oneClass8="<<uniform<<" noChange="<<noChange;
        if(n)cout<<" rmsTopFloor="<<sqrt(top.sum/n)<<","<<sqrt(floor.sum/n)
                 <<" peakTopFloor="<<top.high<<","<<floor.high
                 <<" oppositeCorrection="<<top.wrongSign<<","<<floor.wrongSign;
        cout<<'\n';
    }
};
struct Selection {
    refinement::Selection prior;
    Set halo,hits,onlyTail,all;
};
struct Pairs {
    Match packet,matched,changed,added,all;
    long packetSkip=0,oldSkip=0,newSkip=0;
    array<joint::Entry,2> worst{};
    void add(int f,const Selection& a,const Selection& b,const Rows& prev,const Rows& now){
        Set both=a.all;
        both.insert(b.all.begin(),b.all.end());
        long skipped=0;
        for(auto p:both){
            bool coarse=a.prior.packet.count(p)||b.prior.packet.count(p);
            bool original=a.prior.refined.count(p)||b.prior.refined.count(p);
            auto i=prev.find(p),j=now.find(p);
            if(i==prev.end()||j==now.end()){
                packetSkip+=coarse;
                ++(original?oldSkip:newSkip);
                ++skipped;
                continue;
            }
            const auto& l=i->second;
            const auto& r=j->second;
            check((l.active||r.active)&&original==(l.legacy||r.legacy),"pair support drift");
            if(coarse)packet.add(f,p,r,&l);
            (original?matched:added).add(f,p,r,&l);
            double before=all.now.high;
            all.add(f,p,r,&l);
            if(all.now.high>before)worst={l,r};
            if(original&&(l.legacy!=l.active||r.legacy!=r.active))changed.add(f,p,r,&l);
            if(f==52&&p==gap){
                auto jump=[&](bool old){
                    return peak(refinement::error(r,old)-refinement::error(l,old));
                };
                check(!l.legacy&&l.active&&r.legacy&&abs(jump(true)-1.036826511)<1e-6,
                      "prior peak changed");
                cout<<"gapJump prior="<<jump(true)<<" events="<<jump(false)<<'\n';
            }
        }
        cout<<"toFrame="<<f<<" attempts="<<both.size()<<" unavailable="<<skipped<<'\n';
    }
    void finish(bool small)const{
        check(packet.n==(small?738:20585)&&packetSkip==(small?0:30)
              &&abs(packet.rms()-(small?.08945884557:.05725473015))<1e-7,"packet cohort drift");
        check(matched.n==(small?762:20654)&&oldSkip==(small?8:84)
              &&abs(matched.rms()-(small?.08896069991:.05730274987))<1e-7,"refined cohort drift");
        check(matched.n+added.n==all.n,"pair accounting");
        cout<<"unscoredPairs originalPacketSubset="<<packetSkip<<" priorRefined="<<oldSkip
            <<" added="<<newSkip<<'\n';
        packet.report("originalPacketPairs");
        matched.report("priorRefinedPairs");changed.report("changedPriorPairs");
        added.report("addedPairs");all.report("expandedPairs");
        for(const auto& r:worst){
            V e=refinement::error(r,false);
            cout<<"expandedPeakEnd active="<<r.active<<" prior="<<r.legacy
                <<" dwell="<<r.lit.top<<","<<r.lit.ground
                <<" ref="<<r.goal.top<<","<<r.goal.ground
                <<" signed="<<e.x<<","<<e.y<<","<<e.z<<'\n';
        }
    }
};
} // namespace events
