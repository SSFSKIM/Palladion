// CPU-only transmission from a finite square on the eight translucent
// W-3d meshes, with the opaque plane sampled at fixed world positions.
#include <functional>
#include <memory>
#include <tuple>
#include <bit>
#include "pilot.h"
namespace model {
#include "geometry.inc"
struct Draw {Mesh mesh;float opacity; Motion kind;V3 anchor;};
vector<Draw> scene(){
    vector<Draw> out;
    auto add=[&](const Mesh& m,bool translucent,array<float,4> color,array<float,3>,float,
                 Motion k=Motion::Static,V3 anchor={}){
        if(translucent)out.push_back({m,color[3],k,anchor});
    };
    #include "draws.inc"
    assert(out.size()==8);
    return out;
}
}
namespace {
constexpr int width=48,height=32,S=width*height,K=64,poses=4;
constexpr double sizeL=.44,lx=.3371,ly=-.2219;
constexpr V corner{lx-sizeL,ly-sizeL,H};
constexpr double dx=5.6/width,dy=4.4/height;
constexpr V origin{-2.8+.371*dx,-2.2+.613*dy,0};
V ground(int j){return origin+V{dx*(j%width),dy*(j/width),0};}
V light(int j,int i,int variant,int n=K) {
    unsigned seed=2*(j*4+variant);
    return corner+V{2*sizeL*((i+rand01(mix(seed)+i))/n),
        2*sizeL*scramble(reverseBits(i,n),n,mix(seed+1)),0};
}
using Hits=array<int,K>;
struct Work {
    long faces=0,groups=0,ambiguous=0,clipped=0,polygonVertices=0,candidates=0;
    long projected=0,segments=0,bottom=0,range=0,samples=0,tests=0,inside=0;
    long sorted=0,topology=0,profile=0,nonempty=0,peak=0;
    long anchorBox=0,anchorTri=0,pointBox=0,pointTri=0;
    void show(string label)const {
        cout<<label<<" "<<faces<<" "<<groups<<" "<<ambiguous<<" "<<clipped<<" "<<polygonVertices
            <<" "<<candidates<<" "<<projected<<" "<<segments<<" "<<bottom<<" "<<range<<" "
            <<samples<<" "<<tests<<" "<<inside<<" "<<sorted<<" "<<topology<<" "<<profile
            <<" "<<nonempty<<" "<<peak<<" "<<anchorBox<<" "<<anchorTri<<" "<<pointBox<<" "<<pointTri<<"\n";
    }
};
struct Indexed {
    struct Link {uint32_t a,b;int face;};
    vector<Link> edges;
    Indexed(const model::Mesh& m,Work& w){
        for(int i=0;i<int(m.indices.size());i+=3)for(int j=0;j<3;j++){
            auto a=m.indices[i+j],b=m.indices[i+(j+1)%3];
            edges.push_back({min(a,b),max(a,b),a<b?i/3+1:-i/3-1});
        }
        sort(edges.begin(),edges.end(),[&](auto a,auto b){
            ++w.sorted;return tie(a.a,a.b)<tie(b.a,b.b);
        });
        w.topology+=edges.size()*sizeof(Link);
    }
};
struct Plane {
    V n;
    double w;
    int fixed;
    double eval(V p)const{return dot(n,p)-w;}
    int sign(V p)const{double x=eval(p);return (x>0)-(x<0);}
};
struct Scene {
    vector<V> v;
    vector<Plane> signs;
    Mesh bvh;
    Scene(const model::Draw& draw,double time,Work& w){
        auto m=model::motion(draw.kind,draw.anchor,time);
        auto& pos=draw.mesh.positions;
        auto& id=draw.mesh.indices;
        for(size_t i=0;i<pos.size();i+=3){
            auto at=[&](int j){return float(m.at(j,0))*float(pos[i])+float(m.at(j,1))*float(pos[i+1])+
                                     float(m.at(j,2))*float(pos[i+2])+float(m.at(j,3));};
            v.push_back({at(0),at(1),at(2)});
            assert(v.back().z>0&&v.back().z<H);
        }
        for(size_t i=0;i<id.size();i+=3) {
            ++w.faces;
            V a=v[id[i]],b=v[id[i+1]],c=v[id[i+2]],n=cross(b-a,c-a);
            bvh.t.push_back({a,b,c});
            // Face side for any light coordinate is affine. A face whose
            // sign cannot change need not be classified at each receiver.
            double h=dot(n,a),x=dot(n,V{lx,ly,H})-h,r=(abs(n.x)+abs(n.y))*sizeL;
            signs.push_back({n,h,x>r?1:x< -r?-1:0});
        }
        bvh.finish();
    }
    // Count all intersections, including front and back of the same shell.
    int layers(V p,V l,long& boxes,long& tris,int j=0)const{
        V d=l-p;
        auto& n=bvh.b[j];
        ++boxes;
        double u=n.lo.z/H,v=n.hi.z/H;
        for(int k:{0,1}) {
            double s=axis(d,k),q=axis(p,k);
            if(s==0){if(q<axis(n.lo,k)||q>axis(n.hi,k))return 0;}
            else{
                double a=(axis(n.lo,k)-q)/s,b=(axis(n.hi,k)-q)/s;
                u=max(u,min(a,b));v=min(v,max(a,b));
                if(u>v)return 0;
            }
        }
        if(n.right){
            int count=layers(p,l,boxes,tris,j+1);
            return count+layers(p,l,boxes,tris,n.right);
        }
        int count=0;
        for(int i=n.first;i<n.end;i++){
            ++tris;
            auto [a,b,c]=bvh.t[i];
            V e=b-a,f=c-a,g=cross(d,f),q=p-a,h=cross(q,e);
            double det=dot(e,g);
            if(det==0)continue;
            double x=dot(q,g)/det,y=dot(d,h)/det;
            count+=x>=0&&y>=0&&x+y<=1;
        }
        return count;
    }
};
struct Bounds {
    double x=1e30,y=1e30,z=-1e30,t=-1e30;
    void add(V p){x=min(x,p.x);y=min(y,p.y);z=max(z,p.x);t=max(t,p.y);}
    bool empty()const{return x>z||y>t;}
};
struct Polygon {
    array<V,8> v{corner,corner+V{2*sizeL,0,0},corner+V{2*sizeL,2*sizeL,0},corner+V{0,2*sizeL,0}};
    int n=4;
    void clip(const Plane& f,int sign,Work& w) {
        if(!n)return;
        if(f.fixed){if(f.fixed!=sign)n=0;return;}
        Polygon q;q.n=0;
        w.polygonVertices+=n;
        V a=v[n-1];double s=f.eval(a)*sign;
        for(int i=0;i<n;i++) {
            V b=v[i];double u=f.eval(b)*sign;
            if((s>0)!=(u>0))q.v[q.n++]=a+(b-a)*(s/(s-u));
            if(u>0)q.v[q.n++]=b;
            a=b;s=u;
        }
        *this=q;
    }
};
// Clip one incidence to the light rectangle, keeping its jump across
// the bottom boundary separately even when the segment is vertical.
struct Profile {
    struct Mark {int id,jump;};
    vector<Mark> edges;
    int root=0;
};
V project(V p,V a){return p+(a-p)*(H/a.z);}
bool covers(V a,V b) {
    double l=0,h=1;
    for(int k:{0,1}) {
        double r=axis(a,k)-axis(corner,k),d=axis(b-a,k);
        if(d==0){if(r<0||r>2*sizeL)return false;continue;}
        double s=-r/d,t=(2*sizeL-r)/d;
        l=max(l,min(s,t));h=min(h,max(s,t));
        if(l>h)return false;
    }
    return true;
}
// Map the support of an emitter line segment back to the ground.
// For every direction component the extrema occur at endpoint/corner pairs.
void bin(const Scene& m,const Indexed& topo,array<Profile,S>& out,Work& w,bool narrow) {
    const auto& edges=topo.edges;
    for(size_t i=0;i<edges.size();) {
        auto edge=edges[i];
        size_t j=i++;
        while(i<edges.size()&&edges[i].a==edge.a&&edges[i].b==edge.b)++i;
        ++w.groups;
        int fixed=0;bool dynamic=false;
        for(size_t h=j;h<i;h++) {
            auto f=edges[h].face;
            int s=m.signs[abs(f)-1].fixed;
            if(!s)dynamic=true;
            fixed+=f>0?s:-s;
        }
        if(!fixed&&!dynamic)continue;
        Bounds lightBounds;
        if(dynamic)++w.ambiguous;
        if(narrow&&dynamic&&i-j==2) {
            // Nonzero jump needs equal *oriented* signs on both incident
            // faces; clip by those two affine constraints in the light.
            ++w.clipped;
            for(int s:{-1,1}){
                Polygon poly;
                for(size_t h=j;h<i;h++){
                    int f=edges[h].face;
                    poly.clip(m.signs[abs(f)-1],f>0?s:-s,w);
                }
                for(int h=0;h<poly.n;h++)lightBounds.add(poly.v[h]);
            }
            if(lightBounds.empty())continue;
        }else{
            lightBounds.add(corner);lightBounds.add(corner+V{2*sizeL,2*sizeL,0});
        }
        V a=m.v[edge.a],b=m.v[edge.b];
        Bounds groundBounds;
        for(auto v:{a,b})for(auto l:{V{lightBounds.x,lightBounds.y,H},V{lightBounds.z,lightBounds.t,H}})
            groundBounds.add(v+(v-l)*(v.z/(H-v.z)));
        int l=max(0,int(ceil((groundBounds.x-origin.x)/dx-1e-10)));
        int r=min(width-1,int(floor((groundBounds.z-origin.x)/dx+1e-10)));
        int t=max(0,int(ceil((groundBounds.y-origin.y)/dy-1e-10)));
        int u=min(height-1,int(floor((groundBounds.t-origin.y)/dy+1e-10)));
        for(int y=t;y<=u;y++)for(int x=l;x<=r;x++){
            ++w.candidates;
            int id=x+y*width;
            V p=ground(id);
            // The receiver is opposite the light across the edge's plane.
            int jump=fixed;
            if(dynamic){
                jump=0;
                for(size_t h=j;h<i;h++) {
                    auto f=edges[h].face;
                    jump+=(f>0?-1:1)*m.signs[abs(f)-1].sign(p);
                }
            }
            if(!jump)continue;
            ++w.projected;
            if(covers(project(p,a),project(p,b)))out[id].edges.push_back({int(j),jump});
        }
    }
    for(int i=0;i<S;i++) {
        auto& s=out[i];
        s.root=m.layers(ground(i),corner,w.anchorBox,w.anchorTri);
        long n=s.edges.size();
        w.segments+=n;w.nonempty+=n>0;w.peak=max(w.peak,n);
        w.profile+=n*sizeof(Profile::Mark)+2*sizeof(int);
    }
}
// Count changes along the path corner -> (sample.x, bottom) -> sample.
// x is stratified with one jittered point per stratum. Consecutive samples
// share all previous bottom crossings, so a crossing is one range update.
template<size_t n>
array<int,n> lookup(const Scene& m,const Indexed& topo,const Profile& profile,V p,
            const array<V,n>& q,Work& w,bool parity) {
    constexpr int N=int(n);
    array<int,n> result{},advance{};
    for(auto mark:profile.edges) {
        auto e=topo.edges[mark.id];
        V a=project(p,m.v[e.a]),b=project(p,m.v[e.b]);
        if((a.y<=corner.y)!=(b.y<=corner.y)) {
            double x=a.x+(b.x-a.x)*((corner.y-a.y)/(b.y-a.y));
            if(x>=corner.x&&x<corner.x+2*sizeL) {
                ++w.bottom;
                int j=clamp(int((x-corner.x)*N/(2*sizeL)),0,N-1);
                j+=q[j].x<x;
                if(j<N)advance[j]+=a.y<b.y?-mark.jump:mark.jump;
            }
        }
        if(a.x==b.x)continue;
        int jump=mark.jump;
        if(a.x>b.x){swap(a,b);jump=-jump;}
        double l=a.x,h=b.x;
        if(a.y!=b.y){
            auto at=[&](double y){return a.x+(b.x-a.x)*((y-a.y)/(b.y-a.y));};
            double v=at(corner.y),z=at(corner.y+2*sizeL);
            l=max(l,min(v,z));h=min(h,max(v,z));
        }
        l=max(l,corner.x);h=min(h,corner.x+2*sizeL);
        if(l>=h)continue;
        ++w.range;
        int first=max(0,int((l-corner.x)*N/(2*sizeL)));
        int end=min(N,1+int((h-corner.x)*N/(2*sizeL)));
        for(int j=first;j<end;j++){
            ++w.tests;
            if(q[j].x<l||q[j].x>=h)continue;
            ++w.inside;
            if((q[j].y-a.y)*(b.x-a.x)>(b.y-a.y)*(q[j].x-a.x))result[j]+=jump;
        }
    }
    int base=profile.root;
    for(int i=0;i<N;i++) {
        base+=advance[i];result[i]+=base;
        if(parity)result[i]&=1;
    }
    w.samples+=N;
    return result;
}
struct Transmission {
    array<double,K> t;
    Transmission(){t.fill(1);}
    void absorb(Hits counts,double alpha) {
        for(int i=0;i<K;i++)for(int j=0;j<counts[i];j++)t[i]*=1-alpha;
    }
};
using Picture=array<Transmission,S>;
using Shots=array<array<Picture,2>,poses>;
V shade(int j,int f,int edit,const Transmission& tr) {
    auto eye=model::camera_eye((49+f)/60.);
    V p=ground(j);
    Site s{p,unit(V{eye.x,eye.y,eye.z}-p),{.18,.18,.18},.81};
    V color;
    for(int i=0;i<K;i++)color=color+s.density(light(j,i,edit)-p)*(tr.t[i]*(4*sizeL*sizeL/K));
    return color*(edit?16.:8.);
}
struct Result {
    long queries=0,nonzero=0,layered=0,changed=0;
    double weighted=0;
};
int run(bool parity){
    auto draws=model::scene();
    // Compare a fresh BVH on every request with the same silhouette reused
    // for the edited opacity and a new set of samples. Store one draw at
    // a time; shade in draw order. Only the source's static poses may hit.
    auto fresh=make_unique<Shots>(),replay=make_unique<Shots>();
    Result r;
    cout<<"kind faces groups ambiguous clipped polygonVertices candidates projected segments bottom range samples tests inside sorted topologyB profileB nonempty peak anchorBox anchorTri pointBox pointTri\n";
    for(size_t d=0;d<draws.size();d++) {
        const auto& draw=draws[d];
        Work w,wide;
        Indexed topo(draw.mesh,w);
        int count=draw.kind==model::Motion::Static?1:poses;
        for(int k=0;k<count;k++) {
            Scene scene(draw,(49+k)/60.,w);
            array<Profile,S> active;
            bin(scene,topo,active,w,true);
            // AABB-only support control, same scene and site grid.
            array<Profile,S> other;
            bin(scene,topo,other,wide,false);
            for(int j=0;j<S;j++) {
                const auto& prof=active[j];
                auto& control=other[j];
                assert(control.root==prof.root&&prof.edges.size()==control.edges.size());
                for(size_t n=0;n<prof.edges.size();n++) {
                    assert(prof.edges[n].id==control.edges[n].id&&prof.edges[n].jump==control.edges[n].jump);
                }
                V p=ground(j);
                for(int edit:{0,1}) {
                    array<V,K> q;Hits actual;
                    for(int i=0;i<K;i++){
                        q[i]=light(j,i,edit);
                        actual[i]=scene.layers(p,q[i],w.pointBox,w.pointTri);
                        r.queries++;r.nonzero+=actual[i]>0;r.layered+=actual[i]>1;
                    }
                    auto got=lookup(scene,topo,prof,p,q,w,parity);
                    if(actual!=got) {
                        int i=0;while(i<K&&got[i]==actual[i])++i;
                        cerr<<"FAIL draw "<<d<<" pose "<<k<<" site "<<j<<" sample "<<i<<" truth "
                            <<actual[i]<<" got "<<got[i]<<" root "<<prof.root<<" lines "<<prof.edges.size()<<"\n";
                        return 1;
                    }
                    double alpha=edit?(.14+draw.opacity*.5):draw.opacity;
                    for(int f=k;f<(count==1?poses:k+1);f++) {
                        (*fresh)[f][edit][j].absorb(actual,alpha);
                        (*replay)[f][edit][j].absorb(got,alpha);
                    }
                }
            }
        }
        w.show("sheet"+to_string(d+6));wide.show("wide"+to_string(d+6));cout<<flush;
    }
    long packed=0,nonblack=0;
    for(int f=0;f<poses;f++)for(int j=0;j<S;j++){
        V orig;
        for(int edit:{0,1}){
            V a=shade(j,f,edit,(*fresh)[f][edit][j]),b=shade(j,f,edit,(*replay)[f][edit][j]);
            assert((bit_cast<array<uint64_t,3>>(a)==bit_cast<array<uint64_t,3>>(b)));
            V x=Film{a,1}.code(),y=Film{b,1}.code();
            for(int i=0;i<3;i++) {
                int value=int(axis(x,i)+.5);
                assert(value==int(axis(y,i)+.5));packed++;nonblack+=value>0;
                r.weighted+=value;
                if(edit)r.changed+=value!=int(axis(orig,i)+.5);
            }
            if(!edit)orig=x;
        }
    }
    cout<<"PASS layer queries "<<r.queries<<" nonzero "<<r.nonzero<<" multihit "<<r.layered
        <<" packed channels "<<packed<<" positive "<<nonblack<<" changed "<<r.changed
        <<" meanCode "<<r.weighted/packed<<"\n";
    return 0;
}
#include "counts.h"
} // namespace
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    string mode=argv[1];
    if(mode=="quality"||mode=="nocorner")return quality(mode=="nocorner");
    if(mode!="parity"&&mode!="sheets")return 2;
    return run(mode=="parity");
}
