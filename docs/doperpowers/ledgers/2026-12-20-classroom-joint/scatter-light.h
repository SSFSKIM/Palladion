#pragma once
// After compact.h and parallax-exact-light.h. Private analytical CPU
// experiment, NovaZeeke's Japanese Classroom via Benedikt Bitterli
// (CC BY 3.0). Keep the staged conversion licence and AgX notice.
namespace room::scatter {
class Shade {
    // One immutable World, original material substitutions and rig.
    // No cache of pose, ray or final direct response. Sparse mesh IDs
    // are not a colour key: the coral edit belongs to ONE mesh.
    using Face=parallax::exact_detail::Face;
    using Surface=parallax::exact_detail::Surface;
    struct Set {
        Face way[2];
        int axis[2]{};
        int victim=0;
    };
    struct Material {
        Surface value;
        bool metallic=false,scalarF=false,gray=false;
    };
    static constexpr int sets=128;
    std::array<Set,sets> faces{};
    std::array<Material,80> materials{}; // 79 meshes in the pinned fixture
    const World* scene=nullptr;
    long probes=0,builds=0,evictions=0,sunDots=0,lambdaBuilds=0,uploads=0;
    long axisSides=0,axisLit=0,scalarF=0,gray=0;
    long sharedAdds=0,unitAdds=0;
    friend void shadeControls();

    static int index(int id){
        return (std::uint32_t(id)*2654435761u)>>25;
    }
    static bool grayBits(V v){
        return illumination_detail::same(v,{v.x,v.x,v.x});
    }
    Material& material(const std::vector<Mesh>& meshes,int target,int id){
        auto& row=materials.at(id);
        if(row.value.id<0){
            ++uploads;
            row.value=Surface(id,meshes.at(id),target);
            constexpr double a=double(.32f)*.32f;
            row.metallic=row.value.a2==a*a;
            row.scalarF=grayBits(row.value.f0);
            row.gray=row.scalarF&&grayBits(row.value.diff);
        }
        return row;
    }

    Light owner(const std::vector<Triangle>& triangles,const std::vector<Mesh>& meshes,
                int target,int id,V ray){
        auto& set=faces[index(id)];
        int slot=1-set.victim; // most recent first
        ++probes;
        if(set.way[slot].id!=id){
            slot=set.victim;
            ++probes;
            if(set.way[slot].id!=id){
                auto& row=set.way[slot];
                ++builds;evictions+=row.id>=0;
                row=Face(id,triangles.at(id));
                sunDots+=1+row.flipped;
                // Test RAW zeros, not an axis inferred from a rounded
                // shading normal. The discarded products can only add
                // signed zeros. The consumers below use >0, a positive
                // lower clamp or a square, never the sign of zero.
                set.axis[slot]=-1;
                for(int k=0;k<3;++k)if(row.raw[(k+1)%3]==0&&row.raw[(k+2)%3]==0){
                    set.axis[slot]=k;break;
                }
            }
        }
        set.victim=1-slot;
        auto& face=set.way[slot];
        const int axis=set.axis[slot];
        const auto& row=material(meshes,target,face.mesh);
        const auto& m=row.value;
        metal+=row.metallic;
        targets+=m.target;
        auto project=[axis](V n,V v){return axis<0?dot(n,v):n[axis]*v[axis];};
        axisSides+=axis>=0;
        Light x;
        x.alpha=1;x.target=m.target;
        if((project(face.raw,ray)>0)!=face.flipped||face.nl<=0){
            x.base=m.fill;
            x.edit=m.target?m.editFill:m.fill;
            return x;
        }

        ++lit;litTargets+=m.target;axisLit+=axis>=0;
        const auto& rig=lighting::rig();
        double a2=m.a2,nl=face.nl;
        if(face.lambdaL==0){
            ++lambdaBuilds;
            face.lambdaL=std::sqrt(nl*nl*(1-a2)+a2);
        }
        // Keep the original double operations, Schlick pow and energy
        // placement. Never orient by eye, by a lane or by a previous ray.
        V v=normalize(ray)*(-1),h=normalize(v+rig.sun);
        double nv=std::max(project(face.n,v),1e-4);
        double nh=std::clamp(project(face.n,h),0.,1.);
        double vh=std::clamp(dot(v,h),0.,1.);
        double d=nh*nh*(a2-1)+1;
        double D=a2/(lighting::pi*d*d);
        double smith=.5/std::max(1e-7,nl*std::sqrt(nv*nv*(1-a2)+a2)+nv*face.lambdaL);
        double power=std::pow(1-vh,5);
        if(row.scalarF){
            // Includes every dielectric. Even a neutral metal must
            // qualify by actual component bits, not a material label.
            ++scalarF;
            double F=m.f0.x+(1-m.f0.x)*power;
            double spec=F*(D*smith);
            auto term=[&](double diffuse){return (1-F)*diffuse/lighting::pi+spec;};
            auto rgb=[&](V diff){return V{term(diff.x),term(diff.y),term(diff.z)};};
            V direct;
            if(row.gray){
                ++gray;
                double value=term(m.diff.x);
                direct={value,value,value};
            }else direct=rgb(m.diff);
            x.base=m.fill+direct*rig.energy*nl;
            x.edit=x.base;
            if(m.target){
                x.edit=m.editFill+rgb(lighting::coral)*rig.energy*nl;
                double t=1-vh;
                x.gain=nl*(1-t*t*t*t*t)/lighting::pi;
            }
        }else{
            check(!m.target,"coloured eraser F0");
            V F=m.f0+(lighting::one-m.f0)*power;
            x.base=m.fill+((lighting::one-F)*m.diff/lighting::pi+F*(D*smith))*rig.energy*nl;
            x.edit=x.base;
        }
        return x;
    }

