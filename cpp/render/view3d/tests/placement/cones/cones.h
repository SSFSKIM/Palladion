#pragma once
#include "../../shutter/gloss/world.h"
#include <bit>
using I=std::int64_t;
struct Work {
    I visits=0,leaves=0,faces=0,kept=0,clips=0,writes=0,values=0;
};
struct Plan {
    int width,height;
    vector<unsigned> map;
    struct Key {int draw,face;};
    vector<Key> keys;
    Work work;
    Plan(int w):width(w),height(w*9/16),map(width*height) {}
    void report(string label) const {
        I selected=0,layers=0;
        for(auto m:map) {selected+=m!=0;layers+=popcount(m);}
        cout<<label<<" width="<<width<<" visits="<<work.visits<<" leaves="<<work.leaves
            <<" faceTests="<<work.faces<<" kept="<<work.kept<<" projects="<<work.clips
            <<" writes="<<work.writes<<" pixels="<<selected<<" drawPixels="<<layers<<endl;
    }
};
// Distribution factor at least four percent of its on-axis value.
bool core(V normal,V eye,double rough) {
    double a2=sq(max(.002,sq(rough)));
    double nh=clamp(dot(normal,normalize(eye+sun)),0.,1.);
    return (1-a2)*(1-nh*nh)<=4*a2;
}
double length(V p){return sqrt(dot2(p));}
struct Bounds {
    V lo{1e9,1e9,1e9},hi{-1e9,-1e9,-1e9};
    void add(V p) {
        lo={min(lo.x,p.x),min(lo.y,p.y),min(lo.z,p.z)};
        hi={max(hi.x,p.x),max(hi.y,p.y),max(hi.z,p.z)};
    }
    V centre() const {return (lo+hi)*.5;}
    double radius() const {return length(hi-lo)*.5;}
};

// Half-width of the .5-frame shutter in seconds. Velocities and
// accelerations bound the authored rigid motions, including midpoints.
constexpr double dt=.25/60, orbit=.5*kPi;
struct MotionLimit {
    double spin=0, speed=0, acceleration=0;
    explicit MotionLimit(Motion m) {
        switch(m) {
        case Motion::Static: break;
        case Motion::Sphere:
            speed=hypot(2.6*kPi,.3*2*kPi);
            acceleration=hypot(2.6*kPi*kPi,.3*4*kPi*kPi); break;
        case Motion::Torus: spin=3*kPi;break;
        case Motion::Saddle: spin=.2*kPi;break;
        case Motion::Band: spin=.6*kPi;break;
        default: throw runtime_error("uncertified motion");
        }
    }
    double velocity(double radius) const {return spin*radius+speed;}
};

struct Index {
    const World& world;
    vector<vector<Bounds>> normals;
    // Heap order above a uniform cut. These are just normal bounds:
    // the geometry BVH, primitive keys and vertices remain resident.
    struct Short {
        array<int16_t,6> data;
        void set(Bounds b) {
            auto down=[](double x){return int16_t(floor(x*32766));};
            auto up=[](double x){return int16_t(ceil(x*32766));};
            assert(max(peak(b.lo),peak(b.hi))<=1.000001);
            data={down(b.lo.x),down(b.lo.y),down(b.lo.z),up(b.hi.x),up(b.hi.y),up(b.hi.z)};
        }
        Bounds get() const {
            auto p=[&](int j){return V{double(data[j]),double(data[j+1]),double(data[j+2])}/32766;};
            return {p(0),p(3)};
        }
    };
    vector<vector<Short>> shortTree;
    I storage=0;
    explicit Index(const World& v,int cutoff=6):world(v) {
        I faces=0,nodes=0;
        for(auto& d:v.draws) {
            if(cutoff>6) {
                size_t leaves=1;
                while(leaves*cutoff<d.faces.size()) leaves*=2;
                auto& packed=shortTree.emplace_back(2*leaves-1);
                auto build=[&](auto&& self,int i,size_t slot)->Bounds {
                    Bounds n;
                    auto& b=d.boxes[i];
                    if(slot<leaves-1) {
                        assert(b.right);
                        auto l=self(self,i+1,slot*2+1),r=self(self,b.right,slot*2+2);
                        n.add(l.lo); n.add(l.hi); n.add(r.lo); n.add(r.hi);
                    } else {
                        for(int j=b.begin;j<b.end;j++) {
                            ++faces;
                            for(int h:d.faces[j]) n.add(d.verts[h].n);
                        }
                    }
                    packed.at(slot).set(n);
                    return n;
                };
                build(build,0,0);
                nodes+=packed.size();
                continue;
            }
            auto& bounds=normals.emplace_back(d.boxes.size());
            for(int i=int(d.boxes.size())-1;i>=0;--i) {
                auto& b=d.boxes[i];
                if(b.right) {
                    for(int k:{i+1,b.right}) {
                        bounds[i].add(bounds[k].lo);
                        bounds[i].add(bounds[k].hi);
                    }
                } else for(int j=b.begin;j<b.end;j++) {
                    ++faces;
                    for(int h:d.faces[j]) bounds[i].add(d.verts[h].n);
                }
            }
            nodes+=bounds.size();
        }
        storage=nodes*(shortTree.empty()?sizeof(Bounds):sizeof(Short));
        cout<<"setup faces="<<faces<<" nodes="<<nodes<<" normalBoxBytes="<<storage<<endl;
    }

