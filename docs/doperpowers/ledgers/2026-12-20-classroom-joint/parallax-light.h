#pragma once
// Private diagnostic after directpath.h and chair-glint.h.
// NovaZeeke's Japanese Classroom via Benedikt Bitterli (CC BY 3.0).
// Keep 01fd2283d:perf/c11/library/classroom/LICENSE.txt and AgX notice.
namespace room::parallax {
namespace frozen_detail {
// The CURRENT conditional centroid denotes X = eye + ray / inv on
// this owner's plane. It need not be the nearest hit at that ray:
// clipping can leave disconnected fragments. Never retrace from
// either eye. A camera argument alone cannot change radiance().
inline double reciprocal(const Triangle& t,V eye,V ray,V raw){
    double d=dot(t.a-eye,raw);
    check(d!=0&&dot2(raw)>0,"invalid frozen-view plane");
    V inv=joint::sparse_detail::depthVector(t,eye,raw,d);
    double z=dot(ray,inv);
    check(z>0&&std::isfinite(z),"nonpositive frozen-view depth");
    return z;
}
inline V reference(V ray,V eyeShift,double inv){
    V toward=eyeShift*inv-ray;
    check(dot2(toward)>0&&std::isfinite(dot2(toward)),"undefined frozen view");
    return normalize(toward);
}
inline Light evaluate(const World& w,const Triangle& t,V n,V view,bool metal){
    Light result;
    result.alpha=1;
    result.base=lighting::shade(lighting::f32(w.meshes.at(t.mesh).color),n,view,metal);
    result.edit=result.base;
    if(t.mesh==w.target){
        result.target=1;
        result.gain=lighting::gain(n,view);
        result.edit=lighting::shade(lighting::coral,n,view,false);
    }
    check(std::isfinite(dot2(result.base)+dot2(result.edit)),"nonfinite frozen response");
    return result;
}
} // namespace frozen_detail

struct Frozen {
    Light live{}; // current-view reconstruction for the driver's bit audit
    long poses=0,hardPoses=0,owners=0,sky=0,rail=0,lit=0,metal=0,identicalEye=0;
    long flipped=0,currentClamp=0,frozenClamp=0,outsideSlab=0;
    double minDepth=farZ,maxDepth=0,maxViewChord=0,maxPlaneError=0,maxWorldGap=0;
    double railWeight=0,maxOwner=0,maxRail=0,maxOther=0,maxPose=0,sse=0;
    Pixel worst{};
    V peakEye{},referenceEye{};

    Light shade(const World& w,const Camera& current,const Camera& frozen,Pixel p,
                const moments::Parts& whole,const boundary::Mass* hard){
        namespace fd=frozen_detail;
        if(!poses)referenceEye=frozen.eye;
        check(illumination_detail::same(referenceEye,frozen.eye),"frozen eye drift");
        ++poses;hardPoses+=hard!=nullptr;
        live={};
        Light held{};
        V shift=frozen.eye-current.eye;
        bool sameEye=peak(shift)==0;
        identicalEye+=sameEye;
        double total=0;
        auto add=[&](int id,double mass,motion_detail::P u){
            check(mass>0&&std::isfinite(mass)&&id>=-1,"invalid frozen support");
            ++owners;total+=mass;
            if(id<0){++sky;return;} // unchanged sky, zero scene contribution
            auto& t=w.triangles.at(id);
            V raw=cross(t.b-t.a,t.c-t.a);
            V ray=motion_detail::rayAt(current,p,u);
            double inv=fd::reciprocal(t,current.eye,ray,raw),depth=1/inv;
            minDepth=std::min(minDepth,depth);
            maxDepth=std::max(maxDepth,depth);
            outsideSlab+=depth<nearZ-1e-8||depth>farZ+1e-8;
            V v=normalize(ray)*(-1);
            V fixed=sameEye?v:fd::reference(ray,shift,inv);
            // Independent world-point reconstruction checks shift sign,
            // depth scaling and the use of the actual moving-eye ray.
            V worldPoint=current.eye+ray*depth;
            double planeError=std::abs(dot(worldPoint-t.a,normalize(raw)));
            double gap=peak(normalize(frozen.eye-worldPoint)-fixed);
            check(planeError<1e-8&&gap<1e-10,"frozen centroid projection drift");
            maxPlaneError=std::max(maxPlaneError,planeError);
            maxWorldGap=std::max(maxWorldGap,gap);
            maxViewChord=std::max(maxViewChord,std::sqrt(dot2(fixed-v)));

            // Preserve the live face side even if the hypothetical eye
            // is behind the plane. A flip is diagnostic, not new visibility.
            V n=normalize(lighting::f32(normalize(raw)));
            if(dot(raw,ray)>0)n=n*(-1);
            flipped+=dot(n,fixed)<0;
            currentClamp+=dot(n,v)<1e-4;
            frozenClamp+=dot(n,fixed)<1e-4;
            bool sun=dot(n,lighting::rig().sun)>0;
            bool metallic=illumination_detail::Material(w.meshes.at(t.mesh)).rough==double(.32f);
            lit+=sun;metal+=metallic;
            Light a=fd::evaluate(w,t,n,v,metallic),b=fd::evaluate(w,t,n,fixed,metallic);
            if(sameEye||!sun)
                check(illumination_detail::same(a.base,b.base)&&illumination_detail::same(a.edit,b.edit),
                      "view-independent lighting changed");
            live.add(a,mass);held.add(b,mass);
            double delta=peak(b.base-a.base);
            maxOwner=std::max(maxOwner,delta);
            if(glint::rail(id)){
                ++rail;railWeight+=mass;
                maxRail=std::max(maxRail,mass*delta);
            }else maxOther=std::max(maxOther,mass*delta);
        };
        if(hard){
            check(hard->z>0&&std::isfinite(hard->z),"invalid frozen transmission");
            for(const auto& [id,r]:hard->weighted){
                check(r.mass>0,"invalid frozen owner");
                add(id,r.mass/hard->z,{r.first.x/r.mass,r.first.y/r.mass});
            }
        }else for(const auto& r:whole)add(r.face,r.mass,r.center);
        check(std::abs(total-1)<1e-9&&live.alpha==held.alpha&&live.target==held.target,
              "frozen weight changed");
        V delta=held.base-live.base;
        sse+=dot2(delta);
        if(peak(delta)>maxPose){maxPose=peak(delta);worst=p;peakEye=current.eye;}
        return held;
    }

