#pragma once
// Optional isolated CPU arm after ribbon.h. Japanese Classroom by
// NovaZeeke via Benedikt Bitterli, CC BY 3.0; keep full staged licence.
// Strict, finite, non-reassociated arithmetic as in the ranked control.
namespace room::ribbon {
struct IntervalProof {
    using Pool=pd::Select::Pool;
    using Plane=pd::Select::Plane;
    struct Bounds {
        int slot;
        double lo,hi;
    };
    vector<Bounds> bands;
    long tried=0,ids=0,edges=0,comparisons=0,partial=0,blocked=0;

    // At a fixed y, each component of Camera::ray is monotone in x
    // (possibly constant or decreasing), including the rounding at each
    // step. Dot with a fixed vector is monotone in each component with
    // its sign. Select the extreme components *before* dot, rather than
    // interpolating the two rounded dots or a projected intercept.
    static V support(V a,V b,V n){
        auto low=[](double x,double y,double s){return s<0?std::max(x,y):std::min(x,y);};
        return {low(a.x,b.x,n.x),low(a.y,b.y,n.y),low(a.z,b.z,n.z)};
    }
    int tryOwner(const Pool& pool,const rd::Grid& q,const Camera& c,Pixel first,Pixel last){
        check(first.second==last.second&&first.first<=last.first&&!q.active.empty(),"bad proof row");
        ++tried;
        V a=c.ray(first.first,first.second),b=c.ray(last.first,last.second);
        bands.clear();
        size_t winner=0;
        double best=-std::numeric_limits<double>::infinity();
        for(int i:q.active){
            int k=pool.index[i];
            const auto& z=pool.faces[k].z;
            double lo=dot(support(a,b,z.n),z.n);
            double hi=dot(support(a,b,-z.n),z.n);
            double m=co::Form{z.x,z.y,lo}.low();
            if(m>best){best=m;winner=bands.size();}
            bands.push_back({k,lo,hi});
        }
        ids+=long(bands.size());
        const auto& w=bands[winner];
        const auto& f=pool.faces[w.slot];
        co::Form front{f.z.x,f.z.y,w.lo};
        auto gate=[](co::Form v,V n,double bias=0.){
            v.c+=bias;
            return v.low()>1e-10*(peak(n)+std::abs(bias));
        };
        auto inside=[&](const Plane& e){
            ++edges;
            return gate(e.local(support(a,b,e.n)),e.n);
        };
        if(!inside(f.a)||!inside(f.b)||!inside(f.c)||
           !gate(front,f.z.n,-1/farZ)||!gate({f.nearX,f.nearY,-w.hi},-f.z.n,1/nearZ)){
            ++partial;return -2;
        }
        for(auto& r:bands)if(&r!=&w){
            ++comparisons;
            const auto& z=pool.faces[r.slot].z;
            co::Form rival{z.x,z.y,r.hi};
            // Require both canonical nomination and dominance against
            // every ID, even if its aperture may later prove empty.
            double scale=1+std::max(std::abs(r.lo),std::abs(r.hi))+std::abs(z.x)+std::abs(z.y);
            if(!(best>rival.low()&&(front-rival).low()>1e-10*scale)){
                ++blocked;return -2;
            }
        }
        return f.id;
    }
};

// A nearer sliver can miss every standard lane; all equal-depth and
// crossing cases must still go to the per-pixel path. Test both signs
// of the rival depth slope over the row.
inline void runControls(){
    Camera c(0);
    c.eye={};c.right={1,0,0};c.up={0,-1,0};c.forward={0,0,1};c.focal=1;
    vector<Pixel> xy{{960,540},{961,540},{962,540},{963,540}};
    rd::Traffic traffic;rd::Grid q(xy,traffic);
    co::Cone global(c,{0,0});
    pd::Select::Pool pool;
    auto full=[](double z){return Triangle{{-4,-4,z},{24,-4,z},{-4,16,z},0};};
    pool.cache(c,global,full(2),0,1);
    pool.cache(c,global,full(1),1,2);
    pool.cache(c,global,full(1),2,3);
    constexpr double h=0x1p-23;
    Triangle needle{{1,.25,.5},{1+h,.25,.5},{1,.25+h,.5},0};
    pool.cache(c,global,needle,3,4);
    IntervalProof proof;
    auto attempt=[&](int i,int j){
        q.active={i,j};
        return proof.tryOwner(pool,q,c,xy.front(),xy.back());
    };
    check(attempt(0,1)==1&&attempt(1,0)==1,"missed full span winner");
    check(attempt(1,2)<0&&attempt(1,3)<0,"certified tie or partial front");
    pool.faces[0].z={{.25,0,.25},.25,0};
    check(attempt(1,0)<0,"certified depth crossing");
    pool.faces[0].z={{-.25,0,1.125},-.25,0};
    check(attempt(0,1)<0,"certified reverse crossing");
    cout<<"runControls full=1 tie=1 needle=1 crossings=2\n";
}


// Rebuild the active list only at a new start, the first expiry or
// an address gap. Within a group later rows are irrelevant and there
// are no intervening starts or expiries. No test of observed winners
// or reference input is used to decide where to split.
struct RunTrial:Trial {
    using Trial::Trial;
    IntervalProof proof;
    long headChecks=0,bounds=0,tries=0,wins=0,sitesWon=0,idsWon=0,hardWon=0;
    long skippedExpiry=0,peakGroup=0,controlExpiry=0;

