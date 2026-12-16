#pragma once
#include "lobe.h"

// Interpolate the three unnormalised edge weights, not the projected
// intersection. Their sum can change sign inside a shutter.
struct Polynomial {
    double a,b,c;
    Polynomial(double left,double mid,double right) {
        c=left;
        a=2*(right+left-2*mid);
        b=right-left-a;
    }
    double operator()(double t) const {return (a*t+b)*t+c;}
    void cut(vector<double>& times,Counts& w,double lo=0,double hi=1) const {
        // Reject sign-stable Bernstein hulls without solving a quadratic.
        w.hulls++;
        double m=c+.5*b, end=a+b+c;
        if(min({m,c,end})>0 || max({m,c,end})<0) return;
        w.roots++;
        auto add=[&](double t){ if(lo<t && t<hi){times.push_back(t); w.cuts++;} };
        if(abs(a)<1e-13){
            if(b!=0) add(-c/b);
        } else if(double det=b*b-4*a*c;det>=0){
            double q=-.5*(b+copysign(sqrt(det),b));
            add(q/a);
            if(q!=0) add(c/q);
        }
    }
};
struct Projection {
    V p[3],n[3];
    int id;
    double sign;
    Projection(Face f, Camera cam):id(f.id) {
        sign=normalSign(f,cross(f.b.p-f.a.p,f.c.p-f.a.p));
        int i=0;
        for(Vertex v:{f.a,f.b,f.c}) {
            p[i]=cam.project(v.p);
            n[i++]=v.n;
        }
    }
    V edges(double x,double y) const {
        auto det=[&](int a,int b){
            return (p[a].x-x)*(p[b].y-y)-(p[b].x-x)*(p[a].y-y);
        };
        return {det(1,2),det(2,0),det(0,1)};
    }
};
V interp(V a,V m,V b,double t) {
    return a*((1-t)*(1-2*t))+m*(4*t*(1-t))+b*(t*(2*t-1));
}
struct Motion {
    Projection p[3];
    Box box;
    bool stationary=false;
    Response* response=nullptr;
    void bound(){
        for(auto &s:p) for(V v:s.p) box.add(v);
        // Empirical padding for this motion class, not a general bound.
        box.x0-=.15;box.x1+=.15;box.y0-=.15;box.y1+=.15;
    }
};
struct Track {
    const Motion* m;
    V e[3];
    Track(const Motion& face,double x,double y):m(&face) {
        for(int i=0;i<3;i++) e[i]=m->p[i].edges(x,y);
    }
    bool inside(double t) const {
        V b=interp(e[0],e[1],e[2],t);
        return (min({b.x,b.y,b.z})>=0 || max({b.x,b.y,b.z})<=0) && b.x+b.y+b.z!=0;
    }
    // Inverse depth is a quotient of two nearly affine functions; cross
    // multiply before fitting a quadratic to the order change.
    pair<double,double> depth(double t) const {
        V b=interp(e[0],e[1],e[2],t);
        auto z=[&](int j){const auto &p=m->p[j].p;return V{p[0].z,p[1].z,p[2].z};};
        return {dot(b,interp(z(0),z(1),z(2),t)),b.x+b.y+b.z};
    }
    Hit hit(double t,V view,Counts& w) const {
        const auto &p=m->p;
        V b=interp(e[0],e[1],e[2],t);
        V n{};
        for(int i=0;i<3;i++){
            double weight=i==0?b.x:i==1?b.y:b.z;
            n=n+interp(p[0].n[i]*p[0].p[i].z,p[1].n[i]*p[1].p[i].z,
                       p[2].n[i]*p[2].p[i].z,t)*weight;
        }
        auto [num,den]=depth(t);
        // Signed projected weights already change sign at a facing flip.
        // Negative screen area points at the camera (image y grows down).
        if(primitiveSide) n=n*(-p[0].sign);
        bool back=den*p[0].sign>0;
        V colour=m->response?m->response->eval(p[0].id,n,view,w,back):shade(p[0].id,n,view,w);
        return {den/num,p[0].id,colour};
    }
};
struct Span {Track track; double lo,hi; Hit held{};};
void findSpans(Track track,vector<Span>& spans,Counts& w) {
    auto &e=track.e;
    // Two edges with opposite signs throughout exclude the entire face.
    V h=e[1]*2-(e[0]+e[2])*.5;
    bool negative=false,positive=false;
    for(auto p:{&V::x,&V::y,&V::z}){
        negative |= max({e[0].*p,h.*p,e[2].*p})<0;
        positive |= min({e[0].*p,h.*p,e[2].*p})>0;
    }
    w.tests++;
    if(negative && positive) return;
    vector<double> cuts{0,1};
    for(auto member:{&V::x,&V::y,&V::z})
        Polynomial(e[0].*member,e[1].*member,e[2].*member).cut(cuts,w);
    w.sorted(int(cuts.size())-2);
    sort(cuts.begin(),cuts.end());
    for(size_t i=1;i<cuts.size();++i) {
        double l=cuts[i-1],h=cuts[i];
        w.tests++;
        if(h-l>1e-11 && track.inside((l+h)/2)) spans.push_back({track,l,h});
    }
}
Film events(const vector<Motion>& faces,double x,double y,V view,Counts& w,bool order,
            vector<double>* collect=nullptr,bool alsoShade=false,Mass* weights=nullptr) {
    vector<Span> spans;
    for(auto &face:faces) {
        w.edges++;
        if(!face.box.overlaps(x,y,0)) continue;
        Track track(face,x,y);
        if(face.stationary){
            w.tests++;
            if(track.inside(0)) spans.push_back({track,0,1,track.hit(0,view,w)});
        } else findSpans(track,spans,w);
    }
    vector<double> times{0,1};
    for(size_t i=0;i<spans.size();i++){
        auto& a=spans[i];
        if(a.lo>0) { times.push_back(a.lo); w.cuts++; }
        if(a.hi<1) { times.push_back(a.hi); w.cuts++; }
        if(!order) continue;
        for(size_t j=0;j<i;j++){
            w.pairs++;
            auto& b=spans[j];
            if(a.track.m->stationary && b.track.m->stationary) continue;
            double lo=max(a.lo,b.lo),hi=min(a.hi,b.hi);
            if(hi<=lo) continue;
            auto distance=[&](double t){
                auto [u,v]=a.track.depth(t);
                auto [r,s]=b.track.depth(t);
                return u*s-r*v;
            };
            Polynomial(distance(0),distance(.5),distance(1)).cut(times,w,lo,hi);
        }
    }
    if(collect){
        collect->insert(collect->end(),times.begin()+2,times.end());
        if(!alsoShade) return {};
    }
    w.sorted(int(times.size())-2);
    sort(times.begin(),times.end());
    Film sum;
    Stack stack;
    for(size_t j=1;j<times.size();j++){
        double dt=times[j]-times[j-1];
        if(dt<1e-11) continue;
        double t=times[j]-dt*.5;
        stack.clear();
        for(auto &a:spans) {
            w.tests++;
            if(a.lo<=t && t<a.hi) stack.push_back(a.track.m->stationary?a.held:a.track.hit(t,view,w));
        }
        sum.add(resolve(stack,w,weights,dt).film,dt);
    }
    return sum;
}

