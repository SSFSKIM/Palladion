#pragma once
namespace residual {
using curved::insist;
constexpr Pixel bowl{182,120},torus{198,126};
inline void pins(int f,Pixel p,const transfer::Record& r){
    if(!((p==bowl&&f==31)||(p==torus&&f==32)))return;
    bool wet=p==bowl;
    insist(r.added()&&r.varying()&&!r.partial&&!r.fallbacks&&r.four==0,
           "lost secondary path witness");
    V error=r.code[transfer::Split]-r.code[transfer::Goal];
    insist(abs(error.x-(wet?-5.78591151417019:5.6604159092438))<1e-6&&
           abs(r.area-(wet?.000370991575394753:.00132830368231442))<1e-9,
           "old exposure estimate drifted");
    const Order other=wet?Order{7,-11,11,-7,1}:Order{7,-7,1};
    insist(abs(r.eight.masses.at(other)-(wet?.483370504492117:.314382212586909))<1e-7,
           "missing reference secondary area");
}

// R15 audit only. Overlay the two pixel bisectors on the independent
// depth partition. Each opaque-ended suffix is charged to its actual
// sub-square, with the transmittance of its actual front prefix.
using Four=array<double,4>;
struct Subcells {
    Four mass{};
    array<transfer::Histogram,4> paths;
    void record(const transfer::Ring& region,int k,double t,const Order& path){
        double a=mixed::oracle::area(region)*t;
        if(a>0){mass[k]+=a;paths[k][path]+=a;}
    }
    void add(const transfer::Ring& q,double t,const Order& path){
        using namespace mixed::oracle;
        Ring l,r;
        cut(q,{-1,0,.5},l,r);
        for(int i=0;i<2;++i){
            const auto& column=i?r:l;
            if(column.size()<3)continue;
            Ring top,bottom;
            cut(column,{0,-1,.5},top,bottom);
            record(top,i,t,path);record(bottom,i+2,t,path);
        }
    }
};
inline void controls(){
    using namespace mixed::oracle;
    Subcells q;
    q.add({{0,0},{1,0},{0,1}},.55,{1});
    for(int i=0;i<4;++i){
        const auto& p=ballLight::lanes[i];
        insist((p[0]>.5)+2*(p[1]>.5)==i,"lane order changed");
        insist(abs(q.mass[i]-.55*(i==0?.25:i==3?0.:.125))<1e-12,"transmitted area control");
    }
}
inline Subcells subcells(const Camera& c,Pixel p,mixed::oracle::Cost& cost){
    using namespace mixed::oracle;
    auto faces=project(c,p,cost);
    Subcells result;
    resolve(faces,cost,[&](const Ring& ring,const vector<int>& ids,double){
        insist(!ids.empty(),"empty projected stack");
        bool wet=faces[ids.front()].id==6;
        Order path;
        for(int i:ids){
            const auto& t=faces[i];
            if(t.id==6)continue;
            if(t.id==5)return;
            path.push_back(transfer::signedId(t));
            if(c.poses[t.id-1].d->m.opacity==1)break;
        }
        result.add(ring,wet?1-c.poses[5].d->m.opacity:1,path);
    });
    return result;
}
} // namespace residual
