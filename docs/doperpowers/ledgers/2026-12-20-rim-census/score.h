#pragma once
namespace rim {
// Coverage refers to the isolated mesh even where the scene guard
// declined. This measures selection bias, never RGB behind a blocker.
struct Geom {
    long n=0,empty=0,full=0;
    double mass=0,fixed=0,time=0,dense=0,policy=0;
    void add(Mass m,bool active){
        ++n;mass+=m.goal;
        fixed+=sq(m.lane-m.goal);time+=sq(m.area-m.goal);
        dense+=sq(m.denseLane-m.goal);
        policy+=sq((active?m.area:m.lane)-m.goal);
        empty+=m.lane<1e-10&&m.goal>1e-10;
        full+=m.lane>1-1e-10&&m.goal<1-1e-10;
    }
    void print(const char* label)const{
        cout<<"geometry "<<label<<" n="<<n<<" mass="<<mass;
        if(n)cout<<" laneRms="<<sqrt(fixed/n)<<" areaRms="<<sqrt(time/n)
                 <<" denseLaneRms="<<sqrt(dense/n)<<" selectiveRms="<<sqrt(policy/n)
                 <<" laneSSE="<<fixed<<" falseEmpty="<<empty<<" falseFull="<<full;
        cout<<'\n';
    }
};

struct Residual {
    double ss=0,high=0;
    int f=0;
    Pixel site{};
    void add(int frame,Pixel p,V error){
        insist(isfinite(dot2(error)),"invalid colour residual");
        ss+=dot2(error);
        if(peak(error)>high){high=peak(error);f=frame;site=p;}
    }
    void print(const char* label,long n)const{
        cout<<" "<<label<<"="<<sqrt(ss/(3*n))<<"/"<<high<<"@"<<f<<":"<<site.first<<","<<site.second;
    }
};
inline int bytePeak(V a,V b){
    auto delta=[](double x,double y){return abs(int(floor(x+.5))-int(floor(y+.5)));};
    return max({delta(a.x,b.x),delta(a.y,b.y),delta(a.z,b.z)});
}
struct Scores {
    Residual fixed,after,fixedSpatial,afterSpatial,time;
    long n=0,better=0,worse=0,overFixed=0,overAfter=0;
    double loss=0;
    int f=0;
    Pixel site{};
    void add(int frame,Pixel p,const Row& r,const Row* prev=nullptr){
        ++n;
        auto error=[&](V Row::*a,V Row::*b){
            V e=(r.*a)-(r.*b);
            if(prev)e=e-((prev->*a)-(prev->*b));
            return e;
        };
        V a=error(&Row::fixed,&Row::truth),b=error(&Row::candidate,&Row::truth);
        fixed.add(frame,p,a);after.add(frame,p,b);
        fixedSpatial.add(frame,p,error(&Row::fixed,&Row::clip8));
        afterSpatial.add(frame,p,error(&Row::candidate,&Row::clip8));
        time.add(frame,p,error(&Row::clip8,&Row::truth));
        double change=peak(b)-peak(a);
        better+=change< -1e-6;worse+=change>1e-6;
        if(change>loss){loss=change;f=frame;site=p;}
        if(!prev){
            overFixed+=bytePeak(r.fixed,r.truth)>1;
            overAfter+=bytePeak(r.candidate,r.truth)>1;
        }
    }
    void print(const char* label,bool pair=false)const{
        cout<<(pair?"jump ":"pixel ")<<label<<" n="<<n;
        if(n){
            fixed.print("fixed",n);after.print("policy",n);
            fixedSpatial.print("fixedSpace",n);afterSpatial.print("policySpace",n);
            time.print("time",n);
            cout<<" better="<<better<<" worse="<<worse<<" maxLoss="<<loss<<"@"<<f<<":"<<site.first<<","<<site.second;
            if(!pair)cout<<" byteOver1="<<overFixed<<"->"<<overAfter;
        }
        cout<<'\n';
    }
};
inline void endpoint(int f,Pixel p,const Row& r){
    auto show=[](const char* name,V v){cout<<" "<<name<<"="<<v.x<<","<<v.y<<","<<v.z;};
    cout<<"endpoint f="<<f<<" at="<<p.first<<","<<p.second<<" active="<<r.active
        <<" fraction="<<r.four<<","<<r.area8<<","<<r.goal;
    show("fixed",r.fixed-r.truth);show("policy",r.candidate-r.truth);
    show("time",r.clip8-r.truth);show("truth",r.truth);cout<<'\n';
}
struct Report {
    Geom geometry,eligible,blocked,miss,turn;
    Scores rim,correction,unchanged,neighbors,changedEdges;
    void add(const Frame& frame,int f){
        long admitted=0,unseen=0,blockedCuts=0,activeTurn=0;
        Scores local;
        for(auto p:frame.domain){
            const bool active=frame.active.count(p),sample=frame.sampled.count(p);
            Mass m=frame.get(p);
            geometry.add(m,active);
            (active?eligible:sample?blocked:miss).add(m,active);
            if(frame.turnover.count(p))turn.add(m,active);
            auto it=frame.rows.find(p);
            if(it==frame.rows.end()){
                ++(sample?blockedCuts:unseen);
                continue;
            }
            ++admitted;
            const Row& r=it->second;
            insist(r.active==sample,"audit promoted a noncandidate or a denied site");
            local.add(f,p,r);rim.add(f,p,r);
            (active?correction:unchanged).add(f,p,r);
            if(frame.turnover.count(p)){++activeTurn;changedEdges.add(f,p,r);}
        }
        for(const auto& [p,r]:frame.rows)if(!frame.domain.count(p))neighbors.add(f,p,r);
        cout<<"support f="<<f<<" rim="<<frame.domain.size()<<" corrected="<<frame.active.size()
            <<" declinedCut="<<blockedCuts<<" unscoredMiss="<<unseen
            <<" scoredFixedMiss="<<admitted-long(frame.active.size())
            <<" scoredNeighborOnly="<<frame.rows.size()-admitted
            <<" turnoverCorrected="<<activeTurn<<"/"<<frame.turnover.size()<<'\n';
        local.print("frame");
    }
    void print()const{
        insist(geometry.n==eligible.n+blocked.n+miss.n&&correction.n==eligible.n
               &&rim.n==correction.n+unchanged.n,"rim accounting");
        geometry.print("all");eligible.print("accepted");blocked.print("declinedCuts");
        miss.print("notDiscovered");turn.print("turnoverSubset");
        rim.print("scoredRim");correction.print("corrected");unchanged.print("fixedMiss");
        neighbors.print("fixedNeighborOnly");changedEdges.print("correctedTurnoverSubset");
    }
};
struct Jumps {
    Scores all,both,one,neither,turn;
    long attempted=0,left=0,right=0,bothLost=0,oneActiveLost=0;
    void add(const Frame& a,const Frame& b,int f){
        Set keys=a.domain;
        keys.insert(b.domain.begin(),b.domain.end());
        attempted+=long(keys.size());
        for(auto p:keys){
            auto i=a.rows.find(p),j=b.rows.find(p);
            bool lostA=i==a.rows.end(),lostB=j==b.rows.end();
            if(lostA||lostB){
                ++(lostA&&lostB?bothLost:lostA?left:right);
                oneActiveLost+=a.active.count(p)||b.active.count(p);
                continue;
            }
            const Row& u=i->second;
            const Row& v=j->second;
            all.add(f,p,v,&u);
            auto& cohort=(u.active&&v.active)?both:((u.active||v.active)?one:neither);
            cohort.add(f,p,v,&u);
            if(a.turnover.count(p)||b.turnover.count(p))turn.add(f,p,v,&u);
        }
    }
    void print(int f)const{
        insist(all.n+left+right+bothLost==attempted&&all.n==both.n+one.n+neither.n,
               "pair accounting");
        cout<<"pairs toFrame="<<f<<" attempts="<<attempted<<" scored="<<all.n
            <<" lostLeft="<<left<<" lostRight="<<right<<" lostBoth="<<bothLost
            <<" unscoredDespiteOneActive="<<oneActiveLost<<'\n';
        all.print("matched",true);both.print("twoActive",true);one.print("oneActive",true);
        neither.print("neitherActive",true);turn.print("turnoverSubset",true);
    }
};
} // namespace rim
