// One graph for the entire moving gap pair. The gap widths are affine
// functions of one integer offset. Merge only equal coefficients.
// Each edge advances exactly one event layer, so keep two value frontiers.
struct Key {
    State state;
    int delta,level;
    auto operator<=>(const Key&)const=default;
    State at(int offset)const{State s=state;s.air+=delta*offset;return s;}
};
struct Symbolic {
    struct Step {Key key;int transmit=-1,reflect=-1;};
    vector<Step> steps;
    vector<int> begin;
    int peak=0;
    long comparisons=0,lowerTests=0;
    static int offset(int f){return Stack(f,0,2).mm[1]-53;}
    void build(int cap) {
        Stack base(0,0,1);
        // Track-wide lower envelopes, one per pose; no input-only bounds
        // from already rendered rays or assumed frame order.
        struct Limit {double x=wall,air=1e6,glass=1e6;};
        array<Limit,F> limit;
        for(int f=0;f<F;f++)for(int i=0;i<S;i++){
            Ray r(f,i);Optics o(r);
            auto& m=limit[f];
            m.x=min(m.x,r.start.x);m.air=min(m.air,o.air.x);m.glass=min(m.glass,o.glass.x);
        }
        auto cmp=[&](Key a,Key b){++comparisons;return a<b;};
        map<Key,int,decltype(cmp)> ids(cmp);
        auto insert=[&](Key key){
            auto [p,fresh]=ids.emplace(key,int(steps.size()));
            if(fresh)steps.push_back({key});
            return p->second;
        };
        insert({first,0,0});
        begin.push_back(0);
        for(int k=0;k<int(steps.size());k++) {
            Key key=steps[k].key;
            auto s=key.state;
            if(key.level==int(begin.size()))begin.push_back(k);
            if(s.i<0||s.i>=N)continue;
            bool visible=false;
            for(int f=0;f<F;f++) {
                ++lowerTests;
                auto m=limit[f];
                if(m.x+unitLength*(m.air*key.at(offset(f)).air+m.glass*s.glass)<=wall+1e-10){
                    visible=true;break;
                }
            }
            if(!visible)continue;
            if(int(steps.size())+2>cap){steps.clear();begin.clear();return;}
            auto successor=[&](int d){
                int j=min(s.i,s.i+d);
                return insert({advance(s,d,base),key.delta+(j==1)-(j==3),key.level+1});
            };
            int t=successor(s.sign),r=successor(-s.sign);
            steps[k].transmit=t;steps[k].reflect=r;
        }
        begin.push_back(int(steps.size()));
        for(int j=1;j<int(begin.size());j++)peak=max(peak,begin[j]-begin[j-1]);
    }
    long capacity()const{return steps.capacity()*sizeof(Step)+begin.capacity()*sizeof(int);}
};
struct Frontier {
    const Symbolic& graph;
    // Path reachability and mix bits, independent across rays. Do not
    // propagate weights: each parent accumulates in the tree's own order.
    vector<uint64_t> live,split;
    vector<V> a,b;
    long visits=0,scans=0,high=0,loads=0;
    explicit Frontier(const Symbolic& g):graph(g),live((g.steps.size()+63)/64),
        split(live.size()),a(g.peak),b(g.peak){}
    long scratch()const{return live.capacity()*16+(a.capacity()+b.capacity())*sizeof(V);}
    template<class Func>
    void eachLive(int j,Func fn) {
        int l=graph.begin[j],h=graph.begin[j+1];
        for(int i=l>>6;i<=(h-1)>>6;i++){
            ++scans;
            auto m=live[i];
            if(64*i<l)m&=(~0ULL)<<(l-64*i);
            if(64*(i+1)>h)m&=(1ULL<<(h-64*i))-1;
            while(m) {
                int k=64*i+countr_zero(m);
                m&=m-1;fn(k);
            }
        }
    }
    V run(Evaluation& e,int f) {
        if(graph.steps.empty())return e.tree(first);
        fill(live.begin(),live.end(),0);
        fill(split.begin(),split.end(),0);
        live[0]=1;
        int depth=0;
        int d=Symbolic::offset(f);
        for(int j=0;j+1<int(graph.begin.size());j++) {
            bool more=false;
            int width=0;
            eachLive(j,[&](int k){
                auto& node=graph.steps[k];++visits;++width;
                auto s=node.key.at(d);
                if(s.i<0||s.i>=N)return;
                auto p=e.optics.at(e.ray,s);
                if(p.x>=wall||e.scene.decal(s.i,p))return;
                assert(node.transmit>=0);
                split[k>>6]|=1ULL<<(k&63);
                for(int id:{node.transmit,node.reflect}) {
                    assert(id>=graph.begin[j+1]&&id<graph.begin[j+2]);
                    live[id>>6]|=1ULL<<(id&63);
                }
                more=true;
            });
            high=max(high,long(width));
            depth=j;if(!more)break;
        }
        auto r=e.optics.R;
        for(int j=depth;j>=0;--j){
            eachLive(j,[&](int k){
                const auto& node=graph.steps[k];++loads;
                V& v=a[k-graph.begin[j]];
                if(split[k>>6]&(1ULL<<(k&63))){
                    int base=graph.begin[j+1];
                    v=b[node.transmit-base]*(1-r)+b[node.reflect-base]*r;
                }else{
                    auto s=node.key.at(d);
                    bool done=terminal(e.scene,s,e.optics.at(e.ray,s),e.optics,v,e.w);
                    assert(done);
                }
            });
            swap(a,b);
        }
        return b[0];
    }
};
// Independently tilted middle plate. Two faces stay parallel to one
// another, not to the other plates. Use world intersection and full
// vector Snell directions. Small slopes keep event order; assert it.
struct Tilt {
    const Stack& scene;
    double slope;
    Trace model;
    long total=0,tir=0;
    double cut=0;
    Tilt(const Stack& s,double a):scene(s),slope(a),model(s){}
    V run(int i,V p,V d,int turns=0,double weight=1) {
        ++total;
        if(weight<cut)return {};
        assert(turns<90&&d.x>0);
        double k=i==2||i==3?slope:0;
        V n=unit({-k,0,1});
        double z=i<0?-ds:i>=N?model.z.back()+ds:model.z[i];
        // Plane: z(x) = z_i + k(x-.34).
        double t=(z+k*(p.x-.34)-p.z)/(d.z-k*d.x);
        assert(t>=-1e-12);
        V q=p+d*t;
        if(q.x>=wall)return {};
        if(i<0||i>=N)return scene.exitLight(i>=N,q);
        if(scene.decal(i,q))return scene.surface(i);
        int sign=d.z>0?1:-1;
        if(sign>0)n=n*(-1);
        double a=-dot(d,n);
        bool in=sign>0?(i%2!=0):(i%2==0);
        double firstIndex=in?indexOfGlass:1,secondIndex=in?1:indexOfGlass;
        double r=firstIndex/secondIndex,s=1-r*r*(1-a*a);
        V bounce=unit(d+n*(2*a));
        assert(a>0&&bounce.z*sign<0);
        if(s<=0){++tir;return run(i-sign,q,bounce,turns+1,weight);}
        double b=sqrt(s);
        V thru=unit(d*r+n*(r*a-b));
        assert(thru.z*sign>0);
        double R=.5*(sq((a-r*b)/(a+r*b))+sq((r*a-b)/(r*a+b)));
        V tcolor=run(i+sign,q,thru,turns+1,weight*(1-R)),rcolor=run(i-sign,q,bounce,turns+1,weight*R);
        return tcolor*(1-R)+rcolor*R;
    }
};
int frontier(bool fail) {
    Symbolic graph,limited;
    graph.build(65536);limited.build(32);
    assert(limited.steps.empty()&&!graph.steps.empty());
    Frontier evaluator(graph),fallback(limited);
    cout<<"symbolic nodes "<<graph.steps.size()<<" levels "<<graph.begin.size()-1<<" maxWidth "<<graph.peak
        <<" capacity "<<graph.capacity()<<" lane "<<evaluator.scratch()<<" compares "<<graph.comparisons
        <<" lowerTests "<<graph.lowerTests<<" refused32 "<<limited.comparisons<<"\n";
    long exact=0,full=0,fallbackNodes=0;
    int tilted=0;
    Stats tilt,small;
    double check=0;
    for(int edit:{0,1,2})for(int f=0;f<F;f++)for(int i=0;i<S;i++) {
        Stack stack(f,edit,2);
        Evaluation ray(stack,i),fresh(stack,i);
        V a=evaluator.run(ray,f),b=fresh.tree(first);
        assert(same(a,b)&&same(code(a),code(b)));
        full+=fresh.w.nodes;++exact;
        if(i==0) {
            Evaluation retry(stack,i);
            assert(same(b,fallback.run(retry,f)));
            fallbackNodes+=retry.w.nodes;
        }
        if(edit)continue;
        double k=.006+.004*sin(.33*f);
        Tilt foil(stack,k),tiny(stack,k*.1);
        V ref=foil.run(0,ray.ray.start,ray.ray.d);
        auto fine=tiny.run(0,ray.ray.start,ray.ray.d);
        if(fail&&!same(code(a),code(ref))){
            cerr<<"FAIL unverified tilt f="<<f<<" i="<<i<<" code "<<sqrt(length2(code(a)-code(ref))/3)<<"\n";
            return 1;
        }
        Counters w;w.nodes=foil.total;tilt.add(a,ref,w,f,i);
        w.nodes=tiny.total;small.add(a,fine,w,f,i);
        ++tilted;
        if(i==0){
            Tilt level(stack,0);
            auto t=level.run(0,ray.ray.start,ray.ray.d);
            check=max(check,sqrt(length2(t-b)/3));
        }
    }
    cout<<"exact "<<exact<<" tree "<<full<<" front "<<evaluator.visits<<" back "<<evaluator.loads
        <<" maskScans "<<evaluator.scans<<" maxActive "<<evaluator.high<<" fallbackNodes "<<fallbackNodes
        <<" tilted "<<tilted<<" zeroTiltDelta "<<check<<"\n";
    cout<<"parallelVs linearRMS codeRMS peak adjacent wrong referenceVisits maxVisits\n";
    tilt.print("slope.006");small.print("slope.0006");
    return check<1e-9?0:1;
}
