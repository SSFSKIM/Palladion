// Frozen W3d. Can the terminal RGB8 image bypass exact layer replay?
#include "../2026-12-17-shot-ggx/world.h"
#include <bit>
#include <compare>
#include "half.inc"
#include "range.h"

float decode(uint32_t h){
    uint32_t e=(h>>10)&31,m=h&1023;
    assert(h<0x7c00);
    return !e?m*0x1p-24f:bit_cast<float>(((e+112)<<23)|(m<<13));
}
float halfRound(float x){return decode(half_bits(x));}
#if defined(RAMP) || defined(MANY)
double stored(double v){volatile float f=float(v);return f;}
V fp(V p){return {stored(p.x),stored(p.y),stored(p.z)};}
#else
V fp(V p){return {float(p.x),float(p.y),float(p.z)};}
#endif
V halfRGB(V p){return each(p,[](double x){return halfRound(float(x));});}
const V background=halfRGB(each({.05,.05,.06},[](double v){return pow((v+.055)/1.055,2.4);}));
constexpr double sx[]={.375,.875,.125,.625},sy[]={.125,.375,.625,.875};
struct Factor {
    V base,brdf;
    float cosine,alpha;
#ifdef MANY
    V normal{},eye{};
    Material material{};
#ifdef ORIGIN
    V bary{},ray64{};
    int pose=0,draw=0,triangle=0;
    double z=0;
#endif
#ifdef PAIR
    V ray{};
#endif
#endif
};
Factor capture(Material m,V n,V eye){
    V base=m.emission+V{.08,.09,.11}*(m.base*.96+scalar(.04));
#ifdef MANY
    return {fp(base),{},0,float(m.opacity),fp(n),fp(eye),m};
#else
    double c=max(0.,dot(n,sun));
    V l=shade(m,n,eye).total()-base;
    V brdf=c>0?V{l.x/E.x,l.y/E.y,l.z/E.z}/c:V{};
    brdf=each(brdf,[](double x){return max(0.,x);});
    return {fp(base),fp(brdf),float(c),float(m.opacity)};
#endif
}
struct Words {
    uint32_t ba,rg;
    auto operator<=>(const Words&)const=default;
    V rgb()const{return {decode(rg&65535),decode(rg>>16),decode(ba&65535)};}
};
Words relight(Factor f,V e){
    V lamp=fp(fp(f.brdf*e)*f.cosine);
    V rgb=fp(fp(f.base+lamp)*f.alpha);
    return {uint32_t(half_bits(f.alpha))<<16|half_bits(rgb.z),
            uint32_t(half_bits(rgb.y))<<16|half_bits(rgb.x)};
}
struct Link {int index;bool end;};
#ifdef PAIR
V originShift{};
#endif
struct Pixel {
    vector<Factor> factors;
    vector<vector<Link>> lanes;
    int refs=0,depth=0;
    bool tied=false,unsafe=false;
    struct Key {int id;double z;int index;};
    void collect(const vector<Camera>& cams,int x,int y,long& visits){
        factors.clear();refs=depth=0;tied=unsafe=false;
        lanes.resize(4*cams.size());
        vector<Face> faces;
        vector<int> ids;
        vector<Key> hits;
        for(size_t t=0;t<cams.size();t++){
            auto& cam=cams[t];cam.collect(x,y,faces);
            visits+=faces.size();
            ids.assign(faces.size(),-1);
            V center=cam.ray(x+.5,y+.5);
            for(int j=0;j<4;j++){
                V ray=cam.ray(x+sx[j],y+sy[j]);
                hits.clear();
                for(int k=0;k<int(faces.size());k++){
                    V n;double z=faces[k].plane(ray,n);
                    if(z>=.1&&z<=100)hits.push_back({faces[k].draw->id,z,k});
                }
                sort(hits.begin(),hits.end(),[](Key a,Key b){return a.z!=b.z?a.z<b.z:a.id>b.id;});
                auto& lane=lanes[4*t+j];lane.clear();
                for(size_t k=0;k<hits.size();k++){
                    auto h=hits[k];
                    auto& face=faces[h.index];
                    int& slot=ids[h.index];
                    if(slot==-1){
                        V n{};double z=face.plane(center,n,true);
                        unsafe|=z<=0;
                        slot=int(factors.size());
                        factors.push_back(capture(face.draw->m,n,normalize(center)*(z>=0?-1.:1.)));
#ifdef ORIGIN
                        auto& a=factors.back();
                        V q{dot(center,face.u),dot(center,face.v),dot(center,face.w)};
                        a.bary=q/(q.x+q.y+q.z);a.z=z;
                        a.pose=int(t);a.draw=face.draw->id-1;a.triangle=face.index;
                        a.ray64=normalize(center)*(z>=0?-1.:1.);
#endif
#ifdef PAIR
                        auto& last=factors.back();
                        last.ray=last.eye;
                        V delta=fp(fp(cam.eye+originShift)-fp(cam.eye+center*z+originShift));
                        if(!isfinite(dot2(delta))||dot2(delta)<1e-20)unsafe=true;
                        else last.eye=fp(normalize(delta));
#endif
                    }
                    bool end=k+1==hits.size()||hits[k+1].id!=h.id||hits[k+1].z!=h.z;
                    tied|=!end;
                    lane.push_back({slot,end});++refs;
                    if(end&&face.draw->m.opacity==1)break;
                }
                depth=max(depth,int(lane.size()));
            }
        }
    }
};
struct Frozen {
    V o{};
    float w=0;
};
struct Result {Frozen env;V s;};
// Ordered packed replay. Recompute the winner of every tie on every edit.
Result fold(const Pixel& p,const vector<Words>& colors){
    V total{},o{};
    float wsum=0;
    V s4{},o4{};
    float w4=0;
    int j=0;
    for(auto& lane:p.lanes){
        V s{};float t=1,w=0;
        Words win{};
        for(auto link:lane){
            win=max(win,colors[link.index]);
            if(!link.end)continue;
            float alpha=decode(win.ba>>16);
            s=fp(s+fp(win.rgb()*t));w+=t*alpha;t*=1-alpha;
            win={};
        }
        s4=fp(s4+halfRGB(s));o4=fp(o4+halfRGB(background*t));w4+=halfRound(w);
        if(++j%4==0){
            total=fp(total+s4*.25);o=fp(o+o4*.25);wsum+=w4*.25f;
            s4=o4=V{};w4=0;
        }
    }
    int poses=j/4;
    return {{o/poses,wsum/poses},total/poses};
}
#ifdef MANY
#include "many.h"
#else
Result exact(const Pixel& p,V energy,vector<Words>& colors){
    colors.clear();
    for(auto& f:p.factors)colors.push_back(relight(f,energy));
    return fold(p,colors);
}
struct Affine {
    Frozen env;
    V base{},slope{};
    bool ok=false;
    void compile(const Pixel& p,Frozen state) {
        env=state;
        if(p.tied||p.unsafe||p.depth>64||!state.w)return;
        for(auto& lane:p.lanes){
            float t=1;
            for(auto link:lane){
                auto f=p.factors[link.index];
                V b=f.base*f.alpha,m=f.brdf*(double(f.cosine)*f.alpha);
                if(peak(b+m*16)>900)return;
                base=base+b*t;slope=slope+m*t;
                t*=1-halfRound(f.alpha);
            }
        }
#ifdef RAMP
        rawBase=base/p.lanes.size();rawSlope=slope/p.lanes.size();
#endif
        base=fp(base/p.lanes.size());slope=fp(slope/p.lanes.size());
        ok=true;
    }
#ifdef RAMP
    V rawBase{},rawSlope{};
#endif
    Range scene(V energy)const{
        assert(ok&&min({energy.x,energy.y,energy.z})>=0&&peak(energy)<=16);
        auto x=base+slope*energy;
        // Two half conversions; fp32 lighting, layer folds, pose/pixel sums,
        // and storage of the response. Constant term covers subnormal halves.
        auto radius=x*.001+scalar(2.1e-6);
        return {x-radius,x+radius};
    }
};
#include "correlated.h"
struct Stats {
    long n=0,active=0,ties=0,unsafe=0,fragments=0,refs=0,visits=0;
    struct Edit {
        Work work;
        long admitted=0,skipped=0,folds=0,wrong=0,channels=0,uncertain=0;
        double width=0,worst=0;
    };
    array<Edit,5> edits{};
    int maxDepth=0;
};
void test(const World& world,int f,int width,int steps,int x0,int y0,int nx,int ny){
    vector<Camera> cams;
    for(int j=0;j<steps;j++)cams.emplace_back(world,width,f+.5*j/steps);
    array<V,5> lights={fp(E),fp(E*(7.25/3)),fp({.18,.21,.27}),fp({12,.7,.125}),V{}};
    Display film;Joint joint{film};Stats stat;Pixel p;vector<Words> colors;
    for(int y=y0;y<y0+ny;y++)for(int x=x0;x<x0+nx;x++){
        ++stat.n;
        p.collect(cams,x,y,stat.visits);
        if(!p.refs){
            for(auto& r:stat.edits)r.work.add(0,0,false);
            continue;
        }
        stat.maxDepth=max(stat.maxDepth,p.depth);
        ++stat.active;stat.refs+=p.refs;stat.fragments+=p.factors.size();stat.ties+=p.tied;
        Affine a;
        for(int i=0;i<int(lights.size());i++){
            auto energy=lights[i];
            auto truth=exact(p,energy,colors);
            if(!i){a.compile(p,truth.env);stat.unsafe+=!a.ok;}
            assert(truth.env.w==a.env.w&&peak(truth.env.o-a.env.o)==0);
            auto goal=film.direct(truth.s,a.env.w,a.env.o);
            auto& r=stat.edits[i];
            if(!a.ok){r.work.add(p.refs,p.factors.size(),false);continue;}
            auto box=a.scene(energy);
            auto range=film.bound(box,a.env.w,a.env.o);
            assert(inside(truth.s,box)&&inside(goal,range));
            Range tight;
            bool good=joint.enclose(box,a.env,tight);
            r.work.gaveUp+=!good;
            if(good){
                assert(inside(goal,tight));
                r.work.width+=peak(tight.hi-tight.lo);
            }
            bool skip=good&&pack(tight.lo)==pack(tight.hi);
            if(skip)assert(pack(goal)==pack(tight.lo));
            r.work.add(p.refs,p.factors.size(),skip);
            auto naive=film.direct(a.base+a.slope*energy,a.env.w,a.env.o);
            r.wrong+=pack(naive)!=pack(goal);
            r.worst=max(r.worst,peak(naive-goal));r.width+=peak(range.hi-range.lo);
            uint32_t low=pack(range.lo),high=pack(range.hi);
            for(int s:{0,8,16})r.channels+=((low^high)&(255u<<s))==0;
            if(low==high){
                assert(low==pack(goal));
                ++r.admitted;r.skipped+=p.factors.size();r.folds+=p.refs;
            }else ++r.uncertain;
        }
    }
    cout<<"f "<<f<<" width "<<width<<" poses "<<steps<<" n "<<stat.n<<" active "<<stat.active
        <<" faces "<<stat.visits<<" tests "<<4*stat.visits<<" captured "<<stat.fragments
        <<" refs "<<stat.refs<<" depth "<<stat.maxDepth<<" ties "<<stat.ties<<" refused "<<stat.unsafe
        <<" coeffBytes "<<40*stat.active<<" lutInterior "<<film.knots<<" jointSlopes "<<joint.slopes<<"\n";
    int i=0;
    for(auto r:stat.edits){
        cout<<"energy "<<i++<<" pass "<<r.admitted<<" boundary "<<r.uncertain<<" channels "<<r.channels
            <<" skipFactors "<<r.skipped<<" skipFolds "<<r.folds<<" uncheckedWrong "<<r.wrong
            <<" worst "<<r.worst<<" meanWidth "<<r.width/max(1L,stat.active-stat.unsafe);
        r.work.print();
        cout<<" jointWidth "<<r.work.width/max(1L,stat.active-stat.unsafe-r.work.gaveUp)<<"\n";
    }
}
void controls(){
    Pixel p;p.lanes.resize(4);
    p.factors={{{0,0,.1},{1,0,0},1,.5f},{{0,0,0},{0,0,1},1,.5f}};
    for(auto& l:p.lanes)l={{0,false},{1,true}};
    p.refs=8;p.depth=2;p.tied=true;
    vector<Words> colors;
    auto a=exact(p,{1,0,0},colors),b=exact(p,{0,0,1},colors);
    Affine c;c.compile(p,a.env);
    assert(!c.ok&&a.s.x==.5&&b.s.z==.5&&b.s.x==0);
    p.tied=false;p.depth=65;
    c.compile(p,a.env);assert(!c.ok);
    cout<<"tie changed and refused; excessive depth refused\n";
}
#ifdef RAMP
#include "ramp.h"
#else
int main(int argc,char** argv){
    if(argc!=2||string(argv[1])!="joint")return 2;
    cout<<fixed<<setprecision(6);
    controls();World w;
    test(w,51,320,1,0,0,320,180);
    test(w,51,320,8,0,0,320,180);
    test(w,17,1920,8,768,336,192,144);
    test(w,83,320,8,0,0,320,180);
}
#endif
#endif
