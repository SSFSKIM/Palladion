#pragma once
#include "chord.h"

// Reconstruct screen-space poses from three evaluations. Each pixel chooses
// temporal panels using its corner crossings. Silhouette motion can still
// enter and exit between corners, so this is a quadrature, not a bound.
Projection at(const Motion& face,double t) {
    Projection result=face.p[0];
    for(int i=0;i<3;i++){
        auto& p=face.p;
        result.p[i]=interp(p[0].p[i],p[1].p[i],p[2].p[i],t);
        result.n[i]=interp(p[0].n[i],p[1].n[i],p[2].n[i],t);
    }
    return result;
}
enum class Overflow { merge, spill, facing, chord, chordAll, chordEdges, deferred };

// A large stack need not move quickly. Distinguish an almost static edge
// from one whose signed projected area can vanish in the exposure.
bool unstable(const vector<Motion>& faces,Counts& w) {
    for(auto& face:faces) {
        auto area=[&](int j){
            auto& v=face.p[j].p;
            return cross(v[1]-v[0],v[2]-v[0]).z;
        };
        double a=area(0),c=area(2),b=2*area(1)-.5*(a+c);
        w.hulls++;
        if(min({a,b,c})<=0 && max({a,b,c})>=0) return true;
    }
    return false;
}
Film integrateCell(const vector<Motion>& tile,Scene scene,double duration,int x,int y,
                   int rule,Counts& w,Spatial* pilot=nullptr,Overflow spill=Overflow::merge) {
    vector<Motion> support;
    for(auto& face:tile) {
        w.edges++;
        if(face.box.overlaps(x,y,1)) support.push_back(face);
    }
    vector<double> times{0,1};
    for(int a=0;a<2;a++) for(int b=0;b<2;b++){
        if(!pilot) events(support,x+a,y+b,{},w,true,&times);
        else {
            auto& cuts=*pilot->knots((x+a-pilot->c.x)*Spatial::pitch,(y+b-pilot->c.y)*Spatial::pitch);
            w.lookups+=cuts.size();
            times.insert(times.end(),cuts.begin(),cuts.end());
        }
    }
    w.sorted(int(times.size())-2);
    sort(times.begin(),times.end());
    if(pilot){
        times.erase(unique(times.begin(),times.end(),[](double a,double b){return abs(a-b)<1e-10;}),times.end());
        // Preserve the isolated early/late cuts instead of reverting to
        // uniform steps. Merge the boundary next to the narrowest interval.
        // At most 64 face/node visits for this integration. This is not
        // a bound on cell count, search, pilot work or pixel lighting.
        size_t panels=min<size_t>(4,32/max<size_t>(1,support.size()));
        assert(panels>=1);
        // Don't trade away temporal resolution on the wider-support arm.
        // Fall back to the original spatial rule, charging attempted work.
        if(support.size()>8 && times.size()>panels+1 &&
           (spill==Overflow::spill || (spill==Overflow::facing && unstable(support,w)))){
            w.areaPixels--;
            w.spills++;
            return pilot->cell((x-pilot->c.x)*Spatial::pitch,(y-pilot->c.y)*Spatial::pitch,
                               Spatial::pitch,1);
        }
        while(times.size()>panels+1){
            size_t remove=1;
            double best=2;
            for(size_t i=1;i+1<times.size();++i){
                w.tests++;
                double cost=(times[i]-times[i-1])*(times[i+1]-times[i]);
                if(cost<best){best=cost;remove=i;}
            }
            times.erase(times.begin()+remove);
        }
    }
    vector<Projection> triangles;
    bool useLine=spill==Overflow::chordAll || spill==Overflow::chordEdges ||
                 (spill==Overflow::chord && support.size()>8);
    bool vertical=false;
    if(useLine){
        int i=(x-pilot->c.x)*Spatial::pitch,j=(y-pilot->c.y)*Spatial::pitch;
        auto weight=[&](int a,int b){return pilot->fetch(i+a*Spatial::pitch,j+b*Spatial::pitch).weight;};
        double ll=weight(0,0),lr=weight(1,0),ul=weight(0,1),ur=weight(1,1);
        vertical=abs(ul+ur-ll-lr)>abs(lr+ur-ll-ul);
    }
    Film sum;
    auto start=w.shades+w.proxies;
    for(size_t i=1;i<times.size();i++){
        double dt=times[i]-times[i-1];
        if(dt<1e-10) continue;
        w.panels++;
        for(int node=0;node<rule;node++) {
            double t=times[i-1]+dt*(rule==1?.5:(node==0?.211324865405187:.788675134594813));
            triangles.clear();
            for(auto& face:support) {
                triangles.push_back(at(face,t));
                w.triangles++;
            }
            w.times++;
            Camera cam=Scene{scene.washer,scene.k+t*duration}.camera();
            auto hit=[&](int j,V q,V view,const Lines& planes){
                const auto &face=triangles[j];
                V normal{};
                for(int k=0;k<3;k++)
                    normal=normal+face.n[k]*(dot(q,planes.e[k])*face.p[k].z);
                V geom=cross(face.p[1]-face.p[0],face.p[2]-face.p[0]);
                bool back=geom.z*face.sign>0;
                if(primitiveSide && back) normal=normal*(-1);
                auto response=support[j].response;
                V colour=response?response->eval(face.id,normal,view,w,back):shade(face.id,normal,view,w);
                return Hit{1/dot(q,planes.depth),face.id,colour};
            };
            if(useLine) sum.add(chords(triangles,cam,x,y,w,hit,vertical,spill==Overflow::chordEdges),dt/rule);
            else sum.add(partitioned(triangles,cam,x,y,w,hit,spill==Overflow::deferred),dt/rule);
        }
    }
    if(spill==Overflow::deferred){
        auto calls=w.shades+w.proxies-start;
        if(calls>64) throw runtime_error("clipped light call budget exceeded");
        w.peakDeferred=max(w.peakDeferred,calls);
    }
    return sum;
}

