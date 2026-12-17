#pragma once
// FIT1: two unknown nonnegative intensities, known positions, fixed materials.
// Nothing in the fitter receives the novel view or a target parameter.
namespace fit {
using many::kernel;
using many::packHalf;
struct Power {double a,b;};
struct Pair {
    V a,b;
    explicit Pair(double spread){
        double az=azimuth(51./60);
        auto lamp=[&](double p){return fp(normalize({cos(p),sin(p),.18}));};
        a=lamp(az-spread);b=lamp(az+spread);
    }
};
const Display film;
V bytes(V x){return each(x,[](double v){return floor(v+.5);});}
V code(Result t){return film.direct(t.s,t.env.w,t.env.o);}
bool floorOnly(const Pixel& p){
    return p.refs==32&&all_of(p.factors.begin(),p.factors.end(),
        [](const Factor& f){return f.material.rough==.9f;});
}
struct Count {
    long visible=0,refs=0,hits=0,faces=0,tests=0,lit=0,folds=0,targets=0;
    void print()const{
        if(visible)cout<<" visible "<<visible<<" faces "<<faces<<" refs "<<refs<<" hits "<<hits;
        else cout<<" cosines "<<tests<<" lit "<<lit<<" folds "<<folds<<" pixelRenders "<<targets;
        cout<<endl;
    }
};
Result fresh(const Pixel& p,Pair lights,Power x,Count& count){
    vector<Words> data;
    V a=fp(scalar(x.a)),b=fp(scalar(x.b));
    for(auto& f:p.factors){
        auto q=kernel(f,lights.a),r=kernel(f,lights.b);
        count.tests+=2;count.lit+=(q.nl>0)+(r.nl>0);
        V s=fp(fp(f.base+q(a))+r(b));
        data.push_back(packHalf(fp(s*f.alpha),f.alpha));
    }
    ++count.targets;count.folds+=p.refs;
    return fold(p,data);
}
struct Basis {
    V c{},a{},b{};
    V at(Power x)const{return c+a*x.a+b*x.b;}
};
struct Sample {
    Basis linear;
    Frozen env;
    V observation;
    V forward(Power x,bool display)const{
        auto y=linear.at(x);
        return display?film.direct(y,env.w,env.o):y;
    }
};
// Acquisition: use geometry for continuous, disjoint, scene-linear terms.
// Respect rounded alpha in the transmittance but do not round RGB at any
// layer of the predictor. The independent target *does* round and pack.
Sample acquire(const Pixel& p,Pair lights,Result target,Count& count){
    assert(!p.tied);
    vector<Basis> terms;
    for(auto& f:p.factors){
        auto q=kernel(f,lights.a),r=kernel(f,lights.b);
        count.tests+=2;count.lit+=(q.nl>0)+(r.nl>0);
        terms.push_back({f.base*f.alpha,q.brdf*(double(q.nl)*f.alpha),r.brdf*(double(r.nl)*f.alpha)});
    }
    Basis out;
    for(auto& lane:p.lanes){
        float t=1;
        for(auto link:lane){
            auto& k=terms[link.index];double w=double(t)/p.lanes.size();
            out.c=out.c+k.c*w;out.a=out.a+k.a*w;out.b=out.b+k.b*w;
            t*=1-halfRound(p.factors[link.index].alpha);
        }
    }
    count.folds+=p.refs;
    return {out,target.env,target.s};
}
struct Moments {
    double aa=0,ab=0,bb=0,ar=0,br=0;
    void add(V a,V b,V r){
        aa+=dot2(a);ab+=dot(a,b);bb+=dot2(b);ar+=dot(a,r);br+=dot(b,r);
    }
    double cond()const{
        double high=.5*(aa+bb+hypot(aa-bb,2*ab));
        return high/sqrt(max(1e-100,aa*bb-ab*ab));
    }
    Power solve()const{
        // Exact two-coordinate box minimum including edges. Add a tiny
        // diagonal only for a singular or almost singular normal matrix.
        double x=aa,y=bb,d=x*y-ab*ab;
        if(d<=1e-14*sq(x+y)){
            double pad=1e-12*(x+y)+1e-25;x+=pad;y+=pad;d=x*y-ab*ab;
        }
        Power best{};
        double minCost=1e100;
        auto consider=[&](double a,double b){
            if(min(a,b)<0||max(a,b)>8)return;
            double cost=x*a*a+y*b*b+2*ab*a*b-2*(ar*a+br*b);
            if(cost<minCost){minCost=cost;best={a,b};}
        };
        consider((ar*y-br*ab)/d,(br*x-ar*ab)/d);
        for(double e:{0.,8.}){
            consider(e,clamp((br-ab*e)/y,0.,8.));
            consider(clamp((ar-ab*e)/x,0.,8.),e);
        }
        return best;
    }
};
struct Answer {string name;Power x;};
using Data=vector<Sample>;
Answer solve(Data data,string name,bool display,bool bins){
    assert(!data.empty());
    // Replace the observation before fitting: a display solve never
    // receives the pre-quantized signal in its residual or initialization.
    if(display)for(auto& s:data)s.observation=bytes(film.direct(s.observation,s.env.w,s.env.o));
    long evals=0;
    auto residual=[&](V target,V estimate){
        V r=target-estimate;
        if(!bins)return r;
        return each(r,[](double v){return v-clamp(v,-.5,.5);});
    };
    auto loss=[&](Power x){
        double cost=0;
        for(auto& s:data){++evals;cost+=dot2(residual(s.observation,s.forward(x,display)));}
        return cost;
    };
    Power x{1,1};
    double condition=0,cost=loss(x);
    int it=0;
    for(;it<(display?12:1);it++){
        Moments g;
        for(auto& s:data){
            V u=s.forward(x,display),a=s.linear.a,b=s.linear.b;
            ++evals;
            if(display){
                constexpr double h=1e-4;
                a=(s.forward({x.a+h,x.b},true)-u)/h;
                b=(s.forward({x.a,x.b+h},true)-u)/h;
                evals+=2;
            }
            V r=residual(s.observation,u);
            if(bins){
                auto active=each(r,[](double v){return v!=0?1.:0.;});
                a=a*active;b=b*active;
            }
            g.add(a,b,r+a*x.a+b*x.b);
        }
        if(!it)condition=g.cond();
        Power candidate=g.solve();
        bool better=false;
        for(double f=1;f>=1./64;f*=.5){
            Power y{x.a+f*(candidate.a-x.a),x.b+f*(candidate.b-x.b)};
            double next=loss(y);
            if(next<cost){
                cost=next;x=y;better=true;break;
            }
        }
        if(!better)break;
    }
    cout<<"fit "<<name<<" samples "<<data.size()<<" initCond "<<condition<<" a "<<x.a<<" b "<<x.b
        <<" lossRMS "<<sqrt(cost/(3*data.size()))<<" updates "<<it<<" predictors "<<evals<<endl;
    return {name,x};
}
struct Error {
    long n=0,wrong=0,two=0;
    double lin=0,den=0,ss=0,peakCode=0;
    void add(Result goal,Result out){
        V a=code(goal),b=code(out);
        ++n;wrong+=pack(a)!=pack(b);two+=peak(bytes(a)-bytes(b))>1;
        lin+=dot2(goal.s-out.s);den+=dot2(goal.s);
        ss+=dot2(a-b);peakCode=max(peakCode,peak(a-b));
    }
    void print(string name)const{
        cout<<name<<" n "<<n<<" linearRel "<<sqrt(lin/den)<<" codeRMS "<<sqrt(ss/(3*n))
            <<" peak "<<peakCode<<" pixels "<<wrong<<" gt1 "<<two<<"\n";
    }
};
struct Study {
    Pair lights;
    const Power target{3.3,.45};
    Data all,floor;
    Error predictor;
    Count basis,labels;
    vector<Answer> fits;
    explicit Study(double spread):lights(spread){}
    void train(const Pixel& p){
        auto goal=fresh(p,lights,target,labels);
        auto s=acquire(p,lights,goal,basis);
        all.push_back(s);if(floorOnly(p))floor.push_back(s);
        predictor.add(goal,{goal.env,s.linear.at(target)});
    }
    void finish(){
        cout<<"chord "<<sqrt(dot2(lights.a-lights.b))<<" target "<<target.a<<" "<<target.b
            <<" basisBytes "<<52*all.size()<<" floor "<<floor.size()<<endl;
        cout<<"acquire";basis.print();cout<<"label";labels.print();
        predictor.print("oracleBasis");
        // Algebra and cone solver check with unrounded targets.
        auto pure=all;
        for(auto& s:pure)s.observation=s.linear.at(target);
        auto check=solve(pure,"idealControl",false,false);
        assert(abs(check.x.a-target.a)+abs(check.x.b-target.b)<1e-5);
        for(auto rows:{&all,&floor}){
            string prefix=rows==&all?"all":"floor";
            fits.push_back(solve(*rows,prefix+"Linear",false,false));
            fits.push_back(solve(*rows,prefix+"RGB8",true,false));
            fits.push_back(solve(*rows,prefix+"Bins",true,true));
        }
        fits.push_back({"unedited",{1,1}});
        fits.push_back({"swapped",{target.b,target.a}});
    }
    vector<Error> totals,flat;
    Count validation;
    void reset(){
        totals.assign(fits.size(),{});flat=totals;validation={};
    }
    void test(const Pixel& p){
        auto goal=fresh(p,lights,target,validation);
        for(size_t i=0;i<fits.size();i++){
            auto y=fresh(p,lights,fits[i].x,validation);
            totals[i].add(goal,y);
            if(floorOnly(p))flat[i].add(goal,y);
        }
    }
    void report(bool train)const{
        cout<<"validate chord "<<sqrt(dot2(lights.a-lights.b));validation.print();
        for(size_t i=0;i<fits.size();i++){
            totals[i].print(fits[i].name);
            if(train&&(fits[i].name.starts_with("floor")||fits[i].name=="swapped"))
                flat[i].print(" onMask");
        }
    }
};
vector<Camera> cameras(const World& w,int frame,int camera){
    vector<Camera> cams;
    for(int i=0;i<8;i++){
        double dt=i/16.;
        cams.emplace_back(w,320,frame+dt);
        if(frame!=camera){
            auto& c=cams.back();
            V eye=camera_eye((camera+dt)/60.);
            for(auto& p:c.poses)p.origin=p.origin+(c.eye-eye);
            c.eye=eye;c.forward=normalize(kTarget-eye);
            c.right=normalize(cross(c.forward,{0,0,1}));c.up=cross(c.right,c.forward);
        }
    }
    return cams;
}
void sweep(const World& w,int frame,int camera,bool train,array<Study,2>& set){
    auto cams=cameras(w,frame,camera);
    Count capture;
    Pixel p;
    for(auto& study:set)study.reset();
    for(int y=3;y<180;y+=8)for(int x=0;x<320;x++){
        p.collect(cams,x,y,capture.faces);
        if(!p.refs)continue;
        ++capture.visible;capture.refs+=p.refs;capture.hits+=p.factors.size();
        for(auto& study:set){
            if(train)study.train(p);
            else study.test(p);
        }
    }
    cout<<"geometry "<<frame<<" camera "<<camera<<" train "<<train;capture.print();
    for(auto& study:set){
        if(train)study.finish();
        else study.report(camera==51);
    }
}
} // namespace fit
#ifdef PALETTE
#include "palette.h"
#else
int main(int argc,char** argv){
    if(argc!=2||string(argv[1])!="fit")return 2;
    cout<<setprecision(8);
    World w;
    array<fit::Study,2> studies{fit::Study(.65),fit::Study(.0007)};
    fit::sweep(w,51,51,true,studies);
    fit::sweep(w,51,51,false,studies);
    fit::sweep(w,51,171,false,studies);
    fit::sweep(w,17,17,false,studies);
}
#endif
