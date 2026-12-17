#pragma once
struct Stats {
    I tested=0,central=0,safe=0,stressed=0,exposed=0,broad=0;
    I searched=0,direct=0;
};
V centre(const Camera& cam,Solid b) {return vertex(cam.poses[b.id-1],b.c);}
// Bound the blocker-relative position on the segment to all points
// of a triangle for the entire analytic half shutter. Use one fraction
// along the ray for the face. The midpoint picks it; endpoints and
// accelerations, not the midpoint observation, supply the proof.
Proof prove(int id,array<V,3> pts,const array<Camera,3>& cams,Solid b) {
    const auto& p=cams[1].poses[id-1];
    V x=vertex(p,(pts[0]+pts[1]+pts[2])/3);
    double q=clamp(dot(centre(cams[1],b),x)/dot2(x),0.,1.);
    MotionLimit m(p.d->kind);
    double r=0,d=0;
    for(V a:pts) {
        r=max(r,length(a));
        for(int k:{0,2}) {
            V v=vertex(cams[k].poses[id-1],a);
            d=max(d,length(centre(cams[k],b)-v*q));
        }
    }
    double a=MotionLimit(Motion::Sphere).acceleration+q*sq(m.spin)*r+(1-q)*7.5*sq(orbit);
    return {d+sq(dt)*a/2,q};
}
bool masked(const Camera& c,V offset,V point,Stats& s) {
    for(auto p:c.poses) {
        if(p.d->m.opacity!=1) continue;
        p.origin=p.origin-offset;
        for(auto t:p.d->faces) {
            ++s.direct;
            Face f(p,t);
            if(!f.front) continue;
            V n;
            double at=f.direct(point-offset,n);
            if(at>0 && at<1 && at*dot(point-offset,c.forward)>.1) return true;
        }
    }
    return false;
}
// A search for counterexamples, not an integral. Aim the pupil point
// away from the blocker; use an interior barycentric point and a pupil
// inside the rim. First check against an enclosing sphere, then check
// both segments by direct triangle intersections against all opaques.
bool findWitness(int frame,int id,int j,array<V,3> pts,const array<Camera,3>& cams,
                 Solid b,double outer,double radius,Stats& s,bool print) {
    for(int k:{0,2,1}) {
        auto& cam=cams[k];
        auto& p=cam.poses[id-1];
        V c=centre(cam,b);
        for(int i=0;i<3;i++) {
            ++s.searched;
            V local=pts[i]*.96+(pts[(i+1)%3]+pts[(i+2)%3])*.02;
            V x=vertex(p,local);
            double z=dot(cam.forward,x);
            if(z<.11 || z>99) continue;
            V v=x*(dot(x,c)/dot2(x))-c;
            v=v-cam.forward*dot(v,cam.forward);
            if(dot2(v)<1e-14) continue;
            V o=normalize(v)*(.95*radius);
            V ray=x-o;
            double u=clamp(dot(c-o,ray)/dot2(ray),0.,1.);
            double gap=length(c-o-ray*u);
            if(gap<outer+1e-6) continue;
            double focus=length(kTarget-cam.eye);
            V screen=ray/z+o/focus;
            double sx=160+dot(cam.right,screen)*cam.focal;
            double sy=90-dot(cam.up,screen)*cam.focal;
            if(sx<0 || sx>=320 || sy<0 || sy>=180) continue;
            Pose lens=p;
            lens.origin=lens.origin-o;
            Face f(lens,p.d->faces[j]);
            V n;
            if(abs(f.direct(ray,n)-1)>1e-6) continue;
            if(masked(cam,o,x,s)) continue;
            if(!masked(cam,{},x,s)) throw runtime_error("pinhole certificate failed");
            if(print) cout<<"witness frame="<<frame<<" quarter="<<k<<" R="<<radius
                <<" draw="<<id<<" face="<<j<<" nearVertex="<<i
                <<" pupil="<<dot(o,cam.right)/radius<<","<<dot(o,cam.up)/radius
                <<" pixel="<<sx<<","<<sy<<" clearance="<<gap-outer<<endl;
            return true;
        }
    }
    return false;
}
void suite() {
    World w;
    Cold cold;
    Solid b{};
    for(auto& d:w.draws) {
        auto a=discover(d,cold);
        if(a.r>b.r) b=a;
    }
    if(!b.id || w.draws[b.id-1].kind!=Motion::Sphere)
        throw runtime_error("need the certified translating sphere");
    double outer=0;
    for(auto v:w.draws[b.id-1].verts) outer=max(outer,length(v.p-b.c));
    cout<<"inner="<<b.r<<" outer="<<outer<<endl;
    I total=0;
    for(int frame:{17,51,31,83}) {
        array<Camera,3> cams{Camera(w,320,frame),Camera(w,320,frame+.25),Camera(w,320,frame+.5)};
        auto& mid=cams[1];
        V c=centre(mid,b);
        double pad=outer+dt*(MotionLimit(Motion::Sphere).speed+7.5*orbit+length(c)*orbit);
        if(dot(mid.forward,c)-pad<.1 || dot(mid.forward,c)+pad>100)
            throw runtime_error("blocker clipping");
        Stats s;
        for(auto& d:w.draws) if(d.m.opacity<1) {
            for(int i=0;i<int(d.faces.size());i++) {
                auto f=d.faces[i];
                array<V,3> pts{d.verts[f[0]].p,d.verts[f[1]].p,d.verts[f[2]].p};
                auto a=prove(d.id,pts,cams,b);
                ++s.tested;
                if(!a.drop(b.r,0)) continue;
                ++s.central;
                for(double radius:{.025,.1}) {
                    I& safe=radius==.025?s.safe:s.stressed;
                    I& found=radius==.025?s.exposed:s.broad;
                    bool ok=a.drop(b.r,radius);
                    safe+=ok;
                    if(findWitness(frame,d.id,i,pts,cams,b,outer,radius,s,!found)) {
                        if(ok) throw runtime_error("unsafe aperture certificate");
                        ++found;
                    }
                }
            }
        }
        total+=s.broad;
        cout<<"frame="<<frame<<" f="<<mid.focal<<" focus="<<length(kTarget-mid.eye)
            <<" tested="<<s.tested<<" pin="<<s.central
            <<" safe025="<<s.safe<<" exposed025="<<s.exposed
            <<" safe100="<<s.stressed<<" exposed100="<<s.broad
            <<" aimed="<<s.searched<<" triangleTests="<<s.direct<<endl;
    }
    if(!total) throw runtime_error("no witnessed reveal");
}
