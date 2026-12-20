// Private analytic, two-sided, CLOSED triangle control for NovaZeeke's
// Japanese Classroom (CC BY 3.0). Keep the full notice with the asset.
// c3b875fc5 inputs. Neither the clock nor the original support arm changes.
#include "index.h"
#include "support.h"
#include "audit.h"
#include "light.h"
#include "motion.h"
#include <optional>

namespace room::absence {
using Triplet=std::array<int,3>; // signed one-based references; minus reverses an edge
using Terms=std::vector<Triplet>;
struct Edge {V point,unit;};
struct Bank {
    std::map<std::pair<support::Key,support::Key>,int> byEnds;
    std::vector<Edge> edges;
    int index(V a,V b){
        auto p=support::key(a),q=support::key(b);
        if(q<p)return -index(b,a);
        check(p!=q,"zero length edge");
        auto [i,fresh]=byEnds.emplace(std::make_pair(p,q),int(edges.size())+1);
        if(fresh)edges.push_back({a,normalize(b-a)});
        return i->second;
    }
    void add(const Triangle& t,Terms& out){
        if(!(dot2(cross(t.b-t.a,t.c-t.a))>0))return;
        out.push_back({index(t.a,t.b),index(t.b,t.c),index(t.c,t.a)});
    }
};
inline bool eligible(const Triangle& t,const support::Sweep& s,double front){
    for(V p:{t.a,t.b,t.c}){
        double a=s.depth(s.a,p),b=s.depth(s.b,p);
        if(!(std::min(a,b)-s.pad>nearZ&&std::max(a,b)+s.pad<front))return false;
    }
    return true;
}

constexpr int ticks=32; // dyadic time coordinates, not sampled poses
struct Region {double x0,y0,x1,y1;int start,end;};
struct Bill {
    long nodes=0,root=0,direct=0,implied=0,noTarget=0,forced=0,terms=0;
    long intervals=0,forms=0,splits[3]{},limited=0;
    int depth=0;
};
struct Form {
    double x=0,y=0,z=0;
    bool ready=false;
    double at(double u,double v)const{return x*(u-960)+y*(v-540)+z;}
};
struct Pose {
    Camera camera;
    double progress;
    std::vector<Form> forms;
    Pose(double frame,size_t n):camera(frame),forms(n){
        double t=std::clamp((frame-30)/240.,0.,1.);
        progress=t*t*(3-2*t);
    }
};
struct State {
    long stamp=0;
    int value=0;
    double dx=0,dy=0,dt=0;
};

struct Search {
    const Bank& bank;
    Bill& cost;
    int frame;
    std::array<std::optional<Pose>,ticks+1> poses;
    std::vector<State> state;
    Region box{};
    double eps=0;
    Search(int f,const Bank& b,Bill& counts):bank(b),cost(counts),frame(f),state(b.edges.size()){}
    Pose& get(int t){
        if(!poses[t])poses[t].emplace(frame+double(t)/ticks,state.size());
        return *poses[t];
    }
    void begin(Region p){
        box=p;
        ++cost.nodes;
        double du=get(p.end).progress-get(p.start).progress;
        eps=52*du*du/8+1e-9;
    }
    const Form& form(int edge,int time){
        Pose& pose=get(time);
        Form& g=pose.forms[edge];
        if(!g.ready){
            ++cost.forms;
            const auto& c=pose.camera;
            const auto& e=bank.edges[edge];
            V n=cross(e.point-c.eye,e.unit);
            g={dot(n,c.right)/c.focal,-dot(n,c.up)/c.focal,dot(n,c.forward),true};
        }
        return g;
    }

