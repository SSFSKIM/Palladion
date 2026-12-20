#pragma once
// After c3b875fc5 motion.h. Japanese Classroom by NovaZeeke,
// Mitsuba version by Benedikt Bitterli, CC BY 3.0. Retain the full
// modification notice at 01fd2283d:perf/c11/library/classroom/LICENSE.txt.
#include <cstdint>

namespace room {
struct ResponseBill {
    long pixels=0,sky=0,hits=0,lit=0,updates=0,changed=0;
    long basisMismatch=0,exactMismatch=0,packedMismatch=0,lost=0,extra=0;
    double area=0,basisScene=0,basisFilm=0,exactFilm=0;
    double packedScene=0,packedFilm=0,packedSSE=0;
    void print(const char* name)const{
        std::cout<<"response "<<name<<" pixels="<<pixels<<" rays="<<32*pixels
                 <<" primaryShades="<<32*pixels-sky<<" targetHits="<<hits
                 <<" directHits="<<lit<<" reshadeControl="<<hits
                 <<" basisControl="<<2*hits<<" mass="<<area<<" updates="<<updates
                 <<" changed8="<<changed<<" rawBytes="<<2*sizeof(double)*updates
                 <<" compactBytes="<<sizeof(std::uint16_t)*updates
                 <<" basisScene="<<basisScene<<" basisFilm="<<basisFilm
                 <<" basisMismatch8="<<basisMismatch<<" exactFilm="<<exactFilm
                 <<" exactMismatch8="<<exactMismatch<<" packedScene="<<packedScene
                 <<" packedSSE="<<packedSSE<<" packedPeak="<<packedFilm
                 <<" packedMismatch8="<<packedMismatch<<" lostEdit8="<<lost
                 <<" extraEdit8="<<extra<<'\n';
    }
};

namespace response_detail {
// No colour or material ID stored in the payload. The caller must
// retain the original linear exposure, pixel address and clock identity.
// Uniform clocks: 32 equal lanes. Opening-preserving: 4 singles
// and 28 doubles over 60. This format is NOT for clipped area or M192.
inline std::uint16_t pack(const Light& l,int denominator){
    const int numerator=int(std::lround(denominator*l.target));
    check(numerator>=0&&numerator<=denominator&&
          std::abs(double(numerator)/denominator-l.target)<1e-12,"non-grid response mass");
    double ratio=numerator?lighting::pi*l.gain/l.target:0;
    // Sun is narrowed to float after normalization.
    check(ratio>=0&&ratio<=1.000001,"invalid light response ratio");
    auto q=unsigned(std::lround(1023*std::min(1.,ratio)));
    return std::uint16_t((unsigned(numerator)<<10)|q);
}
inline V apply(std::uint16_t word,int denominator,V original,V delta){
    double mass=double(word>>10)/denominator;
    double ratio=(word&1023u)/1023.;
    const auto& r=lighting::rig();
    return original+delta*(r.env+r.energy*(ratio/lighting::pi))*(.96*mass);
}
} // namespace response_detail

struct Response {
    int lanes=0,sky=0,hits=0,lit=0,units32=0,units60=0;
    double mass=0;
    V derivative{};

    // Same visibility decisions, independent response: recover the
    // diagonal RGB derivative by subtracting two complete shades. No
    // access to Light.target, Light.gain, the old colour or the edit.
    void add(const World& world,const Camera& camera,int face,V ray,double weight){
        ++lanes;
        if(std::abs(weight-1./32)<1e-14)++units32;
        else if(std::abs(weight-1./60)<1e-14)++units60;
        else if(std::abs(weight-2./60)<1e-14)units60+=2;
        else check(false,"unexpected clock lane weight");
        if(face==-1){++sky;return;}
        const auto& t=world.triangles.at(face);
        if(t.mesh!=world.target)return;
        ++hits;mass+=weight;
        V raw=cross(t.b-t.a,t.c-t.a);
        V n=normalize(lighting::f32(normalize(raw)));
        if(dot(raw,camera.eye-t.a)<0)n=-n;
        V view=-normalize(ray);
        lit+=dot(n,lighting::rig().sun)>0;
        V black=lighting::shade({0,0,0},n,view,false);
        V white=lighting::shade({1,1,1},n,view,false);
        derivative+=(white-black)*weight;
    }

    void verify(const World& world,const Light& l,int denominator,ResponseBill& b)const{
        check(lanes==32&&((denominator==32&&units32==32&&units60==0)||
                          (denominator==60&&units60==60&&units32==0)),"wrong exposure weights");
        check(std::abs(mass-l.target)<1e-12&&((hits==0)==(l.target==0)),"response support drift");
        ++b.pixels;b.sky+=sky;b.hits+=hits;b.lit+=lit;b.area+=mass;
        if(!hits){
            check(l.gain==0&&peak(l.base-l.edit)==0,"edit outside clock support");
            return;
        }
        ++b.updates;
        V delta=lighting::coral-lighting::f32(world.meshes.at(world.target).color);
        V oracle=l.base+derivative*delta;
        V exact=relit(world,l);
        const auto& rig=lighting::rig();
        check(peak(derivative-(rig.env*l.target+rig.energy*l.gain)*.96)<1e-10&&
              peak(oracle-l.edit)<1e-10&&peak(exact-l.edit)<1e-10,"affine response discrepancy");
        b.basisScene=std::max(b.basisScene,peak(oracle-l.edit));
        auto word=response_detail::pack(l,denominator);
        V compact=response_detail::apply(word,denominator,l.base,delta);
        double bound=.96*peak(delta*rig.energy)*mass*(.5/1023+1e-6)/lighting::pi;
        check(peak(compact-exact)<=bound+1e-12,"response storage error exceeds half step");
        b.packedScene=std::max(b.packedScene,peak(compact-l.edit));

        V before=display(l.base,l.alpha),after=display(l.edit,l.alpha);
        V probe=display(oracle,l.alpha),full=display(exact,l.alpha);
        V packed=display(compact,l.alpha);
        b.basisFilm=std::max(b.basisFilm,peak(probe-after));
        b.exactFilm=std::max(b.exactFilm,peak(full-after));
        b.packedFilm=std::max(b.packedFilm,peak(packed-after));
        b.packedSSE+=dot2(packed-after);
        b.basisMismatch+=lighting::differs(probe,after);
        b.exactMismatch+=lighting::differs(full,after);
        b.packedMismatch+=lighting::differs(packed,after);
        bool changed=lighting::differs(before,after),stored=lighting::differs(before,packed);
        b.changed+=changed;b.lost+=changed&&!stored;b.extra+=!changed&&stored;
    }
};
} // namespace room
