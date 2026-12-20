#pragma once
// f31-32 certified rim domain. After sphere_base.inc, transfer::Pixel
// and Moment{a,x,y} with *raw* first moments in the pixel's local square.
namespace transfer {
struct Sample {
    V fixed{},candidate{};
    bool fallback=false;
    double four=0;
    V fixedWave{},fixedBall{},fixedBackground{},wave{},ball{},background{};
    vector<int> suffix;
};

namespace lighting {
using ballLight::require;
struct Work {
    long rays=0,tests=0,hits=0,removedBall=0,waves=0,balls=0,backs=0;
    Work& operator+=(const Work& b){
        rays+=b.rays;tests+=b.tests;hits+=b.hits;removedBall+=b.removedBall;
        waves+=b.waves;balls+=b.balls;backs+=b.backs;
        return *this;
    }
    void print(const char* name)const{
        cout<<"lightWork "<<name<<" rays="<<rays<<" tests="<<tests
            <<" sortedDistinct="<<hits<<" removedBall="<<removedBall
            <<" shades="<<waves+balls+backs<<" wave="<<waves<<" ball="<<balls
            <<" background="<<backs<<'\n';
    }
};
enum class Use { Fixed, Wave, Sphere, Background };
enum class Cover { Dry, Wet, Split };
enum Failure { Ok, InvalidMoment, MissingWet, WrongPrefix, MissedSphere, MissingEnd, Count };
struct Cohort {
    long poses=0,faces=0;
    Work lanes,attempt,retry;
    array<long,Count> status{};
    Cohort& operator+=(const Cohort& b){
        poses+=b.poses;faces+=b.faces;
        lanes+=b.lanes;attempt+=b.attempt;retry+=b.retry;
        for(int i=0;i<Count;++i)status[i]+=b.status[i];
        return *this;
    }
    void print(const char* name)const{
        require(lanes.rays==4*poses && accumulate(status.begin(),status.end(),0L)==poses &&
                retry.rays==4*(poses-status[Ok]),"light population mismatch");
        cout<<"lightGroup "<<name<<" collections="<<poses<<" candidates="<<faces
            <<" ok="<<status[Ok]<<" invalidMoment="<<status[InvalidMoment]
            <<" missingWet="<<status[MissingWet]<<" wrongPrefix="<<status[WrongPrefix]
            <<" missedSphere="<<status[MissedSphere]<<" missingEnd="<<status[MissingEnd]<<'\n';
    }
};

struct Energy {
    V wave{},ball{},back{};
    V total()const{return wave+ball+back;}
};

// All four fixed lanes and each charged ray intersect the same full scene.
// A split atom factors out the wave entirely before shading its suffix;
// the outgoing transmission is already in the spatial weight in that case.
struct Rays {
    const Camera& c;
    Pixel p;
    const vector<Face>& faces;
    Cover cover;
    Sample& out;
    Failure trace(Use use,ballLight::Point offset,double weight,Energy& energy,Work& w)const{
        V ray=c.ray(p.first+offset[0],p.second+offset[1]);
        V view=normalize(ray)*(-1);
        Stack hits;
        stackAt(faces,ray,true,hits);
        ++w.rays;w.tests+=long(faces.size());w.hits+=long(hits.size());
        if(hits.empty())return MissingEnd;
        bool wet=hits.front().draw==6;
        if(use==Use::Wave && !wet)return MissingWet;
        if(use!=Use::Fixed && cover!=Cover::Split && wet!=(cover==Cover::Wet))
            return WrongPrefix;
        double t=weight;
        for(const auto& h:hits){
            const auto& face=faces[h.at];
            const auto& m=face.draw->m;
            if(h.draw==6){
                if(&h!=&hits.front())return WrongPrefix;
                if(use!=Use::Fixed && use!=Use::Wave && cover==Cover::Split)continue;
            }else if(use==Use::Sphere && h.draw!=5)return MissedSphere;
            if(h.draw==5 && use==Use::Background){++w.removedBall;continue;}
            V value=shade(m,h.normal,view).total()*(t*m.opacity);
            if(h.draw==6){
                energy.wave=energy.wave+value;++w.waves;
                if(use==Use::Wave)return Ok;
            }else if(h.draw==5){
                energy.ball=energy.ball+value;++w.balls;
                if(use==Use::Fixed)out.four+=.25;
            }else{
                energy.back=energy.back+value;++w.backs;
                if(use==Use::Background)out.suffix.push_back(face.front?h.draw:-h.draw);
            }
            if(m.opacity==1)return Ok;
            t*=1-m.opacity;
        }
        return MissingEnd;
    }