// A separating axis of the middle triangle is tested against all three
// Bernstein controls of every projected vertex. If separated, their entire
// convex hull misses the pixel, hence so does the interpolant used by at().
bool sweptOverlap(const Motion& face,int x,int y,Counts& w) {
    auto& p=face.p;
    for(int k=0;k<3;k++){
        V tangent=p[1].p[k]-p[1].p[(k+1)%3];
        V axis={tangent.y,-tangent.x,0};
        double radius=.5*(abs(axis.x)+abs(axis.y));
        V centre={x+.5,y+.5,0};
        bool below=true,above=true;
        for(int j=0;j<3;j++){
            double a=dot(axis,p[0].p[j]-centre);
            double b=dot(axis,p[1].p[j]-centre);
            double c=dot(axis,p[2].p[j]-centre);
            double m=2*b-(a+c)/2;
            w.hulls++;
            below &= max({a,m,c}) < -radius-1e-9;
            above &= min({a,m,c}) > radius+1e-9;
            if(!below && !above) break;
        }
        if(below||above) return false;
    }
    return true;
}

template<bool tight=false,int cap=8,Overflow spill=Overflow::merge>
Film silhouette(Spatial& s,Scene scene,double duration,int x,int y) {
    int i=(x-s.c.x)*s.pitch,j=(y-s.c.y)*s.pitch;
    double low=1,high=0;
    Mass lo,hi{};
    lo.fill(1.);
    for(int a:{0,s.pitch}) for(int b:{0,s.pitch}){
        double weight=s.fetch(i+a,j+b).weight;
        low=min(low,weight);
        high=max(high,weight);
        if(s.contributions){
            const auto& weights=s.contributions[s.knots(i+a,j+b)-s.corners];
            for(size_t k=1;k<weights.size();k++){
                lo[k]=min(lo[k],weights[k]);
                hi[k]=max(hi[k],weights[k]);
                s.w.masses++;
            }
        }
    }
    // Tiny coverage still carries visible encoded contrast against black.
    // Relative variation detects a thin silhouette missed by a fixed delta.
    double delta=high-low;
    if(s.contributions) for(size_t k=1;k<hi.size();k++)
        delta=max(delta,hi[k]-lo[k]);
    if(delta>.25*high){
        int count=0;
        vector<Motion> local;
        for(auto& face:s.faces){
            s.w.edges++;
            if(!face.box.overlaps(x,y,1)) continue;
            if(tight && !sweptOverlap(face,x,y,s.w)) continue;
            if(tight) local.push_back(face);
            ++count;
            if(tight && count>cap) break;
        }
        if(count<=cap){
            s.w.areaPixels++;
            return integrateCell(tight?local:s.faces,scene,duration,x,y,2,s.w,&s,spill);
        }
    }
    return s.cell(i,j,s.pitch,1);
}

Image sweptArea(const Crop& c,int f,int rule,Counts& w) {
    Image out{},pick{};
    direct(c,Frame(c,f,w),{four[0]},1,false,pick,w);
    for(size_t i=0;i<out.size();++i) out[i].id=pick[i].id;
    vector<double> times={double(f)};
    if(c.washer && f<drop && f+1>drop) times.push_back(drop);
    times.push_back(f+1.);
    for(size_t k=1;k<times.size();k++) {
        double lo=times[k-1],hi=times[k],mid=(lo+hi)/2;
        Scene a{c.washer,lo},m{c.washer,mid},b{c.washer,hi};
        auto A=mesh(a,mid<drop),M=mesh(m,mid<drop),B=mesh(b,mid<drop);
        auto ca=a.camera(),cm=m.camera(),cb=b.camera();
        vector<Motion> faces;
        w.times+=3;
        w.triangles+=3*A.size();
        for(size_t i=0;i<A.size();i++){
            Motion face{{Projection(A[i],ca),Projection(M[i],cm),Projection(B[i],cb)},{}};
            face.bound();
            if(face.box.overlaps(c.x,c.y,side)) faces.push_back(face);
        }
        for(int i=0;i<side*side;i++){
            auto start=w.total();
            Film value=integrateCell(faces,a,hi-lo,c.x+i%side,c.y+i/side,rule,w);
            out[i].film.add(value,hi-lo);
            w.charge(i,start);
        }
    }
    return out;
}
