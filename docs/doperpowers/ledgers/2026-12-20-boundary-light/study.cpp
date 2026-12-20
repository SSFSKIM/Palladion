// Private single translation unit. No host or device APIs.
#include "../2026-12-17-shot-ggx/world.h"
#include "reference.h"
#include "axis_geometry.h"

namespace barlight {
using Cells=std::array<axis::Areas,8>;
constexpr double dx[]={.375,.875,.125,.625},dy[]={.125,.375,.625,.875};
constexpr double eps=1e-9;
double weight(int j){return (j?2.:1.)/15;}
Fractions areas(const axis::Areas& a){return {a.top,a.side,a.end,a.floor};}
bool mixed(const Fractions& a){
    return count_if(a.begin(),a.end(),[](double x){return x>eps;})>1;
}
bool valid(const Cells& c){
    return all_of(c.begin(),c.end(),[](const auto& a){return a.valid;});
}
V code(V x){
    check(isfinite(dot2(x)),"nonfinite scene light");
    V rgb=Film{x,1}.code();
    check(isfinite(dot2(rgb)),"nonfinite film output");
    return rgb;
}
int byteCode(double x){return int(floor(x+.5));}
int bytePeak(V x,V y){
    return max({abs(byteCode(x.x)-byteCode(y.x)),abs(byteCode(x.y)-byteCode(y.y)),
                abs(byteCode(x.z)-byteCode(y.z))});
}

// Whole pixel x shutter sufficient test, not a centre or four-point test.
// Fixed scene proof and guard costs in README. No all-draw queries here.
struct Guard {
    Camera open,close;
    Guard(const World& w,int width,int frame):
        open(w,width,frame),close(w,width,frame+.5){
        check(frame>=50&&frame<=52&&close.eye.y>6.84,"guard outside shot");
    }
    bool accepts(Pixel p)const{
        for(int i=0;i<4;i++){
            double x=p.first+(i&1),y=p.second+(i>>1);
            for(auto camera:{&open,&close}){
                V r=camera->ray(x,y);
                if(r.z>=-.1)return false;
                V floorPoint=camera->eye+r*(-camera->eye.z/r.z);
                if(floorPoint.y<=2.30||dot2(floorPoint)>sq(5.99))return false;
            }
        }
        return true;
    }
};
struct LaneBill {
    long queries=0,tests=0,shades=0,foreign=0,barBehind=0;
    void print(const char* label)const{
        cout<<label<<" laneQueries="<<queries<<" triTests="<<tests<<" shades="<<shades
            <<" foreignRays="<<foreign<<" barBehindOther="<<barBehind<<"\n";
    }
};
struct Samples {
    V fixed{};
    array<V,4> sum{};
    array<int,4> hits{};
};
struct Tracer {
    vector<Face> faces;
    Stack stack;
    bool negative=false;
    Samples get(const Camera& cam,Pixel pixel,bool allowed,bool hardNegative,LaneBill& cost){
        Samples out;
        auto [x,y]=pixel;
        cam.collect(x,y,faces);
        for(int k=0;k<4;k++){
            V ray=cam.ray(x+dx[k],y+dy[k]);
            stackAt(faces,ray,true,stack);
            cost.queries++;cost.tests+=faces.size();
            if(hardNegative&&k==2){
                auto depth=[&](int id){
                    for(const auto& hit:stack)if(hit.draw==id)return hit.z;
                    return 0.;
                };
                check(!allowed&&depth(4)>0&&depth(4)+1e-5<depth(3),"lost upright occluder");
                negative=true;
                cout<<"negative f51 320 160,124 lane2 upright="<<depth(4)
                    <<" bar="<<depth(3)<<" first="<<stack.front().draw<<"\n";
            }
            bool foreign=false,hidden=false;
            for(auto& h:stack){
                if(h.draw==barId&&foreign)hidden=true;
                if(h.draw!=barId&&h.draw!=floorId)foreign=true;
            }
            cost.barBehind+=hidden;
            bool clean=!stack.empty()&&(stack.front().draw==barId||stack.front().draw==floorId);
            cost.foreign+=!clean;
            if(!allowed)continue; // audit only; declined pixels keep their original resolve
            check(clean,"unsafe guard admitted another foreground");
            auto& hit=stack.front();
            auto& face=faces[hit.at];
            check(face.draw->m.opacity==1,"expected opaque first hit");
            Region id=region(hit.draw,hit.normal);
            V value=shade(face.draw->m,hit.normal,normalize(ray)*(-1)).total();
            ++cost.shades;
            out.fixed=out.fixed+value*.25;
            out.sum[id]=out.sum[id]+value;
            ++out.hits[id];
        }
        return out;
    }
};

enum Arm {Fixed,Strict,Fill,One,Spatial,Coarse,Centroid,Truth};
constexpr const char* label[Truth]={"fixed","strict","fill","one","areaR15","M96","centroid192"};
struct Result {
    array<V,Truth+1> scene{};
    bool cut=false,eligible=false,complete=true,unanimous=false,inner=false;
    double top=0,four=0;
};
struct Cost {
    long guards=0,refused=0,invalid=0,active=0,strictFallback=0,unanimous=0,inner=0;
    long missingTop=0,missingFloor=0,oneLight=0,filled=0,mixedPoses=0,unanimousPoses=0;
    LaneBill baseline,declined,adjacent;
    OracleCost coverage,r15,m96,m192;
    double discrepancy=0;
};
// Challenged estimates use only sparse areas, scene parameters and
// (for strict/fill) existing fixed-ray samples. No dense position or colour.
struct Reconstruction {
    V massLight{},dark;
    double top=0,ground=0;
    bool missing=false,alwaysBar=true,anyNormalSplit=false,unanimous=false;
    static V centre(const Camera& cam,Pixel p,Region id){
        auto& mat=cam.poses[id==Top?2:0].d->m;
        V view=normalize(cam.ray(p.first+.5,p.second+.5))*(-1);
        return shade(mat,{0,0,1},view).total();
    }
    void add(const Camera& cam,Pixel p,int j,const axis::Areas& a,const Samples& lanes,Cost& work){
        double w=weight(j);
        top+=a.top*w;ground+=a.floor*w;
        alwaysBar&=a.floor<=eps;
        anyNormalSplit|=a.top>eps&&a.side+a.end>eps;
        if(mixed(areas(a))){
            ++work.mixedPoses;
            if(*max_element(lanes.hits.begin(),lanes.hits.end())==4){
                ++work.unanimousPoses;unanimous=true;
            }
        }
        V value=dark*(a.side+a.end);
        for(Region id:{Top,Ground}){
            double m=id==Top?a.top:a.floor;
            if(m<=eps)continue;
            if(lanes.hits[id])value=value+lanes.sum[id]*(m/lanes.hits[id]);
            else{
                missing=true;++work.filled;
                if(id==Top)++work.missingTop;else ++work.missingFloor;
                value=value+centre(cam,p,id)*m;
            }
        }
        massLight=massLight+value*w;
    }
    void finish(const Camera& anchor,Pixel p,Result& r,Cost& work)const{
        r.scene[Strict]=missing?r.scene[Fixed]:massLight;
        r.scene[Fill]=massLight;
        r.complete=!missing;r.unanimous=unanimous;
        r.inner=alwaysBar&&anyNormalSplit;
        work.strictFallback+=missing;work.inner+=r.inner;work.unanimous+=unanimous;
        r.top=top;
        V once=dark*(1-top-ground);
        if(top>eps){once=once+centre(anchor,p,Top)*top;++work.oneLight;}
        if(ground>eps){once=once+centre(anchor,p,Ground)*ground;++work.oneLight;}
        r.scene[One]=once;
    }
};
struct Stats {
    struct Error {
        double square=0,scene=0,high=0,delta=0,flash=0,loss=0,spatial=0;
        int over=0,bytes=0,better=0,worse=0,byteHigh=0;
        Pixel at{},harm{};
    };
    array<Error,Truth> errors{};
    long n=0,pairs=0;
    void add(Pixel p,const Result& r,const Result* prev){
        ++n;
        if(prev)++pairs;
        V goal=code(r.scene[Truth]);
        V base=code(r.scene[Fixed])-goal;
        V spaceGoal=code(r.scene[Spatial]);
        for(int k=0;k<Truth;k++){
            auto& e=errors[k];
            V out=code(r.scene[k]),d=out-goal;
            double a=peak(d);
            e.square+=dot2(d);e.scene+=dot2(r.scene[k]-r.scene[Truth]);
            e.spatial+=dot2(out-spaceGoal);
            if(a>e.high){e.high=a;e.at=p;}
            if(a-peak(base)>e.loss){e.loss=a-peak(base);e.harm=p;}
            int be=bytePeak(out,goal);
            e.over+=a>1;e.bytes+=be>1;e.byteHigh=max(e.byteHigh,be);
            e.better+=a+1e-6<peak(base);e.worse+=a>peak(base)+1e-6;
            if(prev){
                V diff=d-(code(prev->scene[k])-code(prev->scene[Truth]));
                e.delta+=dot2(diff);e.flash=max(e.flash,peak(diff));
            }
        }
    }
    void print(const char* name)const{
        cout<<name<<" n="<<n<<" pairs="<<pairs<<"\n";
        if(!n)return;
        for(int k=0;k<Truth;k++){
            auto& e=errors[k];
            cout<<label[k]<<" rms="<<sqrt(e.square/(3*n))<<" peak="<<e.high
                <<" at="<<e.at.first<<","<<e.at.second<<" over1="<<e.over
                <<" byteOver1="<<e.bytes<<" bytePeak="<<e.byteHigh
                <<" better="<<e.better<<" worse="<<e.worse
                <<" sceneRms="<<sqrt(e.scene/(3*n));
            if(k<Spatial)cout<<" vsAreaR15="<<sqrt(e.spatial/(3*n))<<" worstLoss="
                <<e.loss<<"@"<<e.harm.first<<","<<e.harm.second;
            if(pairs)cout<<" jump="<<sqrt(e.delta/(3*pairs))<<" flash="<<e.flash;
            cout<<"\n";
        }
    }
};

using Records=map<Pixel,Result>;

void auditCoverage(const Reference& triangle,const axis::Frame& geometry,int j,Cost& bill){
    // Intentionally exhaustive and excluded from the candidate's input.
    for(int y=triangle.y0;y<triangle.y1;y++)for(int x=triangle.x0;x<triangle.x1;x++){
        Pixel site{x,y};
        Fractions exact=triangle.pixel(site,bill.coverage,false).fraction;
        auto at=geometry.cells.find(site);
        if(at==geometry.cells.end()){
            check(!mixed(exact),"missed a mixed cell");
            continue;
        }
        auto& a=at->second[j];
        if(!a.valid)continue;
        Fractions got=areas(a);
        for(int i=0;i<4;i++)
            bill.discrepancy=max(bill.discrepancy,abs(got[i]-exact[i]));
    }
    for(const auto& [site,states]:geometry.cells){
        auto [x,y]=site;
        if(x>=triangle.x0&&x<triangle.x1&&y>=triangle.y0&&y<triangle.y1)continue;
        if(states[j].valid)check(abs(states[j].floor-1)<1e-8,"bar outside projection");
    }
    check(bill.discrepancy<1e-8,"area disagreement");
}
void midpoint(const World& w,int width,int frame,Records& records,int n,OracleCost& bill){
    for(int j=0;j<n;j++){
        Camera c(w,width,frame+.5*(j+.5)/n);
        Reference ref(c,bill);
        for(auto& [p,r]:records){
            Integral est=ref.pixel(p,bill);
            auto& mean=r.scene[n==96?Coarse:Truth];
            mean=mean+est.high*(1./n);
            if(n==192)r.scene[Centroid]=r.scene[Centroid]+est.low*(1./n);
        }
    }
}
void witness(const Records& records,const Tracer& trace){
    const auto& r=records.at({109,174});
    check(r.eligible&&trace.negative,"missing positive or negative control");
    check(abs(r.top-.52465432)<1e-7&&abs(r.four-.6)<1e-8,"lost normal split");
    check(abs(code(r.scene[Fixed]).y-157.92525)<.0001,"lost fixed lane shading");
    double green=code(r.scene[Truth]).y;
    check(green>150.50&&green<155.40,"square reference outside analytic range");
    cout<<"witness 109,174 top="<<r.top<<" laneTop="<<r.four;
    for(int k=0;k<=Truth;k++){
        V rgb=code(r.scene[k]);
        cout<<" "<<(k==Truth?"truth":label[k])<<"="<<rgb.x<<","<<rgb.y<<","<<rgb.z;
    }
    cout<<"\n";
}
void frameReport(int frame,int width,const axis::Frame& g,const Cost& bill){
    cout<<"frame="<<frame<<" width="<<width<<" pieces="<<g.pieces<<" cutPoses="<<g.sites
        <<" uncut="<<g.uncut<<" union="<<g.cells.size()
        <<" cellPayload="<<g.cells.size()*sizeof(std::pair<const Pixel,Cells>)
        <<" guards="<<bill.guards<<" unsafe="<<bill.refused<<" invalidSafe="<<bill.invalid
        <<" eligible="<<bill.active<<" inner="<<bill.inner<<" unanimous="<<bill.unanimous
        <<" mixedPoses="<<bill.mixedPoses<<" unanimousPoses="<<bill.unanimousPoses
        <<" strictFallback="<<bill.strictFallback<<" virtualTop="<<bill.missingTop
        <<" virtualFloor="<<bill.missingFloor<<" fillExtra="<<bill.filled
        <<" oneShades="<<bill.oneLight<<" sharedDark=1 maxAreaDelta="<<bill.discrepancy<<"\n";
    bill.baseline.print("guardedFixed");
    bill.declined.print("declinedAudit");
    bill.adjacent.print("neighborAudit");
    bill.coverage.print("supportAudit");
    bill.r15.print("spaceAudit");
    bill.m96.print("M96Audit");
    bill.m192.print("M192Audit");
}
void study(const World& world,int width){
    vector<axis::Frame> frames;
    frames.reserve(3);
    for(int f=50;f<=52;f++)frames.emplace_back(f,width);
    Records previous;
    Stats total,jumps,inner,unanimous,missing;
    for(int t=0;t<3;t++){
        int f=t+50;
        const auto& g=frames[t];
        Cost bill;
        Tracer trace;
        Guard guard(world,width,f);
        Records rows;
        vector<Camera> cameras;
        for(int j=0;j<8;j++)cameras.emplace_back(world,width,f+j/15.);
        // One shared material constant, not a sample near the silhouette.
        V dark=shade(world.draws[2].m,{-1,0,0},{-1,0,0}).total();
        check(peak(dark-shade(world.draws[2].m,{0,1,0},{0,1,0}).total())==0,
              "end and side do not share an ambient shade");
        for(const auto& [p,states]:g.cells){
            ++bill.guards;
            bool safe=guard.accepts(p);
            if(!safe){
                ++bill.refused;
                for(int j=0;j<8;j++){
                    bool hard=width==320&&f==51&&p==Pixel{160,124}&&j==0;
                    trace.get(cameras[j],p,false,hard,bill.declined);
                }
                continue;
            }
            auto& r=rows[p];r.cut=true;r.eligible=valid(states);
            if(r.eligible)++bill.active;else ++bill.invalid;
            Reconstruction correction;
            correction.dark=dark;
            for(int j=0;j<8;j++){
                auto lanes=trace.get(cameras[j],p,true,false,bill.baseline);
                r.scene[Fixed]=r.scene[Fixed]+lanes.fixed*weight(j);
                r.four+=lanes.hits[Top]*weight(j)*.25;
                if(r.eligible)correction.add(cameras[j],p,j,states[j],lanes,bill);
            }
            if(r.eligible)correction.finish(cameras[4],p,r,bill);
            else r.scene[One]=r.scene[Fill]=r.scene[Strict]=r.scene[Fixed];
        }
        check(bill.guards==bill.refused+bill.active+bill.invalid,"missing guard classification");
        check(bill.active>0&&bill.refused>0,"empty guard control");
        check(bill.baseline.shades==32*(bill.active+bill.invalid),"fixed shade bill");
        // The following support extension is for jump scoring only. It
        // cannot change discovery, eligibility or a corrected result.
        for(int adj:{t-1,t+1})if(adj>=0&&adj<3){
            for(const auto& item:frames[adj].cells){
                Pixel p=item.first;
                if(g.cells.count(p)||rows.count(p)||!guard.accepts(p))continue;
                auto& r=rows[p];
                for(int j=0;j<8;j++){
                    auto lanes=trace.get(cameras[j],p,true,false,bill.adjacent);
                    r.scene[Fixed]=r.scene[Fixed]+lanes.fixed*weight(j);
                }
                r.scene[One]=r.scene[Fill]=r.scene[Strict]=r.scene[Fixed];
            }
        }
        for(int j=0;j<8;j++){
            Reference ref(cameras[j],bill.r15);
            auditCoverage(ref,g,j,bill);
            for(auto& [p,r]:rows)
                r.scene[Spatial]=r.scene[Spatial]+ref.pixel(p,bill.r15).high*weight(j);
        }
        midpoint(world,width,f,rows,96,bill.m96);
        midpoint(world,width,f,rows,192,bill.m192);
        frameReport(f,width,g,bill);
        if(width==320&&f==51)witness(rows,trace);
        Stats local;
        for(const auto& [p,r]:rows){
            if(r.cut){
                local.add(p,r,nullptr);total.add(p,r,nullptr);
                if(r.inner)inner.add(p,r,nullptr);
                if(r.unanimous)unanimous.add(p,r,nullptr);
                if(!r.complete)missing.add(p,r,nullptr);
            }
            auto it=previous.find(p);
            if(it!=previous.end()&&(r.cut||it->second.cut))
                jumps.add(p,r,&it->second);
        }
        local.print("isolatedFrame");
        previous=std::move(rows);
    }
    check(total.n&&jumps.pairs&&unanimous.n&&missing.n,"missing comparison populations");
    cout<<"summary width="<<width<<"\n";
    total.print("isolatedAll");inner.print("internalOnly");
    unanimous.print("hadUnanimousCut");missing.print("hadMissingLight");
    jumps.print("adjacentUnion");
}
} // namespace barlight

int main()try{
    cout<<setprecision(10);
    axis::check();
    const World w;
    long bytes=0,tri=0;
    for(const auto& d:w.draws){
        bytes+=d.verts.size()*sizeof(Vertex)+d.faces.size()*sizeof(array<int,3>)+d.boxes.size()*sizeof(Box);
        tri+=d.faces.size();
    }
    barlight::check(tri==993444,"mesh pin");
    cout<<"meshTriangles="<<tri<<" meshPayload="<<bytes<<"\n";
    for(int width:{320,1920})barlight::study(w,width);
    cout<<"PASS boundary RGB controls; inspect quality, tails, fallback and work separately\n";
}catch(const std::exception& e){
    cerr<<"FAIL "<<e.what()<<"\n";return 1;
}
