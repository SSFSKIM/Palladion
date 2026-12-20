#pragma once
// Include after sphere_base.inc and mixed::Pixel. Certified f31 patch
// only. These are opaque-ended scene radiances, not film codes.
namespace mixed {
struct Samples {
    V fixed{},candidate{};
    double four=0;
};

namespace transport {
using ballLight::Point;
using ballLight::require;

struct Work {
    long rays=0,tests=0,ordered=0,skippedBall=0,shades=0;
    long sphereEnds=0,otherEnds=0,withTorus=0;
    array<long,14> draws{};
    void print(const char* label)const{
        cout<<label<<" rays="<<rays<<" directTests="<<tests<<" sortedDistinctHits="<<ordered
            <<" removedBall="<<skippedBall<<" shades="<<shades<<" sphereEnds="<<sphereEnds
            <<" otherEnds="<<otherEnds<<" throughTorus="<<withTorus;
        for(int i=1;i<=13;++i)if(draws[i])cout<<" draw"<<i<<"="<<draws[i];
        cout<<'\n';
    }
};
struct Ray {
    V wave{},through{};
    int end=0,torus=0;
    V total()const{return wave+through;}
};

inline Ray trace(const Camera& c,Pixel p,Point offset,const vector<Face>& faces,
                 bool removeBall,Work& work,bool openingPin=false){
    V dir=c.ray(p.first+offset[0],p.second+offset[1]);
    V view=normalize(dir)*(-1);
    Stack hits;
    stackAt(faces,dir,true,hits);
    ++work.rays;work.tests+=long(faces.size());work.ordered+=long(hits.size());
    require(!hits.empty()&&hits.front().draw==6,"missing certified wave prefix");
    if(openingPin){
        require(hits.size()>=2&&hits[1].draw==5&&abs(hits[0].z-5.071920698)<1e-7&&
                abs(hits[1].z-5.38161014)<1e-7,"lost f31 opening wave/sphere order");
    }
    Ray value;
    double transmission=1;
    int layers=0;
    for(const auto& h:hits){
        if(removeBall&&h.draw==5){++work.skippedBall;continue;}
        const auto& mat=faces[h.at].draw->m;
        if(h.draw==6)require(layers==0&&mat.opacity==double(.45f),"multiple or changed sheet");
        if(h.draw==5)require(layers==1&&mat.opacity==1,"foreign layer before sphere");
        V light=shade(mat,h.normal,view).total()*(transmission*mat.opacity);
        if(!layers)value.wave=light;
        else value.through=value.through+light;
        ++layers;++work.shades;++work.draws.at(h.draw);
        value.torus+=h.draw==7;
        transmission*=1-mat.opacity;
        if(mat.opacity==1){value.end=h.draw;break;}
    }
    require(value.end!=0&&transmission==0&&isfinite(dot2(value.total())),"missing opaque end");
    if(value.end==5)++work.sphereEnds;
    else{
        ++work.otherEnds;
        // At this one square the ray at Z=.55 is inside the moving
        // torus; no assumption of exactly two hits or constant shading.
        if(p==Pixel{190,122})require(value.torus>=2,"lost exposed torus crossing");
    }
    work.withTorus+=value.torus!=0;
    return value;
}
} // namespace transport

struct Bill {
    long collections=0,candidates=0,fallbacks=0,retryTests=0,retryShades=0;
    transport::Work fixed,covered,exposed;
    void print()const{
        ballLight::require(fixed.rays==4*collections&&exposed.sphereEnds==0&&
                           covered.otherEnds<=fallbacks,"mixed light bill");
        cout<<"mixedLight sharedCollections="<<collections<<" candidates="<<candidates
            <<" fallbackPoses="<<fallbacks<<" fallbackTests="<<retryTests
            <<" fallbackShades="<<retryShades<<'\n';
        fixed.print("fixedFour");covered.print("coveredCentroid");exposed.print("complementCentroid");
    }
};

inline Samples sample(const Camera& c,Pixel p,double area,ballLight::Point centroid,Bill& bill){
    using transport::trace;
    using ballLight::require;
    require(c.width==320&&c.poses.size()==13&&area>=-1e-10&&area<=1+1e-10,"mixed domain");
    vector<Face> faces;
    c.collect(p.first,p.second,faces);
    ++bill.collections;bill.candidates+=long(faces.size());
    bool witness=p==Pixel{190,122};
    bool opening=witness&&dot2(c.eye-camera_eye(31./60))<1e-18;
    long before=bill.fixed.shades;
    Samples out;
    V fixedWave{};
    for(int k=0;k<4;++k){
        auto q=trace(c,p,ballLight::lanes[k],faces,false,bill.fixed,opening&&k==2);
        out.fixed=out.fixed+q.total()*.25;
        fixedWave=fixedWave+q.wave*.25;
        if(q.end==5)out.four+=.25;
    }
    // An uncertain or missed covered hit keeps the original four rays.
    auto fallback=[&](){
        ++bill.fallbacks;bill.retryTests+=4*long(faces.size());
        bill.retryShades+=bill.fixed.shades-before;
        out.candidate=out.fixed;
        return out;
    };
    auto inside=[](ballLight::Point q){
        return q[0]>=0&&q[0]<=1&&q[1]>=0&&q[1]<=1;
    };
    double a=clamp(area,0.,1.);
    if(a==1)centroid={.5,.5};
    transport::Ray s,b;
    if(a>0){
        if(!inside(centroid))return fallback();
        s=trace(c,p,centroid,faces,false,bill.covered);
        if(s.end!=5)return fallback();
    }
    if(a<1){
        // The complement centroid can lie on the sphere. Remove only
        // that draw, then resolve the complete remaining ordered stack.
        ballLight::Point q{.5,.5};
        if(a>0)for(int i=0;i<2;++i)q[i]=(.5-a*centroid[i])/(1-a);
        if(!inside(q))return fallback();
        b=trace(c,p,q,faces,true,bill.exposed);
    }
    out.candidate=s.total()*a+b.total()*(1-a);
    if(witness){
        cout<<"mixedLightPin 190,122 opening="<<opening<<" area="<<a<<" four="<<out.four
            <<" complementTorus="<<b.torus;
        ballLight::rgb("fixedWave",fixedWave);
        ballLight::rgb("coveredWave",s.wave);ballLight::rgb("transmittedSphere",s.through);
        ballLight::rgb("exposedWave",b.wave);ballLight::rgb("transmittedStack",b.through);
        cout<<'\n';
    }
    return out;
}
} // namespace mixed
