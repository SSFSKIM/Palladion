// Standalone private experiment. Geometry and lighting definitions only;
// no legacy scheduler, captures, alternate lights or renderer targets.
#include "../2026-12-17-shot-ggx/world.h"
#include "swept.h"
#include <string_view>

namespace exposure {
struct Rule {
    const char* name;
    int step,denom,offset,divisor;
    array<int,8> weight;
    constexpr double time(int j)const{return double(step*j+offset)/denom;}
    constexpr double mass(int j)const{return double(weight[j])/divisor;}
};
constexpr array<Rule,5> rules{{
    {"U8",1,8,0,8,{1,1,1,1,1,1,1,1}},
    {"U8C",1,8,0,1386,{49,196,226,188,131,104,156,336}},
    {"R15",2,15,0,15,{1,2,2,2,2,2,2,2}},
    {"R15C",2,15,0,443520,{24269,61513,63203,61231,57921,55597,56583,63203}},
    {"Mid8",2,16,1,8,{1,1,1,1,1,1,1,1}}
}};
constexpr bool exact(const Rule& r,int degree) {
    long long wanted=r.divisor,actual=0;
    for(int i=0;i<degree;i++)wanted*=r.denom;
    for(int j=0;j<8;j++) {
        if(r.weight[j]<=0||r.time(j)<0||r.time(j)>=1)return false;
        long long p=r.weight[j];
        for(int i=0;i<degree;i++)p*=r.step*j+r.offset;
        actual+=p;
    }
    return (degree+1)*actual==wanted;
}
static_assert(exact(rules[1],0)&&exact(rules[1],1)&&exact(rules[1],2)&&exact(rules[1],3));
static_assert(exact(rules[3],0)&&exact(rules[3],1)&&exact(rules[3],2)&&exact(rules[3],3));
static_assert(!exact(rules[0],1)&&!exact(rules[2],1)&&!exact(rules[4],2));

void require(bool ok,string_view msg){if(!ok)throw runtime_error(string(msg));}
void controls() {
    for(auto& rule:rules) {
        double cum=0,stepError=0,mean=0;
        for(int i=0;i<8;i++){
            double u=rule.time(i);
            stepError=max(stepError,abs(cum-u));
            cum+=rule.mass(i);stepError=max(stepError,abs(cum-u));
            mean+=rule.mass(i)*u;
        }
        require(exact(rule,0),"mass");
        cout<<rule.name<<" meanTime="<<mean<<" stepSup="<<stepError<<"\n";
    }
    // One monotone visibility step just before the last pose:
    // cubic moments need not improve the step estimator.
    auto remaining=[](const Rule& r,double cut){
        double val=0;
        for(int j=0;j<8;j++)if(r.time(j)>cut)val+=r.mass(j);
        return abs(val-(1-cut));
    };
    require(remaining(rules[1],.874)>remaining(rules[0],.874),"step negative");
    require(remaining(rules[3],.933)>remaining(rules[2],.933),"step negative R");
}

struct Target {int width,f,x,y;bool held;};
constexpr int paths=5; // pixel centre and four separate, fixed standard rays
constexpr double sx[paths]={.5,.375,.875,.125,.625},sy[paths]={.5,.125,.375,.625,.875};
struct Sample {
    Film film;
    V spec{};
    void add(const Sample& q,double scale) {
        film.add(q.film,scale);spec=spec+q.spec*scale;
    }
    V display()const{return film.code();}
};
// Never replace coverage with a different arm's coverage in a mixed case.
struct Group {
    Sample centre,lanes;
    void add(const Group& g,double scale) {
        centre.add(g.centre,scale);lanes.add(g.lanes,scale);
    }
};
struct Bill {
    long poses=0,faces=0,tests=0,hits=0,centre=0,lanes=0,pixelRate=0;
    void add(const Bill& b) {
        poses+=b.poses;faces+=b.faces;tests+=b.tests;hits+=b.hits;
        centre+=b.centre;lanes+=b.lanes;pixelRate+=b.pixelRate;
    }
    void print(const char* name) const {
        cout<<"work "<<name<<" pixelPoses="<<poses<<" candidates="<<faces<<" tests="<<tests
            <<" hits="<<hits<<" centreShade="<<centre<<" laneShades="<<lanes
            <<" uniqueLaneFaces="<<pixelRate<<"\n";
    }
};
struct Signature {
    vector<int> keys,faces;
    vector<V> normals;
    bool set=false,same=true,one=true;
    double maxStep=0;
    unsigned mask=0;
    long visits=0,maxLayers=0;
    void visit(const vector<int>& ids,const vector<int>& tri,const vector<V>& n) {
        ++visits;maxLayers=max(maxLayers,long(ids.size()));
        if(!set){
            keys=ids;faces=tri;normals=n;set=true;
            for(int id:ids)mask|=1u<<abs(id);
            return;
        }
        if(ids!=keys){same=false;return;}
        one&=tri==faces;
        for(size_t j=0;j<n.size();j++)maxStep=max(maxStep,dot2(normals[j]-n[j]));
    }
    bool coherent()const{return set&&same&&!keys.empty()&&maxStep<.36;}
};
struct Scratch {
    vector<Face> faces;
    Stack stack;
    vector<int> keys,tri,used;
    vector<double> depths;
    vector<V> normals;
    swept::Sheet tube;
    Group sample(const Camera& c,Target site,Signature& sig,Bill& work,
                 swept::Cost& expense,int& rejected,int dense=0,bool idsOnly=false,Signature* gate=nullptr){
        c.collect(site.x,site.y,faces);
        work.poses++;work.faces+=faces.size();used.clear();
        Group out;
        for(int k=0;k<paths;k++){
            V r=c.ray(site.x+sx[k],site.y+sy[k]);
            stackAt(faces,r,dense!=0,stack);
            work.tests+=faces.size();work.hits+=stack.size();
            keys.clear();tri.clear();depths.clear();normals.clear();
            Sample part;
            double trans=1;
            for(auto& hit:stack){
                auto& face=faces[hit.at];auto& m=face.draw->m;
                keys.push_back(face.front?hit.draw:-hit.draw);
                tri.push_back(face.index);
                depths.push_back(hit.z*sqrt(dot2(r)));
                normals.push_back(hit.normal);
                if(!idsOnly) {
                    if(!k)++work.centre;
                    else {
                        ++work.lanes;
                        if(find(used.begin(),used.end(),hit.at)==used.end()){
                            used.push_back(hit.at);++work.pixelRate;
                        }
                    }
                    Light light=shade(m,hit.normal,normalize(r)*(-1));
                    double w=trans*m.opacity;
                    part.film.add({light.total(),1},w);
                    part.spec=part.spec+light.spec*w;
                }
                trans*=1-m.opacity;
                if(trans==0)break;
            }
            if(idsOnly)continue;
            sig.visit(keys,tri,normals);
            if(k&&gate)gate->visit(keys,tri,normals);
            if(dense==192&&!rejected){
                int why=tube.check(c,r,keys,depths,192,expense);
                ++expense.fail[why];
                rejected=why;
            }
            if(k==0)out.centre=part;
            else out.lanes.add(part,.25);
        }
        return out;
    }
};

struct Errors {
    long n=0,pairs=0,over1=0,packed=0,worse=0;
    double sum=0,top=0,dsum=0,dtop=0,lin=0;
    Target worst{};
    int prev=-100;
    V last{};
    void add(Target t,V e,V codeReference,double baseline,double scene) {
        require(isfinite(dot2(e))&&isfinite(scene),"nonfinite");
        ++n;sum+=dot2(e);lin=max(lin,scene);
        if(peak(e)>top){top=peak(e);worst=t;}
        over1+=peak(e)>1;worse+=peak(e)>baseline+.25;
        auto round1=[](double x){return round(x);};
        packed+=peak(each(codeReference+e,round1)-each(codeReference,round1))>1;
        if(prev+1==t.f){
            ++pairs;dsum+=dot2(e-last);dtop=max(dtop,peak(e-last));
        }
        last=e;prev=t.f;
    }
    void print(const char* label)const{
        if(!n)return;
        cout<<label<<" n="<<n<<" rms="<<sqrt(sum/(3*n))<<" peak="<<top<<" >1="<<over1
            <<" byte>1="<<packed<<" worse.25="<<worse<<" scenePeak="<<lin
            <<" pairs="<<pairs<<" deltaRMS="<<sqrt(dsum/(3*max(1L,pairs)))<<" deltaPeak="<<dtop
            <<" at="<<worst.f<<","<<worst.x<<","<<worst.y<<"\n";
    }
};
struct Result {
    array<Group,5> q{};
    Group coarse{},fine{};
    Signature sig;
    int rejected=0;
    bool sampled=false,useCubic=false;
    array<Bill,3> bills{};
};
struct Panel {
    Errors delta,specDelta,otherDelta,hybrid;
    array<Errors,5> beauty,spec,rest;
    void reset(){
        delta.prev=specDelta.prev=otherDelta.prev=hybrid.prev=-100;
        for(auto* v:{&beauty,&spec,&rest})for(auto& s:*v)s.prev=-100;
    }
    void add(Target t,const Result& r,bool centre,bool accepted){
        auto get=[&](const Group& g){return centre?g.centre:g.lanes;};
        Sample truth=get(r.fine),coarse=get(r.coarse);
        V ref=truth.display();
        double base=peak(get(r.q[0]).display()-ref);
        delta.add(t,coarse.display()-ref,ref,base,peak(coarse.film.L-truth.film.L));
        if(!centre) {
            auto pick=get(r.q[r.useCubic?3:2]);
            hybrid.add(t,pick.display()-ref,ref,base,peak(pick.film.L-truth.film.L));
        }
        if(accepted) {
            V s=coarse.spec-truth.spec,other=coarse.film.L-truth.film.L-s;
            specDelta.add(t,Film{truth.film.L+s,truth.film.w}.code()-ref,ref,base,peak(s));
            otherDelta.add(t,Film{truth.film.L+other,truth.film.w}.code()-ref,ref,base,peak(other));
        }
        for(int i=0;i<5;i++){
            Sample x=get(r.q[i]);
            beauty[i].add(t,x.display()-ref,ref,base,peak(x.film.L-truth.film.L));
            if(!accepted)continue;
            require(abs(x.film.w-truth.film.w)<1e-10,"interior opacity");
            V s=x.spec-truth.spec,other=x.film.L-truth.film.L-s;
            // Replace just one term in the dense integral, then apply film.
            spec[i].add(t,Film{truth.film.L+s,truth.film.w}.code()-ref,ref,base,peak(s));
            rest[i].add(t,Film{truth.film.L+other,truth.film.w}.code()-ref,ref,base,peak(other));
        }
    }
    void show()const{
        delta.print("M96-M192");
        specDelta.print("M96-spec");otherDelta.print("M96-other");
        hybrid.print("R15-screened");
        for(int i=0;i<5;i++){
            cout<<"rule "<<rules[i].name<<"\n";
            beauty[i].print("all");spec[i].print("spec");rest[i].print("other");
        }
    }
};

struct Work {
    Scratch query;
    swept::Cost guard;
    Bill opening,m96,m192;
    array<Bill,3> bill{},accepted{};
    long maxLayers=0;
    Result solve(const World& world,Target t){
        Signature gate;
        Result r;
        auto pose=[&](double u){return Camera(world,t.width,t.f+.5*u);};
        for(int i=0;i<5;i+=2){
            for(int j=0;j<8;j++){
                auto cam=pose(rules[i].time(j));
                auto g=query.sample(cam,t,r.sig,r.bills[i/2],guard,r.rejected,0,false,i==2?&gate:nullptr);
                r.q[i].add(g,rules[i].mass(j));
                if(i<4)r.q[i+1].add(g,rules[i+1].mass(j));
            }
            bill[i/2].add(r.bills[i/2]);
            if(!i)r.sampled=r.sig.coherent();
        }
        // Only R15's own four visible stacks can select its alternate weights.
        require(gate.visits==32,"missing gate observation");
        r.useCubic=gate.coherent();
        // Charge a geometry-only opening pass to Mid8, including ID visibility.
        query.sample(pose(0),t,r.sig,opening,guard,r.rejected,0,true);
        for(int N:{96,192}){
            auto& integral=N==96?r.coarse:r.fine;
            for(int i=0;i<N;i++){
                auto g=query.sample(pose((i+.5)/N),t,r.sig,N==96?m96:m192,guard,r.rejected,N);
                integral.add(g,1./N);
            }
        }
        require(r.sig.visits==paths*(24+96+192),"missing pose");
        maxLayers=max(maxLayers,gate.maxLayers);
        if(r.sig.coherent()&&!r.rejected){
            for(int i=0;i<3;i++){
                accepted[i].add(r.bills[i]);
                require(r.bills[i].centre==long(r.sig.keys.size())*8&&
                        r.bills[i].lanes==long(r.sig.keys.size())*32,"unequal shade count");
            }
        }
        return r;
    }
    void print()const{
        for(int i=0;i<3;i++)bill[i].print(rules[2*i].name);
        opening.print("Mid8-extra-opening");
        m96.print("M96");m192.print("M192");guard.print();
        cout<<"risk peakLayers="<<maxLayers<<" R15-signature-visits="<<4*bill[1].poses<<"\n";
        cout<<"matched subset (opening geometry excluded)\n";
        for(int i=0;i<3;i++)accepted[i].print(rules[2*i].name);
    }
};

enum Subset {Smooth,Floor,Mixed,Unproven,Categories};
struct Population {
    Panel panels[Categories][2];
    long total=0,blank=0,apparent=0,leak=0,one=0,changed=0,hidden=0,torus=0,route=0,unsafe=0;
    void begin(){
        for(auto& v:panels)for(auto& p:v)p.reset();
    }
    void record(Target t,const Result& r){
        ++total;
        if(r.sig.same&&r.sig.keys.empty()){++blank;return;}
        bool ok=r.sig.coherent()&&!r.rejected;
        route+=r.useCubic;unsafe+=r.useCubic&&!ok;
        apparent+=r.sampled;
        leak+=r.sampled&&!r.sig.coherent();
        hidden+=r.sampled&&r.sig.coherent()&&r.rejected;
        Subset which=!r.sig.coherent()?Mixed:r.rejected?Unproven:
                     (r.sig.mask==(1u<<1)?Floor:Smooth);
        if(ok){
            one+=r.sig.one;changed+=!r.sig.one;
            torus+=bool(r.sig.mask&(1u<<7));
        }
        panels[which][0].add(t,r,true,ok);
        panels[which][1].add(t,r,false,ok);
    }
    void report(int w,bool held)const {
        cout<<"population width="<<w<<" held="<<held<<" total="<<total<<" blank="<<blank
            <<" U8apparent="<<apparent<<" sampledLeak="<<leak<<" guardDecline="<<hidden
            <<" R15Croute="<<route<<" R15Cunverified="<<unsafe
            <<" acceptedSameTri="<<one<<" acceptedChangeTri="<<changed<<" acceptedTorus="<<torus<<"\n";
        constexpr const char* label[]={"interior","floor","mixed","guardDeclined"};
        for(int i=0;i<Categories;i++)for(int j=0;j<2;j++) {
            const Panel& p=panels[i][j];
            if(!p.delta.n)continue;
            cout<<"panel "<<label[i]<<" "<<(j?"four":"centre")<<"\n";
            p.show();
        }
    }
};

void run(){
    controls();
    const World world;
    long tris=0,bvh=0,verts=0;
    for(auto& d:world.draws) {
        tris+=d.faces.size();bvh+=d.boxes.size();verts+=d.verts.size();
    }
    require(world.draws.size()==13&&tris==993444,"wrong mesh set");
    cout<<"meshes vertices/triangles/boxes "<<verts<<" "<<tris<<" "<<bvh
        <<" logicalB "<<verts*sizeof(Vertex)+tris*sizeof(array<int,3>)+bvh*sizeof(Box)<<"\n";
    Work work;
    constexpr Target checks[]={
        {320,17,0,176,false},{320,17,149,73,false},{320,17,152,71,false},
        {320,17,133,64,false},{320,17,160,75,false},{320,31,115,91,false},
        {320,51,109,174,false},{320,83,174,77,false},
        {1920,17,810,365,false},{1920,17,894,438,false},
        {1920,51,1011,388,false},{1920,51,936,405,false}
    };
    long accepted=0,controlsFloor=0;
    for(int w:{320,1920})for(bool held:{false,true}){
        Population pop;
        auto series=[&](Target t){
            pop.begin();
            int centre=t.f;
            for(int df=-2;df<=2;df++) {
                t.f=centre+df;
                auto r=work.solve(world,t);
                pop.record(t,r);
                if(!t.held&&df==0) {
                    cout<<"control "<<w<<" "<<t.f<<" "<<t.x<<","<<t.y<<" mask="<<r.sig.mask
                        <<" coherent="<<r.sig.coherent()<<" guard="<<r.rejected
                        <<" refDelta="<<peak(r.coarse.lanes.display()-r.fine.lanes.display())
                        <<" fourPeak";
                    for(auto& v:r.q)cout<<" "<<peak(v.lanes.display()-r.fine.lanes.display());
                    cout<<"\n";
                    if(w==320&&t.f==17&&t.x==0)
                        controlsFloor+=r.sig.coherent()&&!r.rejected&&r.sig.mask==(1u<<1);
                }
            }
        };
        if(!held){
            for(auto t:checks)if(t.width==w)series(t);
        } else {
            // Distinct frames, centre-stratified screen grid. No light/visibility query for selection.
            for(int f:{9,43,72,103})for(int y=0;y<4;y++)for(int x=0;x<6;x++)
                series({w,f,(2*x+1)*w/12,(2*y+1)*(w*9/16)/8,true});
        }
        pop.report(w,held);
        accepted+=pop.panels[Smooth][0].delta.n;
    }
    work.print();
    cout<<flush;
    require(controlsFloor>0,"lost analytic clear-floor control");
    require(accepted>0,"no safe nonfloor hit: no light conclusion");
    cout<<"PASS controls; compare lighting errors, not preset identity\n";
}
} // namespace exposure

int main()try{
    cout<<setprecision(9);
    exposure::run();
}catch(const exception& e){
    cerr<<"FAIL "<<e.what()<<"\n";return 1;
}
