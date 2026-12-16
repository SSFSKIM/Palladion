// The camera dollies during exposure (fixed rotation over a single
// shutter, rotates between frames). A narrow front reflection moves too.
// For each reachable state compute the first future sample that could
// change its colour. This is a certificate for that state, not a proof
// about a neighbouring pixel or an exposure with a different time grid.
constexpr double travel=.079;
struct Held {
    V color;
    int until=-1;
};
struct Tally {long nodes=0,reads=0,roots=0,thresholds=0,maxActive=0;};
struct Events {
    const Lattice& graph;
    const Stack& start;
    Ray ray;
    Optics optics;
    vector<Held> cache;
    int steps;
    bool broken;
    Tally w;
    Events(const Lattice& g,const Stack& s,int i,int n,bool foil):
        graph(g),start(s),ray(s.time,i),optics(ray),cache(g.nodes.size()),steps(n),broken(foil){}
    Held sample(int id,int j,Stack& s,const Ray& r) {
        auto& h=cache[id];
        if(j<h.until){++w.reads;return h;}
        ++w.nodes;
        const auto& node=graph.nodes[id];
        auto state=node.state;
        V p=optics.at(r,state),base=optics.at(ray,state);
        h.until=steps;
        // Reachability or a piecewise-constant source can only change
        // at one of these roots. Inspect the two adjacent samples too
        // rather than trusting rounded roots on exact boundaries.
        auto watch=[&](double x,double slope) {
            ++w.thresholds;
            double root=steps*(.5-x/slope)-.5;
            if(root>=j-1&&root<=steps+1)
                h.until=min(h.until,max(j+1,int(floor(root))-1));
        };
        auto strip=[&](double x,double width,double velocity) {
            watch(x-width,velocity);watch(x+width,velocity);
        };
        auto disk=[&](double x,double y,double radius) {
            if(abs(y)<radius)strip(x,sqrt(sq(radius)-sq(y)),travel);
        };
        int i=state.i;
        if(i<0||i>=N){
            V q=base+optics.air*ds;
            watch(q.x-wall,travel);
            if(i<0){
                if(!broken)strip(q.x-.495-.107*sin(.36*s.time)-q.y*.34,s.thin?.0008:.019,travel+.055);
            }else{
                strip(q.x-.43-.14*cos(.34*s.time),.029,travel);
                disk(q.x-.60,q.y-.027,.038);
            }
        }else{
            watch(base.x-wall,travel);
            if(i==2&&abs(base.y)<.06)
                strip(base.x-.263-.113*sin(.34*s.time)-(s.edit==2?.053:0)+.27*base.y,.014,travel-.041);
            if(i==4)disk(base.x-.46+.062*cos(.48*s.time),base.y-.005,.041);
        }
        Counters discard;
        if(terminal(s,state,p,optics,h.color,discard))return h;
        assert(node.transmit>=0&&node.reflect>=0);
        auto a=sample(node.transmit,j,s,r);
        auto b=sample(node.reflect,j,s,r);
        h.until=min({h.until,a.until,b.until});
        h.color=a.color*(1-optics.R)+b.color*optics.R;
        return h;
    }
    V integrate(vector<V>* audit=nullptr){
        V sum;
        for(int i=0;i<steps;){
            Ray r=ray;
            Stack s=start;
            s.shutter=(i+.5)/steps-.5;
            r.start.x+=travel*s.shutter;
            auto h=sample(0,i,s,r);
            assert(h.until>i&&h.until<=steps);
            ++w.roots;
            for(;i<h.until;i++){
                if(audit)audit->push_back(h.color);
                // No multiplication by a run length: preserve the exact
                // original order, including the exposure accumulation.
                sum=sum+h.color;
            }
        }
        return sum/steps;
    }
};
struct Workline {
    long nodes=0,hits=0,roots=0,probes=0,peak=0;
    void add(Tally t){
        nodes+=t.nodes;hits+=t.reads;roots+=t.roots;probes+=t.thresholds;
        peak=max(peak,t.nodes);
    }
    void print(string label){
        cout<<label<<" "<<nodes<<" "<<hits<<" "<<roots<<" "<<probes<<" "<<peak<<"\n";
    }
};
int ghost(bool broken) {
    for(bool thin:{false,true}) {
        Lattice graph;
        for(int f=0;f<F;f++)for(int i=0;i<S;i++) {
            Ray r(f,i);r.start.x-=travel*.5;graph.include(r);
        }
        graph.build(Stack(0,0,0));
        assert(!graph.nodes.empty());
        Solver memo(graph);
        constexpr int fine=2048;
        int checks=0;
        array<Stats,4> quality;
        array<Workline,7> cost;
        for(int f=0;f<F;f++)for(int i=0;i<S;i++){
            Stack s(f,0,0);s.thin=thin;
            auto ordinary=[&](int n,int arm,vector<V>* compare=nullptr){
                V sum;Tally t;
                for(int j=0;j<n;j++){
                    Stack a=s;
                    a.shutter=(j+.5)/n-.5;
                    Evaluation e(a,i);
                    e.ray.start.x+=travel*a.shutter;
                    auto v=memo.run(e);
                    if(compare) {
                        if(!same((*compare)[j],v)) {
                            cerr<<"FAIL stale source "<<thin<<" frame "<<f<<" site "<<i<<" step "<<j<<"\n";
                            return V{-1,-1,-1};
                        }
                        ++checks;
                    }
                    sum=sum+v;t.nodes+=e.w.nodes;t.reads+=e.w.hits;++t.roots;
                }
                cost[arm].add(t);
                return sum/n;
            };
            vector<V> samples;
            Events event(graph,s,i,fine,broken);
            V value=event.integrate(&samples);
            cost[3].add(event.w);
            V truth=ordinary(fine,2,&samples);
            if(truth.x<0)return 1;
            assert(same(value,truth)&&same(code(value),code(truth)));
            // A coprime grid/phase sensitivity check, event accelerated.
            Events check(graph,s,i,8191,false);
            V high=check.integrate();
            cost[4].add(check.w);
            quality[0].add(truth,high,{},f,i);
            quality[1].add(ordinary(8,0),high,{},f,i);
            quality[2].add(ordinary(64,1),high,{},f,i);
            for(int k=0;k<2;k++) {
                int n=k?64:8;
                Events exact(graph,s,i,n,false);
                V v=exact.integrate();
                cost[k+5].add(exact.w);
                V base;
                for(int j=0;j<n;j++) {
                    Stack a=s;a.shutter=(j+.5)/n-.5;
                    Evaluation e(a,i);e.ray.start.x+=travel*a.shutter;
                    base=base+memo.run(e);
                }
                assert(same(base/n,v));
            }
        }
        cout<<"thin "<<thin<<" states "<<graph.nodes.size()<<" cmp "<<graph.compares
            <<" sharedCapacity "<<graph.nodes.capacity()*sizeof(Node)
            <<" cachePerRay "<<graph.nodes.size()*sizeof(Held)<<" sampleChecks "<<checks<<"\n";
        cout<<"method nodes cached roots thresholds maxNodesPerRay\n";
        for(int i=0;i<7;i++)cost[i].print(array<string,7>{"fresh8","fresh64","fresh2048","event2048","event8191","event8","event64"}[i]);
        cout<<"method linearRMS codeRMS peak adjacent wrong\n";
        for(int i=0;i<3;i++)quality[i].print(array<string,3>{"refDelta","fresh8","fresh64"}[i]);
        cout<<flush;
    }
    return 0;
}
