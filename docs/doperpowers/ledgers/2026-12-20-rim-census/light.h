#pragma once
// Include after sphere_base.inc (396f3ce65 through namespace curved)
// and the census Row. Only pixels certified through the floor enter.
namespace rim {
namespace radiometry {
using ballLight::Bill;
using ballLight::display;
using ballLight::require;

struct Bin {
    vector<array<int,3>> ids;
    Bill work;
    V low8{},low192{};
};

// Controls from the unbinned 2564e6265 receipt, not admission criteria.
inline void controls(const Rows& rows,const map<Pixel,Bin>& bins){
    auto test=[&](Pixel p,long clips,double fixed,double candidate,double spatial,double clock){
        auto it=rows.find(p);
        cout<<"rimLightPin "<<p.first<<","<<p.second;
        if(it==rows.end()){cout<<" refused\n";return;}
        const auto& r=it->second;
        auto close=[](double a,double b){return abs(a-b)<1e-6;};
        const auto& b=bins.at(p).work;
        require(b.clips==clips && (p.second==148 ? b.maxNL<0 : b.minNL>0),
                "f32 clipped geometry or light class changed");
        require(r.active && close(peak(r.fixed-r.truth),fixed) &&
                close(peak(r.candidate-r.truth),candidate) &&
                close(peak(r.candidate-r.clip8),spatial) &&
                close(peak(r.clip8-r.truth),clock),"f32 light control drift");
        cout<<" clips="<<b.clips<<" fixed="<<peak(r.fixed-r.truth)
            <<" region="<<peak(r.candidate-r.truth)<<" spatial="<<peak(r.candidate-r.clip8)
            <<" timing="<<peak(r.clip8-r.truth)<<"\n";
    };
    test({173,138},1522,.5294043017,.331613857,.007500359753,.3241134973);
    test({174,138},3949,.151373845,.05030870014,.006628970484,.04367972965);
    test({181,148},5166,8.183167816,.03089658274,1.737373339e-7,.03089675648);
}

struct Samples {
    Bill selected,other;
    long active=0,fallbacks=0,retryTests=0;
    void run(const World& world,int f,Rows& rows){
        for(int j=0;j<8;++j){
            Camera c(world,320,f+j/15.);
            double w=(j?2.:1.)/15;
            for(auto& [p,r]:rows){
                auto [x,y]=p;
                Bill& b=r.active?selected:other;
                long before=b.fixedTests;
                auto lane=ballLight::fixed(c,x,y,b);
                r.four+=w*lane.fraction;
                r.fixed=r.fixed+lane.rgb*w;
                V light=lane.rgb;
                if(r.active){
                    active+=j==0;
                    if(!ballLight::estimate(c,x,y,r.track.area[j],r.track.centroid[j],light,b)){
                        ++fallbacks;retryTests+=b.fixedTests-before;
                        light=lane.rgb;
                    }
                }
                r.candidate=r.candidate+light*w;
            }
        }
        require(selected.fixedShades==32*active &&
                other.fixedShades==32*(long(rows.size())-active),"lost fixed lanes");
        cout<<"rimLight f="<<f<<" active="<<active<<" fixedTests="<<selected.fixedTests
            <<" fixedShades="<<selected.fixedShades<<" centroidBoxes="<<selected.boxes
            <<" leafFaces="<<selected.triangles<<" ball="<<selected.topLights
            <<" floor="<<selected.floorLights<<" fallbackPoses="<<fallbacks
            <<" fallbackTests="<<retryTests<<" fallbackShades="<<4*fallbacks
            <<" otherFixedTests="<<other.fixedTests<<" otherFixedShades="<<other.fixedShades<<"\n";
    }
};

struct Oracle {
    map<Pixel,Bin> bins;
    Draw subset{};
    long scans=0,front=0,lookups=0,entries=0,peakIds=0;
    double areaDelta=0,momentDelta=0;
    explicit Oracle(const Draw& mesh,const Rows& rows){
        subset.id=mesh.id;subset.m=mesh.m;subset.verts=mesh.verts;
        for(const auto& item:rows)bins.try_emplace(item.first);
    }
    // Original draw order. Padding is only for the broad phase: the
    // original per-pixel projection, clip and two integrators run unchanged.
    void index(const Camera& c){
        for(auto& item:bins)item.second.ids.clear();
        const auto& pose=c.poses[4];
        auto project=[&](V p){
            double z=dot(p,c.forward);
            require(z>.1&&z<100,"rim outside near/far planes");
            return ballLight::Point{c.width*.5+c.focal*dot(p,c.right)/z,
                                    c.height*.5-c.focal*dot(p,c.up)/z};
        };
        for(auto ids:pose.d->faces){
            ++scans;
            Face face(pose,ids);
            if(!face.front)continue;
            ++front;
            auto a=project(face.a),b=project(face.b),d=project(face.c);
            auto lo=[&](int i){return int(floor(min({a[i],b[i],d[i]})-1e-8));};
            auto hi=[&](int i){return int(ceil(max({a[i],b[i],d[i]})+1e-8));};
            for(int y=lo(1);y<hi(1);++y)for(int x=lo(0);x<hi(0);++x){
                ++lookups;
                auto it=bins.find({x,y});
                if(it!=bins.end()){it->second.ids.push_back(ids);++entries;}
            }
        }
        long capacity=0;
        for(const auto& item:bins)capacity+=long(item.second.ids.capacity());
        peakIds=max(peakIds,capacity);
    }
    void integrate(const World& world,int f,Rows& rows){
        if(rows.empty())return;
        for(int n:{8,192})for(int j=0;j<n;++j){
            bool sparse=n==8;
            double w=sparse?(j?2.:1.)/15:1./192;
            Camera c(world,320,sparse?f+j/15.:f+.5*(j+.5)/192);
            index(c);
            // This camera is local to one reference pose. The reference
            // reads vertices, material and faces only; no BVH or candidate.
            c.poses[4].d=&subset;
            for(auto& [p,bin]:bins){
                auto& r=rows.at(p);
                subset.faces.swap(bin.ids);
                ballLight::Reference ref{c,p.first,p.second,bin.work};
                ref.integrate();
                subset.faces.swap(bin.ids);
                if(sparse){
                    r.clip8=r.clip8+ref.high*w;bin.low8=bin.low8+ref.low*w;
                    r.area8+=ref.area*w;
                    if(!r.active)continue;
                    double a=r.track.area[j];
                    areaDelta=max(areaDelta,abs(a-ref.area));
                    momentDelta=max({momentDelta,abs(a*r.track.centroid[j][0]-ref.mx),
                                     abs(a*r.track.centroid[j][1]-ref.my)});
                }else{
                    r.truth=r.truth+ref.high*w;bin.low192=bin.low192+ref.low*w;
                    r.goal+=ref.area*w;
                }
            }
        }
        require(areaDelta<1e-8&&momentDelta<1e-8,"rim moments vs front triangles");
    }
};

// Classify only after both quadratures and clocks. A visible front
// triangle may have negative interpolated N.V. Never reject it here.
struct Class {
    long n=0;
    double fixedSpace=0,space=0,time=0,fixed=0,total=0,high=-1;
    Pixel where{};
    double minNL=0,maxNL=0,minNV=0;
    void add(Pixel p,const Row& r,const Bill& b){
        ++n;
        fixedSpace+=dot2(r.fixed-r.clip8);space+=dot2(r.candidate-r.clip8);
        time+=dot2(r.clip8-r.truth);
        fixed+=dot2(r.fixed-r.truth);total+=dot2(r.candidate-r.truth);
        double e=peak(r.candidate-r.clip8);
        if(e>high){high=e;where=p;minNL=b.minNL;maxNL=b.maxNL;minNV=b.minNV;}
    }
    void print(const char* name)const{
        cout<<"rimActive sampledNL="<<name<<" n="<<n;
        if(n){
            auto rms=[&](double s){return sqrt(s/(3*n));};
            cout<<" spatialRms="<<rms(fixedSpace)<<"->"<<rms(space)
                <<" timingRms="<<rms(time)<<" totalRms="<<rms(fixed)<<"->"<<rms(total)
                <<" spatialPeak="<<high<<"@"<<where.first<<","<<where.second;
            if(maxNL>=minNL)cout<<" atPeakNL="<<minNL<<","<<maxNL<<" minNV="<<minNV;
        }
        cout<<"\n";
    }
};

inline void evaluate(const World& world,int f,Rows& rows){
    require(world.draws.size()==13&&world.draws[4].faces.size()==9024,"sphere fixture changed");
    Samples samples;
    samples.run(world,f,rows);
    Oracle audit(world.draws[4],rows);
    audit.integrate(world,f,rows);
    Class dark,bright,mixed,empty;
    double sensitivity8=0,sensitivity192=0;
    long visits=0,clips=0,fans=0,high=0,low=0;
    for(auto& [p,r]:rows){
        const auto& bin=audit.bins.at(p);
        const auto& b=bin.work;
        require(b.poses==200,"missing oracle poses");
        visits+=b.faces;clips+=b.clips;fans+=b.fans;high+=b.highLights;low+=b.lowLights;
        r.fixed=display(r.fixed);r.candidate=display(r.candidate);
        r.clip8=display(r.clip8);r.truth=display(r.truth);
        sensitivity8=max(sensitivity8,peak(display(bin.low8)-r.clip8));
        sensitivity192=max(sensitivity192,peak(display(bin.low192)-r.truth));
        if(r.active){
            auto& group=!b.fans?empty:b.maxNL<=0?dark:b.minNL>0?bright:mixed;
            group.add(p,r,b);
        }else require(peak(r.fixed-r.candidate)==0,"changed unselected neighbour");
    }
    long poses=200*long(rows.size());
    require(visits==audit.entries && high==4*poses+96*fans && low==poses+24*fans,
            "rim reference work mismatch");
    require(dark.n+bright.n+mixed.n+empty.n==samples.active,"lost active light class");
    cout<<"rimOracle f="<<f<<" faces="<<audit.scans<<" front="<<audit.front
        <<" binLookups="<<audit.lookups<<" maxBinIdBytes="<<audit.peakIds*sizeof(array<int,3>)
        <<" pixelPoses="<<poses<<" faceRetests="<<visits<<" clips="<<clips<<" fans="<<fans
        <<" highShades="<<high<<" lowShades="<<low<<" areaDelta="<<audit.areaDelta
        <<" momentDelta="<<audit.momentDelta<<" sensitivity8="<<sensitivity8
        <<" sensitivity192="<<sensitivity192<<"\n";
    dark.print("dark");bright.print("lit");mixed.print("mixed");empty.print("empty");
    if(f==32)controls(rows,audit.bins);
}
} // namespace radiometry

inline void shadeRows(const World& world,int f,Rows& rows){
    radiometry::evaluate(world,f,rows);
}
} // namespace rim
