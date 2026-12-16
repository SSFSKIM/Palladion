// CPU-only identity and reuse study; no inference about a hardware vertex cache.
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iostream>
#include <numeric>
#include <tuple>
#include <vector>
using namespace std;
using U=uint32_t;
using I=int64_t;
#include "geometry.inc"

using Vertex=array<float,6>;
using Out=array<float,10>; // clip4, world3, unnormalised normal3
static_assert(sizeof(Vertex)==24 && sizeof(Out)==40);
struct Draw {
    vector<Vertex> data;
    vector<U> indices;
    Motion kind;
    V3 anchor;
    Draw(const Mesh& src,Motion k=Motion::Static,V3 a={}):kind(k),anchor(a){
        if(!src.normals.empty()){
            assert(src.normals.size()==src.positions.size());
            for(size_t i=0;i<src.positions.size();i+=3)
                data.push_back({float(src.positions[i]),float(src.positions[i+1]),float(src.positions[i+2]),
                                float(src.normals[i]),float(src.normals[i+1]),float(src.normals[i+2])});
            indices=src.indices;
        } else {
            // Flat branch from mesh.cpp: compute face normals in double BEFORE
            // narrowing, then each corner is a separately indexed record.
            auto v=[&](size_t j){
                auto p=src.positions.data()+src.indices[j]*3;
                return V3{p[0],p[1],p[2]};
            };
            for(size_t i=0;i<src.indices.size();i+=3){
                auto n=cross(v(i+1)-v(i),v(i+2)-v(i));
                double d=sqrt(dot(n,n));
                n=d>0?V3{n.x/d,n.y/d,n.z/d}:V3{};
                for(int j=0;j<3;j++){
                    auto p=v(i+j);
                    indices.push_back(data.size());
                    data.push_back({float(p.x),float(p.y),float(p.z),float(n.x),float(n.y),float(n.z)});
                }
            }
        }
        for(auto i:indices) assert(i<data.size());
    }
};
vector<Draw> scene(){
    vector<Draw> out;
    auto add=[&](const Mesh& m,bool,array<float,4>,array<float,3>,float,
                 Motion k=Motion::Static,V3 anchor={}){
        out.emplace_back(m,k,anchor);
    };
    #include "draws.inc"
    assert(out.size()==13);
    return out;
}
struct Transform { M4 clip,world; };
Transform view(const Draw& d,double opening,double time){
    auto origin=camera_eye(opening);
    auto mat=translate(origin*(-1))*motion(d.kind,d.anchor,time);
    auto cam=look_at(camera_eye(time)-origin,kTarget-origin,{0,0,1});
    M4 p;
    p.at(1,1)=1/tan(.5*float(40*kPi/180));
    p.at(0,0)=p.at(1,1)*9/16;
    p.at(2,2)=.1/99.9; p.at(2,3)=10/99.9; p.at(3,2)=-1;
    return {p*cam*mat,mat};
}
Out vs(const Vertex& a,const Transform& m){
    auto mul=[&](const M4& b,int k,int i,float w){
        return float(b.at(k,0))*a[i]+float(b.at(k,1))*a[i+1]+float(b.at(k,2))*a[i+2]+float(b.at(k,3))*w;
    };
    Out o;
    for(int k=0;k<4;k++) o[k]=mul(m.clip,k,0,1);
    for(int k=0;k<3;k++){
        o[k+4]=mul(m.world,k,0,1);
        o[k+7]=mul(m.world,k,3,0); // rigid poses
    }
    return o;
}

