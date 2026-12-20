#pragma once
namespace mixed::oracle {
// Independent broad phase: project all eight corners of each object
// box and descend only those whose screen bounds touch this square.
// No candidate ray frusta, stackAt, sparse contour or centroid input.
inline vector<Triangle> project(const Camera& c,Pixel p,Cost& w){
    vector<Triangle> out;
    auto point=[&](V v){
        double z=dot(c.forward,v);
        insist(z>.1&&z<100,"reference outside depth range");
        return P{160-p.first+c.focal*dot(c.right,v)/z,
                 90-p.second-c.focal*dot(c.up,v)/z};
    };
    auto away=[](const auto& points){
        double l=1e30,r=-l,t=l,b=-l;
        for(P q:points){l=min(l,q.x);r=max(r,q.x);t=min(t,q.y);b=max(b,q.y);}
        return r< -1e-8||l>1+1e-8||b< -1e-8||t>1+1e-8;
    };
    for(const auto& pose:c.poses){
        auto visit=[&](auto&& self,int k)->void{
            ++w.boxes;
            const auto& d=*pose.d;
            const auto& box=d.boxes[k];
            array<P,8> corners;
            for(int i=0;i<8;++i){
                V v{i&1?box.hi.x:box.lo.x,i&2?box.hi.y:box.lo.y,i&4?box.hi.z:box.lo.z};
                corners[i]=point(pose.origin+pose.rot.map(v));
            }
            if(away(corners))return;
            if(box.right){self(self,k+1);self(self,box.right);return;}
            for(int i=box.begin;i<box.end;++i){
                ++w.faces;
                Face face(pose,d.faces[i]);
                if(!face.front&&d.m.opacity==1)continue;
                array<P,3> a{point(face.a),point(face.b),point(face.c)};
                if(away(a))continue;
                double m=.5*abs(det(a[1]-a[0],a[2]-a[0]));
                if(m<=tiny){++w.slivers;w.removed+=m;continue;}
                auto& t=out.emplace_back(a[0],a[1],a[2]);
                ++w.triangles;
                t.id=d.id;
                array<V,3> pos{face.a,face.b,face.c},n{face.n0,face.n1,face.n2};
                for(int v=0;v<3;++v){
                    double iz=1/dot(c.forward,pos[v]);
                    t.inverse=t.inverse+t.weights[v]*iz;
                    t.normals[v]=n[v]*(face.front?iz:-iz);
                }
            }
        };
        visit(visit,0);
    }
    return out;
}

struct Energy {
    V wave{},ball{},suffix{};
    V total()const{return wave+ball+suffix;}
    void add(Energy e,double k){
        wave=wave+e.wave*k;
        ball=ball+e.ball*k;
        suffix=suffix+e.suffix*k;
    }
};
struct Integral {
    double area=0,mx=0,my=0,torus=0;
    Energy high{},low{};
    void add(const Integral& b,double w){
        area+=b.area*w;mx+=b.mx*w;my+=b.my*w;torus+=b.torus*w;
        high.add(b.high,w);low.add(b.low,w);
    }
};

// Registration audit only. Compare the actual four lanes by a separate
// projected barycentric hit test, inverse-depth sort and reverse fold.
inline void registration(const Camera& c,Pixel pixel,const vector<Triangle>& faces,
                         const Samples& sample,double& error){
    V average{};
    double laneMass=0;
    for(auto offset:ballLight::lanes){
        P p{offset[0],offset[1]};
        vector<int> ids;
        for(int i=0;i<int(faces.size());++i){
            const auto& a=faces[i].weights;
            if(a[0].at(p)>=0&&a[1].at(p)>=0&&a[2].at(p)>=0)ids.push_back(i);
        }
        sort(ids.begin(),ids.end(),[&](int a,int b){
            double x=faces[a].inverse.at(p),y=faces[b].inverse.at(p);
            return x==y?faces[a].id<faces[b].id:x<y;
        });
        V view=normalize(c.ray(pixel.first+p.x,pixel.second+p.y))*(-1),light{};
        int end=0;
        for(int i:ids){
            const auto& t=faces[i];
            const auto& m=c.poses[t.id-1].d->m;
            if(m.opacity==1)end=t.id;
            light=shade(m,t.normal(p),view).total()*m.opacity+light*(1-m.opacity);
        }
        insist(end!=0,"no projected opaque hit");
        laneMass+=end==5?.25:0;
        average=average+light*.25;
    }
    insist(laneMass==sample.four,"different projected lane ownership");
    error=max(error,peak(average-sample.fixed));
}
using Orders=map<vector<int>,double>;
inline Integral integrate(const Camera& c,Pixel pixel,Cost& w,const Samples* sample,double& error,
                          Orders* orders,double weight){
    const auto faces=project(c,pixel,w);
    if(sample)registration(c,pixel,faces,*sample,error);
    Integral out;
    resolve(faces,w,[&](const Ring& ring,const vector<int>& ids,double mass){
        insist(!ids.empty()&&faces[ids.front()].id==6,"missing sheet before ordered stack");
        size_t layers=0;
        int opaque=0,torus=0;
        for(int i:ids){
            int id=faces[i].id;
            insist(!layers||id!=6,"second wave");
            ++layers;
            torus+=id==7;
            if(c.poses[id-1].d->m.opacity==1){opaque=id;break;}
        }
        insist(opaque!=0&&(opaque!=5||layers==2),"invalid opaque end or sphere prefix");
        if(pixel==focus&&opaque!=5)insist(torus>=2,"missing torus behind wave");
        if(orders){
            vector<int> sequence;
            for(size_t i=0;i<layers;++i)sequence.push_back(faces[ids[i]].id);
            (*orders)[sequence]+=mass*weight;
        }
        if(torus)out.torus+=mass;
        auto evaluate=[&](P p,double k,Energy& dest,long& count){
            V view=normalize(c.ray(pixel.first+p.x,pixel.second+p.y))*(-1);
            // Back to front, ending at the opaque hit. Keep separate
            // contributions for the sheet, ball and exposed remainder.
            Energy e;
            for(size_t j=layers;j>0;--j){
                const auto& t=faces[ids[j-1]];
                const auto& m=c.poses[t.id-1].d->m;
                V v=shade(m,t.normal(p),view).total()*m.opacity;
                ++count;
                if(j==1){
                    e.wave=v;
                    e.ball=e.ball*(1-m.opacity);
                    e.suffix=e.suffix*(1-m.opacity);
                }else if(t.id==5)e.ball=v;
                else e.suffix=v+e.suffix*(1-m.opacity);
            }
            dest.add(e,k);
        };
        auto rule=[&](P a,P b,P d,double m,Energy& dest,long& count){
            P g=(a+b+d)*(1./3);
            for(P p:{a,b,d})evaluate((g+p)*.5,m/3,dest,count);
        };
        for(size_t k=2;k<ring.size();++k){
            P a=ring[0],b=ring[k-1],d=ring[k];
            double m=.5*det(b-a,d-a);
            if(m<=0){insist(m> -1e-12,"nonconvex fragment");continue;}
            ++w.fan;
            if(opaque==5){
                out.area+=m;
                out.mx+=m*(a.x+b.x+d.x)/3;
                out.my+=m*(a.y+b.y+d.y)/3;
            }
            rule(a,b,d,m,out.low,w.low);
            P ab=(a+b)*.5,ad=(a+d)*.5,bd=(b+d)*.5;
            rule(a,ab,ad,m/4,out.high,w.high);
            rule(ab,b,bd,m/4,out.high,w.high);
            rule(ad,bd,d,m/4,out.high,w.high);
            rule(ab,bd,ad,m/4,out.high,w.high);
        }
    });
    insist(isfinite(dot2(out.high.total()))&&isfinite(dot2(out.low.total())),
           "nonfinite quadrature");
    return out;
}
} // namespace mixed::oracle
