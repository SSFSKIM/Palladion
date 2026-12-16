// Conditional sampling in the normals of two projected families.
struct Work {
    Cost cost;
    int groups=0, comparisons=0, selected=0, chords=0, residual=0, recoded=0, clipped=0;
};
struct Square {
    double a,b;
    explicit Square(V n):a(R*max(abs(n.x),abs(n.y))),b(R*min(abs(n.x),abs(n.y))){}
    double cdf(double x) const {
        if(x<=-a-b) return 0;
        if(x>=a+b) return 1;
        if(abs(x)<=a-b || b==0) return .5+x/(2*a);
        double tail=sq(a+b-abs(x))/(8*a*b);
        return x<0?tail:1-tail;
    }
    double inv(double u) const {
        if(min(u,1-u)>=b/(2*a)) return (2*u-1)*a;
        return copysign(a+b-sqrt(8*a*b*min(u,1-u)),u-.5);
    }
};
// Monotone deletion of sorted, disjoint intervals. Both the compressed
// coordinate and its generalized inverse take one binary search.
struct Skip {
    struct Gap { double lo,hi,at,lost; };
    vector<Gap> gaps;
    void add(double lo,double hi) {
        if(hi<=lo) return;
        assert(gaps.empty() || gaps.back().hi<=lo+1e-12);
        double offset=gaps.empty()?0:gaps.back().lost;
        gaps.push_back({lo,hi,lo-offset,offset+hi-lo});
    }
    double map(double x,Work& w) const {
        auto it=upper_bound(gaps.begin(),gaps.end(),x,[&](double a,Gap g){w.comparisons++;return a<g.lo;});
        if(it==gaps.begin()) return x;
        auto g=*prev(it);
        return max(g.at,x-g.lost);
    }
    double inv(double u,Work& w) const {
        auto it=upper_bound(gaps.begin(),gaps.end(),u,[&](double a,Gap g){w.comparisons++;return a<g.at;});
        return it==gaps.begin()?u:u+prev(it)->lost;
    }
};

