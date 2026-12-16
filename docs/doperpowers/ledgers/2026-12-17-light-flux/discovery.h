// Compare the stored topology + clipped winding sweep against fresh triangle
// union and point rays. Raw input order precedes BVH reordering.
struct Discovery {
    array<Stat,12> v;
    void add(Work w,long size,long pieces) {
        int i=0;
        for(long x:{w.tested,w.signs,w.proj,w.inside,w.anchor,w.pairs,w.slabs,w.visits,
                    w.sort,w.scratch,size,pieces})v[i++].add(x);
    }
    void print(string name)const{
        if(v[0].a.empty())return;
        cout<<name<<" n="<<v[0].a.size()<<setprecision(2);
        for(auto& s:v)cout<<" "<<s.avg()<<"/"<<s.pct(.99);
        cout<<"\n";
    }
};
Mesh geometry(int f,int track) {
    if(track!=1)return frame(f,track==2,0,false);
    Mesh soup;
    for(auto face:mesh({false,20+f*4.},true)) {
        // Cross the outer edge; the initial offset 1.74 left all sites black.
        V d{-.63+.055*f,.35,2.62};
        soup.t.push_back({face.a.p+d,face.b.p+d,face.c.p+d});
    }
    return soup;
}
int discovery(bool broken,bool crossOnly) {
    // Separate faces that used to meet. Merely checking counts cannot
    // authorize cancelling an edge in this stream.
    Mesh split;
    split.quad({0,0,2},{1,0,0},{0,1,0});
    Topology transient;
    Work dummy;
    transient.build(split.t,dummy);
    split.t[1][0].y+=.01;
    assert(!transient.accepts(split.t,dummy));
    cout<<"PASS topology split invalidates weld\n";
    for(int track:{0,1,2}) {
        if(crossOnly&&track!=1)continue;
        Topology topo;
        Work build,setup;
        Discovery accepted,failed;
        int rebuilds=0,checks=0,litSites=0;
        Meter base;
        double maxArea=0,maxErr=0;
        long denied=0,bytes=0;
        for(int f=0;f<frames;f++) {
            auto raw=geometry(f,track);
            if(!topo.accepts(raw.t,setup)) {
                topo.build(raw.t,build);
                ++rebuilds;
            }
            bytes=topo.edges.size()*sizeof(Topology::Join)+topo.leader.size()*sizeof(int);
            Packet packet(topo,raw.t,receiver(0),receiver(N-1),setup);
            raw.finish();
            Patch control(raw,receiver(0),receiver(N-1),base);
            for(int i=0;i<N;i++) {
                V p=receiver(i);
                Work w;
                auto cells=sparse(packet,p,w,48,broken);
                if(w.overflow){
                    ++denied;failed.add(w,packet.bytes(),0);
                    // A rejection is not black: measure the full point fallback.
                    Meter m;
                    Site site{p,unit(V{4.48,-.22,H}-p),{.016,.024,.038},.024};
                    auto rgb=sample(raw,site,nullptr,1024,4*i,m,false);
                    assert(isfinite(norm(rgb)));
                    base.ray.boxes+=m.ray.boxes;base.ray.tris+=m.ray.tris;
                    continue;
                }
                accepted.add(w,packet.bytes(),cells.size());
                auto ref=solve(control,p,base);
                auto area=[](const vector<Trap>& regions){
                    double value=0;for(auto& c:regions)value+=c.area();return value;
                };
                double error=abs(area(cells)-area(ref));
                maxArea=max(maxArea,error);
                if(error>1e-8){
                    cerr<<"FAIL aperture area track="<<track<<" frame="<<f<<" site="<<i
                        <<" got="<<area(cells)<<" expected="<<area(ref)<<"\n";return 1;
                }
                if(!cells.empty())++litSites;
                for(int edit:{0,1}) {
                    int u=f+edit*9;
                    V eye{(edit?5.6:4.48)+.16*f/(frames-1.),-.22+.42*f/(frames-1.),H};
                    Site site{p,unit(eye-p),edit?V{.10,.16,.27}:V{.016,.024,.038},edit?.065:.024};
                    CountEdges measure;
                    auto shade=[&](const vector<Trap>& aperture) {
                        auto c=contour(aperture,measure);
                        if(!track)c=Bars(u,1,p).clip(Bars(u,0,p).clip(c,measure),measure);
                        return integrate(c,site,measure).flux;
                    };
                    auto x=shade(cells),y=shade(ref);
                    V hue=edit?V{.61,.96,1.82}:V{1.4,1.08,.87};
                    maxErr=max(maxErr,norm(x-y));
                    assert(norm(x-y)<1e-8&&same(packed(lit(x,hue)),packed(lit(y,hue))));
                }
                Cost c;
                for(int j=0;j<1024;j++) {
                    V l{R*(2*rand01(2*j+4096*i)-1),R*(2*rand01(2*j+1+4096*i)-1),H};
                    int count=0;
                    for(auto& r:cells)count+=r.inside(l);
                    assert(count==!raw.blocked(p,l-p,c));++checks;
                }
            }
        }
        cout<<array<string,3>{"washer","cross-section","washer+screen-as-triangles"}[track]
            <<" builds "<<rebuilds<<" weldCmp "<<build.weld<<" sort "<<build.sorted<<" linksB "<<bytes
            <<" checkXYZ "<<setup.check<<" faces "<<setup.faces<<" edges "<<setup.edges
            <<" nonempty "<<litSites<<" rays "<<checks<<" denied "<<denied<<scientific<<setprecision(3)
            <<" maxArea "<<maxArea<<" maxLinear "<<maxErr<<fixed<<"\n";
        cout<<"mean/p99 candidates faceSigns projections interior anchors pairs slabs visits comparisons scratchB packetB traps\n";
        accepted.print("admitted");failed.print("refused-prefix");
        if(denied)cout<<"point1024 fallback mean boxes "<<base.ray.boxes/double(denied)
            <<" tris "<<base.ray.tris/double(denied)<<"\n";
        if(checks)cout<<"full sweep mean pairs "<<base.pairs/(checks/1024.)
            <<" visits "<<base.visits/(checks/1024.)<<" compares "<<base.sorts/(checks/1024.)<<"\n";
        cout<<flush;
    }
    return 0;
}