    Failure estimate(Moment sphere,Moment wet,Moment joint,Energy& e,Work& w)const{
        auto atom=[&](Use use,Moment v){
            if(!(v.a>=-1e-12&&v.a<=1+1e-12))return InvalidMoment;
            if(v.a<=1e-12)return Ok;
            double x=v.x/v.a,y=v.y/v.a;
            if(!(x>=0&&x<=1&&y>=0&&y<=1))return InvalidMoment;
            return trace(use,{x,y},v.a,e,w);
        };
        auto subtract=[](Moment a,double k,Moment b){
            return Moment{a.a-k*b.a,a.x-k*b.x,a.y-k*b.y};
        };
        Moment all{1,.5,.5};
        if(cover==Cover::Split){
            // I = alpha * integral_M W + integral_(T S) C + integral_(T-TS) B.
            // T=1-alpha M. M, S and MS are not independent. Wave opacity
            // is included by trace, but T has to enter both centroid weights.
            auto fail=atom(Use::Wave,wet);
            if(fail!=Ok)return fail;
            double alpha=c.poses[5].d->m.opacity;
            all=subtract(all,alpha,wet);
            sphere=subtract(sphere,alpha,joint);
        }
        // Uniform poses keep the two 81b27251a full-stack rays, including
        // their own wave where present. Only the virtual background ray
        // skips draw 5. Never substitute the floor for the ordered suffix.
        auto fail=atom(Use::Sphere,sphere);
        if(fail!=Ok)return fail;
        return atom(Use::Background,subtract(all,1,sphere));
    }
};
} // namespace lighting

struct LightBill {
    lighting::Cohort uniform,partial;
    lighting::Work inactive;
    long inactiveFaces=0;
    LightBill& operator+=(const LightBill& b){
        uniform+=b.uniform;partial+=b.partial;inactive+=b.inactive;inactiveFaces+=b.inactiveFaces;
        return *this;
    }
    void print()const{
        uniform.print("uniform");partial.print("partial");
        cout<<"lightExtra collections="<<inactive.rays/4<<" candidates="<<inactiveFaces<<'\n';
        inactive.print("fixedOnly");
        lighting::Work fixed=uniform.lanes,common=uniform.attempt,split=partial.attempt;
        fixed+=partial.lanes;common+=uniform.retry;split+=partial.retry;
        uniform.retry.print("uniformRetries");partial.retry.print("partialRetries");
        partial.lanes.print("partialFixed");split.print("partialPaid");
        fixed.print("activeFixed");
        // Mutually exclusive policy totals. Both pay for failed attempts
        // and four lanes on failure. Inactive audit rays are separate.
        auto limited=common;
        limited+=partial.lanes;limited.print("activeUniformOnly");
        common+=split;common.print("activeWithSplit");
    }
};

inline Sample shadePose(const Camera& c,Pixel p,Moment sphere,Moment wet,Moment joint,
                        bool active,LightBill& bill){
    using lighting::Cover;
    ballLight::require(c.width==320&&c.poses.size()==13&&c.poses[5].d->m.opacity==double(.45f),
                       "unexpected mixed fixture");
    vector<Face> faces;
    c.collect(p.first,p.second,faces);
    Cover cover=(!active||wet.a<=1e-10)?Cover::Dry:wet.a>=1-1e-10?Cover::Wet:Cover::Split;
    Sample out;
    lighting::Rays rays{c,p,faces,cover,out};
    lighting::Energy fixed;
    lighting::Work lanes;
    for(auto offset:ballLight::lanes)
        ballLight::require(rays.trace(lighting::Use::Fixed,offset,.25,fixed,lanes)==lighting::Ok,
                           "invalid fixed reference stack");
    out.fixedWave=fixed.wave;out.fixedBall=fixed.ball;out.fixedBackground=fixed.back;
    out.fixed=fixed.total();
    lighting::Energy e=fixed;
    if(active){
        auto& group=cover==Cover::Split?bill.partial:bill.uniform;
        ++group.poses;group.faces+=long(faces.size());group.lanes+=lanes;
        lighting::Energy proposed;
        auto fail=rays.estimate(sphere,wet,joint,proposed,group.attempt);
        ++group.status.at(fail);
        if(fail!=lighting::Ok){
            group.retry+=lanes;
            out.fallback=true;out.suffix.clear();
        }else e=proposed;
    }else{bill.inactive+=lanes;bill.inactiveFaces+=long(faces.size());}
    out.wave=e.wave;out.ball=e.ball;out.background=e.back;out.candidate=e.total();
    ballLight::require(isfinite(dot2(out.fixed))&&isfinite(dot2(out.candidate)),"nonfinite light");
    return out;
}
} // namespace transfer
