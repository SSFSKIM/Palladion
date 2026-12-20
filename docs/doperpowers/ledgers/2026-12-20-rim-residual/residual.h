#pragma once
// After dfdb6b564 study.cpp through the namespace close. Only active
// R15 poses. No independence assumption between the sphere and sheet.
namespace residual {
struct Result {
    Energy value{};
    bool fallback=false;
    array<Order,4> suffix;
};

struct Bill {
    long masks=0,fanTests=0,fanClips=0,wetClips=0,stripWalls=0,vertices=0;
    long zero=0,poses=0,faces=0,emptyControls=0,fallbacks=0;
    double maxGap=0;
    transfer::lighting::Work kept,background,retry;
    Bill& operator+=(const Bill& b){
        masks+=b.masks;fanTests+=b.fanTests;fanClips+=b.fanClips;wetClips+=b.wetClips;
        stripWalls+=b.stripWalls;vertices+=b.vertices;zero+=b.zero;
        poses+=b.poses;faces+=b.faces;emptyControls+=b.emptyControls;fallbacks+=b.fallbacks;
        maxGap=max(maxGap,b.maxGap);
        kept+=b.kept;background+=b.background;retry+=b.retry;
        return *this;
    }
    void print()const{
        cout<<"quadrants masks="<<masks<<" fanTests="<<fanTests<<" fanClips="<<fanClips
            <<" wetClips="<<wetClips<<" stripWalls="<<stripWalls<<" inputVertices="<<vertices
            <<" zeroWeights="<<zero<<" maxGap="<<maxGap<<'\n';
        cout<<"residual collections="<<poses<<" candidates="<<faces
            <<" emptyControls="<<emptyControls<<" fallbackPoses="<<fallbacks<<'\n';
        kept.print("residualKept");background.print("residualBackground");
        retry.print("residualRetry");
        auto all=kept;all+=background;all+=retry;
        all.print("residualStandalone");
    }
};

namespace quadrants {
using transfer::P;
using transfer::Ring;
using curved::insist;
constexpr double alpha=double(.45f);
constexpr double tol=1e-9;

inline Ring half(const Ring& in,bool horizontal,bool high,Bill& bill){
    if(in.empty())return {};
    ++bill.stripWalls;bill.vertices+=long(in.size());
    auto d=[&](P p){return ((horizontal?p.x:p.y)-.5)*(high?1:-1);};
    Ring out;
    P a=in.back();
    double u=d(a);
    for(P b:in){
        double v=d(b);
        if((u<0&&v>0)||(u>0&&v<0))out.push_back(a+(b-a)*(u/(u-v)));
        if(v>=0)out.push_back(b);
        a=b;u=v;
    }
    return out;
}

// Areas in each fixed lane's own quarter: s=sphere, w=wet, j=both.
// Only if both surfaces cut do we intersect their trimmed pieces.
inline array<double,4> measure(Pixel pixel,const Mask& mask,P origin,const rim::PoseCuts& pose,
                               const vector<Ring>& strips,Bill& bill){
    ++bill.masks;
    array<double,4> s{},w{},j{},out{};
    array<Ring,4> square;
    array<vector<Ring>,4> pieces;
    const double a=mask.sphere.a;
    const int phase=mask.phase();
    for(int k=0;k<4;++k){
        bool right=k&1,bottom=k&2;
        double x=right?.5:0.,y=bottom?.5:0.;
        square[k]={{x,y},{x+.5,y},{x+.5,y+.5},{x,y+.5}};
        if(a==1)s[k]=.25;
        if(phase==2)w[k]=.25;
        if(phase==1)for(const auto& strip:strips){
            Ring q=half(half(strip,true,right,bill),false,bottom,bill);
            double m=transfer::integral(q).a;
            insist(m>=-tol,"reversed quadrant strip");
            if(m<=0)continue;
            w[k]+=m;
            pieces[k].push_back(std::move(q));
        }
    }
    if(a>0&&a<1){
        P offset{double(pixel.first),double(pixel.second)},o=origin-offset;
        for(const auto& edge:pose.lines){
            ++bill.fanTests;
            P l=edge.first-offset,h=edge.second-offset;
            insist(det(l-o,h-o)>0,"non-star quadrant fan");
            double x0=min({o.x,l.x,h.x}),x1=max({o.x,l.x,h.x});
            double y0=min({o.y,l.y,h.y}),y1=max({o.y,l.y,h.y});
            for(int k=0;k<4;++k){
                P lo=square[k][0],hi=square[k][2];
                if(x1<=lo.x||x0>=hi.x||y1<=lo.y||y0>=hi.y)continue;
                ++bill.fanClips;
                s[k]+=transfer::overlap(square[k],o,l,h).a;
                for(const auto& q:pieces[k]){
                    ++bill.wetClips;
                    j[k]+=transfer::overlap(q,o,l,h).a;
                }
            }
        }
    }
    for(int k=0;k<4;++k){
        if(phase==2)j[k]=s[k];
        else if(a==1)j[k]=w[k];
        insist(s[k]>=-tol&&s[k]<=.25+tol&&w[k]>=-tol&&w[k]<=.25+tol&&
               j[k]>=max(0.,s[k]+w[k]-.25)-tol&&j[k]<=min(s[k],w[k])+tol,
               "invalid quadrant coverage");
        double m=.25-s[k]-alpha*(w[k]-j[k]);
        insist(m>=-tol&&m<=.25+tol,"invalid transmitted mass");
        out[k]=m<=1e-12?0:min(.25,m);
        bill.zero+=out[k]==0;
    }
    auto check=[&](const array<double,4>& q,double goal){
        double error=abs(accumulate(q.begin(),q.end(),0.)-goal);
        insist(error<1e-8,"quadrant mass disagrees with whole square");
        bill.maxGap=max(bill.maxGap,error);
    };
    check(s,a);check(w,mask.wet.a);check(j,mask.joint.a);
    check(out,1-a-alpha*(mask.wet.a-mask.joint.a));
    return out;
}

inline bool control(){
    // A quarter-width ball, crossed by a quarter-height wet band.
    // Then move the band onto the ball, keeping its marginal area.
    Mask m;
    m.sphere.a=m.wet.a=.25;m.joint.a=.0625;
    rim::PoseCuts pose;
    pose.lines={{{0,0},{.25,0}},{{.25,0},{.25,1}},{{.25,1},{0,1}},{{0,1},{0,0}}};
    Bill audit;
    Ring top{{0,0},{1,0},{1,.25},{0,.25}};
    auto v=measure({0,0},m,{.125,.5},pose,{top},audit);
    array<double,4> expected{.125-alpha*.0625,.25-alpha*.125,.125,.25};
    for(int k=0;k<4;++k){
        auto lane=ballLight::lanes[k];
        insist((lane[0]>.5)==bool(k&1)&&(lane[1]>.5)==bool(k&2)&&
               abs(v[k]-expected[k])<1e-12,"quadrant registration control");
    }
    m.joint.a=.25;
    Ring left{{0,0},{.25,0},{.25,1},{0,1}};
    v=measure({0,0},m,{.125,.5},pose,{left},audit);
    for(int k=0;k<4;++k)
        insist(abs(v[k]-((k&1)?.25:.125))<1e-12,"correlated masks");
    return true;
}
} // namespace quadrants

inline array<double,4> weights(Pixel p,const Mask& mask,transfer::P origin,
                               const rim::PoseCuts& pose,const vector<transfer::Ring>& strips,Bill& b){
    static const bool checked=quadrants::control();
    curved::insist(checked,"quadrant controls");
    return quadrants::measure(p,mask,origin,pose,strips,b);
}

inline Result correct(const Camera& c,Pixel p,const Mask& mask,const array<double,4>& mass,
                      const Sample& old,Bill& bill){
    namespace light=transfer::lighting;
    using light::Use;
    using light::Cover;
    using transfer::Moment;
    using curved::insist;
    ++bill.poses;
    vector<Face> faces;
    c.collect(p.first,p.second,faces);
    bill.faces+=long(faces.size());
    insist(c.poses[5].d->m.opacity==quadrants::alpha,"different wave transmission");
    Result out;
    Sample scratch;
    Cover phase=mask.partial()?Cover::Split:mask.phase()==2?Cover::Wet:Cover::Dry;
    light::Rays retained{c,p,faces,phase,scratch};
    light::Energy e;
    if(old.fallback){
        // Preserve and price the original failed attempt and four lanes.
        ++bill.fallbacks;
        insist(retained.estimate(mask.sphere,mask.wet,mask.joint,e,bill.kept)!=light::Ok,
               "inconsistent prior fallback");
        e={};
        for(auto xy:ballLight::lanes)
            insist(retained.trace(Use::Fixed,xy,.25,e,bill.retry)==light::Ok,"fallback lane");
        out.fallback=true;out.value={e.wave,e.ball,e.back};
        return out;
    }

    // Re-evaluate and charge exactly the rays needed for the first two
    // terms. No centroid suffix is used. On full wet poses retain the
    // old complementary wave ray, but stop after its first layer.
    auto pay=[&](Use use,Moment m){
        if(m.a<=1e-12)return;
        insist(retained.trace(use,{m.x/m.a,m.y/m.a},m.a,e,bill.kept)==light::Ok,
               "lost retained light term");
    };
    Moment s=mask.sphere;
    if(mask.partial()){
        pay(Use::Wave,mask.wet);
        const auto& j=mask.joint;
        constexpr double a=quadrants::alpha;
        s={s.a-a*j.a,s.x-a*j.x,s.y-a*j.y};
    }
    pay(Use::Sphere,s);
    if(phase==Cover::Wet)pay(Use::Wave,{1-s.a,.5-s.x,.5-s.y});
    insist(peak(e.wave-old.wave)<1e-11&&peak(e.ball-old.ball)<1e-11&&peak(e.back)==0,
           "residual changed wave or sphere");

    // Cover::Split means the transmission is already in the quadrature
    // weight. Drop 6 and look through 5 even on a normally covered lane.
    // The alternate suffix still has every ordered hit to first opaque.
    light::Rays lanes{c,p,faces,Cover::Split,scratch};
    for(int k=0;k<4;++k)if(mass[k]>0){
        scratch.suffix.clear();
        insist(lanes.trace(Use::Background,ballLight::lanes[k],mass[k],e,bill.background)
                   ==light::Ok&&!scratch.suffix.empty(),"missing residual background");
        out.suffix[k]=std::move(scratch.suffix);
    }
    if(mask.sphere.a==0&&!mask.partial()){
        ++bill.emptyControls;
        insist(peak(e.back-old.fixedBackground)<1e-10,"changed uniform exposed quadrature");
    }
    out.value={e.wave,e.ball,e.back};
    return out;
}
} // namespace residual
