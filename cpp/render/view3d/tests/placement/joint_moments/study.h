#pragma once
#include "scene.h"
void counter() {
    Cost c;
    auto center=contour(box(.4375,0,.125)),sides=contour(box(0,0,.0625));
    auto right=contour(box(.9375,0,.0625));
    sides.insert(sides.end(),right.begin(),right.end());
    auto a=repair(box(0,0),center,{},1,c),b=repair(box(0,0),sides,{},1,c);
    auto x=repair(box(.4375,0,.125),center,{},1,c);
    auto y=repair(box(.4375,0,.125),sides,{},1,c);
    auto& p=standard_pattern();
    int n=0,m=0;
    for(double u:p.x) {
        n+=u>=.4375 && u<.5625;
        m+=u<.0625 || u>=.9375;
    }
    for(auto q:p.positions) require(abs(q.x-.5)>.0625 && abs(q.x-.5)<.4375,"lane");
    cout<<"matched S1="<<n<<","<<m<<" clearMomentsDelta="<<norm(a.visible-b.visible)
        <<" joint="<<x.visible.a<<","<<y.visible.a<<endl;
    require(n==m && norm(a.visible-b.visible)<1e-12 && x.visible.a==0 && y.visible.a==.125,"marginal control");
}
struct Error {
    I residual=0;
    double peak=0,ss=0;
    void add(double d) {
        peak=max(peak,abs(d));ss+=d*d;
        residual+=abs(d)>1e-8;
    }
    void print(string name,I n) const {
        cout<<name<<" nonzero="<<residual<<" rms="<<sqrt(ss/n)<<" peak="<<peak<<endl;
    }
};
void run(double gap,double alpha) {
    Cost bins,local,control,allEdges;
    I area=0,pose=0,rows=0,marks=0,triRefs=0,maxRefs=0,fragments=0;
    I fallback=0,point=0,gate=0,truth=0,miss=0,missing=0,clear4=0,gateEdge=0;
    double residual=0;
    Error raw,independent,cov,byFallback,byPoint,byGeometry,rawFixed,frame;
    array<double,N> accum{};
    for(int f=0;f<96;f++) {
        accum.fill(0);
        for(int j=0;j<8;j++) {
            Scene s(f+j/8.,gap,bins);
            ++pose;
            rows+=s.rowRefs;marks+=s.edgeMarks;triRefs+=s.triRefs;
            maxRefs=max(maxRefs,s.rowRefs+s.triRefs);
            for(int i=0;i<N;i++) {
                int x=i%W,y=i/W;
                Pt o{double(x),double(y)};
                auto pixel=box(x,y);
                auto p=band(s,o);
                auto mass=reference(s,pixel,o,alpha,control);
                auto a=reference(s,p,o,alpha,control);
                double m=mass.visible.a;
                // Joint minus product of exact spatial marginals.
                double correction=a.visible.a-m*a.full.a;
                bool relevant=abs(correction)>1e-8;
                ++area;
                truth+=relevant;
                auto& pattern=standard_pattern();
                int n=0,h=0,d=0,both=0;
                for(int k=0;k<64;k++) n+=s.covered(o+Pt{pattern.x[k],pattern.y[k]});
                for(auto q:pattern.positions) {
                    auto v=o+Pt{q.x,q.y};
                    bool ink=s.covered(v),lit=s.lit(v.x);
                    h+=ink;d+=lit;both+=ink && lit;
                }
                double u=d/4.,q=4-alpha*h?(d-alpha*both)/(4-alpha*h):u;
                double estimate=m*(q-u);
                bool zero=alpha==1 && h==4 && n<64;
                bool mixed=n>0 && n<64 && d>0 && d<4;
                bool candidate=s.edge[i] && !s.bins[i].empty();
                point+=mixed;fallback+=zero;gate+=candidate;
                gateEdge+=s.edge[i];
                miss+=relevant && !mixed;
                missing+=relevant && d==0;
                clear4+=relevant && h==0;
                if(!candidate) require(!relevant && abs(estimate)<1e-8,"missed pair");
                double fixed=estimate,measured=m*q;
                if(candidate) {
                    auto full=repair(pixel,s.rows[y],o,alpha,local);
                    Joint sum{};
                    for(int index:s.bins[i]) {
                        auto piece=intersect(s.front[index],pixel,local);
                        auto part=repair(piece,s.rows[y],o,alpha,local);
                        sum.full=sum.full+part.full;
                        sum.visible=sum.visible+part.visible;
                        fragments+=part.full.a>1e-14;
                    }
                    residual=max({residual,norm(full.visible-mass.visible),
                        norm(sum.full-a.full),norm(sum.visible-a.visible)});
                    fixed=sum.visible.a-full.visible.a*sum.full.a;
                    measured=sum.visible.a;
                }
                // Price unconditional exact clipping on every ink boundary,
                // omitting the same broad-phase empty bins.
                if(s.edge[i]) repair(pixel,s.rows[y],o,alpha,allEdges);
                raw.add(m*q-a.visible.a);
                independent.add(-correction);
                cov.add(estimate-correction);
                byFallback.add(zero?0:estimate-correction);
                byPoint.add(mixed?0:estimate-correction);
                byGeometry.add(fixed-correction);
                rawFixed.add(measured-a.visible.a);
                accum[i]+=(estimate-correction)/8;
            }
        }
        for(double v:accum) frame.add(v);
    }
    cout<<"gap="<<gap<<" ink="<<alpha<<" sites="<<area<<" nonzero="<<truth
        <<" fallback="<<fallback<<" mixed="<<point<<" missed="<<miss
        <<" noLit="<<missing<<" noInk="<<clear4<<" inkEdge="<<gateEdge
        <<" gate="<<gate<<" pieces="<<fragments<<" momentPeak="<<residual<<endl;
    cout<<"poses="<<pose<<" rowIDs="<<rows<<" edgeMarks="<<marks<<" triIDs="<<triRefs
        <<" peakIDs="<<maxRefs<<" setupPlanes="<<bins.clips<<" setupVertices="<<bins.vertices
        <<" localRowTests="<<local.edges<<" wedges="<<local.wedges<<" localPlanes="<<local.clips
        <<" localVertices="<<local.vertices<<" allEdgeInkOnlyPlanes="<<allEdges.clips
        <<" oraclePlanes="<<control.clips<<endl;
    raw.print("rawJoint",area);independent.print("noCovariance",area);cov.print("sampleCovariance",area);
    byFallback.print("repairFallback",area);byPoint.print("repairMixed",area);
    byGeometry.print("repairGeometry",area);rawFixed.print("rawPlusLocal",area);
    frame.print("sampleCovarianceU8",area/8);
    require(residual<1e-8 && !byGeometry.residual && miss>0 && missing>0,"geometry control");
}
void suite() {
    counter();
    run(.625,1);
    run(.625,.5);
    run(.0625,1);
}
