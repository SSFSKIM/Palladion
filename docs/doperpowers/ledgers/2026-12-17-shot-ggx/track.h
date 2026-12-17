#pragma once
namespace broad {
namespace trace {
bool signal(const Dose& d){
    V delta=d.finalPose.L-d.initial.L;
    auto mean=d.center.total.L;
    return abs(delta.x)>.10*(mean.x+.01)||abs(delta.y)>.10*(mean.y+.01)||
           abs(delta.z)>.10*(mean.z+.01);
}
V endpoint(const Dose& d){
    auto est=d.center.total;
    est.L=est.L+(d.finalPose.L-d.initial.L)*step;
    return est.code();
}
enum Variant {Original,UniformAlpha,Signal,Ordered,Centroid,Midpoint,MidCentroid,N};
struct Change {
    Errors err;
    V prior{};
    double sum=0,largest=0;
    int differences=0;
    void add(Site p,V value,V goal,double base,bool adjacent){
        err.add(p,value,goal,base);
        V diff=value-goal;
        if(adjacent){
            ++differences;sum+=dot2(diff-prior);
            largest=max(largest,peak(diff-prior));
        }
        prior=diff;
    }
};
struct Track {
    Change c[N];
    double space=0,time=0;
    int fired=0;
    void visit(Site p,int e,const Sample& s,const Sample& mid,const Reference& ref,
               const Reference& a,const Reference& b,bool adjacent) {
        auto& d=s.d[e];
        auto goal=ref.value[e].total.code();
        space=max(space,peak(goal-a.value[e].total.code()));
        time=max(time,peak(goal-b.value[e].total.code()));
        V base=d.center.total.code(),corrected=endpoint(d);
        bool use=d.constantOpacity&&signal(d);
        fired+=use;
        V values[]={base,d.constantOpacity?corrected:base,use?corrected:base,
            use&&smooth(s.signature)?corrected:base,
            smooth(s.signature)?estimate(s,e,ref.value[e])[Whole]:base,
            mid.d[e].center.total.code(),mid.d[e].centroid.total.code()};
        for(int k=0;k<N;k++)c[k].add(p,values[k],goal,peak(base-goal),adjacent);
    }
    void print(int lamp,string group)const{
        cout<<"lamp "<<lamp<<" group "<<group<<" n "<<c[0].err.n<<" pairs "<<c[0].differences
            <<" fired "<<fired<<" spaceDelta "<<space<<" timeDelta "<<time<<"\n";
        const char* names[]={"base","sameAlpha","signal","ordered","centroidEnd","mid","midCentroid"};
        for(int k=0;k<N;k++){
            auto& m=c[k];
            cout<<names[k]<<" dRMS "<<sqrt(m.sum/(3*max(1,m.differences)))<<" dMax "<<m.largest;
            m.err.print();
        }
    }
};
void run(const World& w,int f,int width,int x0,int y0,int nx,int ny){
    auto cams=cameras(w,f,width);
    Query q;
    Picks picks[6];
    int uniform=0,stable=0,marked[2]{},miss[2]{},high[2]{},mixed[2]{};
    double tail[2]{};
    for(int y=y0;y<y0+ny;y++)for(int x=x0;x<x0+nx;x++){
        auto s=q.get(cams,x,y,f);
        if(s.extrapolated)continue;
        if(s.signature.continuous&&s.signature.ids.empty())continue;
        bool ok=smooth(s.signature);
        stable+=ok;
        uniform+=s.d[0].constantOpacity;
        for(int e:{0,1}){
            auto& d=s.d[e];
            bool use=signal(d)&&d.constantOpacity;
            marked[e]+=use;
            mixed[e]+=use&&!ok;
            auto test=estimate(s,e,d.lanes);
            double proxy=peak(test[Base]-test[Point]);
            if(ok){
                high[e]+=proxy>1;miss[e]+=proxy>1&&!use;
                if(!use)tail[e]=max(tail[e],proxy);
                picks[e*3].add(proxy,s);
                if(!use)picks[e*3+1].add(proxy,s);
            }else if(use)picks[e*3+2].add(peak(endpoint(d)-test[Base]),s);
        }
    }
    cout<<"f "<<f<<" w "<<width<<" uniform "<<uniform<<" stable "<<stable;
    q.w.print();
    for(int e:{0,1})cout<<"lamp "<<e<<" marked "<<marked[e]<<" mixed "<<mixed[e]
        <<" stableProxy>1 "<<high[e]<<" missed "<<miss[e]<<" tail "<<tail[e]<<"\n";
    Track stats[2][3];
    Query left,mid;
    long totalTests=0;
    vector<int> seen;
    for(int k=0;k<6;k++)for(auto p:picks[k].best(2)){
        int index=p.x+width*p.y;
        if(find(seen.begin(),seen.end(),index)!=seen.end())continue;
        seen.push_back(index);
        cout<<"trace "<<k<<" "<<p.x<<","<<p.y<<" groups ";
        int previous=-1;
        for(int j=f-2;j<=f+2;j++){
            p.frame=j;
            auto s=left.get(cameras(w,j,width),p.x,p.y,j);
            auto m=mid.get(cameras(w,j,width,.5),p.x,p.y,j);
            Reference r(w,p,610,48,0,width),a(w,p,233,48,0,width),b(w,p,610,24,0,width);
            totalTests+=r.tests+a.tests+b.tests;
            auto ok=[&](const Reference& v){return smooth(v.sig)&&v.sig.same(s.signature);};
            int g=!smooth(s.signature)||s.extrapolated?2:ok(r)&&ok(a)&&ok(b)?0:1;
            cout<<g;
            for(int e:{0,1})stats[e][g].visit(p,e,s,m,r,a,b,g==previous);
            previous=g;
        }
        cout<<"\n";
    }
    cout<<"direct tests "<<totalTests<<" left";left.w.print();cout<<"mid";mid.w.print();
    string names[]={"interior","hidden","mixed"};
    for(int e:{0,1})for(int g:{0,1,2})if(stats[e][g].c[0].err.n)stats[e][g].print(e,names[g]);
    cout<<flush;
}
} // namespace trace
void track(const World& w){
    trace::run(w,17,1920,768,336,192,144);
    trace::run(w,51,1920,876,336,192,144);
    trace::run(w,31,W,0,0,W,H);
    trace::run(w,83,W,0,0,W,H);
}
} // namespace broad
