#pragma once
// Private CPU probe after directpath.h. NovaZeeke's Japanese Classroom
// via Benedikt Bitterli (CC BY 3.0); preserve the conversion licence at
// 01fd2283d:perf/c11/library/classroom/LICENSE.txt and AgX notice.
#include <bit>
#include <cstdint>

namespace room::parallax {
inline bool sameLight(const Light& a,const Light& b){
    auto bits=[](double x){return std::bit_cast<std::uint64_t>(x);};
    return illumination_detail::same(a.base,b.base)&&illumination_detail::same(a.edit,b.edit)&&
           bits(a.alpha)==bits(b.alpha)&&bits(a.target)==bits(b.target)&&bits(a.gain)==bits(b.gain);
}

namespace exact_detail {
// One fixed World, upload precision and analytic lighting::rig(). There
// are no position, texture, shadow, bounce or time inputs to this BRDF.
// Cache the one potentially lit orientation. The side test MUST still
// use the original (unrounded) raw normal and actual conditional ray.
struct Face {
    int id=-1,mesh=-1;
    V raw{},n{};
    double nl=0,lambdaL=0;
    bool flipped=false;
    Face()=default;
    Face(int key,const Triangle& t):id(key),mesh(t.mesh){
        raw=cross(t.b-t.a,t.c-t.a);
        check(dot2(raw)>0&&std::isfinite(dot2(raw)),"invalid exact face");
        n=normalize(lighting::f32(normalize(raw)));
        nl=dot(n,lighting::rig().sun);
        if(nl<0){
            flipped=true;
            n=n*(-1);
            nl=dot(n,lighting::rig().sun);
        }
    }
};

// Once N.L <= 0, even different oriented normals of this mesh can
// share fill. Keep the fill for lit uses too, without distributing
// energy or N.L across diffuse and specular (changes rounding).
struct Surface {
    int id=-1;
    bool target=false;
    V f0{},diff{},fill{},editFill{};
    double a2=0;
    Surface()=default;
    Surface(int key,const Mesh& mesh,int eraser):id(key),target(key==eraser){
        const illumination_detail::Material m(mesh);
        diff=m.diff;f0=m.f0;
        fill=lighting::rig().env*m.fill();
        double a=std::max(.002,m.rough*m.rough);
        a2=a*a;
        if(target){
            check(mesh.name=="FoamEraser"&&m.rough==double(.68f),"unexpected exact edit");
            editFill=lighting::rig().env*(lighting::coral*(lighting::one-f0)+f0);
        }
    }
};

// Opportunity audit only. Translated eyes can produce identical rays
// on full pixels but not necessarily on clipped ones. Index by pixel
// for locality only; face ID and all three ray bits decide equality.
// Never read this table to compute a candidate value.
struct Repeats {
    struct Entry {int id=-1;V ray{};Light value{};};
    std::array<Entry,256> slots{};
    long reads=0,hits=0,evicted=0;
    void observe(Pixel p,int id,V ray,const Light& value){
        ++reads;
        auto& row=slots[(unsigned(p.first)*91u+unsigned(p.second))%slots.size()];
        if(row.id==id&&illumination_detail::same(row.ray,ray)){
            check(sameLight(row.value,value),"same lit inputs changed response");
            ++hits;
        }else{
            evicted+=row.id>=0;
            row={id,ray,value};
        }
    }
};
} // namespace exact_detail

// Cold per rule/frame. Fixed direct-mapped tables: every collision
// reconstructs from the immutable inputs, never a borrowed response.
struct ExactLight {
    long poses=0,hardPoses=0,owners=0,sky=0,lit=0;
    long faceBuilds=0,faceEvictions=0,surfaceBuilds=0,surfaceEvictions=0;
    long sunDots=0;
    long targets=0,litTargets=0,targetBuilds=0,lambdaBuilds=0;
    std::array<exact_detail::Face,128> faces{};
    std::array<exact_detail::Surface,16> surfaces{};
    exact_detail::Repeats repeats;
    const World* source=nullptr;