    int endOf(rd::Grid& q,const vector<Pixel>& keys,int y,int first){
        auto& d=replay.bill.query;
        int limit=q.row[y].last;
        size_t n=0;
        for(int z:q.active){
            ++d.activeTests;
            int end=q.spans[z].end;
            if(end>first){q.active[n++]=z;limit=std::min(limit,end);}
        }
        q.active.resize(n);
        for(int z=q.slots[first].head;z>=0;z=q.spans[z].next){
            q.active.push_back(z);
            limit=std::min(limit,q.spans[z].end);
        }
        long count=long(q.active.size());
        d.peakActive=std::max(d.peakActive,count);
        bounds+=count;
        int x=keys[q.slots[first].site].first;
        int end=first+1;
        while(end<limit){
            ++headChecks;
            auto& slot=q.slots[end];
            if(slot.head>=0||keys[slot.site].first!=x+(end-first))break;
            ++end;
        }
        peakGroup=std::max(peakGroup,long(end-first));
        skippedExpiry+=count*(end-first-1);
        return end;
    }

    // This is exactly the successful strict-square branch of retain
    // and collect for the unreduced All path. Neither the centroid
    // of transmitted light nor the signed integral is shared.
    void emit(boundary::Cell& dst,int id,bool hard){
        auto& s=replay.bill.work;
        ++s.constant;++s.proof;++s.owners;++s.out;
        dst.uniform=true;
        sd::append(dst.cut.whole,id,{1,.5,.5});
        dst.cut.out=dst.cut.whole;
        if(hard){
            ++hardWon;++cost.requests;++cost.proved;++cost.single;
            pd::square(dst,id);
            ++cost.emitted;cost.vertices+=4;
            cost.maxPieces=std::max(cost.maxPieces,1L);
            cost.maxVertices=std::max(cost.maxVertices,4L);
        }
    }

