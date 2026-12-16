// Separable emitter proposal in coordinates of the two families.
struct Marginal {
    double m,width;
    double F(double x) const {
        double d=x-m;
        return .5+.5*d/sqrt(d*d+width*width);
    }
    double inv(double u) const {
        assert(u>0 && u<1);
        return m+width*(u-.5)/sqrt(u*(1-u));
    }
    double pdf(double x) const {
        double t=sq(x-m)+sq(width);
        return .5*sq(width)/(t*sqrt(t));
    }
};
struct Guide {
    V n,t,o;
    Marginal a,b;
    Skip primary,secondary;
    double jac,lo,hi,available;
    bool radial;
    const Select& selection;
    // When the secondary normal is nearly parallel to the primary,
    // a fixed conditional width in that oblique coordinate is much too wide.
    Marginal conditional(double x) const {
        if(!radial) return b;
        // Match the peak of the normalized (1+y^2)^-2 conditional using
        // an invertible (1+y^2)^-3/2 density with scale pi/4.
        return {b.m+(x-a.m)*dot(n,o),abs(jac)*(numbers::pi/4)*hypot(a.width,x-a.m)};
    }
    Guide(const Select& sel,const Site& site,bool radial=false):radial(radial),selection(sel) {
        assert((!sel.finite && !sel.joint) || radial);
        n=sel.primary<0?V{1,0,0}:sel.n;
        t={-n.y,n.x,0};
        o=sel.secondary<0?t:sel.other;
        V center{site.warp[0].m,site.warp[1].m,0};
        a={dot(n,center),2*site.alpha*H};
        b={dot(o,center),2*site.alpha*H};
        jac=dot(t,o);
        double r=R*(abs(n.x)+abs(n.y));
        lo=a.F(-r);hi=a.F(r);
        for(auto g:sel.first.gaps)
            primary.add(a.F(sel.square.inv(g.lo)),a.F(sel.square.inv(g.hi)));
        if(radial) secondary=sel.second;
        else for(auto g:sel.second.gaps) secondary.add(b.F(g.lo),b.F(g.hi));
        available=max(0.,hi-lo-(primary.gaps.empty()?0:primary.gaps.back().lost));
    }
    Span chord(double x,Marginal given) const {
        double l=-3*R,h=3*R;
        for(int k:{0,1}){
            double origin=axis(n,k)*x,d=axis(t,k);
            if(abs(d)<1e-14) continue;
            double p=(-R-origin)/d,q=(R-origin)/d;
            l=max(l,min(p,q));h=min(h,max(p,q));
        }
        assert(l<h);
        double y=x*dot(n,o);
        return {given.F(y+jac*l),given.F(y+jac*h)};
    }
    double draw(double u,double v,V& light,Work& w) const {
        if(!available) return 0;
        double x=a.inv(primary.inv(lo+u*available,w));
        w.chords++;
        auto given=conditional(x);
        auto [l,h]=chord(x,given);
        Skip cut,clipped;
        if((selection.finite || selection.joint)) selection.clip(x,clipped,w);
        if(radial) for(auto gap:((selection.finite || selection.joint)?clipped:secondary).gaps){
            cut.add(given.F(gap.lo),given.F(gap.hi));
            w.recoded++;
        }
        auto& active=radial?cut:secondary;
        double start=active.map(l,w),end=active.map(h,w);
        if(start==end) return 0;
        double y=given.inv(active.inv(start+v*(end-start),w));
        light=n*x+t*((y-x*dot(n,o))/jac)+V{0,0,H};
        return available/(hi-lo)*((end-start)/(h-l));
    }
    double pdf(V l) const {
        double x=dot(n,l);
        auto given=conditional(x);
        auto [start,end]=chord(x,given);
        return a.pdf(x)/(hi-lo)*given.pdf(dot(o,l))*abs(jac/(end-start));
    }
};
Result guided(const Case& c,const Site& site,int budget,int cap,uint32_t seed,Work& w,bool split,bool radial=false,bool stable=false,bool coherent=false,bool joint=false) {
    Select sel(c,site.p,cap,w,stable,coherent,joint);
    Guide guide(sel,site,radial);
    int n=budget/2;
    Result result;
    for(int pass=0;pass<2;pass++) {
        auto sx=mix(seed+2*pass),sy=mix(seed+2*pass+1);
        for(int i=0;i<n;i++) {
            double u=scramble(i,n,sx),v=scramble(reverseBits(i,n),n,sy);
            V l;
            double m=pass?guide.draw(u,v,l,w):sel.sample(u,v,l,w);
            if(!m || sel.blocked(l,true,w)) continue;
            if(!pass) result.vis+=m/n;
            V d=l-site.p;
            double uniform=1/sq(2*R);
            if(!split) result.rgb=result.rgb+site.density(d)*(m/(n*(uniform+guide.pdf(l))));
            else {
                // Subtract the exact diffuse term and estimate the specular
                // term from its own proposal (no MIS).
                double r2=length2(d);
                V normal=unit(d/sqrt(r2)+site.view);
                double F=.04+.96*pow(1-dot(site.view,normal),5);
                V diff=site.base*((1-F)/numbers::pi*12*sq(H/r2));
                result.rgb=result.rgb+(pass?(site.density(d)-diff)/guide.pdf(l):diff/uniform)*(m/n);
            }
            w.cost.brdf++;
        }
    }
    return result;
}
int guideRun(bool radial=false){
    for(string name:{"clear","cross","grid","oblique","skew","finite","mixed","rim"}){
        auto c=makeCase(name,true);
        vector<Extra> stats(7);
        Stats delta;
        for(int i=0;i<60;i++){
            auto site=c.site(i);
            auto truth=dense(c.mesh,site,121393,75025,.77,.18);
            delta.add(dense(c.mesh,site,28657,17711,.21,.47),truth,{});
            for(int j=0;j<128;j++){
                uint32_t seed=4*(i*128+j);
                for(int k=0;k<7;k++){
                    Work w;
                    int n=k==1||k==3||k==6?64:16;
                    Result r=k<2?selected(c,site,n,0,seed,w):
                        guided(c,site,n,k<4?0:16,seed,w,k==5||(!radial && k==6),radial);
                    stats[k].add(r,truth,w);
                }
            }
        }
        cout<<name<<" triangles="<<c.mesh.t.size()<<" sharp=1\n";
        delta.print("refDelta");
        for(int i=0;i<7;i++)
            stats[i].print(array<string,7>{"point16","point64","marg16","marg64","mis16","split16",radial?"mis64":"split64"}[i]);
    }
    return 0;
}
int guideCheck(){
    Marginal f{.72,.21};
    assert(abs(f.F(.72)-.5)<1e-12);
    for(int i=1;i<1024;i++) {
        double u=i/1024.,x=f.inv(u);
        assert(abs(f.F(x)-u)<1e-12);
        assert(abs((f.F(x+1e-6)-f.F(x-1e-6))*5e5-f.pdf(x))<2e-8);
    }
    int rays=0;
    for(string name:{"clear","cross","grid","finite","skew","slot"}) {
        auto c=makeCase(name,true);
        Site site({0,name=="finite"?.4:0,0},true);
        Work w;
        Select sel(c,site.p,16,w,false,true,true);
        if(name=="finite") assert(sel.finite);
        Guide g(sel,site,true);
        // In emitter coordinates, a glint's conditional center cannot depend
        // on the strip basis. Its conditional width grows away from peak.
        double x=g.a.m+.3;
        auto test=g.conditional(x);
        V peak{site.warp[0].m,site.warp[1].m,0};
        assert(abs((test.m-x*dot(g.n,g.o))/g.jac-dot(peak,g.t))<1e-10);
        assert(test.width>g.conditional(g.a.m).width);
        constexpr int n=131072;
        double estimate=0;
        for(int i=0;i<n;i++){
            V l;
            double m=g.draw(scramble(i,n,11),scramble(reverseBits(i,n),n,17),l,w);
            if(m==0) continue;
            assert(m>0 && m<=1+1e-10 && abs(l.x)<=R+1e-10 && abs(l.y)<=R+1e-10);
            bool blocked=sel.blocked(l,true,w);
            assert(blocked==c.mesh.blocked(site.p,l-site.p,w.cost));
            rays++;
            if(!blocked) estimate+=m/g.pdf(l)/(n*sq(2*R));
        }
        double actual=dense(c.mesh,site,121393,75025,.77,.18).vis;
        cout<<name<<" density-corrected visibility "<<estimate<<" ref "<<actual<<endl;
        assert(abs(estimate-actual)<.01);
    }
    cout<<"guided point residual checks "<<rays<<endl;
    return 0;
}
