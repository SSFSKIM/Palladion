// CPU-only. No SDK, device or third-party dependency. Run at the repository root.
#include "swept_area.h"
#include "scan.h"
#include "bins.h"
#include <iomanip>
#include <numeric>

struct Result {
    Counts w;
    vector<V> rgb;
    vector<int> ids;
    vector<double> weight;
};

template<class Fn> Result run(const Crop& c,Fn fn) {
    Result r;
    for(int f=c.first;f<c.first+c.length;f++){
        r.w.frame();
        Image frame=fn(f,r.w);
        for(auto& p:frame){
            V v=p.film.code();
            assert(isfinite(dot(v,v)) && p.film.weight>=0 && p.film.weight<1.000001);
            r.rgb.push_back(v);
            r.ids.push_back(p.id);
            r.weight.push_back(p.film.weight);
        }
    }
    return r;
}

struct Error {
    double ss=0,worst=0,n=0;
    void record(V v) {
        ss+=dot(v,v);
        n+=3;
        worst=max({worst,abs(v.x),abs(v.y),abs(v.z)});
    }
    double rms() const {return sqrt(ss/n);}
};

void compare(string label,const Result& row,const Result& ref,const Result& opening,bool ids=true) {
    Error code,dt,ds;
    int mismatch=0,worst=0;
    double coverage=0;
    int count=int(ref.rgb.size());
    for(int i=0;i<count;i++){
        auto err=[&](int j){return row.rgb[j]-ref.rgb[j];};
        double before=code.worst;
        code.record(err(i));
        if(code.worst>before) worst=i;
        if(i>=side*side) dt.record(err(i)-err(i-side*side));
        if(i%side) ds.record(err(i)-err(i-1));
        if((i/side)%side) ds.record(err(i)-err(i-side));
        if(ids && row.ids[i]!=opening.ids[i]) mismatch++;
        coverage+=abs(row.weight[i]-ref.weight[i]);
    }
    auto &w=row.w;
    cout<<label<<" "<<fixed<<setprecision(5)<<code.rms()<<" "<<code.worst<<" "
        <<ds.rms()<<" "<<dt.rms()<<" "<<coverage/count<<" "<<(ids?mismatch:-1)
        <<" "<<setprecision(2)<<w.times*16./count<<" "<<double(w.triangles)/count
        <<" "<<double(w.edges)/count<<" "<<double(w.tests)/count<<" "<<double(w.roots)/count
        <<" "<<double(w.pairs)/count<<" "<<double(w.cuts)/count<<" "<<double(w.sort)/count
        <<" "<<double(w.shades)/count<<" "<<double(w.layers)/count<<" "<<double(w.samples)/count
        <<" "<<double(w.hulls)/count<<" "<<double(w.lookups)/count<<" "<<double(w.views)/count
        <<" "<<double(w.total())/count<<" "<<w.maxPixel<<" "<<w.refined
        <<" "<<double(w.lit)/count<<" "<<double(w.builds)/count<<" "<<double(w.proxies)/count
        <<" "<<w.slots*sizeof(Response)<<" "<<w.peakShade<<" "<<w.peakLit<<" "<<w.maxCells
        <<" "<<w.areaPixels<<" "<<w.panels<<" "<<worst<<" "<<double(w.masses)/count<<" "<<w.spills
        <<" "<<w.peakDeferred<<endl;
    if(ids && mismatch) throw runtime_error("opening picks disagree");
}