    // Until the first actual eraser hit, the two ordered RGB prefixes
    // coincide bit for bit and both edit moments are +0. Fork BEFORE
    // adding the target, then keep using the ordinary ordered additions.
    void add(Light& sum,bool& split,const Light& x,double weight){
        if(x.target&&!split){sum.edit=sum.base;split=true;}
        if(split)sum.add(x,weight);
        else{
            ++sharedAdds;
            if(weight==1){
                ++unitAdds;
                sum.base+=x.base;sum.alpha+=x.alpha;
            }else{
                sum.base+=x.base*weight;sum.alpha+=x.alpha*weight;
            }
        }
    }

public:
    long poses=0,hardPoses=0,owners=0,sky=0,lit=0,metal=0,targets=0,litTargets=0;
    Light shade(const World& w,const Camera& c,Pixel p,const moments::Parts& whole,
                const boundary::Mass* conditional){
        if(!scene)scene=&w;
        check(scene==&w,"scatter light crossed Worlds");
        ++poses;hardPoses+=conditional!=nullptr;
        Light sum;
        bool split=false;
        double total=0;
        auto submit=[&](int id,double weight,motion_detail::P center){
            check(id>=-1&&weight>0&&std::isfinite(weight),"invalid scatter owner");
            ++owners;total+=weight;
            Light x;
            if(id<0)++sky;
            else x=owner(w.triangles,w.meshes,w.target,id,motion_detail::rayAt(c,p,center));
            add(sum,split,x,weight);
        };
        if(conditional){
            double z=conditional->z;
            check(z>0&&std::isfinite(z),"invalid scatter transmission");
            for(const auto& [id,r]:conditional->weighted){
                check(r.mass>0,"empty scatter owner");
                submit(id,r.mass/z,{r.first.x/r.mass,r.first.y/r.mass});
            }
        }else for(const auto& part:whole)submit(part.face,part.mass,part.center);
        check(std::abs(total-1)<1e-9,"scatter owner imbalance");
        if(!split)sum.edit=sum.base;
        return sum;
    }
    void print(const char* label)const{
        long hits=owners-sky;
        check(poses>=hardPoses&&owners>=poses&&lit<=hits&&metal<=hits&&litTargets<=targets&&
              builds<=hits&&lambdaBuilds<=builds&&lambdaBuilds<=lit&&uploads<=long(materials.size())&&
              probes>=hits&&probes<=2*hits&&axisLit<=axisSides&&axisLit<=lit&&
              gray<=scalarF&&scalarF<=lit&&unitAdds<=sharedAdds&&sharedAdds<=owners,
              "scatter shade accounting");
        std::cout<<"scatterShade stage="<<label<<" visible="<<poses<<" boundary="<<hardPoses
            <<" owners="<<owners<<" sky="<<sky<<" metal="<<metal<<" dark="<<hits-lit
            <<" targets="<<targets<<" litTargets="<<litTargets<<" sideTests="<<hits
            <<" faceProbes="<<probes<<" builds="<<builds<<" evictions="<<evictions
            <<" normalNormalizations="<<2*builds<<" sunDots="<<sunDots
            <<" materialReads="<<hits<<" uploads="<<uploads<<" lambdaL="<<lambdaBuilds
            <<" ggx="<<lit<<" directRGB="<<lit+litTargets<<" axisSide="<<axisSides
            <<" axisLit="<<axisLit<<" oneTermDots="<<axisSides+2*axisLit
            <<" scalarF="<<scalarF<<" gray="<<gray<<" fresnelChannels="<<3*lit-2*scalarF
            <<" diffuseChannels="<<3*(lit+litTargets)-2*gray
            <<" sharedAdds="<<sharedAdds<<" unitAdds="<<unitAdds<<" dualAdds="<<owners-sharedAdds
            <<" face_B="<<sizeof(faces)<<" material_B="<<sizeof(materials)
            <<" totalWithCounters_B="<<sizeof(*this)<<'\n';
    }
};

inline void shadeControls(){
    // A two-way conflict between unrelated normals/materials must
    // reconstruct the right face and Smith term on the next miss.
    Shade probe;
    std::vector<Mesh> m{{"metal","ChairFrameBSDF",{.7,.55,.4}},
                        {"FoamEraser","matte",{.3,.2,.9}},
                        {"gray","WindowFrameBSDF",{.6,.6,.6}}};
    auto clash=[](int id){do{++id;}while(Shade::index(id)!=Shade::index(0));return id;};
    int b=clash(0),c=clash(b);
    std::vector<Triangle> faces(c+1);
    faces[0]={{},{1,0,0},{0,1,0},0};
    faces[b]={{},{0,1,0},{1,0,0},1};
    faces[c]={{},{1,0,1},{0,1,0},2};
    Light stock,actual;
    bool split=false;
    auto sample=[&](int id,V ray,double weight){
        const auto& t=faces.at(id);
        V raw=cross(t.b-t.a,t.c-t.a);
        V n=normalize(lighting::f32(normalize(raw)));
        if(dot(raw,ray)>0)n=n*(-1);
        V v=normalize(ray)*(-1);
        Light ref;ref.alpha=1;
        ref.base=lighting::shade(lighting::f32(m[t.mesh].color),n,v,t.mesh!=1);
        ref.edit=ref.base;
        if(t.mesh==1){
            ref.edit=lighting::shade(lighting::coral,n,v,false);
            ref.target=1;ref.gain=lighting::gain(n,v);
        }
        auto x=probe.owner(faces,m,1,id,ray);
        check(parallax::sameLight(ref,x),"scatter material drift");
        stock.add(ref,weight);
        probe.add(actual,split,x,weight);
    };
    sample(0,{.1,.2,-1},.125);
    sample(0,{1,0,-1e-8},.125);
    sample(b,{0,0,-1},.125);
    sample(c,{.1,-.2,-1},.125);
    sample(b,{0,0,1},.25);
    sample(0,{.1,.2,-1},.25);
    check(split&&parallax::sameLight(actual,stock)&&probe.evictions==2&&probe.uploads==3&&
          probe.targets==2&&probe.litTargets==1&&probe.gray==1&&probe.scalarF==2&&
          probe.axisSides==5&&probe.sharedAdds==2,"scatter shade controls");
    std::cout<<"scatterShadeControls collision=1 axis=1 colored=1 gray=1 coral=1 ordered=1\n";
}
} // namespace room::scatter
