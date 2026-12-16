#pragma once
// Coordinates below are in units of the emitter height above the surface.
// Estimate the first change of *lobe shape*, not just the smooth prefactor.
// See NOTES, experiment E. A separate numerical arm, not a replay of B/D.
namespace skew {
struct EdgeMoments {double mass,first,warp;};
struct Fit {
    Approx proxy;
    V q;
    double c,B,scale;
    Fit(const Site& s):proxy(s),q(proxy.v),c(s.view.z),scale(2*s.alpha) {
        double F=.04+.96*pow(1-c,5),z=sq(c)*(1-sq(s.alpha));
        B=4*c-.5*c*(1+z/(z+sq(s.alpha)))-2.4*sq(c)*pow(1-c,4)/F;
    }
    V delta(V d)const{
        double t=dot(q,d);
        return (d*t+q*((dot(d,d)-t*t)/sq(c)))*(.5*c);
    }
    V map(V d)const{return squash(d,q)/scale+V{0,0,1};}
    EdgeMoments edge(V a,V b)const {
        V e=b-a,u=map(a),v=map(b);
        double x=1/sqrt(dot(u,u)),y=1/sqrt(dot(v,v));
        V m=u*x,n=v*y;
        double sn=sqrt(length2(cross(m,n))),cs=dot(m,n);
        double I=sn<1e-12&&cs>0?1:atan2(sn,cs)/sn;
        double L=x*y*I;
        // Bernstein moments of 1/Q² in the projective parameter in which
        // both endpoints are unit vectors. Use sum/difference to avoid
        // cancellation on a chord passing close to the peak.
        double plus=.5*length2(m+n),minus=.5*length2(m-n);
        double p=(I+1)/plus;
        double k=minus<1e-5?1./3+minus*(2./15+minus*2./35):(I-1)/minus;
        double flux=.25*x*y*cross(delta(a*x+b*y)*p+delta(a*x-b*y)*k,e).z;
        double first=-.5*sq(scale)*cross(q,e).z*L/sq(sq(c));
        return {.5*cross(a,b).z*L,first,flux};
    }
    V displacement(V l)const{l.z=H;return (l-proxy.o)/H;}
};
#ifndef FIT_ONLY
struct Pair {V plain,gradient,full;};
Pair correct(const Boundary& edges,const Site& s) {
    if(edges.empty())return {};
    Fit fit(s);
    double mass=0,first=0,warp=0;
    for(auto e:edges) {
        auto term=fit.edge(fit.displacement(e.a),fit.displacement(e.b));
        mass+=term.mass;first+=term.first;warp+=term.warp;
    }
    auto& a=fit.proxy;
    V diffuse=a.diff*Moment(edges,a.p,H,{}).mass;
    auto rgb=[&](double corr){return diffuse+a.spec*((mass+corr)*sq(H));};
    return {rgb(0),rgb(fit.B*first),rgb((fit.B-2.5*fit.c)*first+warp)};
}
Boundary quad(const vector<Trap>& cells) {
    Boundary edges;
    for(auto t:cells) {
        V a{t.a,t.la,0},b{t.b,t.lb,0},c{t.b,t.hb,0},d{t.a,t.ha,0};
        edges.insert(edges.end(),{{a,b},{b,c},{c,d},{d,a}});
    }
    return edges;
}
int verify(bool omit) {
    double worst=0;
    int tests=0;
    for(double c:{.23,.55,.87})for(double alpha:{.008,.04,.23}){
        V v{sqrt(1-c*c),0,c};
        Site s{{},v,{},alpha};
        Fit fit(s);
        for(int i=0;i<96;i++) {
            V a{rand01(5*i)-.5,rand01(5*i+1)-.5,0};
            V b{rand01(5*i+2)-.5,rand01(5*i+3)-.5,0};
            if(i%5==0)b=a*(-1)+V{.0001,.00001,0};
            if(i%5==1)b=a+V{.0000001,.0000003,0};
            auto term=fit.edge(a,b);
            // Composite 2-point Gauss on the original affine parameter,
            // no angle formula and no endpoint normalization.
            double direct=0;
            constexpr int n=2048;
            for(int j=0;j<n;j++)for(double offset:{-.28867513459481287,.28867513459481287}){
                V d=a+(b-a)*((j+.5+offset)/n);
                direct+=cross(fit.delta(d),b-a).z/sq(length2(fit.map(d)))/(2*n);
            }
            worst=max(worst,abs(term.warp-direct));
            ++tests;
        }
    }
    cout<<scientific<<"edge tests "<<tests<<" max absolute error "<<worst<<endl;
    if(worst>1e-11)return 1;
    // At fixed scaled distance from the mirror, the relative residual
    // must tend to zero quadratically in lobe width, not linearly.
    for(double c:{.55,.85}) {
        double previous=0;
        for(double alpha:{.008,.004,.002,.001}) {
            V v{sqrt(1-c*c),0,c};
            Site s{{},v,{},alpha};
            Fit fit(s);
            V d=V{1.3,-.7,0}*alpha,g=fit.map(d);
            double Q=dot(g,g);
            double exact=s.density(fit.proxy.o+d*H-s.p).x/fit.proxy.spec.x;
            double rough=1/sq(Q);
            double factor=1+fit.B*dot(fit.q,d);
            if(!omit)factor-=4*dot(g,squash(fit.delta(d),fit.q))/(Q*fit.scale);
            double error=abs(rough*factor/exact-1);
            cout<<"c "<<c<<" alpha "<<alpha<<" raw "<<abs(rough/exact-1)<<" corrected "<<error<<endl;
            if(previous&&error>previous*.30){cerr<<"FAIL first-order error remains\n";return 1;}
            previous=error;
        }
    }
    cout<<fixed<<"PASS angle integral and shrinking-width check\n";
    return 0;
}
struct Stats {
    array<Scores,3> errors;
    Stat angles;
    void add(const Boundary& e,Site s,V hue,V ref,int i,bool kept,bool fresh) {
        auto p=correct(e,s);
        int k=0;
        for(auto val:{p.plain,p.gradient,p.full})
            errors[k++].record(lit(val,hue),ref,i,0,kept,fresh);
        angles.add(2*e.size());
    }
    void print(string label)const{
        cout<<label<<" n "<<angles.a.size()<<" angles avg/p99 "<<angles.avg()<<"/"<<angles.pct(.99)<<"\n";
        cout<<"method linearRMS codeRMS code99 codeMax adjErrRMS revealRMS negativeFrac\n";
        for(int k=0;k<3;k++)errors[k].print(array<string,3>{"plain","gradient","warp"}[k]);
        cout<<flush;
    }
};
int stress() {
    // Pure specular; sweep the mirror from inside to outside the emitter.
    // Independent obliquity and roughness. No diffuse term to mask negatives.
    Boundary square=quad({{-R,R,-R,-R,R,R}});
    for(double c:{.85,.55,.23})for(double alpha:{.024,.15}){
        Stats stats;
        Stat coarse;
        for(int j=0;j<45;j++){
            double x=4.4*j/44.;
            V view{sqrt(1-c*c),0,c};
            Site s{{x+H*view.x/c,.31,0},view,{},alpha};
            V truth=reference({},s,2048);
            coarse.add(norm(reference({},s,512)-truth));
            stats.add(square,s,{1,1,1},truth,0,j>0,false);
        }
        cout<<"cos "<<c<<" alpha "<<alpha<<" refDelta "<<coarse.rms()<<"\n";
        stats.print("off-peak");
    }
    return 0;
}
#endif
} // namespace skew