    void print(const char* arm,int frame)const{
        check(owners>=poses&&lit<=owners-sky&&metal<=owners-sky&&std::isfinite(sse),
              "frozen accounting");
        std::cout<<"parallaxLight arm="<<arm<<" frame="<<frame<<" visible="<<poses
                 <<" boundary="<<hardPoses<<" owners="<<owners<<" sky="<<sky
                 <<" currentAuditShades="<<owners-sky<<" frozenShades="<<owners-sky
                 <<" lit="<<lit<<" metal="<<metal<<" railOwners="<<rail<<" railWeight="<<railWeight
                 <<" reference="<<referenceEye.x<<","<<referenceEye.y<<","<<referenceEye.z
                 <<" sameEyePoses="<<identicalEye<<" flipped="<<flipped
                 <<" currentClamp="<<currentClamp<<" frozenClamp="<<frozenClamp
                 <<" outsideSlab="<<outsideSlab<<" depthRange="<<minDepth<<","<<maxDepth
                 <<" planeError="<<maxPlaneError<<" directionGap="<<maxWorldGap
                 <<" maxViewChord="<<maxViewChord<<" peakOwner="<<maxOwner
                 <<" weightedRailPeak="<<maxRail<<" weightedOtherPeak="<<maxOther
                 <<" visibleSceneRms="<<(poses?std::sqrt(sse/(3*poses)):0)
                 <<" scenePeak="<<maxPose<<" xy="<<worst.first<<","<<worst.second
                 <<" eye="<<peakEye.x<<","<<peakEye.y<<","<<peakEye.z<<'\n';
    }
};

inline void lightControls(){
    namespace fd=frozen_detail;
    V ray{0,1,0},eye{},shift{.25,0,0};
    Triangle tri{{-1,2,-1},{0,2,1},{1,2,-1},0};
    V raw=cross(tri.b-tri.a,tri.c-tri.a);
    double inv=fd::reciprocal(tri,eye,ray,raw);
    V moved=fd::reference(ray,shift,inv),here=fd::reference(ray,{},inv);
    check(inv==.5&&peak(moved-normalize(V{.25,-2,0}))<1e-15&&
          peak(here-V{0,-1,0})==0&&moved.x>fd::reference(ray,shift,.25).x,
          "frozen view lost sign or distance");
    V n=normalize(here+lighting::rig().sun),colour{.7,.55,.4};
    auto gap=[&](V normal){
        return peak(lighting::shade(colour,normal,moved,true)-
                    lighting::shade(colour,normal,here,true));
    };
    check(gap(n)>.01&&gap(-n)==0,"frozen GGX response missing");
    std::cout<<"parallaxLightControls plane=1 depthSensitive=1 dark=1 metalGap="<<gap(n)<<'\n';
}
} // namespace room::parallax