    Light shade(const World& w,const Camera& c,Pixel p,const moments::Parts& whole,
                const boundary::Mass* hard){
        if(!source)source=&w;
        check(source==&w,"exact cache crossed Worlds");
        ++poses;hardPoses+=hard!=nullptr;
        Light sum;
        double total=0;
        auto add=[&](int id,double weight,motion_detail::P u){
            check(id>=-1&&weight>0&&std::isfinite(weight),"invalid exact owner");
            ++owners;
            total+=weight;
            Light item;
            if(id==-1)++sky;
            else item=owner(w.triangles,w.meshes,w.target,id,p,motion_detail::rayAt(c,p,u));
            sum.add(item,weight); // original Light::add, even for sky
        };
        if(hard){
            check(hard->z>0&&std::isfinite(hard->z),"invalid exact transmission");
            for(const auto& [id,r]:hard->weighted){
                check(r.mass>0,"empty exact owner");
                add(id,r.mass/hard->z,{r.first.x/r.mass,r.first.y/r.mass});
            }
        }else for(const auto& r:whole)add(r.face,r.mass,r.center);
        check(std::abs(total-1)<1e-9,"exact owner imbalance");
        return sum;
    }

    void print(const char* arm,int frame)const{
        long hits=owners-sky;
        check(poses>=hardPoses&&owners>=poses&&hits>=lit&&targets<=hits&&litTargets<=lit&&
              faceBuilds<=hits&&surfaceBuilds<=hits&&lambdaBuilds<=lit&&lambdaBuilds<=faceBuilds&&
              sunDots>=faceBuilds&&sunDots<=2*faceBuilds&&repeats.reads==lit&&
              repeats.hits+repeats.evicted<=lit,"exact light accounting");
        std::cout<<"parallaxExactLight arm="<<arm<<" frame="<<frame<<" visible="<<poses
                 <<" boundary="<<hardPoses<<" owners="<<owners<<" sky="<<sky
                 <<" orderedAdds="<<owners<<" raysAndSideTests="<<hits
                 <<" dark="<<hits-lit<<" lit="<<lit<<" targets="<<targets<<" litTargets="<<litTargets
                 <<" faceReads="<<hits<<" faceBuilds="<<faceBuilds<<" faceEvictions="<<faceEvictions
                 <<" normalNormalizations="<<2*faceBuilds<<" sunDots="<<sunDots
                 <<" surfaceReads="<<hits<<" surfaceBuilds="<<surfaceBuilds
                 <<" surfaceEvictions="<<surfaceEvictions<<" editFillBuilds="<<targetBuilds
                 <<" lambdaLBuilds="<<lambdaBuilds<<" viewNormalizations="<<lit
                 <<" ggx="<<lit<<" directRGB="<<lit+litTargets
                 <<" faceBytes="<<sizeof(faces)<<" surfaceBytes="<<sizeof(surfaces)
                 <<" candidateBytesInclCounters="<<sizeof(*this)-sizeof(repeats)<<'\n';
        std::cout<<"parallaxLitRepeatAudit arm="<<arm<<" frame="<<frame
                 <<" reads="<<repeats.reads<<" exactHits="<<repeats.hits
                 <<" writes="<<lit-repeats.hits<<" evictions="<<repeats.evicted
                 <<" slots="<<repeats.slots.size()<<" extraBytesInclCounters="<<sizeof(repeats)
                 <<" skippedGGX=0\n";
    }

private:
    friend void exactLightControls();
    Light owner(const std::vector<Triangle>& triangles,const std::vector<Mesh>& meshes,
                int target,int id,Pixel p,V ray){
        auto& face=faces[id%faces.size()];
        if(face.id!=id){
            ++faceBuilds;faceEvictions+=face.id>=0;
            face=exact_detail::Face(id,triangles.at(id));
            sunDots+=1+face.flipped;
        }
        auto& m=surfaces[face.mesh%surfaces.size()];
        if(m.id!=face.mesh){
            ++surfaceBuilds;surfaceEvictions+=m.id>=0;
            m=exact_detail::Surface(face.mesh,meshes.at(face.mesh),target);
            targetBuilds+=m.target;
        }
        targets+=m.target;
        Light out;
        out.alpha=1;out.target=m.target;
        if((dot(face.raw,ray)>0)!=face.flipped||face.nl<=0){
            out.base=m.fill;
            out.edit=m.target?m.editFill:m.fill;
            return out;
        }

        // lighting::shade in the original binary64 operation order.
        // The dielectric edit has the same F0 and roughness, hence
        // exactly the same F and specular term as the original eraser.
        ++lit;litTargets+=m.target;
        const auto& r=lighting::rig();
        const V n=face.n,v=normalize(ray)*(-1);
        const double nl=face.nl,a2=m.a2;
        if(face.lambdaL==0){
            face.lambdaL=std::sqrt(nl*nl*(1-a2)+a2);
            ++lambdaBuilds;
        }
        double nv=std::max(dot(n,v),1e-4);
        V h=normalize(v+r.sun);
        double nh=std::clamp(dot(n,h),0.,1.),vh=std::clamp(dot(v,h),0.,1.);
        double d=nh*nh*(a2-1)+1;
        double D=a2/(lighting::pi*d*d);
        double smith=.5/std::max(1e-7,nl*std::sqrt(nv*nv*(1-a2)+a2)+nv*face.lambdaL);
        V F=m.f0+(lighting::one-m.f0)*std::pow(1-vh,5);
        V spec=F*(D*smith);
        auto rgb=[&](V fill,V diff){
            return fill+((lighting::one-F)*diff/lighting::pi+spec)*r.energy*nl;
        };
        out.base=rgb(m.fill,m.diff);
        out.edit=out.base;
        if(m.target){
            out.edit=rgb(m.editFill,lighting::coral);
            double t=1-vh; // gain uses a product, not the Schlick pow above
            out.gain=nl*(1-t*t*t*t*t)/lighting::pi;
        }
        repeats.observe(p,id,ray,out);
        return out;
    }
};

inline void exactLightControls(){
    // Synthetic opposite windings, lit and dark eraser (absent on some
    // panels), face and mesh slot conflicts, and a grazing clamp.
    ExactLight probe;
    int clash=int(probe.faces.size()),other=int(probe.surfaces.size());
    std::vector<Mesh> m(other+1);
    m[0]={"metal","ChairFrameBSDF",{.7,.55,.4}};
    m[1]={"FoamEraser","matte",{.3,.2,.9}};
    m[other]={"other","matte",{.2,.4,.1}};
    std::vector<Triangle> t(clash+1);
    t[0]={{},{1,0,0},{0,1,0},0};
    t[1]={{},{0,1,0},{1,0,0},1};
    t[clash]=t[0];t[clash].mesh=other;
    auto sample=[&](int id,V ray){
        Light x=probe.owner(t,m,1,id,{0,0},ray);
        V n{0,0,ray.z>0?-1.:1.},v=normalize(ray)*(-1);
        Light ref;
        ref.alpha=1;
        ref.base=lighting::shade(lighting::f32(m[t[id].mesh].color),n,v,id==0);
        ref.edit=ref.base;
        if(id==1){
            ref.target=1;
            ref.edit=lighting::shade(lighting::coral,n,v,false);
            ref.gain=lighting::gain(n,v);
        }
        check(sameLight(x,ref),"exact light synthetic response");
        return x;
    };
    V a{.1,.2,-1},b{-.1,.1,-1};
    Light metal=sample(0,a);
    sample(0,a);
    sample(0,{std::nextafter(a.x,1.),a.y,a.z});
    Light changed=sample(0,b),dark=sample(0,-a),again=sample(0,-b);
    sample(0,{1,0,-1e-8});
    Light edit=sample(1,a),back=sample(1,-a);
    sample(clash,a);
    Light reload=sample(0,a);
    check(sameLight(reload,metal)&&!sameLight(changed,metal)&&sameLight(dark,again)&&
          !sameLight(dark,metal)&&edit.gain>0&&back.gain==0&&peak(back.base-back.edit)>0&&
          probe.faceEvictions==2&&probe.surfaceEvictions==2&&probe.repeats.hits==1&&
          probe.lit==8&&probe.lambdaBuilds==4&&probe.litTargets==1&&probe.targets==2,
          "exact light cache control");
    Light zero;
    for(double Light::*field:{&Light::alpha,&Light::target,&Light::gain}){
        Light bad;
        bad.*field=-0.;
        check(!sameLight(bad,zero),"exact light ignored scalar bits");
    }
    std::cout<<"parallaxExactControls sides=1 clamp=1 eraser=1 collision=1 rayUlp=1 signedZero=1\n";
}
} // namespace room::parallax
