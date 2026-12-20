#pragma once
// Private exclusion gate. No hits, face normals, RGB, sample depths,
// reference masks or scene cut coordinates. Motion rates in radians/exposure.
namespace sweep {
using Plane=Frustum::Plane;
struct Bill {
    long queries=0,groundCorners=0,draws=0,nodes=0,planes=0,pruned=0,culledFaces=0,
         ambiguous=0,skipped=0,failedDomain=0,rootClear=0;
    void print()const{
        cout<<" queries="<<queries<<" floorCorners="<<groundCorners<<" draws="<<draws
            <<" boxes="<<nodes<<" planePairs="<<planes<<" boxReject="<<pruned
            <<" facesPruned="<<culledFaces<<" firstAmbiguousLeaf="<<ambiguous
            <<" facesUnvisitedAfterRefusal="<<skipped<<" badDomain="<<failedDomain
            <<" clearAtRoots="<<rootClear<<'\n';
    }
};

double support(const Box& b,Plane p){
    V n=p.n;
    return dot(n,{n.x>0?b.hi.x:b.lo.x,n.y>0?b.hi.y:b.lo.y,n.z>0?b.hi.z:b.lo.z})+p.h;
}
bool apart(const Box& b,Plane a,Plane z,double excess){
    return max(support(b,a),support(b,z)) < -excess;
}
struct Envelope {
    const Pose *a,*z;
    double excess;
};
double norm(V v){return sqrt(dot2(v));}
bool bound(const Draw& d,double& excess){
    const auto& box=d.boxes.front();
    V corner{max(abs(box.lo.x),abs(box.hi.x)),max(abs(box.lo.y),abs(box.hi.y)),
             max(abs(box.lo.z),abs(box.hi.z))};
    const double radius=norm(corner);
    constexpr double turn=2*kPi/120,omega=.25*turn;
    double position=radius,velocity=0,acceleration=0;
    auto spin=[&](double rate){
        velocity=rate*radius;
        acceleration=rate*velocity;
    };
    switch(d.kind){
        case Motion::Static:break;
        case Motion::Sphere:
            position+=2.6+1.2;
            velocity=2.6*.5*turn+.3*turn;
            acceleration=2.6*sq(.5*turn)+.3*sq(turn);
            break;
        case Motion::Torus:position+=1.3;spin(1.5*turn);break;
        case Motion::Saddle:spin(.1*turn);break;
        case Motion::Band:position+=norm(d.anchor);spin(.3*turn);break;
        default:return false;
    }
    // All four frustum normals have norm < 2. n dot eye is constant
    // under the rigid camera orbit. Bound the departure of n dot X
    // from its chord by max second derivative / 8, uniformly per draw.
    excess=.25*(sq(omega)*position+2*omega*velocity+acceleration)+1e-8;
    // Domain of this camera model: all competitor boxes are in front
    // of near, so containment of smaller screen rectangles is monotone.
    return isfinite(excess)&&position<7.9;
}

struct Gate {
    const Camera &a,&z;
    vector<Envelope> inputs;
    long total=0;
    bool known=false;
    Gate(const Camera& start,const Camera& finish):a(start),z(finish){
        if(a.poses.size()!=z.poses.size()||a.poses.size()<3)return;
        if(a.width!=z.width||a.height!=z.height||a.focal!=z.focal||
           -dot(a.eye,a.forward)<8.01||a.width>2*a.focal||a.height>2*a.focal)return;
        inputs.reserve(a.poses.size()-2);
        for(size_t i=0;i<a.poses.size();++i){
            auto left=&a.poses[i],right=&z.poses[i];
            if(!left->d||left->d!=right->d||left->d->id!=int(i+1))return;
            const auto& d=*left->d;
            if(d.id==1||d.id==3)continue;  // the two inputs of the isolated estimator
            double delta=0;
            if(d.boxes.empty()||!bound(d,delta))return;
            inputs.push_back({left,right,delta});
            total+=long(d.faces.size());
        }
        known=true;
    }
    auto bytes()const{return inputs.capacity()*sizeof(Envelope);}
    bool clear(int x0,int y0,int x1,int y1,Bill& work)const{
        ++work.queries;
        if(!known||x0<0||y0<0||x1>a.width||y1>a.height||x0>=x1||y0>=y1){
            ++work.failedDomain;return false;
        }
        // The fallback plane is the inscribed disk of the finite floor.
        // Ray z and the radius of its intersection are invariant in time.
        for(int x:{x0,x1})for(int y:{y0,y1}){
            ++work.groundCorners;
            V v=a.ray(x,y);
            if(!(v.z<-.1&&dot2(a.eye+v*(-a.eye.z/v.z))<sq(5.99))){
                ++work.failedDomain;return false;
            }
        }
        auto walls=[&](const Camera& c){
            return array<V,4>{
                c.up+c.forward*((y1-.5*c.height)/c.focal),
                c.up*(-1)+c.forward*((.5*c.height-y0)/c.focal),
                c.right+c.forward*((.5*c.width-x0)/c.focal),
                c.right*(-1)+c.forward*((x1-.5*c.width)/c.focal)};
        };
        const auto start=walls(a),end=walls(z);
        const long before=work.culledFaces,boxes=work.nodes;
        for(auto input:inputs){
            ++work.draws;
            array<Plane,4> lo,hi;
            for(int k=0;k<4;++k){
                lo[k]={input.a->local(start[k]),dot(start[k],input.a->origin)};
                hi[k]={input.z->local(end[k]),dot(end[k],input.z->origin)};
            }
            auto disjoint=[&](auto&& self,int at)->bool{
                const Box& b=input.a->d->boxes[at];
                ++work.nodes;
                for(int k=0;k<4;++k){
                    ++work.planes;
                    if(apart(b,lo[k],hi[k],input.excess)){
                        ++work.pruned;
                        work.culledFaces+=b.end-b.begin;
                        return true;
                    }
                }
                if(!b.right){
                    ++work.ambiguous;
                    return false;
                }
                return self(self,at+1)&&self(self,b.right);
            };
            if(!disjoint(disjoint,0)){
                work.skipped+=total-(work.culledFaces-before);
                return false;
            }
        }
        if(work.culledFaces-before!=total)throw runtime_error("incomplete competitor proof");
        work.rootClear+=work.nodes-boxes==long(inputs.size());
        return true;
    }
};
} // namespace sweep
