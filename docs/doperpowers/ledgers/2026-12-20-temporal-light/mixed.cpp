// Independent extension of shutter.cpp: fixed four-ray colour across
// changes in ordered draw/facing, not area reconstruction. One TU only.
#include "../2026-12-17-shot-ggx/world.h"
#include <map>

namespace exposure::mixed {
void require(bool ok,const char* message){if(!ok)throw runtime_error(message);}
struct Target {int width,f,x,y;};
struct Sample {
    Film film;
    V spec{};
    V display() const {return film.code();}
    void add(const Sample& s,double w){film.add(s.film,w);spec=spec+s.spec*w;}
};
struct Rule {
    const char* name;
    int step,offset,denom,divisor;
    array<int,8> weights;
    double time(int j)const{return (j*step+offset)/double(denom);}
    double mass(int j)const{return weights[j]/double(divisor);}
};
constexpr Rule rules[]={
    {"U8",1,0,8,8,{1,1,1,1,1,1,1,1}},
    {"U8C",1,0,8,1386,{49,196,226,188,131,104,156,336}},
    {"R15",2,0,15,15,{1,2,2,2,2,2,2,2}},
    {"R15C",2,0,15,443520,{24269,61513,63203,61231,57921,55597,56583,63203}},
    {"Mid8",2,1,16,8,{1,1,1,1,1,1,1,1}}
};
constexpr double sx[]={.375,.875,.125,.625},sy[]={.125,.375,.625,.875};
using Key=vector<int>;
constexpr int N=24576;
struct State {
    Sample sum;
    double mass=0;
    void add(const Sample& x,double w){sum.add(x,w);mass+=w;}
};
struct Lane {
    map<Key,State> states;
    Key previous;
    bool initialized=false;
    int changes=0;
    void add(const Key& key,const Sample& x,double w){
        if(initialized&&key!=previous)++changes;
        initialized=true;
        previous=key;
        states[key].add(x,w);
    }
};
struct Integral {
    array<Lane,4> lane;
    Sample result;
    void add(int id,const Key& key,const Sample& x,double w){
        lane[id].add(key,x,w);
        result.add(x,w*.25);
    }
};
struct BillM {
    long poses=0,faces=0,tests=0,shades=0;
    void show()const {
        cout<<" cost="<<poses<<"/"<<faces<<"/"<<tests<<"/"<<shades;
    }
};
struct Trace {
    vector<Face> faces;
    Stack hits;
    Key key;
    // Separate location and mass. The phase split reuses alternate dense
    // evaluations, no new pose or geometry query.
    void trace(const World& world,Target t,double u,bool direct, BillM& work,
               Integral& a,double w,Integral* other=nullptr,double weight=0) {
        Camera cam(world,t.width,t.f+.5*u);
        cam.collect(t.x,t.y,faces);++work.poses;work.faces+=faces.size();
        for(int k=0;k<4;k++) {
            V r=cam.ray(t.x+sx[k],t.y+sy[k]);
            stackAt(faces,r,direct,hits);work.tests+=faces.size();
            key.clear();
            Sample value;
            double trans=1;
            for(auto& hit:hits) {
                auto& face=faces[hit.at];
                key.push_back(face.front?hit.draw:-hit.draw);
                auto m=face.draw->m;
                auto l=shade(m,hit.normal,normalize(r)*(-1));
                ++work.shades;
                value.film.add({l.total(),1},trans*m.opacity);
                value.spec=value.spec+l.spec*(trans*m.opacity);
                trans*=1-m.opacity;
                if(trans==0)break;
            }
            a.add(k,key,value,w);
            if(other)other->add(k,key,value,weight);
        }
    }
};

struct Difference {
    Sample occupancy,retimed;
    V withinSpec{},withinOther{};
    double absent=0,totalVariation=0;
    int changes=0;
    bool supported=true;
    void compare(const Integral& sparse,const Integral& dense) {
        for(int i=0;i<4;i++) {
            auto& ref=dense.lane[i].states;
            auto& query=sparse.lane[i].states;
            changes+=sparse.lane[i].changes;
            for(auto& [key,bin]:query) {
                auto it=ref.find(key);
                // Never manufacture a conditional mean for a state missed
                // by the densest reference (including tiny endpoint hits).
                if(it==ref.end()){supported=false;return;}
                const State& truth=it->second;
                double factor=bin.mass/truth.mass;
                occupancy.add(truth.sum,.25*factor);
                V a=bin.sum.spec-truth.sum.spec*factor;
                withinSpec=withinSpec+a*.25;
                withinOther=withinOther+(bin.sum.film.L-truth.sum.film.L*factor-a)*.25;
            }
            for(auto& [key,bin]:ref) {
                auto it=query.find(key);
                double observed=it==query.end()?0.:it->second.mass;
                totalVariation+=.125*abs(bin.mass-observed);
                if(!observed){absent+=bin.mass*.25;continue;}
                retimed.add(it->second.sum,.25*bin.mass/observed);
            }
        }
        auto& actual=sparse.result.film;
        require(abs(actual.w-occupancy.film.w)<1e-9,"state weight drift");
        require(peak(actual.L-occupancy.film.L-withinSpec-withinOther)<1e-9,"split");
    }
};
void report(const char* label,const Integral& sparse,const Integral& dense,
            const Integral& original,const BillM& work) {
    Difference d;
    d.compare(sparse,dense);
    V ref=dense.result.display(),out=sparse.result.display();
    cout<<label<<" peak="<<peak(out-ref)<<" oldPeak="<<peak(out-original.result.display());
    work.show();
    if(!d.supported){cout<<" unsupportedState\n";return;}
    V occ=d.occupancy.display();
    // Ordered contrasts after the nonlinear film, not a sum of peak magnitudes.
    V spec=Film{d.occupancy.film.L+d.withinSpec,d.occupancy.film.w}.code();
    auto vectorOut=[](V a){cout<<a.x<<","<<a.y<<","<<a.z;};
    cout<<" changes="<<d.changes<<" tv="<<d.totalVariation<<" absent="<<d.absent
        <<" dwell=";vectorOut(occ-ref);
    cout<<" specAfter=";vectorOut(spec-occ);
    cout<<" otherAfter=";vectorOut(out-spec);
    cout<<" withinPeak="<<peak(out-occ);
    if(!d.absent)cout<<" oracleDwellPeak="<<peak(d.retimed.display()-ref);
    else cout<<" oracleDwellPeak=missing";
    cout<<"\n";
}

void site(const World& w,Target t) {
    Trace ray;
    Integral dense,phase[2],m96,m192,m1536;
    BillM truth,coarse,original,closer;
    auto midpoint=[&](int n,Integral& sum,BillM& b) {
        for(int i=0;i<n;i++)
            ray.trace(w,t,(i+.5)/n,true,b,sum,1./n,n==N?&phase[i%2]:nullptr,2./n);
    };
    midpoint(96,m96,coarse);midpoint(192,m192,original);
    midpoint(1536,m1536,closer);midpoint(N,dense,truth);
    V ref=dense.result.display();
    cout<<"site "<<t.width<<" "<<t.f<<" "<<t.x<<","<<t.y<<" ref="<<ref.x<<","<<ref.y<<","<<ref.z
        <<" phaseGap="<<peak(phase[0].result.display()-phase[1].result.display());
    truth.show();cout<<"\n";
    for(int j=0;j<4;j++) {
        const Lane& lane=dense.lane[j];
        cout<<"lane "<<j<<" transitions="<<lane.changes;
        for(auto& [key,bin]:lane.states) {
            cout<<" [";
            for(int id:key)cout<<id<<",";
            cout<<"]="<<bin.mass;
        }
        cout<<"\n";
    }
    report("M96",m96,dense,m192,coarse);
    report("M192",m192,dense,m192,original);
    report("M1536",m1536,dense,m192,closer);
    for(int i=0;i<5;i+=2) {
        Integral base,cubic;
        BillM bill;
        for(int j=0;j<8;j++)
            ray.trace(w,t,rules[i].time(j),false,bill,base,rules[i].mass(j),
                      i==4?nullptr:&cubic,i==4?0.:rules[i+1].mass(j));
        report(rules[i].name,base,dense,m192,bill);
        if(i<4)report(rules[i+1].name,cubic,dense,m192,bill);
        if(i==2&&t.f==11&&t.width==1920)
            require(abs(peak(base.result.display()-m192.result.display())-3.14157545)<1e-5,"lost mixed witness");
        if(i==2&&t.f==17&&t.width==1920){
            Difference d;
            d.compare(base,dense);
            require(d.supported&&!d.absent&&d.totalVariation<1e-9&&
                    peak(d.occupancy.display()-ref)<1e-8,"torus no-dwell control");
        }
    }
}
void runMixed(){
    // Two different layer signatures with a common front. A front-only
    // index would absorb the dwell error into the lighting residual.
    Integral dense,query;
    Sample bright{{{2,2,2},1},{1,1,1}},dark{{{.25,.25,.25},1},{}};
    for(int lane=0;lane<4;lane++) {
        dense.add(lane,{6,1},bright,.25);
        dense.add(lane,{6,4},dark,.75);
        query.add(lane,{6,4},dark,1.);
    }
    Difference negative;
    negative.compare(query,dense);
    require(negative.supported&&negative.absent==.25&&negative.totalVariation==.25&&
            peak(negative.withinSpec)==0&&peak(negative.withinOther)==0,"lost rear state");
    const World w;
    constexpr Target sites[]={
        {1920,11,800,405},{1920,51,936,405},{1920,52,936,405},
        {320,51,109,174},{1920,17,810,365}
    };
    for(auto t:sites)site(w,t);
    cout<<"PASS controls; inspect phase and support before interpreting deltas\n";
}
}
int main()try{
    cout<<setprecision(10);
    exposure::mixed::runMixed();
}catch(const exception& e) {
    cerr<<"FAIL "<<e.what()<<"\n";return 1;
}