// Dyadic nodes at pixel boundaries can be shared by up to four neighbours.
// Cache the *integrated correlated signal*, not an encoded colour.
struct Spatial {
    static constexpr int pitch=8, extent=pitch*side+1;
    const Crop& c;
    const vector<Motion>& faces;
    Camera camera;
    Counts& w;
    bool valid[extent*extent]={};
    Film cache[extent*extent]={};
    vector<double>* corners=nullptr;
    Mass* contributions=nullptr;
    vector<double>* knots(int x,int y) {
        return corners && !(x%pitch) && !(y%pitch) ? corners+(y/pitch)*(side+1)+x/pitch : nullptr;
    }
    Film fetch(int x,int y) {
        int i=y*extent+x;
        w.lookups++;
        if(!valid[i]){
            double u=c.x+x/double(pitch),v=c.y+y/double(pitch);
            auto k=knots(x,y);
            cache[i]=events(faces,u,v,camera.view(u,v),w,true,k,true,
                            k && contributions ? contributions+(k-corners) : nullptr);
            valid[i]=true;
        }
        return cache[i];
    }
    Film cell(int x,int y,int size,int levels) {
        Film average,centre;
        for(int j=0;j<3;j++) for(int i=0;i<3;i++){
            auto sample=fetch(x+i*size/2,y+j*size/2);
            average.add(sample,(i==1?4:1)*(j==1?4:1)/36.);
            if(i==1 && j==1) centre=sample;
        }
        if(levels==0) return average;
        // Test the discrepancy in display codes. Only use it to choose the
        // rule; the actual reconstruction remains scene-linear through pooling.
        w.views+=2;
        V d=average.code()-centre.code();
        if(max({abs(d.x),abs(d.y),abs(d.z)})<=.25) return average;
        w.refined++;
        Film sum;
        for(int j=0;j<2;j++) for(int i=0;i<2;i++)
            sum.add(cell(x+i*size/2,y+j*size/2,size/2,levels-1),.25);
        return sum;
    }
};

