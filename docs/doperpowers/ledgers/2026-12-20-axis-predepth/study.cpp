// Private geometry-only control. shared.inc is extracted unchanged from
// 448966de6 (see README). Do not link to a renderer.
#include <bit>
#include <chrono>
#include "shared.inc"
} // namespace barlight
#include "audit.h"
#include "sweep.h"

namespace study {
using axis::Pixel;
using barlight::check;
using Clock=std::chrono::steady_clock;
long us(Clock::time_point start){
    return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-start).count();
}

// A tiny static competitor crossing an actual eligible square but not
// one of its 32 rays. Neither scene-specific Y nor lane unanimity can
// be a positive isolation certificate. No new temporal samples.
void needle(const vector<Camera>& cams,const barlight::Guard& old){
    Pixel target{109,174};
    const auto& a=cams.front();
    Draw d{};
    d.id=14;d.kind=Motion::Static;d.m.opacity=.5;
    for(auto [x,y]:{pair{.031,.031},pair{.032,.031},pair{.031,.032}})
        d.verts.push_back({a.eye+a.ray(109+x,174+y)*2,{0,0,1}});
    d.faces.push_back({0,1,2});
    d.build(0,1);
    auto insert=[&](Camera c){
        c.poses.push_back({&d,c.eye*(-1),{{1,0,0},{0,1,0},{0,0,1}}});
        return c;
    };
    int hits=0;
    for(const auto& c:cams){
        auto modified=insert(c);
        Face face(modified.poses.back(),d.faces[0]);
        V normal;
        for(int k=0;k<4;++k)
            hits+=face.direct(c.ray(109+barlight::dx[k],174+barlight::dy[k]),normal)>0;
        if(&c==&a)check(abs(face.direct(c.ray(109.03125,174.03125),normal)-2)<1e-5,
                        "needle did not pierce square");
    }
    check(!hits&&old.accepts(target),"needle not hidden from old tests");
    auto left=insert(old.open),right=insert(old.close);
    sweep::Bill work;
    sweep::Gate base(old.open,old.close),changed(left,right);
    check(base.clear(109,174,110,175,work),"needle needs an admitted unmodified square");
    check(changed.known&&!changed.clear(109,174,110,175,work)&&work.ambiguous==1,
          "missed subpixel competitor or unrelated refusal");
    d.kind=Motion::Billboard;
    sweep::Gate unknown(left,right);
    check(!unknown.clear(109,174,110,175,work)&&work.failedDomain==1,"missing motion bounds");
    // The two ends of a circular arc can miss a plane which the
    // interior reaches. Test actual support, not a new camera pose.
    const double theta=.07;
    Box point{};point.add({1,0,0});
    Frustum::Plane l{{cos(theta/2),sin(theta/2),0},-.9999};
    Frustum::Plane r{{cos(theta/2),-sin(theta/2),0},-.9999};
    check(sweep::apart(point,l,r,0)&&!sweep::apart(point,l,r,theta*theta/8),
          "shutter curvature negative");
    cout<<"negative needleHits=0 old=1 swept=0 unknown=0 chordOnlyWrong=1\n";
}

