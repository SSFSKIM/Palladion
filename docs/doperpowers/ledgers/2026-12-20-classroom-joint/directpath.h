#pragma once
// This file compiles before the arrangement reader is even declared.
// Given the paid direct packet, the same paths run on the entire
// sample, with no old certificates, field classes or reference cells.
namespace room::beam_trial {
using Type=pqbeam::Type;

// Write once in playback. Read solely for verification after both
// pictures are frozen. Not part of the owner or transport payload.
struct Trace {
    moments::Parts whole;
    bd::Mass mass{};
};
struct Playback {
    Pictures frames;
    array<vector<Trace>,16> audit;
};

struct Cost {
    LightBill lights;
    bd::Integrator calc;
    ink::RunBill runs;
    long independent=0,conditioned=0,edgeCopies=0,maxCopy=0;
    Light whole(const World& w,const Camera& c,Pixel p,const moments::Parts& parts){
        check(!parts.empty(),"missing direct owner");
        ++independent;
        Light x;
        for(auto& r:parts)x.add(radiance(w,c,r.face,md::rayAt(c,p,r.center),lights),r.mass);
        return x;
    }
    Light apply(const World& w,const Camera& c,Pixel p,const bd::Edges& edges,
                const bd::Pieces& pieces,bd::Mass& m){
        ++conditioned;edgeCopies+=long(edges.size());
        maxCopy=std::max(maxCopy,long(edges.capacity()*sizeof(bd::Edge)));
        check(!edges.empty()&&!pieces.empty(),"empty beam integral");
        m=calc.solve(edges,pieces);
        check(m.z>0&&std::isfinite(m.z),"invalid beam transmission");
        Light x;
        double total=0;
        for(auto& [id,r]:m.weighted){
            check(r.mass>0,"invalid beam mass");
            md::P u{r.first.x/r.mass,r.first.y/r.mass};
            check(u.x>=-1e-8&&u.x<=1+1e-8&&u.y>=-1e-8&&u.y<=1+1e-8,"invalid beam centroid");
            double q=r.mass/m.z;
            x.add(radiance(w,c,id,md::rayAt(c,p,u),lights),q);
            total+=q;
        }
        check(std::abs(total-1)<1e-9,"direct weight imbalance");
        return x;
    }
    void print(Arm k,long n,long valid)const{
        check(independent+conditioned==n&&runs.pixels==valid,"beam work accounting");
        cout<<"directPaid "<<names[k]<<" whole="<<independent<<" conditioned="<<conditioned
            <<" copiedEdges="<<edgeCopies<<" peakCopyBytes="<<maxCopy<<'\n';
        if(k!=Whole)calc.print();
        lights.print(names[k]);runs.print(names[k]);
    }
};
struct Bill {
    picks::Bill ids;
    bd::Geometry baseline,adapter;
    array<Cost,3> cost{};
    long opaque=0,edges=0,visibleBoundaries=0,proved=0,conflicts=0,valid=0;
    long types[3]{},opaqueTypes[3]{};
    long sitesChecked=0;
    void print(long n)const{
        long steps=16*n;
        check(ids.matched==8*n&&sitesChecked==steps-opaque&&
              types[0]+types[1]+types[2]==steps&&
              cost[Whole].conditioned==0&&cost[All].conditioned==visibleBoundaries&&
              cost[Guarded].conditioned==visibleBoundaries-proved,"beam dispatch accounting");
        cout<<"directPaidSummary sites="<<n<<" steps="<<steps<<" zero="<<types[0]
            <<" constant="<<types[1]<<" boundary="<<types[2]<<" edges="<<edges
            <<" opaque="<<opaque<<" opaqueTypes="<<opaqueTypes[0]<<","<<opaqueTypes[1]<<","<<opaqueTypes[2]
            <<" visibleBoundary="<<visibleBoundaries<<" uniformProof="<<proved
            <<" visibleZero="<<conflicts<<" validFrames="<<valid
            <<" geometryChecks="<<sitesChecked<<'\n';
        ids.print();
        cout<<"directDiscovery whole\n";baseline.print();
        cout<<"directDiscovery guardedOrAll\n";adapter.print();
        for(auto k:paths)cost[k].print(k,steps-opaque-conflicts,valid);
    }
};

struct Exposure {
    array<ink::State,8> keys{};
    array<array<Light,8>,3> values{};
    Rendered picture;
    void shade(const World& w,const Camera& c,const beam::Pair& src,size_t i,int f,int j,
               const jn::Input& input,const bd::Cell& base,const bd::Cell& cell,
               Trace& log,Bill& b){
        auto p=src.sites[i];const auto& row=src.step(i,f,j);
        keys[j]=input.screen;
        ++b.types[size_t(row.type)];b.edges+=long(row.edges.size());
        if(input.screen.a==1){
            ++b.opaque;++b.opaqueTypes[size_t(row.type)];return;
        }
        check(base.uniform==cell.uniform&&jn::sameCut(base.cut,cell.cut),"direct adapter drift");
        ++b.sitesChecked;
        log.whole=cell.cut.whole;
        unsigned bit=1u<<j;
        if(row.type==Type::Zero){
            picture.zero|=bit;++b.conflicts;return;
        }
        bool boundary=row.type==Type::Boundary;
        check(boundary==!cell.pieces.empty(),"wrong direct polygon request");
        if(boundary){
            picture.boundary|=bit;
            ++b.visibleBoundaries;b.proved+=cell.uniform;
        }
        values[Whole][j]=b.cost[Whole].whole(w,c,p,base.cut.whole);
        // Each candidate pays its own shade and conversion of
        // signed fans. Guarded skips that conversion on a proof.
        if(boundary&&!cell.uniform){
            picture.repair|=bit;
            bd::Mass m;
            values[Guarded][j]=b.cost[Guarded].apply(w,c,p,src.edges(i,f,j),cell.pieces,m);
        }else values[Guarded][j]=b.cost[Guarded].whole(w,c,p,cell.cut.whole);
        if(boundary)
            values[All][j]=b.cost[All].apply(w,c,p,src.edges(i,f,j),cell.pieces,log.mass);
        else values[All][j]=b.cost[All].whole(w,c,p,cell.cut.whole);
        if(!boundary||!cell.uniform){
            auto& a=values[All][j];auto& g=values[Guarded][j];
            check(peak(a.base-g.base)==0&&peak(a.edit-g.edit)==0&&a.alpha==g.alpha,
                  "matching direct decisions changed light");
        }
    }
    Rendered finish(Bill& b){
        if(picture.zero)return picture;
        ++b.valid;
        for(auto k:paths){
            ink::Runs stream;
            for(int j=0;j<8;++j)stream.add(keys[j],values[k][j],b.cost[k].runs);
            picture.value[k]=stream.finish(b.cost[k].runs);
        }
        return picture;
    }
};

inline Camera pose(int f,int j){
    auto node=timing::node(timing::Mid,j);
    return Camera(59+f+double(node.ticks)/timing::length);
}
inline Playback render(const World& w,const beam::Pair& src){
    Playback out;
    Bill b;
    const auto n=src.sites.size();
    check(n==16200,"incomplete direct input");
    cout<<"directPair first="<<src.first<<" sites="<<n<<" classroom=59,60"
        <<" auditTraceBytes="<<sizeof(Trace)<<" auditExposureBytes="<<sizeof(Exposure)
        <<" runBytes="<<sizeof(ink::Runs)<<std::endl;
    for(int f=0;f<2;++f){
        check(b.ids.solve(w,Camera(59+f),src.sites).size()==n,"direct opening queries");
        vector<Exposure> active(n);
        for(int j=0;j<8;++j){
            auto c=pose(f,j);
            vector<jn::Input> rows;rows.reserve(n);
            vector<bool> requests(n,false);
            for(size_t i=0;i<n;++i){
                rows.push_back(src.read(i,f,j));
                auto& d=rows.back();
                check(!d.cut&&d.line.x==0&&d.line.y==0&&d.line.b<0&&d.screen.a>=0&&d.screen.a<=1,
                      "invalid direct overlay");
                requests[i]=d.screen.a<1&&src.step(i,f,j).type==Type::Boundary;
            }
            auto base=b.baseline.solve(w,c,src.sites,rows,vector<bool>(n,false));
            auto cells=b.adapter.solve(w,c,src.sites,rows,requests);
            check(base.size()==n&&cells.size()==n,"incomplete beam geometry");
            auto& log=out.audit[8*f+j];log.resize(n);
            for(size_t i=0;i<n;++i)try{
                active[i].shade(w,c,src,i,f,j,rows[i],base[i],cells[i],log[i],b);
            }catch(const std::exception&){
                auto p=src.sites[i];
                std::cerr<<"beam candidate frame="<<src.first+f<<" pose="<<j
                         <<" p="<<p.first<<","<<p.second<<" edges="<<src.step(i,f,j).edges.size()
                         <<" pieces="<<cells[i].pieces.size()<<'\n';
                throw;
            }
        }
        out.frames[f].reserve(n);
        for(auto& x:active)out.frames[f].push_back(x.finish(b));
    }
    b.print(long(n));
    cout<<"directFrozen first="<<src.first<<" frames="<<2*n<<std::endl;
    return out;
}
} // namespace room::beam_trial