// Opening lane-zero pick control. Clip to the near plane; all far depths fit.
// Later draw for equal depth. All faces two-sided with nonzero alpha.
struct Pick {
    float z=0;
    U draw=0;
    bool operator==(const Pick&) const=default;
};
struct Target {
    vector<Pick> image=vector<Pick>(320*180);
    I ties=0,deg=0,clip=0;
    struct Point{ I x,y; double z; };
    static I edge(Point a,Point b,I x,I y){return (b.x-a.x)*(y-a.y)-(b.y-a.y)*(x-a.x);}
    static bool inside(Point a,Point b,I x,I y){
        I e=edge(a,b,x,y);
        return e>0 || (e==0 && (a.y>b.y || (a.y==b.y && b.x>a.x)));
    }
    void raster(Point a,Point b,Point c,U id){
        I area=edge(a,b,c.x,c.y);
        if(!area){ ++deg;return; }
        if(area<0){ swap(b,c);area=-area; }
        int xl=max(I(0),(min({a.x,b.x,c.x})-96+255)/256);
        int xr=min(I(319),(max({a.x,b.x,c.x})-96)/256);
        int yl=max(I(0),(min({a.y,b.y,c.y})-32+255)/256);
        int yr=min(I(179),(max({a.y,b.y,c.y})-32)/256);
        for(int j=yl;j<=yr;j++) for(int i=xl;i<=xr;i++){
            I x=i*256+96,y=j*256+32;
            if(!inside(a,b,x,y)||!inside(b,c,x,y)||!inside(c,a,x,y)) continue;
            float z=(edge(b,c,x,y)*a.z+edge(c,a,x,y)*b.z+edge(a,b,x,y)*c.z)/area;
            auto& p=image[j*320+i];
            if(z==p.z && p.draw!=id) ++ties;
            if(z>p.z || (z==p.z && id>=p.draw)) p={z,id};
        }
    }
    void triangle(const array<Out,3>& tri,U id){
        Point polygon[4];
        int n=0;
        auto add=[&](double x,double y,double z,double w){
            polygon[n++]={llround((1+x/w)*160*256),llround((1-y/w)*90*256),z/w};
        };
        auto a=tri.back();
        for(auto b:tri){
            double u=double(a[3])-a[2],v=double(b[3])-b[2];
            if((u<0)!=(v<0)){
                auto at=[&](int k){return a[k]+(double(b[k])-a[k])*u/(u-v);};
                add(at(0),at(1),at(2),at(3)); ++clip;
            }
            if(v>=0) add(b[0],b[1],b[2],b[3]);
            a=b;
        }
        for(int j=2;j<n;j++) raster(polygon[0],polygon[j-1],polygon[j],id);
    }
};