struct Select {
    const Case& c;
    V p;
    int primary=-1,secondary=-1;
    bool finite=false;
    bool joint=false;
    struct RangeGroup {
        int index,first,end;
        double slope,offset,stretch,capSlope,capLo,capHi;
    };
    vector<RangeGroup> slices;
    V n{},t{},other{};
    Square square{{1,0,0}};
    Skip first,second;
    double mass=1;
    Select(const Case& scene,V receiver,int budget,Work& w,bool stable=false,bool coherent=false,bool together=false):c(scene),p(receiver) {
        if(!budget) return;
        struct Plan { int id,l,r; double score; bool clipped; };
        vector<Plan> order;
        for(int i=0;i<int(c.families.size());i++) {
            auto& f=c.families[i];
            w.groups++;
            V axis=f.normal();
            double z=f.z/H,origin=(1-z)*dot(axis,p);
            double reach=z*R*(abs(axis.x)+abs(axis.y));
            // A truncated slat cannot be treated as an infinite line.
            bool clipped=abs((1-z)*dot(f.tangent(),p))+reach>=f.half;
            if(clipped && !coherent) continue;
            int l=lower_bound(f.bars.begin(),f.bars.end(),origin-reach,
                [&](Span s,double x){ w.comparisons++; return s.second<x; })-f.bars.begin();
            int r=upper_bound(f.bars.begin(),f.bars.end(),origin+reach,
                [&](double x,Span s){ w.comparisons++; return x<s.first; })-f.bars.begin();
            if(l==r || r-l>budget) continue;
            // Crude projected coverage per query, not a point result.
            double width=f.bars[l].second-f.bars[l].first;
            double score=(r-l)*width/reach;
            // Prefer paying per chord for the sparser family. Pitch is
            // estimated once from authored endpoints, not receiver position.
            if(coherent) score=reach*f.bars.size()/(f.bars.back().second-f.bars.front().first);
            order.push_back({i,l,r,score,clipped});
        }
        if(!stable) sort(order.begin(),order.end(),[&](Plan a,Plan b){w.comparisons++;return a.clipped!=b.clipped?!a.clipped:a.score>b.score;});
        for(auto [i,l,r,score,clipped]:order) {
            if(r-l>budget || (clipped && primary<0)) continue;
            auto& f=c.families[i];
            V axis=f.normal();
            if(primary<0){
                primary=i; n=axis; t=f.tangent(); square=Square(n);
            } else if(abs(dot(t,axis))>1e-5) {secondary=i; other=axis; finite=clipped;}
            else continue;
            double z=f.z/H,origin=(1-z)*dot(axis,p);
            for(int j=l;j<r;j++) {
                auto [lo,hi]=f.bars[j];
                double a=(lo-origin)/z,b=(hi-origin)/z;
                if(i==primary) first.add(square.cdf(a),square.cdf(b));
                else second.add(a,b);
            }
            if(together) slices.push_back({i,l,r,0,0,0,0,0,0});
            w.selected+=r-l; budget-=r-l;
            if(secondary>=0) break;
        }
        if(together && secondary>=0) {
            // Sweep across both normals at once instead of almost parallel
            // to one family. Keep the two translated lists in sorted order.
            joint=true;
            t=unit(n+other*(dot(n,other)>=0?1.:-1.));
            n={t.y,-t.x,0}; other=t;
            square=Square(n);
            first.gaps.clear();second.gaps.clear();
            for(auto& group:slices){
                auto& f=c.families[group.index];
                double z=f.z/H;
                V u=f.normal(),v=f.tangent();
                group.stretch=1/(z*dot(t,u));
                group.slope=-dot(n,u)/dot(t,u);
                group.offset=-(1-z)*dot(p,u)*group.stretch;
                if(abs(dot(t,v))<1e-14) {
                    // Parallel to an end-cap plane. Full span required here.
                    assert(group.index==primary || !finite);
                    group.capLo=-3*R; group.capHi=3*R;
                } else {
                    group.capSlope=-dot(n,v)/dot(t,v);
                    group.capLo=(-f.half-(1-z)*dot(p,v))/(z*dot(t,v));
                    group.capHi=( f.half-(1-z)*dot(p,v))/(z*dot(t,v));
                    if(group.capLo>group.capHi) swap(group.capLo,group.capHi);
                }
            }
        }
        mass=clamp(first.map(1,w),0.,1.);
    }
    bool blocked(V light,bool conditioned,Work& w) const {
        for(int i=0;i<int(c.families.size());i++){
            if(conditioned && (i==primary || i==secondary)) continue;
            w.residual++;
            auto& f=c.families[i];
            V at=p+(light-p)*(f.z/H);
            if(abs(dot(at,f.tangent()))>f.half) continue;
            double q=dot(at,f.normal());
            // A lattice is a hint, not a contract. A checked bracket also
            // handles nonperiodic positions and roundoff at the endpoints.
            if(f.bars.size()>=3){
                int n=f.bars.size();
                double step=f.bars[1].first-f.bars[0].first;
                int j=int(clamp(floor((q-f.bars[0].first)/step),0.,double(n-1)));
                w.comparisons+=2;
                if(q>=f.bars[j].first && (j==n-1 || q<f.bars[j+1].first)){
                    w.comparisons++;
                    if(q<=f.bars[j].second) return true;
                    continue;
                }
            }
            auto it=lower_bound(f.bars.begin(),f.bars.end(),q,
                [&](Span s,double x){w.comparisons++;return s.second<x;});
            if(it!=f.bars.end() && it->first<=q) return true;
        }
        return c.rest.blocked(p,light-p,w.cost);
    }
    // Along a primary chord, a finite family's endpoint restriction
    // is a single interval in its normal coordinate, shared by all bars.
    void clip(double x,Skip& cut,Work& w) const {
        if(joint) {
            array<vector<Span>,2> list;
            for(int i:{0,1}) {
                auto& q=slices[i];
                auto& f=c.families[q.index];
                double dx=q.slope*x+q.offset;
                double low=q.capLo+q.capSlope*x,high=q.capHi+q.capSlope*x;
                for(int j=q.first;j<q.end;j++) {
                    auto [a,b]=f.bars[j];
                    double l=dx+q.stretch*a,h=dx+q.stretch*b;
                    if(l>h) swap(l,h);
                    w.clipped++;
                    l=max(l,low); h=min(h,high);
                    if(l<h) list[i].push_back({l,h});
                }
                if(q.stretch<0) reverse(list[i].begin(),list[i].end());
            }
            size_t i=0,j=0;
            double end=-3*R;
            while(i<list[0].size() || j<list[1].size()) {
                w.comparisons+=i<list[0].size() && j<list[1].size();
                auto [a,b]=j==list[1].size() || (i<list[0].size() && list[0][i]<list[1][j])
                           ?list[0][i++]:list[1][j++];
                cut.add(max(a,end),min(3*R,b));end=max(end,b);
            }
            return;
        }
        assert(finite);
        auto& f=c.families[secondary];
        auto v=f.tangent();
        double z=f.z/H,scale=z*dot(t,v)/dot(t,other);
        double center=(1-z)*dot(p,v)+z*x*dot(n,v)-scale*x*dot(n,other);
        if(scale==0){
            if(abs(center)<=f.half) cut=second;
            return;
        }
        double lo=(-f.half-center)/scale,hi=(f.half-center)/scale;
        if(lo>hi) swap(lo,hi);
        for(auto gap:second.gaps){
            w.clipped++;
            cut.add(max(gap.lo,lo),min(gap.hi,hi));
        }
    }
    double sample(double u,double v,V& light,Work& w) const {
        if(primary<0) {light={R*(2*u-1),R*(2*v-1),H};return 1;}
        if(mass==0) return 0;
        w.chords++;
        double x=square.inv(first.inv(u*mass,w));
        V origin=n*x;
        double lo=-3*R,hi=3*R;
        for(int k:{0,1}){
            double a=axis(origin,k),b=axis(t,k);
            if(abs(b)<1e-14) continue;
            double l=(-R-a)/b,h=(R-a)/b;
            lo=max(lo,min(l,h)); hi=min(hi,max(l,h));
        }
        assert(lo<hi);
        double y=lo+(hi-lo)*v,answer=mass;
        if(secondary>=0){
            double a=dot(origin,other),b=dot(t,other);
            double l=a+lo*b,h=a+hi*b;
            Skip cut;
            if(finite || joint) clip(x,cut,w);
            auto& active=(finite || joint)?cut:second;
            double start=active.map(l,w),end=active.map(h,w);
            if(start==end) return 0;
            answer*=clamp((end-start)/(h-l),0.,1.);
            y=(active.inv(start+v*(end-start),w)-a)/b;
        }
        light=origin+t*y+V{0,0,H};
        return answer;
    }
};
Result selected(const Case& c,const Site& site,int budget,int cap,uint32_t seed,Work& w) {
    Select sel(c,site.p,cap,w);
    int n=budget/(c.sharp?2:1);
    Result result;
    for(int pass=0;pass<(c.sharp?2:1);pass++){
        auto sx=mix(seed+2*pass),sy=mix(seed+2*pass+1);
        for(int i=0;i<n;i++) {
            double u=scramble(i,n,sx),v=scramble(reverseBits(i,n),n,sy);
            V l;
            double m=1;
            if(!pass && sel.primary>=0) m=sel.sample(u,v,l,w);
            else {
                if(c.mesh.sweep) swap(u,v);
                l=pass?V{site.warp[0].inv(u),site.warp[1].inv(v),H}:V{R*(2*u-1),R*(2*v-1),H};
            }
            // The warped specular proposal has no strip conditioning.
            if(!m || sel.blocked(l,!pass,w)) continue;
            if(!pass) result.vis+=m/n;
            double pdf=1/sq(2*R);
            if(c.sharp) pdf=.5*(pdf+site.warp[0].pdf(l.x)*site.warp[1].pdf(l.y));
            w.cost.brdf++;
            result.rgb=result.rgb+site.density(l-site.p)*(m/(budget*pdf));
        }
    }
    return result;
}
struct Extra {
    Stats stats;
    vector<double> groups,compare,selected,chords,residual,recoded,clipped;
    void add(Result v,Result b,Work w){
        stats.add(v,b,w.cost);
        groups.push_back(w.groups); compare.push_back(w.comparisons);
        selected.push_back(w.selected); chords.push_back(w.chords); residual.push_back(w.residual);recoded.push_back(w.recoded);clipped.push_back(w.clipped);
    }
    void print(string name) const {
        stats.print(name);
        cout<<"  strips";
        for(auto x:{&groups,&compare,&selected,&chords,&residual,&recoded,&clipped})
            cout<<" "<<accumulate(x->begin(),x->end(),0.)/x->size()<<" "<<pct(*x,.99);
        cout<<endl;
    }
};
int selectiveRun(){
    for(string name:{"contact","slot","wires","cross","grid","oblique","skew","finite","mixed","washer","glint","rim"}){
        auto c=makeCase(name,name=="glint" || name=="rim");
        vector<Extra> stats(7);
        Stats delta;
        for(int i=0;i<c.cols*c.rows;i++){
            auto site=c.site(i);
            auto a=dense(c.mesh,site,28657,17711,.21,.47);
            auto truth=dense(c.mesh,site,121393,75025,.77,.18);
            delta.add(a,truth,{});
            for(int j=0;j<128;j++){
                uint32_t seed=4*(i*128+j);
                for(int k=0;k<7;k++){
                    Work w;
                    Result r;
                    if(k<2) r=estimate(c.mesh,site,c.sharp,16,2,seed,w.cost,false,k==0?8:24);
                    else r=selected(c,site,k==3?64:16,k<4?0:k==4?4:k==5?8:16,seed,w);
                    if(k==2 && j==0) {
                        Cost cr;
                        auto z=estimate(c.mesh,site,c.sharp,16,0,seed,cr);
                        assert(length2(z.rgb-r.rgb)<1e-20 && z.vis==r.vis);
                    }
                    stats[k].add(r,truth,w);
                }
            }
        }
        cout<<name<<" triangles="<<c.mesh.t.size()<<" sharp="<<c.sharp<<"\n";
        delta.print("refDelta");
        int i=0;
        for(auto label:{"prefix8","prefix24","fast16","fast64","select4","select8","select16"})
            stats[i++].print(label);
    }
    return 0;
}

