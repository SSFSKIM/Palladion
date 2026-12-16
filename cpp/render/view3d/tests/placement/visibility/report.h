#pragma once
#include "workload.h"
#include "clip.h"

namespace vis {
struct Counts {
    Count all=0,partial=0,positive=0,rawMiss=0,liveMiss=0,noPass=0,split=0,parts=0,verts=0;
    Count pairs=0,passes=0,sides=0,cuts=0,zCuts=0,spill=0,spillMiss=0,missing=0;
    Count peakParts=0,peakPoly=0,peakVerts=0,peakPass=0,peakPairs=0;
    double area=0,rawLoss=0,liveLoss=0,pointLoss=0,ghost=0,spillLoss=0,spillMass=0;
    void record(const Fragment& f,const vector<Fragment>& solid,const Result& r) {
        const auto& w=r.w;
        all++; partial+=!f.full; missing+=!f.bits;
        pairs+=w.pairs; passes+=w.passes; sides+=w.sides; cuts+=w.cuts; zCuts+=w.depthCuts;
        parts+=r.count; verts+=w.vertices; split+=w.split; noPass+=!w.passes;
        peakParts=std::max<Count>(peakParts,w.pieces);
        peakVerts=std::max<Count>(peakVerts,w.peakVerts);
        peakPoly=std::max<Count>(peakPoly,w.maxPoly);
        peakPass=std::max<Count>(peakPass,w.passes);
        peakPairs=std::max<Count>(peakPairs,w.pairs);
        double a=r.visible.area, point=.25*std::popcount(f.live);
        double delta=std::abs(a-point);
        pointLoss+=delta;
        if (w.overflow()) {
            spill++; spillLoss+=delta; spillMass+=a;
            spillMiss+=!f.live && a>1e-12;
        }
        if (f.bits && r.missingBlocker) {
            double excess=solve(f,solid,Known::Sampled).visible.area-a;
            require(excess>=-1e-8,"omitting blockers lost support");
            ghost+=std::max(0.,excess);
        }
        if (a>1e-12) {
            positive++; area+=a;
            if (!f.bits) {rawMiss++; rawLoss+=a;}
            if (!f.live) {liveMiss++; liveLoss+=a;}
        }
    }
    void log(const char* label) const {
        std::cout<<label<<" refs="<<all<<" partial="<<partial<<" zero="<<missing
          <<" positive="<<positive<<" area="<<area<<" rawMiss="<<rawMiss<<"/"<<rawLoss
          <<" liveMiss="<<liveMiss<<"/"<<liveLoss<<" ghost="<<ghost<<" pointL1="<<pointLoss
          <<" noPass="<<noPass<<" pairs="<<pairs<<" passes="<<passes<<" sides="<<sides
          <<" cuts="<<cuts<<" zCuts="<<zCuts<<" split="<<split<<" pieces="<<parts<<" verts="<<verts
          <<" peakPieces/vertices/polygon/passes/pairs="<<peakParts<<"/"<<peakVerts<<"/"<<peakPoly
          <<"/"<<peakPass<<"/"<<peakPairs
          <<" spill="<<spill<<" spillMiss="<<spillMiss<<" spillArea="<<spillMass<<" spillL1="<<spillLoss<<"\n";
    }
};

struct Study {
    Counts solid, thin;
    Count active=0, flags=0, samples=0, depths=0, groups=0, absent=0, peak=0, over=0;
    double mass=0,lost=0,l1=0;
    Count maskFlags=0, missed=0, replay=0, replayRefs=0, replayPairs=0;
    double missedL1=0;
    int heavyX=0,heavyY=0;
    void visit(const Scene& s,const Pixel& p,int x,int y) {
        samples+=p.points; depths+=p.depthTests;
        auto n=p.solid.size()+p.thin.size();
        if (!n) return;
        active++;
        if (Count(n)>peak) {heavyX=x; heavyY=y; peak=Count(n);}
        over+=n>64;
        bool hazard=false, sampledEdge=false, need=false;
        double opaque=0;
        // Compare by draw too: missing one subtriangle needn't mean a
        // whole shaded surface is absent at the four samples.
        double exact[14]{}, hits[14]{};
        for (bool solidPass:{true,false}) for (auto& f:solidPass?p.solid:p.thin) {
            sampledEdge|=(f.bits && f.bits!=15) || (f.live && f.live!=15);
            // Before clipping: store one routing bit if the conservative
            // bin is independently available. Full masks are not a proof.
            need |= !f.full;
            if (!need) for (auto& b:p.solid) if (b.id!=f.id) {
                replayPairs++;
                auto z=b.depth-f.depth;
                if (z.lo()<0 && z.hi()>0) {need=true; break;}
            }
            auto r=solve(f,p.solid);
            auto& counts=solidPass?solid:thin;
            counts.record(f,p.solid,r);
            hazard |= r.w.passes!=0;
            if (solidPass) opaque+=r.visible.area;
            int draw=s[f.id].draw;
            exact[draw]+=r.visible.area;
            hits[draw]+=.25*std::popcount(f.live);
        }
        require(opaque<=1+1e-7,"overlapping opaque winners");
        require(!hazard || need,"one-bit routing missed a clipping site");
        maskFlags+=sampledEdge;
        missed+=hazard && !sampledEdge;
        replay+=need;
        if (need) replayRefs+=n;
        flags+=hazard;
        for (int i=1;i<=13;i++) {
            if (exact[i]>1e-12) {
                groups++; mass+=exact[i];
                if (!hits[i]) {absent++;lost+=exact[i];}
            }
            double delta=std::abs(exact[i]-hits[i]);
            l1+=delta;
            if (!sampledEdge) missedL1+=delta;
            if (!need) require(delta<1e-9,"implicit interior changed mass");
        }
    }
};

struct Rect { int x0,y0,x1,y1; };
Rect bounds(const Tri& t,int width,int height) {
    auto [a,b,c]=t.v;
    return {std::max(0,int(std::floor(std::min({a.p.x,b.p.x,c.p.x})))),
            std::max(0,int(std::floor(std::min({a.p.y,b.p.y,c.p.y})))),
            std::min(width,int(std::ceil(std::max({a.p.x,b.p.x,c.p.x})))),
            std::min(height,int(std::ceil(std::max({a.p.y,b.p.y,c.p.y}))))};
}
// Direct check without binning, SAT or clip planes. A local AABB
// saves testing hundreds of thousands of unrelated faces per ray.
void verifySite(const Scene& s,int x,int y) {
    P origin{double(x),double(y)};
    Pixel p;
    vector<int> ids;
    for (int i=0;i<int(s.size());i++) {
        auto [a,b,c]=s[i].v;
        if ((a.p.x<x && b.p.x<x && c.p.x<x) || (a.p.x>x+1 && b.p.x>x+1 && c.p.x>x+1) ||
            (a.p.y<y && b.p.y<y && c.p.y<y) || (a.p.y>y+1 && b.p.y>y+1 && c.p.y>y+1)) continue;
        p.add(s,i,origin);
        ids.push_back(i);
    }
    array<double,14> exact{};
    for (auto* group:{&p.solid,&p.thin})
        for (auto& f:*group) exact[s[f.id].draw]+=solve(f,p.solid).visible.area;
    auto rays=[&](int n) {
        array<double,14> mass{};
        for (int j=0;j<n;j++) for (int i=0;i<n;i++) {
            P q=origin+P{(i+.5)/n,(j+.5)/n};
            int front=-1;
            double z=-1e30,d;
            for (auto id:ids) if (s[id].opaque && hit(s[id],q,d) && d>=z) {
                z=d;front=id;
            }
            if (front>=0) mass[s[front].draw]+=1./(n*n);
            for (auto id:ids) if (!s[id].opaque && hit(s[id],q,d) && (d>z || (d==z && id>front)))
                mass[s[id].draw]+=1./(n*n);
        }
        return mass;
    };
    auto a=rays(256),b=rays(513);
    double error=0,delta=0;
    for (int i=1;i<=13;i++) {
        error=std::max(error,std::abs(exact[i]-b[i]));
        delta=std::max(delta,std::abs(b[i]-a[i]));
    }
    std::cout<<"rays xy="<<x<<","<<y<<" box="<<ids.size()<<" worstDraw="<<error<<" halfDelta="<<delta<<"\n";
    require(error<.01,"draw area disagrees with independent rays");
}

void frame() {
    constexpr int W=320,H=180,B=8,NX=(W+B-1)/B,NY=(H+B-1)/B;
    auto scene=workload::load(W,H);
    vector<vector<int>> tile(NX*NY);
    Count refs=0,box=0;
    for (int i=0;i<int(scene.size());i++) {
        auto r=bounds(scene[i],W,H);
        if (r.x0>=r.x1 || r.y0>=r.y1) continue;
        box+=(r.x1-r.x0)*(r.y1-r.y0);
        for (int y=r.y0/B;y*B<r.y1;y++) for (int x=r.x0/B;x*B<r.x1;x++) {
            tile[y*NX+x].push_back(i);refs++;
        }
    }
    Study study;
    Count peakTile=0;
    for (int ty=0;ty<NY;ty++) for (int tx=0;tx<NX;tx++) {
        array<Pixel,B*B> pixels{};
        auto& bin=tile[ty*NX+tx];
        peakTile=std::max<Count>(peakTile,bin.size());
        for (int id:bin) {
            auto r=bounds(scene[id],W,H);
            for (int y=std::max(ty*B,r.y0);y<std::min(ty*B+B,r.y1);y++)
                for (int x=std::max(tx*B,r.x0);x<std::min(tx*B+B,r.x1);x++)
                    pixels[(y%B)*B+x%B].add(scene,id,{double(x),double(y)});
        }
        for (int k=0;k<B*B;k++) {
            auto& p=pixels[k];
            p.opaqueTest();
            study.visit(scene,p,tx*B+k%B,ty*B+k/B);
        }
    }
    require(study.samples==4*box,"tile bin lost or doubled a candidate");
    auto& a=study;
    std::cout<<"tileRefs="<<refs<<" peakTile="<<peakTile<<" packedTileB="<<4*(refs+NX*NY+1)
             <<" box="<<box<<" pointTests="<<a.samples<<" depthTests="<<a.depths
             <<" active="<<a.active<<" needsClip="<<a.flags<<" peakPixel="<<a.peak<<" over64="<<a.over<<"\n";
    a.solid.log("opaque"); a.thin.log("transparent");
    std::cout<<"drawPixel groups="<<a.groups<<" mass="<<a.mass<<" absent="<<a.absent
             <<" missingArea="<<a.lost<<" pointL1="<<a.l1<<"\n";
    std::cout<<"maskFlags="<<a.maskFlags<<" missedClip="<<a.missed<<" missedDrawL1="<<a.missedL1
             <<" conservativeFlags="<<a.replay<<" replayRefs="<<a.replayRefs
             <<" flagDepthPairs="<<a.replayPairs<<" flagBytes="<<W*H/8<<"\n";
    // Alternative information budgets over the same bins. A key suffices
    // only if its backing geometry is still accessible. Count full
    // key expansion even for primitives ultimately outside the tile.
    for (int block : {1,16,64,256,1000000}) {
        Count keys=0,expansion=0;
        for (auto& list:tile) {
            int prev=-1;
            for (int face:list) if (face/block!=prev) {
                prev=face/block;
                keys++;
                expansion+=std::min(block,int(scene.size())-prev*block);
            }
        }
        std::cout<<"block="<<block<<" keys="<<keys<<" packedB="<<4*(keys+NX*NY+1)
                 <<" triangleVisits="<<expansion<<"\n";
    }
    verifySite(scene,a.heavyX,a.heavyY);
    for (auto xy:array<P,8>{{{160,90},{134,63},{176,103},{212,56},{94,115},{143,83},{191,125},{240,143}}})
        verifySite(scene,int(xy.x),int(xy.y));
}
} // namespace vis
