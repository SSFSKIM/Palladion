// Private CPU transport model. A ray travels through a stack of parallel
// glass plates bounded by a black side wall. No temporal feedback.
#include "../2026-12-17-light-flux/pilot.h"
#include <bit>
#include <map>
#include <tuple>

namespace glass {
constexpr int N=6,F=18,S=16;
constexpr double indexOfGlass=1.52,unitLength=.001,wall=.68,ds=.14;
struct Stack {
    // World axes: +Z moves away from the camera. Front and rear emissive
    // cards are in air beyond the stack. Narrow, moving interior decals
    // are opaque on both sides of their corresponding interfaces.
    array<int,N-1> mm{64,58,64,58,64};
    double time;
    int edit;
    bool thin=false;
    double shutter=0;
    Stack(double t,int e,int variant):time(t),edit(e){
        if(variant==1)mm={61,53,72,69,57};
        if(variant==2){
            int k=int(round(11*sin(.39*t)));
            mm={61,53+k,72,69-k,57};
        }
    }
    bool decal(int j,V p) const {
        if(j==2){
            double u=p.x-.263-.113*sin(.34*time)-(edit==2?.053:0)-.041*shutter;
            return abs(u+.27*p.y)<.014&&abs(p.y)<.060;
        }
        if(j==4)return sq(p.x-.46+.062*cos(.48*time))+sq(p.y-.005)<sq(.041);
        return false;
    }
    V surface(int j)const{return j==2?V{.056,.11,.05}:V{.075,.02,.016};}
    V exitLight(bool rear,V p)const{
        // The front card emits back toward the glass, outside the forward
        // primary ray. Its bright strip can be reached after several turns.
        if(p.x>=wall)return {};
        if(!rear) {
            double x=p.x-.495-.107*sin(.36*time);
            if(abs(x-p.y*.34+.055*shutter)<(thin?.0008:.019))
                return edit==1?V{4,140,540}:V{520,97,8};
            return {.023,.041,.075};
        }
        if(abs(p.x-(.43+.14*cos(.34*time)))<.029)return {.006,.018,.035};
        if(sq(p.x-.60)+sq(p.y-.027)<sq(.038))return {.25,1.3,5.1};
        return {.19,.27,.34};
    }
};
struct Ray {
    V start,d;
    Ray(double time,int site) {
        V camera{-.19+.045*sin(.26*time),-.015+.023*cos(.44*time),-.16};
        double angle=.98+.16*sin(.31*time)+.015*(site%4-1.5);
        double y=.012+.042*(site/4-1.5);
        d=unit({sin(angle),y,cos(angle)});
        start=camera+d*(-camera.z/d.z);
        assert(d.x>0&&start.x<wall);
    }
};
struct State {
    int i,sign,air,glass;
    auto operator<=>(const State&)const=default;
};
struct Optics {
    V air,glass;
    double R;
    Optics(const Ray& r) {
        // Tangential optical momentum n * sin(theta) is invariant under
        // all specular transmission and reflection at parallel surfaces.
        V q{r.d.x,r.d.y,0};
        double a=r.d.z,b=sqrt(sq(indexOfGlass)-dot(q,q));
        air=q/a;glass=q/b;
        double g=sq(indexOfGlass);
        R=.5*(sq((a-b)/(a+b))+sq((g*a-b)/(g*a+b)));
    }
    V at(const Ray& r,State s)const {
        return r.start+air*(s.air*unitLength)+glass*(s.glass*unitLength);
    }
};
struct Counters {
    long nodes=0,hits=0,sources=0,skips=0,decals=0,front=0,rear=0,clip=0,turns=0;
    int peak=0;
};
// -1 front escape; N rear escape. State is at the next incoming interface.
// Total nonnegative lateral progress in *both* media, in integer mm.
State advance(State s,int sign,const Stack& stack) {
    int i=s.i+sign;
    if(i>=0&&i<N) {
        int j=min(s.i,i);
        (j%2==0?s.glass:s.air)+=stack.mm[j];
    }
    s.i=i;s.sign=sign;
    return s;
}
bool terminal(const Stack& scene,State s,V p,Optics opt,V& answer,Counters& w) {
    if(p.x>=wall){++w.clip;answer={};return true;}
    if(s.i<0||s.i>=N) {
        ++w.sources;
        if(s.i<0)++w.front;else ++w.rear;
        answer=scene.exitLight(s.i>=N,p+opt.air*ds);
        return true;
    }
    if(scene.decal(s.i,p)){++w.decals;answer=scene.surface(s.i);return true;}
    return false;
}
struct Evaluation {
    const Stack& scene;
    Ray ray;
    Optics optics;
    Counters w;
    int depth=100;
    double cut=0;
    Evaluation(const Stack& s,int i):scene(s),ray(s.time,i),optics(ray){}
    V tree(State s,int turns=0,double throughput=1) {
        ++w.nodes;
        w.peak=max(w.peak,turns);
        if(throughput<cut||turns>depth){++w.skips;return {};}
        V result;
        if(terminal(scene,s,optics.at(ray,s),optics,result,w))return result;
        assert(turns<90);
        double r=optics.R;
        auto a=tree(advance(s,s.sign,scene),turns+1,throughput*(1-r));
        auto b=tree(advance(s,-s.sign,scene),turns+1,throughput*r);
        return a*(1-r)+b*r;
    }
};
// Independent world-space tracing, no integer sums or shared terminal warp.
// Construct a Snell direction anew at every event and use the two cosines
// to compute the dielectric Fresnel term. Both ends in air.
struct Trace {
    const Stack& scene;
    array<double,N> z{};
    Counters w;
    explicit Trace(const Stack& s):scene(s) {
        for(int i=1;i<N;i++)z[i]=z[i-1]+s.mm[i-1]*.001;
    }
    V run(int i,V pos,V dir,int n=0){
        ++w.nodes;
        bool forward=dir.z>0;
        double plane=i<0?-ds:i>=N?z.back()+ds:z[i];
        V p=pos+dir*((plane-pos.z)/dir.z);
        if(p.x>=wall)return {};
        if(i<0||i>=N)return scene.exitLight(i>=N,p);
        if(scene.decal(i,p))return scene.surface(i);
        assert(n<90);
        V normal{0,0,forward?-1.:1.};
        bool inside=forward?(i%2!=0):(i%2==0);
        double ni=inside?indexOfGlass:1.,nt=inside?1.:indexOfGlass;
        double a=-dot(normal,dir),eta=ni/nt;
        double b=sqrt(1-eta*eta*(1-a*a));
        double r=.5*(sq((ni*a-nt*b)/(ni*a+nt*b))+sq((nt*a-ni*b)/(nt*a+ni*b)));
        V t=unit(dir*eta+normal*(eta*a-b)),d=dir+normal*(2*a);
        int j=forward?1:-1;
        V transmitted=run(i+j,p,t,n+1),reflected=run(i-j,p,d,n+1);
        return transmitted*(1-r)+reflected*r;
    }
};

constexpr State first{0,1,0,0};
struct Node {
    State state;
    int transmit=-1,reflect=-1;
};
struct Lattice {
    vector<Node> nodes;
    long compares=0,links=0;
    double x0=wall,ad=1e5,gd=1e5;
    int refusals=0;
    bool alias;
    explicit Lattice(bool bad=false):alias(bad){}
    void include(Ray r) {
        Optics o(r);
        x0=min(x0,r.start.x);ad=min(ad,o.air.x);gd=min(gd,o.glass.x);
    }
    void build(const Stack& scene) {
        assert(ad>0&&gd>0&&x0<wall);
        auto cmp=[&](State a,State b){++compares;return a<b;};
        map<State,int,decltype(cmp)> table(cmp);
        auto insert=[&](State s) {
            State key=s;
            if(alias){key.air+=key.glass;key.glass=0;}
            auto [p,newNode]=table.emplace(key,int(nodes.size()));
            if(newNode)nodes.push_back({s});
            return p->second;
        };
        insert(first);
        for(int i=0;i<int(nodes.size());i++){
            auto s=nodes[i].state;
            if(s.i<0||s.i>=N)continue;
            if(!alias&&x0+unitLength*(ad*s.air+gd*s.glass)>wall+1e-10)continue;
            if(nodes.size()>65536){++refusals;nodes.clear();return;}
            if(alias&&s.air+s.glass>2000)continue;
            int t=insert(advance(s,s.sign,scene));
            int r=insert(advance(s,-s.sign,scene));
            nodes[i].transmit=t;nodes[i].reflect=r;links+=2;
        }
    }
};
struct Value {V rgb;int stamp=0;};
struct Solver {
    const Lattice& graph;
    vector<Value> cache;
    int epoch=0;
    explicit Solver(const Lattice& g):graph(g),cache(g.nodes.size()){}
    V resolve(Evaluation& e,int k) {
        auto& w=e.w;
        auto& dst=cache[k];
        if(dst.stamp==epoch){++w.hits;return dst.rgb;}
        ++w.nodes;
        auto node=graph.nodes[k];
        auto s=node.state;
        if(!terminal(e.scene,s,e.optics.at(e.ray,s),e.optics,dst.rgb,w)){
            assert(node.transmit>=0&&node.reflect>=0);
            double r=e.optics.R;
            auto a=resolve(e,node.transmit);
            auto b=resolve(e,node.reflect);
            dst.rgb=a*(1-r)+b*r;
        }
        dst.stamp=epoch;return dst.rgb;
    }
    V run(Evaluation& e) {
        ++epoch;
        if(graph.nodes.empty())return e.tree(first);
        return resolve(e,0);
    }
};
V code(V v){return each(Film{v,1}.code(),[](double x){return floor(x+.5);});}
bool same(V a,V b){return bit_cast<array<uint64_t,3>>(a)==bit_cast<array<uint64_t,3>>(b);}
int checks(bool alias){
    Stack stack(0,0,0);
    stack.mm.fill(64);
    Lattice l(alias);
    for(int i=0;i<S;i++)l.include(Ray(stack.time,i));
    l.build(stack);
    Solver solve(l);
    long visited=0,hits=0;
    for(int i=0;i<S;i++){
        Evaluation e(stack,i),fresh(stack,i);
        V v=solve.run(e),r=fresh.tree(first);
        if(!same(v,r)){
            cerr<<"FAIL media distances at site "<<i<<" maxCodeRMS "<<sqrt(length2(code(v)-code(r))/3)<<"\n";
            return 1;
        }
        visited+=e.w.nodes;hits+=e.w.hits;
    }
    cout<<"PASS equal thickness: states "<<l.nodes.size()<<" visited "<<visited<<" hits "<<hits<<"\n";
    assert(hits>0);
    return 0;
}
struct Stats {
    double linear=0,rms=0,peak=0,adj=0;
    V prev[S]{};
    long nodes=0,hits=0,sources=0,decals=0,skips=0,maxnodes=0;
    int n=0,steps=0,deepest=0,wrong=0;
    void add(V a,V truth,Counters cost,int f,int i) {
        auto diff=code(a)-code(truth);
        linear+=length2(a-truth)/3;
        rms+=length2(diff)/3;
        peak=max(peak,sqrt(length2(diff)/3));
        wrong+=length2(diff)>0;
        if(f){adj+=length2(diff-prev[i])/3;++steps;}
        prev[i]=diff;
        ++n;
        nodes+=cost.nodes;hits+=cost.hits;sources+=cost.sources;decals+=cost.decals;skips+=cost.skips;
        maxnodes=max(maxnodes,cost.nodes);deepest=max(deepest,cost.peak);
        assert(isfinite(linear));
    }
    void print(string name)const{
        cout<<name<<" "<<fixed<<setprecision(8)<<sqrt(linear/n)<<" "<<sqrt(rms/n)<<" "<<peak
            <<" "<<sqrt(adj/steps)<<" "<<wrong<<"/"<<n<<" "<<nodes<<" "<<maxnodes
            <<" "<<hits<<" "<<sources<<" "<<decals<<" "<<skips<<" "<<deepest<<"\n";
    }
};
int track(int variant) {
    array<array<Stats,7>,3> scores;
    long states=0,maxstates=0,links=0,cmp=0,builds=0,refused=0,checks=0;
    long peakBytes=0;
    int changed[3]{},reuseFailures[3]{};
    double traceMax=0;
    V baseline[F][S]{};
    for(int f0=0;f0<F;){
        int end=variant==2?f0+1:F;
        Stack recipe(f0,0,variant);
        Lattice graph;
        for(int f=f0;f<end;f++)for(int i=0;i<S;i++)graph.include(Ray(f,i));
        graph.build(recipe);
        Solver solve(graph);
        ++builds;states+=graph.nodes.size();maxstates=max(maxstates,long(graph.nodes.size()));
        links+=graph.links;cmp+=graph.compares;refused+=graph.refusals;
        peakBytes=max(peakBytes,long(graph.nodes.capacity()*sizeof(Node)+solve.cache.capacity()*sizeof(Value)));
        for(int edit:{0,1,2})for(int f=f0;f<end;f++)for(int i=0;i<S;i++) {
            Stack scene(f,edit,variant);
            assert(scene.mm==recipe.mm);
            Evaluation e(scene,i),cold(scene,i);
            auto result=solve.run(e),truth=cold.tree(first);
            assert(same(result,truth));
            ++checks;
            if(!edit)baseline[f][i]=result;
            else changed[edit]+=!same(code(result),code(baseline[f][i]));
            auto& stats=scores[edit];
            stats[0].add(truth,truth,cold.w,f,i);
            stats[1].add(result,truth,e.w,f,i);
            Trace ray(scene);
            auto check=ray.run(0,e.ray.start,e.ray.d);
            traceMax=max(traceMax,sqrt(length2(check-truth)/3));
            stats[2].add(check,truth,ray.w,f,i);
            for(int arm=0;arm<4;arm++) {
                Evaluation approx(scene,i);
                if(arm<2)approx.depth=arm?12:6;
                else approx.cut=arm==2?.0001:1e-7;
                auto v=approx.tree(first);
                stats[arm+3].add(v,truth,approx.w,f,i);
            }
        }
        // Repeat in reverse order with no useful cache (only the graph
        // is resident). Revisions must not affect the result of a base seek.
        for(int f=end-1;f>=f0;f--)for(int i=S-1;i>=0;i--) {
            Stack s(f,0,variant);Evaluation seek(s,i);
            reuseFailures[0]+=!same(solve.run(seek),baseline[f][i]);
        }
        f0=end;
    }
    cout<<"variant "<<variant<<" builds "<<builds<<" states "<<states<<" peak "<<maxstates
        <<" links "<<links<<" cmp "<<cmp<<" graphPlusOneCacheCapacity "<<peakBytes
        <<" refused "<<refused<<" checks "<<checks<<" seekFailures "<<reuseFailures[0]
        <<" worldMax "<<scientific<<traceMax<<"\n";
    for(int edit:{0,1,2}){
        cout<<"edit "<<edit<<" changed "<<changed[edit]<<"\n";
        cout<<"method linearRMS codeRMS peak adjacent wrong visits maxVisits hits sources decals skips maxDepth\n";
        for(int k=0;k<7;k++)scores[edit][k].print(array<string,7>{
            "tree","memo","world","depth6","depth12","cut1e-4","cut1e-7"}[k]);
    }
    cout<<flush;
    return traceMax<1e-8&&!reuseFailures[0]?0:1;
}
#include "symbolic.h"
#include "ghost.h"
#include "beam.h"
#include "rotation.h"
} // namespace glass
int main(int argc,char**argv){
    if(argc!=2)return 2;
    string cmd=argv[1];
    if(cmd=="circle"||cmd=="mismatch")return glass::turn::compare(cmd=="mismatch");
    if(cmd=="rotation")return glass::turn::test();
    if(cmd=="beam"||cmd=="frozen")return glass::beams(cmd=="frozen");
    if(cmd=="ghost"||cmd=="miss")return glass::ghost(cmd=="miss");
    if(cmd=="frontier"||cmd=="tilt")return glass::frontier(cmd=="tilt");
    if(cmd=="check"||cmd=="alias")return glass::checks(cmd=="alias");
    if(cmd!="run")return 2;
    for(int variant:{0,1,2})if(int rc=glass::track(variant))return rc;
}
