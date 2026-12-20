#pragma once
namespace rim {
using curved::Shape;
using curved::Eye;
using curved::XY;
using Edge=pair<int,int>;
using Segment=pair<XY,XY>;
struct PoseCuts {
    curved::Cells cuts;
    vector<Segment> lines;
    // Diagnostic tags only. No correspondence in the estimator.
    map<Edge,Segment> tags;
};
struct Mass {
    double lane=0,area=0,goal=0,denseLane=0;
    bool boundary()const{
        constexpr double eps=1e-10;
        return (goal>eps&&goal<1-eps)||abs(area-goal)>eps||
               abs(lane-goal)>eps||abs(denseLane-goal)>eps;
    }
};
struct Frame {
    map<Pixel,curved::Track> tracks;
    Set sampled,active,turnover; // sampled cut, certified cut, diagnostic
    map<Pixel,Mass> oracle;
    Set domain,clear; // frozen rim and all certified scoring sites
    Rows rows;
    Mass get(Pixel p)const{
        auto it=oracle.find(p);
        return it==oracle.end()?Mass{}:it->second;
    }
};

inline void build(const Shape& mesh,int f,array<PoseCuts,8>& poses,Frame& frame){
    curved::GridNormals normals;
    int signs=0,tests=0,edges=0,pieces=0,cuts=0,winding=0;
    for(int j=0;j<8;++j){
        auto& pose=poses[j];
        Eye eye(f,2.*j/15,1);
        auto ids=curved::discover(mesh,eye,normals,signs,tests);
        for(auto [a,b]:ids){
            XY p=eye.project(eye.centre+mesh.vertices.at(a));
            XY q=eye.project(eye.centre+mesh.vertices.at(b));
            pose.cuts.split(p,q);
            pose.lines.emplace_back(p,q);
            insist(pose.tags.emplace(Edge{a,b},Segment{p,q}).second,"duplicate contour");
        }
        edges+=int(ids.size());pieces+=pose.cuts.pieces;cuts+=int(pose.cuts.data.size());
        for(const auto& [p,c]:pose.cuts.data)frame.sampled.insert(p);
    }
    // Use this instant's contour alone, even on a fully covered pose.
    for(auto p:frame.sampled){
        auto& track=frame.tracks[p];
        for(int j=0;j<8;++j){
            const auto& pose=poses[j];
            auto it=pose.cuts.data.find(p);
            if(it==pose.cuts.data.end()){
                winding+=int(pose.lines.size());
                track.area[j]=curved::inside(pose.lines,{p.first+.5,p.second+.5})?1:0;
                track.centroid[j]={.5,.5};
            }else{
                const auto& c=it->second;
                double a=c.area();
                insist(a>1e-9&&a<1-1e-9,"prior partial cut drift");
                track.area[j]=a;
                track.centroid[j]={c.mx()/a,c.my()/a};
                ++track.cuts;
            }
            track.mean+=(j?2.:1.)*track.area[j]/15;
        }
    }
    const auto& pin=pins[f-30];
    insist(edges==pin.edges&&pieces==pin.pieces&&cuts==pin.cuts,"sampled contour counts");
    cout<<"discovery f="<<f<<" signs="<<signs<<" facing="<<tests<<" edges="<<edges
        <<" pieces="<<pieces<<" cutPoses="<<cuts<<" union="<<frame.sampled.size()
        <<" uncutEdgeTests="<<winding<<'\n';
}

// Audit only. Tag the endpoint squares of disappearing/appearing
// directed edges. This does not label an interpolated or swept region.
inline void changes(const array<PoseCuts,8>& poses,int f,Frame& frame){
    auto difference=[&](const PoseCuts& a,const PoseCuts& b){
        int n=0;
        for(const auto& [id,line]:a.tags)if(!b.tags.count(id)){
            curved::Cells pieces;
            pieces.split(line.first,line.second);
            for(const auto& it:pieces.data)frame.turnover.insert(it.first);
            ++n;
        }
        return n;
    };
    int left=0,joined=0;
    for(int j=1;j<8;++j){
        left+=difference(poses[j-1],poses[j]);
        joined+=difference(poses[j],poses[j-1]);
    }
    if(f!=30)insist(left==(f==31?14:10)&&left==joined,"prior edge changes lost");
    cout<<"turnover f="<<f<<" left="<<left<<" joined="<<joined
        <<" touched="<<frame.turnover.size()<<'\n';
}

inline void census(const Shape& mesh,int f,const array<PoseCuts,8>& poses,Frame& frame){
    changes(poses,f,frame);
    int boxes=0,edges=0,partial=0,unanimous=0;
    double worst=0;
    auto take=[&](int j,bool dense){
        Eye eye(f,dense?(j+.5)/192:2.*j/15,1);
        auto path=mesh.contour(eye);
        edges+=int(path.size());
        if(!dense){
            const auto& pose=poses[j];
            map<array<double,4>,int> exact;
            XY p=path.back();
            for(XY q:path){++exact[{p.x,p.y,q.x,q.y}];p=q;}
            for(auto [a,b]:pose.lines)
                insist(--exact[{a.x,a.y,b.x,b.y}]==0,"wrong directed edge");
            insist(path.size()==pose.lines.size(),"incomplete cycle");
            if(f==32){
                set<Edge> ids;
                for(const auto& it:pose.tags)ids.insert(it.first);
                curved::flip(mesh,eye,j,ids);
            }
        }
        curved::raster(path,320,180,[&](int x,int y,curved::Foot foot){
            ++boxes;
            Pixel p{x,y};
            auto& m=frame.oracle[p];
            if(dense){
                m.goal+=foot.area/192;
                m.denseLane+=foot.four()/192;
            }else{
                double w=(j?2.:1.)/15;
                m.area+=foot.area*w;
                m.lane+=foot.four()*w;
                bool cut=foot.area>1e-9&&foot.area<1-1e-9;
                insist(cut==bool(poses[j].cuts.data.count(p)),"incomplete cut set");
                partial+=cut;
                unanimous+=cut&&(foot.mask==0||foot.mask==15);
                auto it=frame.tracks.find(p);
                if(it!=frame.tracks.end())worst=max(worst,abs(foot.area-it->second.area[j]));
            }
        });
    };
    for(int j=0;j<8;++j)take(j,false);
    for(int j=0;j<192;++j)take(j,true);
    double fixed=0,spatial=0;
    for(const auto& [p,m]:frame.oracle){
        if(m.boundary())frame.domain.insert(p);
        fixed+=sq(m.lane-m.goal);spatial+=sq(m.area-m.goal);
    }
    checkSums(f,fixed,spatial);
    for(const auto& [p,r]:frame.tracks){
        worst=max(worst,abs(r.mean-frame.get(p).area));
        frame.domain.insert(p); // include even a tiny R15-only intervention
    }
    insist(worst<1e-9&&partial==pins[f-30].cuts&&unanimous==pins[f-30].unanimous,
           "prior coverage drift");
    cout<<"census f="<<f<<" poses=200 edges="<<edges<<" boxes="<<boxes
        <<" partial="<<partial<<" unanimous="<<unanimous<<" maxAreaDelta="<<worst
        <<" rim="<<frame.domain.size()<<" referenceOnly="<<frame.domain.size()-frame.sampled.size()
        <<" priorWiderUnion="<<pins[f-30].priorN<<'\n';
}
} // namespace rim