// A fully associative LRU of vertex *outputs*, reset per draw, and
// independent triangle batches. Not asserted to exist on any backend.
I misses(const Draw& d,int capacity) {
    vector<U> cache;
    I n=0;
    for(U i:d.indices){
        auto h=find(cache.begin(),cache.end(),i);
        if(h!=cache.end()) cache.erase(h);
        else { ++n; if(int(cache.size())>=capacity) cache.pop_back(); }
        cache.insert(cache.begin(),i);
    }
    return n;
}
I batches(const Draw& d,U triangles){
    vector<U> stamp(d.data.size(),~0u);
    I n=0;
    for(U j=0;j<d.indices.size();j++){
        auto& t=stamp[d.indices[j]];
        if(t!=j/(3*triangles)){ ++n; t=j/(3*triangles); }
    }
    return n;
}
template<size_t N> I distinct(const Draw& d,bool canonical){
    vector<array<U,N>> keys;
    for(auto& v:d.data){
        array<U,N> key;
        for(size_t j=0;j<N;j++) key[j]=(canonical && v[j]==0)?0:bit_cast<U>(v[j]);
        keys.push_back(key);
    }
    sort(keys.begin(),keys.end());
    return unique(keys.begin(),keys.end())-keys.begin();
}
struct Census{
    I stored=0,corner=0,positions=0,signedPositions=0,tuples=0,ideal=0;
    I lru8=0,lru32=0,lru128=0,b16=0,b32=0,b128=0;
    void add(const Draw& d){
        stored+=d.data.size();corner+=d.indices.size();
        positions+=distinct<3>(d,true);signedPositions+=distinct<3>(d,false);
        tuples+=distinct<6>(d,false);
        ideal+=batches(d,d.indices.size()/3);
        lru8+=misses(d,8);lru32+=misses(d,32);lru128+=misses(d,128);
        b16+=batches(d,16);b32+=batches(d,32);b128+=batches(d,128);
    }
    void show(string_view label) const{
        cout<<label<<" stored "<<stored<<" position "<<positions<<" positionBits "<<signedPositions
            <<" fullBits "<<tuples<<" corners "<<corner<<" referenced "<<ideal<<" LRU8 "<<lru8
            <<" LRU32 "<<lru32<<" LRU128 "<<lru128<<" batch16 "<<b16<<" batch32 "<<b32
            <<" batch128 "<<b128<<endl;
    }
};
struct Work {
    I pulls=0,indexed=0,writes=0,reads=0,peak=0;
    void show(int n) const{
        cout<<"poses "<<n<<" pulls "<<pulls<<" indexedBatch32 "<<indexed<<" slabVS "<<writes
            <<" indexB "<<pulls*4<<" pullVertexB "<<pulls*24<<" indexedVertexB "<<indexed*24
            <<" slabVertexB "<<writes*24<<" slabWriteB "<<writes*40<<" slabReadB "<<reads*40
            <<" biggestDrawSlabB "<<peak*40<<endl;
    }
};
struct Batch {
    vector<U> stamp;
    vector<Out> data;
    explicit Batch(size_t n):stamp(n,~0u),data(n){}
    Out get(U i,U batch,const Draw& d,const Transform& m,Work& w){
        if(stamp[i]!=batch){
            data[i]=vs(d.data[i],m);
            stamp[i]=batch;
            ++w.indexed;
        }
        return data[i];
    }
};
void verify(string_view label,const vector<Draw>& draws,int steps,bool witness=false){
    Census c;
    for(auto& d:draws) c.add(d);
    c.show(label);
    Work w;
    Target pull,index,slab;
    for(int k=0;k<steps;k++) for(U j=0;j<draws.size();j++){
        const auto& d=draws[j];
        auto m=view(d,51./60.,(51.+.5*k/8)/60.);
        if(witness){
            // Two coincident opaque draws, then the same bytes under a different transform.
            m={M4::identity(),M4::identity()};
            if(j==2) m.clip.at(0,3)=m.world.at(0,3)=.5;
        }
        vector<Out> transformed;
        transformed.reserve(d.data.size());
        for(auto& v:d.data){ transformed.push_back(vs(v,m)); ++w.writes; }
        w.peak=max(w.peak,I(d.data.size()));
        Batch reuse(d.data.size());
        for(U t=0;t<d.indices.size();t+=3){
            array<Out,3> a,b,e;
            for(int r=0;r<3;r++){
                U i=d.indices[t+r];
                a[r]=vs(d.data[i],m); ++w.pulls;
                b[r]=reuse.get(i,t/96,d,m,w);
                e[r]=transformed[i]; ++w.reads;
                assert(memcmp(&a[r],&b[r],40)==0 && memcmp(&a[r],&e[r],40)==0);
            }
            if(!k){
                pull.triangle(a,j+1);
                index.triangle(b,j+1);
                slab.triangle(e,j+1);
            }
        }
    }
    assert(w.indexed==steps*c.b32 && w.reads==w.pulls && w.pulls==steps*c.corner);
    assert(pull.image==index.image && pull.image==slab.image);
    auto covered=count_if(pull.image.begin(),pull.image.end(),[](Pick p){return p.draw!=0;});
    cout<<"picks "<<pull.image.size()<<" covered "<<covered<<" ties "<<pull.ties
        <<" degenerate "<<pull.deg<<" nearCuts "<<pull.clip<<endl;
    if(witness){
        assert(pull.ties && pull.deg && covered);
        assert(pull.image[90*320+100].draw==2 && pull.image[90*320+180].draw==3);
        assert(draws[0].data[0][0]==draws[0].data[3][0] && draws[0].data[0][5]!=draws[0].data[3][5]);
    }
    w.show(steps);
}
int main(){
    auto draws=scene();
    verify("orbit",draws,8);
    for(size_t i=0;i<draws.size();i++){
        auto& d=draws[i];
        cout<<"draw "<<i+1<<" vertices "<<d.data.size()<<" positions "<<distinct<3>(d,true)
            <<" positionBits "<<distinct<3>(d,false)<<" tuples "<<distinct<6>(d,false)<<endl;
    }
    Mesh m;
    for(double sign:{1.,-1.}) for(auto v:{V3{-.6,-.4,.5},V3{0.,-.4,.5},V3{-.6,.6,.5}})
        m.vertex(v,{0,0,sign});
    m.indices={0,1,2,3,4,5,0,0,1};
    verify("hard-seam",vector<Draw>(3,Draw(m)),1,true);
    m.normals.clear();
    verify("flat",vector<Draw>(1,Draw(m)),1);
    cout<<"OK"<<endl;
}
