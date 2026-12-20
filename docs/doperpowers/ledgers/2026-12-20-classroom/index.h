#pragma once
#include "room.h"

namespace room {
inline World::World(std::istream& in){
    int count=0;
    in>>count;
    check(count==79,"classroom stream header");
    size_t vertices=0;
    for(int i=0;i<count;++i){
        Mesh m;
        int n=0,faces=0;
        in>>std::quoted(m.name)>>std::quoted(m.material)>>m.color.x>>m.color.y>>m.color.z>>n>>faces;
        check(in&&n>=0&&faces>=0&&n<100000&&faces<=103832,"mesh sizes");
        if(m.name=="FoamEraser"){
            check(target==-1,"duplicate target");target=i;
        }
        meshes.push_back(m);
        std::vector<V> xyz(n);
        for(V& v:xyz){
            in>>v.x>>v.y>>v.z;
            // The dolly eye has norm <10 m. Bound camera distance
            // by 200 m without imposing an unrelated per-axis limit.
            check(in&&dot2(v)<190.*190.,"world envelope");
        }
        vertices+=xyz.size();
        for(int j=0;j<faces;++j){
            int a,b,c;
            check(bool(in>>a>>b>>c),"mesh indices");
            if(i==target)eraser.push_back(int(triangles.size()));
            triangles.push_back({xyz.at(a),xyz.at(b),xyz.at(c),i});
        }
    }
    check(vertices==91591&&triangles.size()==103832&&!eraser.empty(),"classroom pin");
    indices.resize(triangles.size());
    std::iota(indices.begin(),indices.end(),0);
    // Keep original ordinals as the stable tie-break. Only the index
    // array is rearranged. No camera or shader input into the tree.
    auto build=[&](auto&& self,int l,int r)->int{
        int at=int(tree.size());
        Node item;
        item.begin=l;item.end=r;
        for(int j=l;j<r;++j){
            const auto& t=triangles[indices[j]];
            item.box.add(t.a);item.box.add(t.b);item.box.add(t.c);
        }
        tree.push_back(item);
        if(r-l>6){
            V span=item.box.hi-item.box.lo;
            int k=span.x>span.y?(span.x>span.z?0:2):(span.y>span.z?1:2);
            int mid=(l+r)/2;
            auto key=[&](int id){
                const auto& t=triangles[id];
                return t.a[k]+t.b[k]+t.c[k];
            };
            std::nth_element(indices.begin()+l,indices.begin()+mid,indices.begin()+r,
                [&](int a,int b){return key(a)!=key(b)?key(a)<key(b):a<b;});
            self(self,l,mid);
            int right=self(self,mid,r);
            tree[at].right=right;
        }
        return at;
    };
    build(build,0,int(indices.size()));
    std::cout<<"room meshes="<<count<<" vertices="<<vertices<<" faces="<<triangles.size()
             <<" eraser="<<target<<" targetFaces="<<eraser.size()<<" nodes="<<tree.size()
             <<" retainedGeometryBytes="<<triangles.capacity()*sizeof(Triangle)+tree.capacity()*sizeof(Node)
                +(indices.capacity()+eraser.capacity())*sizeof(int)<<'\n';
}

// Closed two-sided rays. Direction has unit axial component (depth
// parameter). Equal depth chooses the earlier triangle in source order.
inline Hit nearest(const World& w,const Camera& c,V ray,RayBill& work){
    ++work.rays;
    Hit best;
    auto visit=[&](auto&& self,int at)->void{
        ++work.boxes;
        const Node& n=w.tree[at];
        double low=nearZ,high=best.face<0?farZ:best.depth;
        for(int axis=0;axis<3;++axis){
            double l=n.box.lo[axis]-c.eye[axis]-1e-9;
            double r=n.box.hi[axis]-c.eye[axis]+1e-9;
            double d=ray[axis];
            if(d==0){if(l>0||r<0)return;continue;}
            l/=d;r/=d;
            low=std::max(low,std::min(l,r));high=std::min(high,std::max(l,r));
            if(low>high)return;
        }
        if(n.right){self(self,at+1);self(self,n.right);return;}
        for(int j=n.begin;j<n.end;++j){
            ++work.tests;
            int id=w.indices[j];
            const auto& t=w.triangles[id];
            V a=t.a-c.eye,b=t.b-c.eye,d=t.c-c.eye;
            V u=cross(b,d);
            double i=dot(ray,u),k=dot(ray,cross(a,b)),h=dot(ray,cross(d,a));
            if((i<0||k<0||h<0)&&(i>0||k>0||h>0))continue;
            double sum=i+k+h;
            if(sum==0||dot2(cross(t.b-t.a,t.c-t.a))==0)continue;
            double depth=dot(a,u)/sum;
            if(depth>=nearZ&&depth<=farZ&&
               (best.face<0||depth<best.depth||(depth==best.depth&&id<best.face)))best={id,depth};
        }
    };
    visit(visit,0);
    return best;
}
} // namespace room
