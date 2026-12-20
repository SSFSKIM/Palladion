// Evaluation-only interior check. Work in each rigid mesh's local frame.
// A candidate may enter or leave a triangle through a shared edge, but
// not through a mesh boundary, fold, seam or overlapping depth interval.
#pragma once
namespace swept {
struct Cost {
    long rays=0,boxes=0,tri=0,edges=0,candidates=0,links=0;
    long fail[6]{};
    void print() const {
        cout<<"guard rays "<<rays<<" boxes "<<boxes<<" tri "<<tri<<" edges "<<edges
            <<" candidate "<<candidates<<" contactEdges "<<links<<" reasons(pass,face,seam,depth,count,empty)";
        for(long n:fail) cout<<" "<<n;
        cout<<"\n";
    }
};
using Edge=array<int,3>; // draw, directed endpoints
struct Span {double lo,hi; int key;};
struct Sheet {
    vector<Span> spans;
    vector<Edge> edges;
    // The unit ray O+sD, 0<=s<=20, dilated by radius e.
    static bool nearBox(const Box& b,V o,V d,double e) {
        double lo=0,hi=20;
        auto axis=[&](double a,double z,double p,double v) {
            if(abs(v)<1e-14)return a-e<=p&&p<=z+e;
            double l=(a-e-p)/v,h=(z+e-p)/v;
            if(l>h)swap(l,h);
            lo=max(lo,l);hi=min(hi,h);return lo<=hi;
        };
        return axis(b.lo.x,b.hi.x,o.x,d.x)&&axis(b.lo.y,b.hi.y,o.y,d.y)
            && axis(b.lo.z,b.hi.z,o.z,d.z);
    }
    // Maximum angular speeds per shutter. Moving sphere is a translation.
    static double omega(Motion m) {
        if(m==Motion::Torus)return .079;
        if(m==Motion::Band)return .016;
        if(m==Motion::Saddle)return .0053;
        return 0;
    }
    bool mesh(const Pose& p,V ray,double dt,Cost& work) {
        const Draw& draw=*p.d;
        V o=p.local(p.origin*(-1)),d=normalize(p.local(ray));
        double rate=omega(draw.kind);
        double travel=(.099+(draw.kind==Motion::Sphere?.073:0))*dt;
        double doMax=travel+rate*dt*sqrt(dot2(o))+1e-9;
        double ddMax=(.0131+rate)*dt+1e-9;
        double radius=doMax+20*ddMax;
        auto visit=[&](auto&& self,int i)->bool {
            auto& box=draw.boxes[i]; ++work.boxes;
            if(!nearBox(box,o,d,radius))return true;
            if(box.right)return self(self,i+1)&&self(self,box.right);
            for(int n=box.begin;n<box.end;n++) {
                ++work.tri;
                auto id=draw.faces[n];
                V a=draw.verts[id[0]].p-o,b=draw.verts[id[1]].p-o,c=draw.verts[id[2]].p-o;
                V norm=cross(b-a,c-a);
                double nd=dot(norm,d),pad=ddMax*sqrt(dot2(norm))+1e-16;
                if(nd>pad&&draw.m.opacity==1)continue; // always culled
                double z0=dot(a,d),z1=dot(b,d),z2=dot(c,d);
                double lo=min({z0,z1,z2})-radius,hi=max({z0,z1,z2})+radius;
                if(hi<.1||lo>20)continue;
                // A hit anywhere in time requires the projected triangle
                // to reach the disk of radius R around the midpoint ray.
                V w[3]={a,b,c};
                bool pos=true,neg=true,contact[3]{};
                double r=radius;
                for(int k=0;k<3;k++) {
                    ++work.edges;
                    V x=w[k],v=w[(k+1)%3]-x;
                    double h=dot(cross(x,v),d);
                    pos&=h>=-1e-14;neg&=h<=1e-14;
                    V px=x-d*dot(x,d),pv=v-d*dot(v,d);
                    double t=dot2(pv)>0?clamp(-dot(px,pv)/dot2(pv),0.,1.):0.;
                    contact[k]=dot2(px+pv*t)<=sq(r+1e-9);
                }
                if(!pos&&!neg&&!contact[0]&&!contact[1]&&!contact[2])continue;
                ++work.candidates;
                if(abs(nd)<=pad)return false;
                spans.push_back({lo,hi,nd<0?draw.id:-draw.id});
                for(int k=0;k<3;k++)if(contact[k]){
                    edges.push_back({draw.id,id[k],id[(k+1)%3]});++work.links;
                }
            }
            return true;
        };
        return visit(visit,0);
    }
    // Disjoint intervals are allowed to change triangles. Every local
    // contact must pair with a reverse edge with identical vertex IDs.
    // Reject conservative near misses rather than guessing the topology.
    int check(const Camera& cam,V ray,const vector<int>& keys,const vector<double>& depth,int count,Cost& w) {
        ++w.rays;
        if(keys.empty())return 5;
        spans.clear();edges.clear();
        for(auto& p:cam.poses)if(!mesh(p,ray,.5/count,w))return 1;
        sort(edges.begin(),edges.end());
        for(size_t k=0;k<edges.size();k++) {
            auto [draw,i,j]=edges[k];
            if((k&&edges[k-1]==edges[k])||
               !binary_search(edges.begin(),edges.end(),Edge{draw,j,i}))return 2;
        }
        sort(spans.begin(),spans.end(),[](auto a,auto b){return a.lo<b.lo;});
        size_t layer=0;
        for(size_t i=0;i<spans.size();) {
            auto [lo,hi,id]=spans[i++];
            if(lo<.15||hi>=20)return 3;
            while(i<spans.size()&&spans[i].lo<=hi) {
                if(spans[i].key!=id)return 3;
                hi=max(hi,spans[i++].hi);
            }
            if(layer>=keys.size()||keys[layer]!=id||depth[layer]<lo||depth[layer]>hi)return 4;
            ++layer;
            if(layer<keys.size()&&depth[layer]<=hi)return 4;
            if(cam.poses[abs(id)-1].d->m.opacity==1)break;
        }
        return layer==keys.size()?0:4;
    }
};
} // namespace swept