    // F = ray dot ((A-eye) cross unit(B-A)). Strict sign over
    // square AND shutter or unknown. Identical endpoints only.
    int sign(int id){
        int k=std::abs(id)-1;
        auto& s=state[k];
        if(s.stamp!=cost.nodes){
            ++cost.intervals;
            const auto& a=form(k,box.start);
            const auto& b=form(k,box.end);
            double x=.5*(box.x0+box.x1),y=.5*(box.y0+box.y1);
            double hx=.5*(box.x1-box.x0),hy=.5*(box.y1-box.y0);
            double v=a.at(x,y),w=b.at(x,y);
            double l=hx*std::abs(a.x)+hy*std::abs(a.y);
            double r=hx*std::abs(b.x)+hy*std::abs(b.y);
            s.stamp=cost.nodes;
            s.value=std::min(v-l,w-r)>eps?1:std::max(v+l,w+r)<-eps?-1:0;
            s.dx=hx*std::max(std::abs(a.x),std::abs(b.x));
            s.dy=hy*std::max(std::abs(a.y),std::abs(b.y));
            s.dt=.5*std::abs(w-v)+eps;
        }
        return id<0?-s.value:s.value;
    }
    // Returns 4 if both strict signs occur (unreachable), otherwise
    // signed count of known edges. Zero means all three are unknown.
    int classify(const Triplet& t){
        ++cost.terms;
        int a=sign(t[0]),b=sign(t[1]),c=sign(t[2]);
        return std::min({a,b,c})<0&&std::max({a,b,c})>0?4:a+b+c;
    }
    bool blocked(const Terms& faces,Terms& keep){
        // Before assuming a miss, trim only unconditional geometric
        // exclusions. Children must not inherit conditional signs.
        for(const auto& t:faces){
            int n=classify(t);
            if(std::abs(n)==3){++cost.direct;return true;}
            if(n!=4)keep.push_back(t);
        }
        // Under the hypothesis that every foreground triangle misses,
        // two strict positive edges force the third STRICTLY negative,
        // not merely nonpositive: equality is covered. Likewise negative.
        bool again=true;
        while(again){
            again=false;
            for(const auto& t:keep){
                int n=classify(t);
                if(std::abs(n)==3){++cost.implied;return true;}
                if(std::abs(n)!=2)continue;
                for(int id:t)if(sign(id)==0){
                    state[std::abs(id)-1].value=(id>0)==(n>0)?-1:1;
                    ++cost.forced;
                    again=true;
                    break;
                }
            }
        }
        return false;
    }

    // Split where an undecided inequality varies, not on a sampled
    // depth or observed colour. Only applied to individual unresolved
    // pixel boxes. A budget exit always means UNKNOWN.
    bool prove(Region p,const Terms& faces,const Terms& target,long& budget,int depth){
        if(budget==0){++cost.limited;return false;}
        --budget;
        begin(p);cost.depth=std::max(cost.depth,depth);
        Terms keep,remain;
        if(blocked(faces,keep))return true;
        // An exposed target point would miss ALL eligible blockers,
        // so even signs forced by that hypothesis apply to it.
        for(const auto& t:target)if(classify(t)!=4)remain.push_back(t);
        if(remain.empty()){++cost.noTarget;return true;}
        if(keep.empty())return false;
        double dx=0,dy=0,dt=0;
        for(const auto& t:keep)if(classify(t)!=4){
            for(int id:t)if(!sign(id)){
                const auto& s=state[std::abs(id)-1];
                dx+=s.dx;dy+=s.dy;dt+=s.dt;
            }
        }
        if(p.end-p.start==1)dt=0;
        if(p.x1-p.x0<=1./16)dx=0;
        if(p.y1-p.y0<=1./16)dy=0;
        if(!(std::max({dt,dx,dy})>0)){++cost.limited;return false;}
        Region l=p,r=p;
        if(dt>=dx&&dt>=dy){
            l.end=r.start=(p.start+p.end)/2;
            ++cost.splits[2];
        }else if(dx>=dy){
            l.x1=r.x0=.5*(p.x0+p.x1);
            ++cost.splits[0];
        }else{
            l.y1=r.y0=.5*(p.y0+p.y1);
            ++cost.splits[1];
        }
        return prove(l,keep,remain,budget,depth+1)&&prove(r,keep,remain,budget,depth+1);
    }

