#pragma once
struct Gate {
    I preparation=0,boxes=0,projects=0,overlaps=0;
    vector<Bounds> opaque;
    int floorId=0;
    static V project(const Camera& c,V p) {
        double z=dot(p,c.forward);
        if(z<=0) return {0,0,z};
        return {160+c.focal*dot(p,c.right)/z,90-c.focal*dot(p,c.up)/z,z};
    }
    explicit Gate(const Camera& c) {
        for(auto& p:c.poses) {
            auto& d=*p.d;
            if(d.m.opacity!=1) continue;
            auto b=d.boxes.front();
            if(d.kind==Motion::Static && b.lo.z==0 && b.hi.z==0 && c.eye.z>0) {
                // Frozen one-sided, upward, non-overlapping floor. A
                // segment ending above it cannot be blocked by it.
                if(floorId) throw runtime_error("multiple floors");
                floorId=d.id;
                continue;
            }
            Bounds r;
            for(double x:{b.lo.x,b.hi.x}) for(double y:{b.lo.y,b.hi.y})
                for(double z:{b.lo.z,b.hi.z}) {
                    ++preparation;
                    V q=project(c,p.origin+p.rot.map({x,y,z}));
                    if(q.z<=.1) throw runtime_error("near clip");
                    r.add(q);
                }
            opaque.push_back(r);
        }
        if(!floorId) throw runtime_error("missing floor");
    }
    static bool slab(double x,double v,double a,double b,double& lo,double& hi) {
        a-=1e-8;b+=1e-8;
        if(v==0) return x>=a && x<=b;
        double l=(a-x)/v,r=(b-x)/v;
        lo=max(lo,min(l,r));
        hi=min(hi,max(l,r));
        return lo<=hi;
    }
    bool retry(const Camera& now,const Camera& start,double x,double y) {
        V ray=now.ray(x,y);
        for(auto& p:now.poses) {
            auto& d=*p.d;
            auto& b=d.boxes.front();
            ++boxes;
            V o=p.local(p.origin*(-1)),v=p.local(ray);
            double l=.1,h=100;
            if(!slab(o.x,v.x,b.lo.x,b.hi.x,l,h) ||
               !slab(o.y,v.y,b.lo.y,b.hi.y,l,h) ||
               !slab(o.z,v.z,b.lo.z,b.hi.z,l,h)) continue;
            // A previously back-facing opaque surface may newly enter.
            if(d.m.opacity==1 && d.id!=floorId) return true;
            auto& q=start.poses.at(d.id-1);
            Bounds range;
            for(double z:{l,h}) {
                ++projects;
                V pt=q.origin+q.rot.map(o+v*z);
                if(d.id!=floorId && pt.z+start.eye.z<=1e-7) return true;
                V a=project(start,pt);
                if(a.x<=1e-6 || a.x>=320-1e-6 || a.y<=1e-6 || a.y>=180-1e-6
                   || a.z<=.100001 || a.z>=99.999999) return true;
                range.add(a);
            }
            // With positive w, projected coordinates on a line segment
            // reach their extrema at the ends. Require source availability
            // for every point, even if the target has no hit there.
            for(auto& r:opaque) {
                ++overlaps;
                if(range.hi.z>=r.lo.z-1e-6 && range.lo.x<=r.hi.x+1e-6
                   && range.hi.x>=r.lo.x-1e-6 && range.lo.y<=r.hi.y+1e-6
                   && range.hi.y>=r.lo.y-1e-6) return true;
            }
        }
        return false;
    }
};
void repair() {
    World w;
    for(int f:{17,51,31,83}) {
        Camera start(w,320,f);
        Gate g(start);
        Traffic ref;
        I flagged=0,need=0,lost=0,replay=0,missed=0;
        for(int j=1;j<8;j++) {
            Camera now(w,320,f+j/16.);
            for(int y=5;y<180;y+=10) for(int x=5;x<320;x+=10) {
                // No destination intersections or reference output
                // are consulted by the selector.
                bool redo=g.retry(now,start,x+.375,y+.125);
                I count=ref.candidates,fail=ref.extra+ref.back+ref.off;
                I wrong=ref.layers[0].misses;
                ref.evaluate(now,start,x+.375,y+.125,(y/10)*32+x/10);
                bool absent=ref.extra+ref.back+ref.off!=fail;
                need+=absent;
                flagged+=redo;
                replay+=redo*(ref.candidates-count);
                lost+=!redo && absent;
                missed+=!redo && ref.layers[0].misses>wrong;
            }
        }
        cout<<"f="<<f<<" rays="<<ref.rays<<" prep="<<g.preparation
            <<" boxes="<<g.boxes<<" projects="<<g.projects<<" overlaps="<<g.overlaps
            <<" flagged="<<flagged<<" need="<<need<<" lost="<<lost<<" missedBase="<<missed
            <<" replayTests="<<replay<<" fullTests="<<ref.candidates<<endl;
        if(lost || missed) throw runtime_error("unmarked source miss");
    }
}