using Footprint=Film(*)(Spatial&,Scene,double,int,int);
Image swept(const Crop& c,int f,int grid,Counts& w,bool order=true,int parts=1,int levels=-1,
            Policy policy=Policy::direct,Footprint refineCell=nullptr,bool layered=false,bool reduce=false) {
    // Negative grid selects adaptive quadrature: pilot at standard 4x,
    // then replace just high-contrast pixels by a full grid.
    auto points=pattern(grid<0?2:grid);
    auto refine=pattern(abs(grid));
    Image out{};
    vector<double> times;
    for(int i=0;i<=parts;i++) times.push_back(f+double(i)/parts);
    if(c.washer && f<drop && f+1>drop) times.push_back(drop);
    sort(times.begin(),times.end());
    for(size_t j=1;j<times.size();j++){
        double lo=times[j-1],hi=times[j],mid=(lo+hi)/2;
        Scene a{c.washer,lo},m{c.washer,mid},b{c.washer,hi};
        bool blades=mid<drop;
        auto A=mesh(a,blades,reduce),M=mesh(m,blades,reduce),B=mesh(b,blades,reduce);
        auto ca=a.camera(),cm=m.camera(),cb=b.camera();
        vector<Motion> faces;
        w.times+=3;
        w.triangles+=3*A.size();
        for(size_t i=0;i<A.size();i++){
            Motion face{{Projection(A[i],ca),Projection(M[i],cm),Projection(B[i],cb)},{}};
            // Explicitly known invariant: the disc camera, solid, coin and
            // illumination hold throughout this cue. No endpoint heuristic.
            face.stationary=levels>=0 && !c.washer && A[i].id!=3;
            face.bound();
            if(face.box.overlaps(c.x,c.y,side)) faces.push_back(face);
        }
        // Deterministic tile traversal, one scratch record per candidate face;
        // independent of other frames and of any actual product cache.
        vector<Response> responses;
        if(policy!=Policy::direct){
            responses.resize(faces.size());
            w.slots=max(w.slots,(long long)faces.size());
            for(size_t i=0;i<faces.size();i++){
                responses[i].policy=policy;
                faces[i].response=&responses[i];
            }
        }
        Spatial spatial{c,faces,cm,w};
        array<vector<double>,(side+1)*(side+1)> corners;
        array<Mass,(side+1)*(side+1)> contributions{};
        if(refineCell) spatial.corners=corners.data();
        if(layered) spatial.contributions=contributions.data();
        for(int i=0;i<side*side;i++) {
            auto start=w.total();
            int x=c.x+i%side,y=c.y+i/side;
            if(j==1){
                // Opening ID: actual first point, never the temporal or spatial estimate.
                Stack hits;
                for(auto &face:faces) {
                    w.edges++;
                    double u=x+four[0].x,v=y+four[0].y;
                    if(!face.box.overlaps(u,v,0)) continue;
                    w.tests++;
                    Track track(face,u,v);
                    if(track.inside(0)) {
                        auto [num,den]=track.depth(0);
                        hits.push_back({den/num,face.p[0].id,{}});
                    }
                }
                out[i].id=resolve(hits,w).first;
            }
            auto gather=[&](const vector<V>& ps,bool pilot) {
                Film avg;
                double spread=0;
                Film base;
                for(size_t k=0;k<ps.size();k++) {
                    double u=x+ps[k].x,v=y+ps[k].y;
                    auto val=events(faces,u,v,cm.view(u,v),w,order);
                    avg.add(val,1./ps.size());
                    if(pilot){
                        if(!k) base=val;
                        V err=val.signal-base.signal;
                        spread=max({spread,abs(err.x),abs(err.y),abs(err.z),abs(val.weight-base.weight)});
                        w.tests++;
                    }
                }
                return pair{avg,spread};
            };
            if(refineCell){
                out[i].film.add(refineCell(spatial,a,hi-lo,x,y),hi-lo);
                w.charge(i,start);
                continue;
            }
            if(levels>=0){
                auto value=spatial.cell((x-c.x)*Spatial::pitch,(y-c.y)*Spatial::pitch,
                                         Spatial::pitch,levels);
                out[i].film.add(value,hi-lo);
                w.charge(i,start);
                continue;
            }
            auto [avg,spread]=gather(points,grid<0);
            if(grid<0 && spread>.01){
                w.refined++;
                avg=gather(refine,false).first;
            }
            out[i].film.add(avg,hi-lo);
            w.charge(i,start);
        }
    }
    return out;
}