    vector<boundary::Cell> solve(const World& w,const Camera& c,int step,const vector<Pixel>& sites,
                                 const vector<joint::Input>& rows,const vector<bool>& hard){
        check(step>=0&&step<poses&&c.frame==beam_trial::pose(step/8,step%8).frame&&
              sites.size()==rows.size()&&hard.size()==sites.size(),"run pose or request");
        vector<boundary::Cell> out(sites.size());
        vector<Pixel> keys;
        vector<int> back;
        for(size_t i=0;i<sites.size();++i){
            ++scans;
            if(rows[i].screen.a==1)continue;
            check(!rows[i].cut&&rows[i].line.x==0&&rows[i].line.y==0&&rows[i].line.b<0,
                  "unexpected run reduction");
            keys.push_back(sites[i]);back.push_back(int(i));
        }
        auto& d=replay.bill.query;auto& s=replay.bill.work;
        long storage=long(out.capacity()*sizeof(boundary::Cell)),polys=0;
        s.outBytes=std::max(s.outBytes,storage);
        if(keys.empty())return out;
        peakMap=std::max(peakMap,long(keys.capacity()*sizeof(Pixel)+back.capacity()*sizeof(int)));
        rd::Grid q(keys,replay.traffic);
        ++d.poses;d.slots+=long(keys.size());
        pd::Select::Pool pool;
        read(w,c,step,q,pool);
        vector<sd::Raw> eager;
        vector<int> ungrouped;
        for(int y=q.t;y<q.b;y=q.next[y+1]){
            q.active.clear();ungrouped.clear();
            for(int k=q.row[y].first;k<q.row[y].last;){
                int end=endOf(q,keys,y,k),length=end-k;
                int winner=-2;
                if(length>=4&&!q.active.empty()){
                    tries+=length;
                    winner=proof.tryOwner(pool,q,c,keys[q.slots[k].site],keys[q.slots[end-1].site]);
                    if(winner>=0){
                        ++wins;sitesWon+=length;idsWon+=length*long(q.active.size());
                    }
                }
                for(int m=k;m<end;++m){
                    ++d.geometry.pixels;
                    int i=back[q.slots[m].site];
                    auto& dst=out[i];
                    bool early=winner>=0;
                    if(early)emit(dst,winner,hard[i]);
                    else{
                        s.setups+=long(q.active.size());
                        co::Cone local(c,sites[i]);
                        early=select.solve(pool,q,local.origin,hard[i]);
                        if(hard[i])pd::retain(pool.material,dst,s,cost);
                        else dst.cut=sd::collect(pool.material,rows[i].line,s,dst.uniform);
                    }
                    if(hard[i]){
                        polys+=long(dst.pieces.capacity()*sizeof(boundary::Piece));
                        for(auto& p:dst.pieces)polys+=long(p.polygon.capacity()*sizeof(boundary::P));
                        audit.compare(dst);
                    }
                    auto& cut=dst.cut;
                    storage+=long((cut.whole.capacity()+cut.in.capacity()+cut.out.capacity())*sizeof(moments::Part));

                    // Audit every member including interiors independently
                    // of grouped setup. Never retry a failed check.
                    controlExpiry+=long(ungrouped.size());
                    std::erase_if(ungrouped,[&](int z){return q.spans[z].end<=m;});
                    for(int z=q.slots[m].head;z>=0;z=q.spans[z].next)ungrouped.push_back(z);
                    check(ungrouped==q.active,"run changed active list");
                    co::Cone verify(c,sites[i]);
                    eager.clear();
                    for(int z:ungrouped){
                        int id=q.spans[z].id;
                        eager.push_back(sd::setup(verify,c.eye,w.triangles[id],id));
                    }
                    if(early){
                        sd::Stats extra;bool proved=false;
                        auto exact=sd::collect(eager,rows[i].line,extra,proved);
                        check(proved&&dst.uniform&&joint::sameCut(exact,cut),"unsafe run owner");
                    }
                    if(winner<0)select.audit(pool,early,eager,rows[i].line,dst);
                    runs.add(sites[i].first,m==k,long(q.active.size()),dst);
                }
                k=end;
            }
            runs.close();
        }
        select.finish(pool);
        d.peakQueue=std::max(d.peakQueue,q.payload());
        s.rawBytes=std::max(s.rawBytes,long(pool.material.capacity()*sizeof(sd::Raw)));
        s.outBytes=std::max(s.outBytes,storage+polys);
        peakPieces=std::max(peakPieces,polys);
        reference.compare(w,c,keys,q);
        return out;
    }

