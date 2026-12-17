#pragma once

struct Count {
    I visits=0,ranges=0,hidden=0,checks=0,direct=0;
    void add(const Count& b) {
        visits+=b.visits;ranges+=b.ranges;hidden+=b.hidden;
        checks+=b.checks;direct+=b.direct;
    }
};
struct Span {int draw,begin,end;};
struct Mask {
    vector<Span> ranges;
    Count cost;
    void query(const Camera& cam,Solid ball,double halfSeconds) {
        const auto& blocker=cam.poses.at(ball.id-1);
        V centre=blocker.origin+blocker.rot.map(ball.c);
        double ballSpeed=MotionLimit(blocker.d->kind).velocity(length(ball.c));
        double eyeSpeed=7.5*orbit;
        double drift=halfSeconds*(ballSpeed+eyeSpeed);
        double front=dot(cam.forward,centre);
        double pad=drift+length(centre)*orbit*halfSeconds+ball.r;
        if(front-pad<=.1 || front+pad>=100) throw runtime_error("blocker may clip");
        for(auto& p:cam.poses) {
            auto& d=*p.d;
            if(d.m.opacity==1) continue;
            MotionLimit limit(d.kind);
            auto visit=[&](auto&& self,int i)->void {
                auto& b=d.boxes[i];
                ++cost.visits;
                V local=(b.lo+b.hi)*.5,q=p.origin+p.rot.map(local);
                double radius=length(b.hi-b.lo)*.5;
                // A ray segment to any point of the node passes within
                // u*radius of u*q. Bound motion of that point relative
                // to the opaque centre, not motion of two screen boxes.
                double u=clamp(dot(centre,q)/dot2(q),0.,1.);
                double gap=length(centre-q*u);
                double speed=limit.velocity(length(local));
                if(gap+u*radius+halfSeconds*(ballSpeed+u*speed+(1-u)*eyeSpeed)<ball.r-1e-8) {
                    ranges.push_back({d.id,b.begin,b.end});
                    ++cost.ranges;
                    cost.hidden+=b.end-b.begin;
                    return;
                }
                if(gap>ball.r+radius+halfSeconds*(ballSpeed+max(eyeSpeed,speed))+1e-8) return;
                if(!b.right || b.end-b.begin<=16) return;
                self(self,i+1);
                self(self,b.right);
            };
            visit(visit,0);
        }
    }
    // Independent validation. Every triangle centroid in every
    // emitted range must be behind an interior segment crossing.
    // Also intersect an actual front face for one ray per range.
    void audit(const Camera& cam,Solid ball) {
        auto& o=cam.poses[ball.id-1];
        V c=o.origin+o.rot.map(ball.c);
        for(auto k:ranges) {
            auto& p=cam.poses[k.draw-1];
            auto& d=*p.d;
            for(int j=k.begin;j<k.end;j++) {
                auto f=d.faces[j];
                V v=(d.verts[f[0]].p+d.verts[f[1]].p+d.verts[f[2]].p)/3.;
                V q=p.origin+p.rot.map(v);
                double a=dot2(q),b=dot(q,c),h=dot2(c)-sq(ball.r);
                double det=b*b-a*h;
                if(det<=0 || b<=0 || b-sqrt(det)>=a) throw runtime_error("lost ball");
                ++cost.checks;
                if(j!=k.begin) continue;
                bool hit=false;
                for(auto t:o.d->faces) {
                    ++cost.direct;
                    Face face(o,t);
                    if(!face.front) continue;
                    V n;
                    auto z=face.direct(q,n);
                    if(z>0 && z<1) {hit=true;break;}
                }
                if(!hit) throw runtime_error("no blocking face");
            }
        }
    }
};
void suite(const World& w) {
    Cold cold;
    Solid ball{};
    I nodes=0,reads=0,targets=0;
    for(auto& d:w.draws) {
        if(d.m.opacity==1) {
            auto q=discover(d,cold);
            cout<<"opaque="<<d.id<<" r="<<q.r<<endl;
            if(q.r>ball.r) ball=q;
        } else {
            targets+=d.faces.size();
            nodes+=d.boxes.size();
            for(auto& b:d.boxes) reads+=3*(b.end-b.begin);
        }
    }
    if(!ball.id) throw runtime_error("no cover");
    cout<<"winner="<<ball.id<<" weld="<<cold.verts<<" planes="<<cold.planes
        <<" edges="<<cold.edges<<" payload="<<cold.peak<<" keep="<<sizeof(ball)
        <<" targets="<<targets<<" nodes="<<nodes<<" bytes="<<nodes*sizeof(Box)
        <<" setupVertexReads="<<reads<<endl;
    Count totalA,totalB;
    int zero=0;
    for(int f=0;f<96;f++) {
        Mask swept;
        swept.query(Camera(w,320,f+.25),ball,dt);
        Count fresh;
        bool audit=f==17 || f==51 || f==31 || f==83;
        for(int j=0;j<8;j++) {
            Camera cam(w,320,f+j/16.);
            Mask now;
            now.query(cam,ball,0);
            if(audit) {
                now.audit(cam,ball);
                swept.audit(cam,ball);
            }
            fresh.add(now.cost);
        }
        if(audit) swept.audit(Camera(w,320,f+.5),ball);
        auto a=swept.cost;
        zero+=!a.hidden;
        totalA.add(a);
        totalB.add(fresh);
        cout<<"f="<<f<<" swept="<<a.visits<<","<<a.ranges<<","<<a.hidden*8
            <<" fresh="<<fresh.visits<<","<<fresh.ranges<<","<<fresh.hidden<<'\n';
    }
    cout<<"zero="<<zero<<" total="<<96*8*targets
        <<" swept="<<totalA.visits<<","<<totalA.ranges<<","<<totalA.hidden*8
        <<" fresh="<<totalB.visits<<","<<totalB.ranges<<","<<totalB.hidden
        <<" centroids="<<totalA.checks+totalB.checks<<" directTests="<<totalA.direct+totalB.direct<<endl;
    if(!totalA.checks || !totalB.checks) throw runtime_error("no positive audit");
}
