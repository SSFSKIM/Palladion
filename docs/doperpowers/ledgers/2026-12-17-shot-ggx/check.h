// Separate low-cost screen from reference-only diagnostics. One directional
// light and achromatic F0 mean specular transport has a single scalar weight.
#pragma once
namespace broad {
constexpr double step=1./(2*(T-1));
bool select(const Dose& d) {
    double scale=d.center.total.L.x+.005;
    return d.center.spec.x>.10*scale || abs(d.last.x-d.first.x)>.04*scale;
}
bool smooth(const Signature& sig){
    return sig.continuous&&!sig.ids.empty()&&sig.spread<.36;
}
enum Arm {Base,Space,Time,Both,Selected,Stale,Point,Whole,Oracle,Count};
array<V,Count> estimate(const Sample& s,int e,const Parts& ref){
    auto& d=s.d[e];
    auto base=d.center.total.code();
    auto space=replaceSpec(d.center,d.centroid.spec);
    auto time=replaceSpec(d.center,d.center.spec+(d.last-d.first)*step);
    auto both=replaceSpec(d.center,d.centroid.spec+(d.end.spec-d.begin.spec)*step);
    auto point=replaceSpec(d.center,d.lanes.spec+(d.laneLast-d.laneFirst)*step);
    auto whole=d.centroid.total;
    whole.L=whole.L+(d.end.total.L-d.begin.total.L)*step;
    return {base,space,time,both,select(d)?both:base,select(s.d[0])?both:base,point,whole.code(),
            replaceSpec(d.center,ref.spec)};
}
struct Errors {
    int n=0,bad=0,worse=0,byteBad=0;
    double sum=0,top=0;
    Site worst{};
    void add(Site p,V val,V goal,double baseline){
        V diff=val-goal;
        ++n;sum+=dot2(diff);
        double err=peak(diff);
        bad+=err>1;
        worse+=err>baseline+.25;
        auto quant=[](double a){return round(a);};
        byteBad+=peak(each(val,quant)-each(goal,quant))>1;
        if(err>top){top=err;worst=p;}
    }
    void print()const{
        cout<<" rms "<<sqrt(sum/(3*max(n,1)))<<" peak "<<top<<" >1 "<<bad<<" packed>1 "<<byteBad
            <<" worseBy.25 "<<worse<<" worst "<<worst.x<<","<<worst.y<<"\n";
    }
};
struct Screen {
    int pass=0,changed=0,high=0,miss=0,staleMiss=0;
    long replay=0;
    double missPeak=0;
    void visit(const Sample& s,int e,double proxy){
        bool on=select(s.d[e]);
        pass+=on;changed+=on!=select(s.d[0]);
        if(on)replay+=s.moved;
        high+=proxy>1;
        miss+=!on&&proxy>1;
        staleMiss+=!select(s.d[0])&&proxy>1;
        if(!on)missPeak=max(missPeak,proxy);
    }
    void print(int e)const {
        cout<<"screen lamp "<<e<<" marked "<<pass<<" changed "<<changed<<" extraShades "<<replay
            <<" proxy>1 "<<high<<" miss "<<miss<<" staleMiss "<<staleMiss<<" missPeak "<<missPeak<<"\n";
    }
};
struct Audit {
    int accepted=0,exposed=0,missed=0;
    Errors err[Count];
    double refSpace=0,refTime=0,specPeak=0,missPeak=0;
    void visit(Site p,const Sample& s,int e,const Reference& ref,const Reference& a,const Reference& b){
        ++accepted;
        auto goal=ref.value[e].total.code();
        auto result=estimate(s,e,ref.value[e]);
        refSpace=max(refSpace,peak(goal-a.value[e].total.code()));
        refTime=max(refTime,peak(goal-b.value[e].total.code()));
        double effect=peak(result[Base]-result[Oracle]);
        exposed+=effect>1;
        missed+=effect>1&&!select(s.d[e]);
        if(!select(s.d[e]))missPeak=max(missPeak,effect);
        specPeak=max(specPeak,effect);
        for(int k=0;k<Count;k++)err[k].add(p,result[k],goal,peak(result[Base]-goal));
    }
    void print(int e)const {
        cout<<"audit lamp "<<e<<" n "<<accepted<<" spaceDelta "<<refSpace<<" timeDelta "<<refTime
            <<" specPeak "<<specPeak<<" spec>1 "<<exposed<<" miss "<<missed<<" missPeak "<<missPeak<<"\n";
        const char* name[]={"base","centroid","endpoint","both","selected","stale","point","whole","oracle"};
        for(int k=0;k<Count;k++){
            cout<<name[k];err[k].print();
        }
    }
};
void region(const World& w,int frame,int width,int x0,int y0,int nx,int ny){
    auto poses=cameras(w,frame,width);
    Query q;
    // Top disagreements and misses on *each* lamp, plus sites chosen without
    // reading either shading result. None of the controls select their own sites.
    Picks picks[9];
    Screen stats[2];
    long eligible=0,moved=0,allMoved=0,visible=0,lanes=0,allLayers=0;
    for(int y=y0;y<y0+ny;y++)for(int x=x0;x<x0+nx;x++){
        auto s=q.get(poses,x,y,frame);
        allMoved+=s.moved;
        if(!smooth(s.signature)||s.extrapolated)continue;
        ++eligible;visible+=s.visible;moved+=s.moved;lanes+=s.lanes;
        allLayers+=s.signature.ids.size();
        for(int e:{0,1}){
            auto& d=s.d[e];
            auto test=estimate(s,e,d.lanes);
            double proxy=peak(test[Base]-test[Point]);
            stats[e].visit(s,e,proxy);
            auto group=&picks[4*e];
            group[0].add(spatial(d),s);
            group[1].add(temporal(d),s);
            group[2].add(proxy,s);
            if(!select(d))group[3].add(proxy,s);
        }
        uint32_t u=uint32_t(x+width*y)+0x9e3779b9u*frame;
        u=(u^(u>>16))*0x7feb352du;
        u=(u^(u>>15))*0x846ca68bu;
        picks[8].add(u^(u>>16),s);
    }
    cout<<"frame "<<frame<<" width "<<width<<" at "<<x0<<","<<y0<<" size "<<nx<<"x"<<ny
        <<" eligible "<<eligible<<" layers "<<allLayers<<" visible "<<visible<<" lanes "<<lanes
        <<" partial "<<moved<<" allPartial "<<allMoved;
    q.w.print();
    for(int e:{0,1})stats[e].print(e);
    Audit a[2];
    vector<int> seen;
    int rejected=0;
    long tests=0;
    double rejectedPeak=0,rejectedAfter=0;
    for(int k=0;k<9;k++)for(auto p:picks[k].best(k==8?12:5)){
        int key=p.x+width*p.y;
        if(find(seen.begin(),seen.end(),key)!=seen.end())continue;
        seen.push_back(key);
        auto s=q.get(poses,p.x,p.y,frame);
        Reference ref(w,p,233,32,0,width),space(w,p,89,32,0,width),time(w,p,233,16,0,width);
        tests+=ref.tests+space.tests+time.tests;
        auto ok=[&](const Reference& r){return smooth(r.sig)&&r.sig.same(s.signature);};
        if(!ok(ref)||!ok(space)||!ok(time)){
            ++rejected;
            for(int e:{0,1}){
                auto results=estimate(s,e,ref.value[e]);
                auto goal=ref.value[e].total.code();
                rejectedPeak=max(rejectedPeak,peak(results[Base]-goal));
                rejectedAfter=max(rejectedAfter,peak(results[Selected]-goal));
            }
            continue;
        }
        for(int e:{0,1})a[e].visit(p,s,e,ref,space,time);
    }
    cout<<"direct "<<seen.size()<<" rejected "<<rejected<<" rejectedPeak "<<rejectedPeak
        <<" rejectedAfter "<<rejectedAfter<<" tests "<<tests<<"\n";
    for(int e:{0,1})a[e].print(e);
    cout<<flush;
}
void check(const World& w){
    for(int f:{31,83})region(w,f,W,0,0,W,H);
    // Sixfold resolution around the survey's actual-light torus witnesses.
    region(w,17,1920,768,336,192,144);
    region(w,51,1920,876,336,192,144);
}
} // namespace broad