struct Output {
    vector<unsigned char> pass;
    sweep::Bill bill;
    long micros=0;
    size_t bytes=0;
};
Output run(const World& w,const vector<Pixel>& sites,int width,int f,bool packet){
    const auto start=Clock::now();
    Camera first(w,width,f),last(w,width,f+.5);
    sweep::Gate gate(first,last);
    Output o;
    o.pass.resize(sites.size());
    o.bytes=o.pass.capacity()+gate.bytes()+(first.poses.capacity()+last.poses.capacity())*sizeof(Pose);
    if(packet){
        // Group only discovered cells, no full-frame mask.
        struct Item {int tile,index;};
        vector<Item> order;
        order.reserve(sites.size());
        for(int i=0;i<int(sites.size());++i){
            auto [x,y]=sites[i];
            order.push_back({(y/8)*((width+7)/8)+x/8,i});
        }
        sort(order.begin(),order.end(),[](Item a,Item b){return a.tile<b.tile;});
        o.bytes+=order.capacity()*sizeof(Item);
        for(size_t i=0;i<order.size();){
            int x0=width,y0=first.height,x1=0,y1=0;
            size_t end=i;
            while(end<order.size()&&order[end].tile==order[i].tile){
                auto [x,y]=sites[order[end++].index];
                x0=min(x0,x);y0=min(y0,y);x1=max(x1,x+1);y1=max(y1,y+1);
            }
            bool ok=gate.clear(x0,y0,x1,y1,o.bill);
            for(;i<end;++i)o.pass[order[i].index]=ok;
        }
    }else for(size_t i=0;i<sites.size();++i){
        auto [x,y]=sites[i];
        o.pass[i]=gate.clear(x,y,x+1,y+1,o.bill);
    }
    o.micros=us(start);
    return o;
}
void score(const char* arm,const Output& o,const vector<Pixel>& sites,const vector<audit::Cell>& cells,
           const axis::Frame& g,int width,int f){
    long pass=0,old=0,extra=0,lost=0,unsafe=0,declinedClear=0,invalid=0;
    for(size_t i=0;i<sites.size();++i){
        auto [x,y]=sites[i];
        auto c=cells[i];
        bool valid=barlight::valid(g.cells.at(sites[i]));
        bool accepted=o.pass[i]&&valid;
        invalid+=!valid;
        if(o.pass[i]&&(c.touches||c.laneSupport)){
            ++unsafe;
            if(unsafe==1)cout<<"FALSE "<<arm<<" at "<<x<<","<<y<<" poses="<<c.touches<<'\n';
        }
        pass+=accepted;old+=c.old;
        extra+=accepted&&!c.old;
        lost+=!accepted&&c.old;
        declinedClear+=!accepted&&!c.touches;
        if(width==320&&f==51&&sites[i]==Pixel{160,124})
            check(!accepted&&c.touches&&c.laneSupport,"upright must decline");
        if(width==1920&&((f==51&&sites[i]==Pixel{652,1048})||(f==52&&sites[i]==Pixel{694,996})))
            cout<<"witness "<<arm<<" "<<x<<","<<y<<" pass="<<accepted<<" foreignMask="<<c.touches<<'\n';
    }
    cout<<arm<<" pass="<<pass<<" reject="<<long(sites.size())-pass<<" invalid="<<invalid
        <<" false="<<unsafe<<" old="<<old<<" extra="<<extra<<" lost="<<lost
        <<" declinedR15Clear="<<declinedClear<<" guardPayload="<<o.bytes<<" us="<<o.micros;
    o.bill.print();
    check(!unsafe,"false pre-depth admission");
    check(pass>0&&pass<long(sites.size()),"vacuous guard");
    check(o.bill.culledFaces+o.bill.skipped==(o.bill.queries-o.bill.failedDomain)*(993444L-2048-12),
          "missing competitor work");
}
void measure(const World& world,int width,int frame){
    const auto start=Clock::now();
    axis::Frame g(frame,width);
    vector<Pixel> sites;
    for(const auto& it:g.cells)sites.push_back(it.first);
    auto discover=us(start);
    cout<<"width="<<width<<" frame="<<frame<<" union="<<sites.size()<<" cuts="<<g.sites
        <<" pieces="<<g.pieces<<" uncut="<<g.uncut<<" discoverUs="<<discover<<'\n';
    // Decide before constructing any reference occupancy.
    auto tile=run(world,sites,width,frame,true);
    auto scalar=run(world,sites,width,frame,false);
    for(size_t i=0;i<sites.size();++i)check(!tile.pass[i]||scalar.pass[i],"packet broke containment");
    const auto baseline=Clock::now();
    barlight::Guard guard(world,width,frame);
    vector<audit::Cell> cells(sites.size());
    int old=0;
    for(size_t i=0;i<sites.size();++i){
        cells[i].old=guard.accepts(sites[i]);
        old+=cells[i].old;
    }
    const auto oldUs=us(baseline);
    const auto brute=Clock::now();
    vector<Camera> cams;
    audit::Bill b;
    audit::Raster raster(sites,width*9/16);
    for(int j=0;j<8;++j){
        cams.emplace_back(world,width,frame+j/15.);
        raster.scan(cams.back(),j,cells,b);
    }
    const auto bruteUs=us(brute),expectedTriangles=8L*(993444-2048-12);
    check(b.triangles==expectedTriangles,"incomplete pre-depth audit");
    const auto ray=Clock::now();
    for(int j=0;j<8;++j)audit::lanes(cams[j],frame,j,sites,cells,b);
    const auto rayUs=us(ray);
    long blocked=0,poseBlocked=0,allMiss=0,openingMiss=0,oldOverlap=0;
    for(const auto& c:cells){
        check(!(c.laneSupport&~c.touches),"triangle oracle missed lane");
        blocked+=c.touches!=0;poseBlocked+=popcount(c.touches);
        allMiss+=c.touches&&!c.laneSupport;
        openingMiss+=c.touches&&!(c.touches&1);
        oldOverlap+=c.touches&&c.old;
    }
    constexpr int controls[2][3][4]={
        {{307,108,761,334},{311,109,856,390},{318,111,902,505}},
        {{6721,2992,6946,4525},{6800,3019,8874,5931},{6816,3050,9420,6274}}};
    const auto& ref=controls[width==1920][frame-50];
    check(int(sites.size())==ref[0]&&old==ref[1]&&b.firstForeign==ref[2]&&b.behind==ref[3],
          "fixed geometry or lane control drift");
    cout<<"brute vertices="<<b.vertices<<" triangles="<<b.triangles<<" rows="<<b.rows
        <<" boxPairs="<<b.pairs<<" triangleMatches="<<b.overlaps<<" vertexBytes="<<b.peakVertexBytes
        <<" us="<<bruteUs<<" blocked="<<blocked<<" poseBlocked="<<poseBlocked
        <<" laneBlind="<<allMiss<<" openBlind="<<openingMiss<<" oldOverlap="<<oldOverlap<<" oldUs="<<oldUs<<'\n';
    cout<<"fixed rays="<<b.lanes<<" tests="<<b.laneTests<<" firstForeign="<<b.firstForeign
        <<" foreignBeforeBar="<<b.behind<<" us="<<rayUs<<'\n';
    score("packet",tile,sites,cells,g,width,frame);
    score("scalar",scalar,sites,cells,g,width,frame);
    if(width==320&&frame==51)needle(cams,guard);
}
} // namespace study
int main()try{
    const auto start=study::Clock::now();
    const World world;
    long bytes=0,tri=0;
    for(const auto& d:world.draws){
        bytes+=d.verts.size()*sizeof(Vertex)+d.faces.size()*sizeof(array<int,3>)+d.boxes.size()*sizeof(Box);
        tri+=d.faces.size();
    }
    barlight::check(tri==993444,"mesh pin");
    cout<<"meshTriangles="<<tri<<" meshPayload="<<bytes<<" worldUs="<<study::us(start)<<'\n';
    axis::check();
    for(int width:{320,1920})for(int f=50;f<=52;++f)study::measure(world,width,f);
    cout<<"PASS pre-depth controls; inspect rejection, work and timings separately\n";
}catch(const std::exception& e){
    cerr<<"FAIL "<<e.what()<<'\n';
    return 1;
}