int selectiveCheck(){
    Work w;
    for(double angle:{0.,.031,.48,.785398163397,-2.912,1.5707963267948966}) {
        Square sq({cos(angle),sin(angle),0});
        for(int i=0;i<=256;i++) {
            double u=i/256.;
            assert(abs(sq.cdf(sq.inv(u))-u)<1e-12);
        }
    }
    Skip s;
    s.add(.2,.3); s.add(.5,.8);
    assert(abs(s.map(.75,w)-.4)<1e-12);
    assert(abs(s.inv(.43,w)-.83)<1e-12);
    Case shortBars=makeCase("finite");
    // At the origin the complete receiver footprint fits even the
    // shortened family. Offset far enough to cross a finite endpoint.
    Select conditioned(shortBars,{0,.4,0},16,w,false,true);
    assert(conditioned.finite && conditioned.secondary>=0);
    Select chord(shortBars,{0,.4,0},16,w,false,true,true);
    assert(chord.joint && chord.first.gaps.empty());
    Case grid=makeCase("grid");
    // Origin sees the full tangential extent. The two axes factor.
    double truth=1;
    for(auto& g:grid.families){
        double h=R*g.z/H,l=0;
        for(auto [a,b]:g.bars) l+=max(0.,min(h,b)-max(-h,a));
        truth*=1-l/(2*h);
    }
    Select select(grid,{},64,w);
    for(int j=0;j<256;j++){
        V p;
        double m=select.sample(rand01(2*j),rand01(2*j+1),p,w);
        assert(abs(m-truth)<1e-10 && !grid.mesh.blocked({},p,w.cost));
    }
    cout<<"aligned grid analytic mass "<<setprecision(12)<<truth<<"\n";
    int64_t classified=0,warped=0,residual=0;
    for(auto name:{"contact","slot","wires","cross","grid","mixed","washer","finite","oblique","skew","uneven"}) {
        auto c=makeCase(name);
        for(int i=0;i<60;i++) for(int cap:{0,4,8,16,64}) {
            V p=c.site(i).p;
            Work setup;
            Select sel(c,p,cap,setup,false,true,true);
            assert(setup.selected<=cap);
            for(int j=0;j<256;j++){
                double u=rand01(512*i+2*j),v=rand01(512*i+2*j+1);
                V l{R*(2*u-1),R*(2*v-1),H};
                assert(sel.blocked(l,false,w)==c.mesh.blocked(p,l-p,w.cost));
                classified++;
                double m=sel.sample(u,v,l,w);
                assert(m>=0 && m<=1+1e-12);
                if(!m) continue;
                assert(abs(l.x)<=R+1e-10 && abs(l.y)<=R+1e-10 && l.z==H);
                bool hit=sel.blocked(l,true,w);
                assert(hit==c.mesh.blocked(p,l-p,w.cost));
                warped++; residual+=hit;
            }
        }
    }
    cout<<"independent full point="<<classified<<" warped="<<warped<<" residual shadow="<<residual<<endl;
    return 0;
}
