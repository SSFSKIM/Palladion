#pragma once
namespace transfer {
using Energy=mixed::oracle::Energy; // wave, transmitted ball, transmitted suffix
using Order=vector<int>;
using Histogram=map<Order,double>;
struct Reference {
    Energy high{},low{};
    Mask mask{};
    Histogram suffix;
};

// For this projection the determinant of the barycentric coordinate
// gradients has the sign of the oriented face determinant. Record
// both sides of a sheet, not just its draw ID or primitive number.
inline int signedId(const mixed::oracle::Triangle& t){
    const auto& a=t.weights[0];const auto& b=t.weights[1];
    return a.a*b.b-a.b*b.a<0?t.id:-t.id;
}

inline Reference reference(const Camera& camera,Pixel pixel,mixed::oracle::Cost& work,
                           const Sample* check,double& lanes){
    auto faces=mixed::oracle::project(camera,pixel,work);
    if(check){
        mixed::Samples base;
        base.fixed=check->fixed;base.four=check->four;
        mixed::oracle::registration(camera,pixel,faces,base,lanes);
    }
    Reference out;
    mixed::oracle::resolve(faces,work,[&](const Ring& ring,const vector<int>& ids,double mass){
        insist(!ids.empty(),"empty reference stack");
        bool wave=faces[ids.front()].id==6;
        size_t start=wave?1:0,stop=start;
        int end=0;
        Order key;
        for(;stop<ids.size();){
            const auto& t=faces[ids[stop++]];
            insist(t.id!=6,"unexpected non-prefix wave");
            key.push_back(signedId(t));
            if(camera.poses[t.id-1].d->m.opacity==1){end=t.id;break;}
        }
        insist(end!=0&&(end!=5||stop==start+1),"unverified foreground or background");
        bool ball=end==5;
        if(!ball)out.suffix[key]+=mass;
        auto region=transfer::integral(ring);
        if(ball)out.mask.sphere=out.mask.sphere+region;
        if(wave)out.mask.wet=out.mask.wet+region;
        if(ball&&wave)out.mask.joint=out.mask.joint+region;

        // The same two spatial rules as 0ee3dc48f. Evaluate each
        // surviving ordered layer in reverse, not from centroid hits.
        auto sampleAt=[&](P p,double w,Energy& e,long& bill){
            V view=normalize(camera.ray(pixel.first+p.x,pixel.second+p.y))*(-1);
            V light{};
            for(size_t k=stop;k>start;--k){
                const auto& t=faces[ids[k-1]];
                const auto& m=camera.poses[t.id-1].d->m;
                light=shade(m,t.normal(p),view).total()*m.opacity+light*(1-m.opacity);
                ++bill;
            }
            if(wave){
                const auto& m=camera.poses[5].d->m;
                e.wave=e.wave+shade(m,faces[ids.front()].normal(p),view).total()*(w*m.opacity);
                w*=1-m.opacity;
                ++bill;
            }
            auto& term=ball?e.ball:e.suffix;
            term=term+light*w;
        };
        auto rule=[&](P a,P b,P d,double w,Energy& e,long& bill){
            P g=(a+b+d)*(1./3);
            for(P p:{a,b,d})sampleAt((p+g)*.5,w/3,e,bill);
        };
        for(size_t k=2;k<ring.size();++k){
            P a=ring[0],b=ring[k-1],d=ring[k];
            double m=.5*det(b-a,d-a);
            if(m<=0){insist(m> -1e-12,"invalid fan");continue;}
            ++work.fan;
            rule(a,b,d,m,out.low,work.low);
            P h=(a+b)*.5,i=(a+d)*.5,j=(b+d)*.5;
            rule(a,h,i,m/4,out.high,work.high);
            rule(h,b,j,m/4,out.high,work.high);
            rule(i,j,d,m/4,out.high,work.high);
            rule(h,j,i,m/4,out.high,work.high);
        }
    });
    insist(isfinite(dot2(out.high.total()))&&isfinite(dot2(out.low.total())),"invalid ordered light");
    return out;
}
} // namespace transfer
