// Independent coherent ray baseline. Traverse the same mesh BVH once
// for the entire emitter cone of a receiver. On a leaf, project triangles
// to the light and rasterize only their x strata. No topology knowledge.
struct Bundle {
    long boxes=0,tris=0,setup=0,tests=0,active=0,peak=0;
    Hits result{};
    const Mesh& mesh;
    V p;
    const array<V,K>& q;
    Bundle(const Mesh& m,V point,const array<V,K>& samples):mesh(m),p(point),q(samples){}
    void visit(int id=0) {
        const auto& n=mesh.b[id];++boxes;
        for(int k:{0,1}){
            double x=axis(p,k),a=axis(corner,k)-x,b=a+2*sizeL;
            if(x+min(a*n.lo.z,a*n.hi.z)/H>axis(n.hi,k)||
               x+max(b*n.lo.z,b*n.hi.z)/H<axis(n.lo,k))return;
        }
        if(n.right){visit(id+1);visit(n.right);return;}
        for(int i=n.first;i<n.end;i++) {
            ++tris;
            auto t=mesh.t[i];
            V a=onLight(p,t[0]),b=onLight(p,t[1]),c=onLight(p,t[2]);
            double x0=max(corner.x,min({a.x,b.x,c.x})),x1=min(corner.x+2*sizeL,max({a.x,b.x,c.x}));
            if(x1<x0||min({a.y,b.y,c.y})>corner.y+2*sizeL||max({a.y,b.y,c.y})<corner.y)continue;
            int l=max(int((x0-corner.x)*K/(2*sizeL)),0);
            int r=min(int((x1-corner.x)*K/(2*sizeL))+1,K);
            ++setup;
            double det=cross(b-a,c-a).z;
            if(det==0)continue;
            if(det<0)swap(b,c);
            for(int h=l;h<r;h++){
                ++tests;
                V x=q[h];
                if(x.x<x0||x.x>x1)continue;
                ++active;
                if(cross(b-a,x-a).z>=0&&cross(c-b,x-b).z>=0&&cross(a-c,x-c).z>=0)++result[h];
            }
        }
    }
    void record(array<long,6>& total) const{
        total[0]+=boxes;total[1]+=tris;total[2]+=setup;total[3]+=tests;total[4]+=active;
        total[5]=max(total[5],tests);
    }
};