    Plan collect(int width,int frame,double rough,bool retain=false) const {
        Plan p(width);
        Camera mid(world,width,frame+.25),start(world,width,frame),end(world,width,frame+.5);
        for(auto& pose:mid.poses) {
            auto& d=*pose.d;
            MotionLimit m(d.kind);
            double r=rough?rough:d.m.rough;
            double a=max(.002,r*r);
            double cone=asin(min(1.,2*a/sqrt(max(1e-20,1-a*a))));
            auto possible=[&](Bounds xyz,Bounds n) {
                V q=xyz.centre(), pos=pose.rot.map(q)+pose.origin;
                double radius=xyz.radius(), maxR=length(q)+radius;
                // AABB ball contains every barycentric position and
                // unnormalized interpolated normal, before any division.
                double reach=radius+dt*(7.5*orbit+m.velocity(maxR));
                double dist=length(pos), nr=n.radius(), nd=length(n.centre());
                if(reach>=dist || nr>=nd) return true;
                V h=sun-pos/dist;
                double chord=2*sin(.5*asin(reach/dist));
                if(chord>=length(h)) return true;
                double angle=cone+dt*m.spin+asin(nr/nd)+asin(chord/length(h))+1e-9;
                if(angle>=kPi*.5) return true;
                double cosine=dot(pose.rot.map(n.centre()),h)/(nd*length(h));
                // Translucent geometry is two-sided.
                return (d.m.opacity==1?cosine:abs(cosine))>=cos(angle);
            };

            auto emit=[&](const array<int,3>& ids) {
                ++p.work.kept;
                double l=width,h=mid.height,b=0,t=0;
                for(int id:ids) {
                    V q=d.verts[id].p;
                    // A world vector in the rotating camera basis has
                    // curvature bounded by |X''|+2w|X'|+w²|X-target|.
                    double R=length(q),speed=m.velocity(R);
                    double offset=length(pose.rot.map(q)+pose.origin+mid.eye-kTarget)+dt*speed;
                    double accel=m.acceleration+R*m.spin*m.spin+2*orbit*speed+orbit*orbit*offset;
                    double pad=.5*accel*dt*dt+1e-10;
                    for(auto cam:{&start,&end}) {
                        auto& e=cam->poses[d.id-1];
                        V v=e.rot.map(q)+e.origin;
                        ++p.work.clips;
                        double z=dot(cam->forward,v);
                        if(z<=pad) {l=h=0;b=width;t=mid.height;continue;}
                        double x=dot(v,cam->right)/z,y=-dot(v,cam->up)/z;
                        double dx=pad*(1+abs(x))/(z-pad),dy=pad*(1+abs(y))/(z-pad);
                        l=min(l,width*.5+cam->focal*(x-dx));
                        b=max(b,width*.5+cam->focal*(x+dx));
                        h=min(h,mid.height*.5+cam->focal*(y-dy));
                        t=max(t,mid.height*.5+cam->focal*(y+dy));
                    }
                }
                int il=int(floor(clamp(l,0.,double(width)))),ib=min(width,1+int(floor(b)));
                int ih=int(floor(clamp(h,0.,double(mid.height)))),it=min(mid.height,1+int(floor(t)));
                for(int y=ih;y<it;y++) for(int x=il;x<ib;x++) {
                    p.map[y*width+x]|=1u<<d.id;
                    ++p.work.writes;
                }
            };
            auto visit=[&](auto&& self,int i,size_t key)->void {
                auto& b=d.boxes[i];
                ++p.work.visits;
                bool packed=!shortTree.empty();
                auto n=packed?shortTree[d.id-1].at(key).get():normals[d.id-1][i];
                if(!possible({b.lo,b.hi},n)) return;
                if(packed ? key*2+1<shortTree[d.id-1].size() : b.right!=0) {
                    self(self,i+1,key*2+1);
                    self(self,b.right,key*2+2);
                    return;
                }
                ++p.work.leaves;
                for(int j=b.begin;j<b.end;j++) {
                    Bounds xyz,n;
                    for(int id:d.faces[j]) {xyz.add(d.verts[id].p);n.add(d.verts[id].n);}
                    ++p.work.faces;
                    if(possible(xyz,n)) {
                        if(retain) p.keys.push_back({d.id,j});
                        emit(d.faces[j]);
                    }
                }
            };
            visit(visit,0,0);
        }
        return p;
    }
};