    // Share the broad search across the old upper mask. Descend only
    // through parts with a nontrivial residual. At a pixel, the actual
    // space/time proof can test separate blockers on different pieces.
    void visit(const Set& keys,const Terms& faces,const Terms& target,Set& unknown){
        if(keys.size()==1){
            auto [x,y]=*keys.begin();
            long budget=127;
            long before=cost.nodes;
            if(!prove({double(x),double(y),x+1.,y+1.,0,ticks},faces,target,budget,0))
                unknown.emplace(x,y);
            else if(cost.nodes==before+1)++cost.root;
            return;
        }
        support::Rect rect;
        for(auto [x,y]:keys)rect.add({double(x),double(y)},0);
        Region p{double(rect.l),double(rect.t),double(rect.r),double(rect.b),0,ticks};
        begin(p);
        Terms keep,remain;
        if(blocked(faces,keep)){cost.root+=long(keys.size());return;}
        for(const auto& t:target)if(classify(t)!=4)remain.push_back(t);
        if(remain.empty()){cost.root+=long(keys.size());++cost.noTarget;return;}
        Set a,b;
        for(auto k:keys){
            bool left=rect.width()>=rect.height()?k.first<(rect.l+rect.r)/2:k.second<(rect.t+rect.b)/2;
            (left?a:b).insert(k);
        }
        check(!a.empty()&&!b.empty(),"empty residual child");
        visit(a,keep,remain,unknown);
        visit(b,keep,remain,unknown);
    }
};

// Controls exercise the actual signs, eligibility and shared-edge logic.
// No sampled ray or rendered colour is used to prove a box hidden.
inline void controls(){
    const support::Sweep sweep(0);
    const Camera& c=sweep.a;
    auto at=[&](double x,double y,double z=2.){return c.eye+c.ray(x,y)*z;};
    V a=at(958,538),b=at(963,538),d=at(963,543),e=at(958,543);
    auto first=Triangle{a,b,d,1},second=Triangle{a,e,d,2}; // opposite winding
    check(eligible(first,sweep,3.)&&!eligible(first,sweep,2.),
          "strict blocker depth or tie");
    check(!eligible({a,b,at(963,543,nearZ),1},sweep,3.),"near-plane touch");
    // Edge-on plane contains the eye. No positive-area blocker proof.
    Triangle grazing{at(959,540,1),at(961,540,2),at(960,540,3),1};
    check(dot2(cross(grazing.b-grazing.a,grazing.c-grazing.a))>0,"grazing triangle degenerate");
    auto test=[&](std::initializer_list<Triangle> faces,bool expected){
        Bank bank;
        std::vector<Triplet> terms;
        for(auto t:faces)if(eligible(t,sweep,3.5))bank.add(t,terms);
        Bill cost;
        Search search(0,bank,cost);
        Region p{960,540,961,541,0,ticks};
        std::vector<Triplet> keep;
        search.begin(p);
        bool hidden=search.blocked(terms,keep);
        check(hidden==expected,"closed edge implication control");
        if(expected)check(cost.forced>0,"diagonal did not require propagation");
    };
    test({first},false);
    test({first,second},true); // includes every point ON the shared diagonal
    test({first,first},false); // copies on the same side do not fill the gap
    auto near=second;
    near.a.x=std::nextafter(near.a.x,2.); // even one ULP cannot weld
    test({first,near},false);
    test({grazing},false);
    test({{at(960,540),at(959,540),at(960,539),1}},false); // one corner touch
    // A miss on an edge is strict only when the other signs are
    // strict. Require the enclosure to retain a grazing vertex.
    Bank gate;
    std::vector<Triplet> terms;
    gate.add(first,terms);
    Bill cost;
    Search probe(0,gate,cost);
    probe.begin({960,540,961,541,0,ticks});
    check(probe.sign(terms.front()[2])==0,"lost diagonal tie");
}

// For each real positive control reproduce the actual sparse and dense
// geometry independently on ALL old unresolved sites. No lighting work.
inline void positive(const World& w,const Frame& old,const Set& now){
    using namespace motion_detail;
    Window window(old.possible);
    Count work;
    Set u8,dense;
    std::map<Pixel,double> mass;
    for(int n:{8,192})for(int j=0;j<n;++j){
        Camera c(old.f+(n==8?j/8.:(j+.5)/192));
        auto bins=window.project(w,c,work);
        for(size_t i=0;i<window.sites.size();++i){
            Pixel p=window.sites[i];
            for(auto lane:lanes){
                auto h=projected(bins[i],lane);
                if(target(w,h.face)){
                    check(now.count(p),"lost lane in real disocclusion");
                    if(n==8)u8.insert(p);
                }
            }
            auto cells=square();
            for(const auto& s:bins[i])insert(cells,s,work);
            double visible=0,total=0;
            for(const auto& part:cells){
                double a=area(part.polygon);
                total+=a;
                if(target(w,part.face))visible+=a;
            }
            check(std::abs(total-1)<1e-8,"positive audit area");
            if(visible>eps)check(now.count(p),"lost positive clipped area");
            if(n==192)mass[p]+=visible/192;
        }
    }
    for(auto [p,v]:mass)if(v>eps)dense.insert(p);
    check(u8.size()==(old.f==59?17:215)&&dense.size()==(old.f==59?28:276),
          "emergence population changed");
    std::cout<<"positive f="<<old.f<<" checked="<<old.possible.size()<<" U8="<<u8.size()
             <<" M192="<<dense.size()<<" kept="<<now.size()<<" scans="<<work.scans
             <<" tests="<<work.tests<<" skipped="<<work.skipped<<'\n';
}

inline Set tighten(const World& w,const Frame& old){
    if(old.possible.empty())return {};
    support::Sweep sweep(old.f);
    double front=farZ;
    Bank bank;
    Terms blockers,target;
    for(int id:w.eraser){
        const auto& t=w.triangles[id];
        for(V v:{t.a,t.b,t.c}){
            double a=sweep.depth(sweep.a,v),b=sweep.depth(sweep.b,v);
            check(std::min(a,b)-sweep.pad>nearZ&&std::max(a,b)+sweep.pad<farZ,"target slab");
            front=std::min(front,std::min(a,b)-sweep.pad);
        }
        bank.add(t,target);
    }
    support::Rect rect;
    for(auto [x,y]:old.possible)rect.add({double(x),double(y)},0);
    support::Cost scan;
    auto groups=support::blockers(w,sweep,rect,front,scan);
    for(const auto& g:groups)for(int id:g.second){
        const Triangle& t=w.triangles[id];
        check(t.mesh!=w.target&&eligible(t,sweep,front),"ineligible nearer blocker");
        bank.add(t,blockers);
    }
    Bill bill;
    Search search(old.f,bank,bill);
    Set unknown;
    search.visit(old.possible,blockers,target,unknown);
    size_t times=0;
    for(auto& p:search.poses)times+=p.has_value();
    auto cache=bank.edges.size()*(sizeof(State)+sizeof(Form)*times);
    std::cout<<"refine f="<<old.f<<" input="<<old.possible.size()
             <<" excluded="<<old.possible.size()-unknown.size()<<" noSubdivision="<<bill.root
             <<" upper="<<unknown.size()<<" boxes="<<scan.boxes<<" leafTests="<<scan.candidates
             <<" eligible="<<scan.eligible<<" blockers="<<blockers.size()<<" target="<<target.size()
             <<" edges="<<bank.edges.size()<<" cameraSlots="<<times<<" formStateBytes="<<cache
             <<" nodes="<<bill.nodes<<" forms="<<bill.forms<<" intervals="<<bill.intervals
             <<" terms="<<bill.terms<<" forced="<<bill.forced<<" directNodes="<<bill.direct
             <<" impliedNodes="<<bill.implied<<" noTargetNodes="<<bill.noTarget
             <<" splitsXYT="<<bill.splits[0]<<","<<bill.splits[1]<<","<<bill.splits[2]
             <<" depth="<<bill.depth<<" budgetOrGranularity="<<bill.limited;
    if(!unknown.empty())std::cout<<" firstRemaining="<<unknown.begin()->first<<","<<unknown.begin()->second;
    std::cout<<'\n';
    return unknown;
}

inline void run(){
    audit::controls();
    controls();
    std::cout<<"controls sharedClosed=1 sameSide=0 oneUlpGap=0 grazing=0 depthTie=0 nearTie=0\n";
    const World w(std::cin);
    // b2fe40603 residual sizes. Controls constrain the INPUT only.
    constexpr size_t prior[]{2,5,21,18,17,17,24,40,52,105,128,108,116,141,108,55,0,33,290};
    long before=0,unknown=0,proved=0;
    for(int i=0;i<19;++i){
        int f=i?42+i:36;
        auto frame=support::bound(w,f);
        check(frame.possible.size()==prior[i],"earlier upper changed");
        auto remaining=tighten(w,frame);
        if(f<58){
            before+=long(frame.possible.size());
            unknown+=long(remaining.size());
            proved+=remaining.empty();
            std::cout<<"verdict f="<<f<<" "<<(remaining.empty()?"HIDDEN":"UNKNOWN")<<'\n';
        }else if(f>=59)positive(w,frame,remaining);
    }
    check(before==957,"missing pre-reveal population");
    std::cout<<"absenceSweep originallyUnknown="<<before<<" remaining="<<unknown
             <<" hiddenFrames="<<proved<<" unresolvedFrames="<<16-proved<<'\n';
}
} // namespace room::absence

int main()try{
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::cout<<std::setprecision(15);
    room::absence::run();
    std::cout<<"PASS absence controls; do not infer absence from a sample miss\n";
}catch(const std::exception& e){
    std::cerr<<"FAIL absence: "<<e.what()<<'\n';
    return 1;
}