bool sliced=false;
void study(Crop c,int space,int time) {
    cout<<"crop "<<c.name<<" xy "<<c.x<<" "<<c.y<<" local frames "<<c.first<<"+"<<c.length
        <<" reference "<<space<<"x"<<space<<" x "<<time<<endl;
    auto uniform=[&](int n,int g,bool centred=false,bool pixel=true){
        return run(c,[&](int f,Counts& w){return uniformSteps(c,f,n,g,centred,pixel,w);});
    };
    auto event=[&](int g,bool order=true,int parts=1){
        return run(c,[&](int f,Counts& w){return swept(c,f,g,w,order,parts);});
    };
    auto opening=uniform(1,2);
    auto scanRef=[&](int n,int order) {
        return run(c,[&](int i,Counts& w){return scan(c,i,n,order,w);});
    };
    auto ref=sliced?scanRef(time,3):uniform(time,space,true,false);
    cout<<"method rgbRMS peak dxRMS dtRMS meanAbsW picks steps/f tri boxes tests roots pairs cuts "
          "sort shades layers resolves hulls lookups extraViews total pixelPeak refined lit builds proxies bytes peakShades peakLit peakCells areaPixels panels worstIndex massOps spills peakDeferred"<<endl;
    if(sliced) {
        compare("GL2",scanRef(time,2),ref,opening,false);
        compare("halfT",scanRef(time/2,3),ref,opening,false);
        compare("lattice",uniform(time,space,true,false),ref,opening,false);
    } else {
        compare("halfS",uniform(time,space/2,true,false),ref,opening,false);
        compare("halfT",uniform(time/2,space,true,false),ref,opening,false);
    }
    if(primitiveSide && !sliced){
        primitiveSide=false;
        auto old=uniform(time,space,true,false);
        primitiveSide=true;
        compare("sideShift",old,ref,opening,false);
    }
    compare("open",opening,ref,opening);
    for(int n:{4,8,16,64}) compare("U"+to_string(n),uniform(n,2),ref,opening);
    for(int n:{4,8,16}) compare("M"+to_string(n),uniform(n,2,true),ref,opening);
    compare("U8x16",uniform(8,4,false,false),ref,opening,false);
    compare("noOrder4",event(2,false),ref,opening);
    for(int g:{2,4,8}) compare("E"+to_string(g*g),event(g),ref,opening);
    for(int g:{4,8}) compare("A"+to_string(g*g),event(-g),ref,opening);
    compare("E16x2",event(4,true,2),ref,opening);
    for(int level:{0,1,2}) compare("Q"+to_string(level),run(c,[&](int i,Counts& w){
        return swept(c,i,2,w,true,1,level);
    }),ref,opening);
    compare("T1",run(c,[&](int i,Counts& w){
        return swept(c,i,2,w,true,1,1,Policy::tangent);
    }),ref,opening);
    for(Policy policy:{Policy::direct,Policy::tangent}) {
        auto h=run(c,[&](int i,Counts& w){
            return swept(c,i,2,w,true,1,1,policy,silhouette);
        });
        compare(policy==Policy::direct?"H":"HT",h,ref,opening);
    }
    compare("layers",run(c,[&](int i,Counts& w){
        return swept(c,i,2,w,true,1,1,Policy::tangent,silhouette,true);
    }),ref,opening);
    compare("hull",run(c,[&](int i,Counts& w){
        return swept(c,i,2,w,true,1,1,Policy::tangent,silhouette<true>,true);
    }),ref,opening);
    compare("compact",run(c,[&](int i,Counts& w){
        return swept(c,i,2,w,true,1,1,Policy::tangent,silhouette<true>,true,true);
    }),ref,opening);
    compare("budget",run(c,[&](int i,Counts& w){
        return swept(c,i,2,w,true,1,1,Policy::tangent,silhouette<true,32>,true,true);
    }),ref,opening);
    compare("spill",run(c,[&](int i,Counts& w){
        return swept(c,i,2,w,true,1,1,Policy::tangent,silhouette<true,32,Overflow::spill>,true,true);
    }),ref,opening);
    compare("facing",run(c,[&](int i,Counts& w){
        return swept(c,i,2,w,true,1,1,Policy::tangent,silhouette<true,32,Overflow::facing>,true,true);
    }),ref,opening);
    compare("chord",run(c,[&](int i,Counts& w){
        return swept(c,i,2,w,true,1,1,Policy::tangent,silhouette<true,32,Overflow::chord>,true,true);
    }),ref,opening);
    compare("chordAll",run(c,[&](int i,Counts& w){
        return swept(c,i,2,w,true,1,1,Policy::tangent,silhouette<true,32,Overflow::chordAll>,true,true);
    }),ref,opening);
    compare("chordEdges",run(c,[&](int i,Counts& w){
        return swept(c,i,2,w,true,1,1,Policy::tangent,silhouette<true,32,Overflow::chordEdges>,true,true);
    }),ref,opening);
    compare("deferred",run(c,[&](int i,Counts& w){
        return swept(c,i,2,w,true,1,1,Policy::tangent,silhouette<true,32,Overflow::deferred>,true,true);
    }),ref,opening);
    // Separate the discretization change in isolation from its effect on
    // event search and scheduling. Compare at equal sample positions and times.
    compare("meshDelta",run(c,[&](int i,Counts& w){
        return uniformSteps(c,i,8,2,false,false,w,true);
    }),uniform(8,2,false,false),opening);
    for(int panels:{1,2,4,8}) compare("P"+to_string(2*panels),run(c,[&](int i,Counts& w){
        return integrateArea(c,i,panels,w);
    }),ref,opening);
    for(int nodes:{1,2}) compare("C"+to_string(nodes),run(c,[&](int i,Counts& w){
        return sweptArea(c,i,nodes,w);
    }),ref,opening);
    // Distinguish fixed-pattern error from temporal error at the same four points.
    auto fixedRef=uniform(time,2,true,false);
    compare("E4_fixed",event(2),fixedRef,opening);
    compare("U8_fixed",uniform(8,2),fixedRef,opening);
    if(!c.washer) {
        int i=(c.length/2)*side*side+2*side+2;
        auto show=[i](string s,const Result& r){
            V v=r.rgb[i];cout<<"centre "<<s<<" "<<v.x<<" "<<v.y<<" "<<v.z<<endl;
        };
        show("opening",opening);
        show("ref",ref);
    }
}
void lighting(const Crop& c) {
    auto q=[&](Policy p){return run(c,[&](int i,Counts& w){
        return swept(c,i,2,w,true,1,1,p);
    });};
    auto base=q(Policy::direct);
    auto opening=run(c,[&](int i,Counts& w){return uniformSteps(c,i,1,2,false,true,w);});
    auto m8=run(c,[&](int i,Counts& w){return uniformSteps(c,i,8,2,true,true,w);});
    cout<<"crop "<<c.name<<" against unmodified Q1"<<endl;
    compare("M8",m8,base,opening);
    compare("Q1",base,base,opening);
    compare("hold",q(Policy::hold),base,opening);
    compare("tangent",q(Policy::tangent),base,opening);
    compare("fine",q(Policy::fine),base,opening);
}
// Frozen selection from projected geometry only. At five evenly spaced
// sweep phases choose the top and bottom of the union at two x fractions.
Crop band(int k,bool bottom){
    Scene s{true,k+.5};
    auto geometry=mesh(s,s.k<drop);
    auto cam=s.camera();
    Box bounds;
    for(auto &f:geometry) for(auto &p:{f.a.p,f.b.p,f.c.p}) bounds.add(cam.project(p));
    double x=bounds.x0+(bounds.x1-bounds.x0)*(bottom?.707:.293);
    double y=bottom?-1e9:1e9;
    for(auto &f:geometry){
        Projection triangle(f,cam);
        for(int i=0;i<3;i++){
            auto a=triangle.p[i],b=triangle.p[(i+1)%3];
            if((a.x>x)==(b.x>x)) continue;
            double at=a.y+(b.y-a.y)*(x-a.x)/(b.x-a.x);
            y=bottom?max(y,at):min(y,at);
        }
    }
    assert(x>=2 && x<1918 && y>=2 && y<1078);
    return {string(bottom?"bottom":"top")+to_string(k),true,int(x)-2,int(y)-2,k-2,4};
}
int main(int argc,char**argv){
    if(argc<2) return 2;
    if(string(argv[1])=="bins"){
        survey();
        return 0;
    }
    if(string(argv[1])=="face" || string(argv[1])=="scan"){
        sliced=string(argv[1])=="scan";
        primitiveSide=true;
        argc--; argv++;
        if(argc<2) return 2;
        cout<<"triangle facing"<<endl;
        if(sliced) cout<<"GL3 scanline reference, spatial grid denotes lattice control only"<<endl;
    }
    if(string(argv[1])=="light"){
        cout<<"method rgbRMS peak dxRMS dtRMS meanAbsW picks steps/f tri boxes tests roots pairs cuts "
              "sort shades layers resolves hulls lookups extraViews total pixelPeak refined lit builds proxies bytes peakShades peakLit peakCells areaPixels panels worstIndex massOps spills peakDeferred"<<endl;
        for(string s:{"flash","depth","grazing","blade","closing"}) lighting(crop(s));
        return 0;
    }
    int space=argc>=3?stoi(argv[2]):16, time=argc>=4?stoi(argv[3]):128;
    assert(space>=8 && time>=8);
    if(string(argv[1])=="bands"){
        for(int k:{36,108,180,252,324})
            for(bool bottom:{false,true}) study(band(k,bottom),space,time);
    } else if(string(argv[1])=="custom"){
        // custom space time disc|washer x y local-first length
        if(argc!=9) return 2;
        Crop c{"custom",string(argv[4])=="washer",stoi(argv[5]),stoi(argv[6]),stoi(argv[7]),stoi(argv[8])};
        if(c.first<0 || c.length<2 || c.first+c.length>(c.washer?330:96)) return 2;
        study(c,space,time);
    } else if(string(argv[1])=="all"){
        for(string s:{"flash","depth","grazing","blade","closing"}) study(crop(s),space,time);
    } else study(crop(argv[1]),space,time);
}