    void print(const char* stage,long total)const{
        auto& d=replay.bill.query;auto& s=replay.bill.work;auto& t=replay.traffic;
        check(scans==total&&reference.faces==select.planes&&reference.matched==d.spans&&
              reference.bill.query.spanLength==d.spanLength&&cost.emitted==audit.pieces&&
              words==disjoint+t.spatialSpans&&readRows==t.nonempty&&t.inputs==d.geometry.pixels&&
              t.rankCalls==t.inputs+2*t.spatialSpans&&t.spatialSpans==t.empty+d.spans&&
              d.spanLength==idsWon+select.ids&&select.sites+sitesWon==d.geometry.pixels&&
              bounds==runs.starts&&bounds+skippedExpiry==d.spanLength&&
              controlExpiry==d.activeTests+skippedExpiry&&proof.tried==wins+proof.partial+proof.blocked&&
              sitesWon<=runs.constantSites&&idsWon<=runs.constantIDs&&hardWon<=cost.proved,
              "run work identity");
        reference.print(stage);
        cout<<"runRead stage="<<stage<<" scans="<<scans<<" rows="<<readRows<<" decode="<<words
            <<" outsideRow="<<disjoint<<" rankCalls="<<t.rankCalls<<" popcounts="<<t.popcounts
            <<" lookupInit="<<lookup.size()<<" lookups="<<d.spans<<" resets="<<select.planes
            <<" lookupBytes="<<lookup.capacity()*sizeof(int)<<" peakMap="<<peakMap
            <<" peakPolygons="<<peakPieces<<" hard="<<cost.requests<<" pieces="<<cost.emitted
            <<" vertices="<<cost.vertices<<" turns="<<cost.turns<<'\n';
        cout<<"runProof stage="<<stage<<" visible="<<d.geometry.pixels<<" groups="<<runs.groups
            <<" headChecks="<<headChecks<<" endBounds="<<bounds<<" peakLength="<<peakGroup
            <<" tried="<<proof.tried<<" triedSites="<<tries<<" wins="<<wins<<" wonSites="<<sitesWon
            <<" wonIDs="<<idsWon<<" wonBoundary="<<hardWon<<" failedFull="<<proof.partial
            <<" failedDepth="<<proof.blocked<<" intervalIDs="<<proof.ids
            <<" depthDots="<<2*proof.ids<<" edgeDots="<<proof.edges
            <<" rivals="<<proof.comparisons<<" scratchBytes="<<proof.bands.capacity()*sizeof(IntervalProof::Bounds)
            <<'\n';
        // All successful group members would nominate that same winner
        // in Select: full, strictly highest low bound, all rivals behind.
        long depth=2*proof.ids+select.ids,edge=proof.edges+3*select.opened;
        cout<<"runLocal stage="<<stage<<" controlExpiry="<<controlExpiry
            <<" expiry="<<d.activeTests<<" controlDepthDots="<<d.spanLength<<" depthDots="<<depth
            <<" controlEdgeDots="<<3*(select.opened+sitesWon)<<" edgeDots="<<edge
            <<" supports="<<2*proof.ids+proof.edges<<" localCones="<<select.sites
            <<" endRays="<<2*proof.tried<<" fallbackIDs="<<select.ids
            <<" fallbackSites="<<select.sites<<" fallbackClips="<<select.escalated<<'\n';
        replay.bill.print();
        cout<<"runFallbackOnly stage="<<stage<<'\n';
        select.print(select.sites,s.setups,d.spans,s.proof-sitesWon,cost.proved-hardWon);
        cout<<"runAuditOnly stage="<<stage<<" orderedSpans="<<reference.matched
            <<" eagerSetups="<<d.spanLength<<" sites="<<d.geometry.pixels<<" fans="<<audit.fans
            <<" adjacent4Sites="<<runs.longSites<<" sameProof4Sites="<<runs.constantSites
            <<" sameProof4IDs="<<runs.constantIDs
            <<" polygonMassL1="<<audit.areaL1<<" firstL1="<<audit.firstL1<<'\n';
    }
};
} // namespace room::ribbon
