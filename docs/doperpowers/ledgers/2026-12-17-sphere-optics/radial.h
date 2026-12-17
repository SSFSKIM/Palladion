// Integrate visibility of a single exit order k over an orthographic
// radial footprint, rather than tracing all orders per quadrature point.
struct Strip {
    Scene center;
    V side;
    double width,cmax;
    explicit Strip(int f,double pixels):center(f,.03,0),width(pixels/512) {
        V n=heading(-.32+.69*f/(frames-1.),.003*sin(6.3*f/(frames-1.)));
        side=unit(cross(center.d,unit(cross(n,center.d))));
        cmax=sqrt(width*(2-width));
    }
    Orbit orbit(double c) const {
        Scene s=center;
        s.origin=s.target+side*(sqrt(1-c*c)*s.radius)-s.d*4.6;
        return Orbit(s);
    }
    Visible arcs()const {
        Orbit o(center);
        o.u=side;o.v=center.d;
        return Visible(o,center);
    }
};
struct Integration {
    long orders=0,branches=0,phaseTests=0,bisect=0,windows=0,fresnel=0,sky=0;
    double mass=0;
    void show()const{
        cout<<" orders "<<orders<<" monotone "<<branches<<" phaseBounds "<<phaseTests<<" bisections "
            <<bisect<<" lit "<<windows<<" fresnel "<<fresnel<<" sky "<<sky<<"\n";
    }
};
double phase(int k,double c){
    double delta=2*acos(sqrt(1-c*c)/ratio);
    return pi/2-2*asin(c)+k*delta;
}
double stationary(int k) {
    return k<2?2.:sqrt((sq(ratio)-1.)/(sq(double(k))-1.));
}
double weight(double c,int k) {
    double h=sqrt(sq(ratio)-1+c*c),r=sq(ratio)*c;
    double R=.5*(sq((c-h)/(c+h))+sq((r-h)/(r+h)));
    return (k?sq(1-R)*pow(R,k-1):R)*c/sqrt(1-c*c);
}
template<class Fn> void quad(double a,double b,Fn fn){
    for(auto [node,w]:{pair{.339981043584856,.652145154862546},pair{.861136311594053,.347854845137454}})
        for(int sign:{1,-1})fn((a+b+(b-a)*node*sign)*.5,(b-a)*w*.5);
}
double tailBound(const Strip& g,int n){
    double C=2*(1+sq(ratio))/sqrt(sq(ratio)-1);
    return 2500*2*C*pow(ratio/(4*n),3)/(g.width*(1-g.width));
}
double order(int k,const Strip& g,const Visible& v,int subdivisions,
             Integration& cost,bool omitTurn){
    if(!v.n)return 0;
    ++cost.orders;
    // A conservative outer support cut for deep orders; beyond it
    // R^(k-1) <= 1e-15. This is distinct from omitting orders k>n.
    double hi=k<2?g.cmax:min(g.cmax,(-log(1e-15)*ratio*.25)/(k-1));
    double contribution=0;
    auto run=[&](double a,double b){
        if(b<=a)return;
        ++cost.branches;
        double x=phase(k,a),y=phase(k,b);
        cost.phaseTests+=2;
        auto inverse=[&](double t){
            if(t<=min(x,y))return x<y?a:b;
            if(t>=max(x,y))return x<y?b:a;
            double l=a,h=b;
            for(int j=0;j<38;j++){
                double m=(l+h)*.5;++cost.bisect;
                if((phase(k,m)<t)==(x<y))l=m;else h=m;
            }
            return (l+h)*.5;
        };
        for(int j=0;j<v.n;j++){
            auto [l,h]=v.segments[j];
            int first=int(ceil((min(x,y)-h)/twopi)),last=int(floor((max(x,y)-l)/twopi));
            for(int n=first;n<=last;n++){
                double lo=inverse(l+n*twopi),end=inverse(h+n*twopi);
                if(lo>end)swap(lo,end);
                ++cost.windows;
                // Limit the range of the Fresnel exponent inside each piece.
                int parts=subdivisions*max(1,int(ceil((end-lo)*k*2)));
                for(int r=0;r<parts;r++)quad(lo+(end-lo)*r/parts,lo+(end-lo)*(r+1)/parts,
                    [&](double c,double w){++cost.fresnel;contribution+=weight(c,k)*w;});
            }
        }
    };
    double m=omitTurn?hi:min(hi,stationary(k));
    run(0,m);run(m,hi);
    return contribution/g.width;
}
V sky(const Strip& g,int parts,Integration& cost){
    V result;
    for(int i=0;i<parts;i++)quad(g.cmax*i/parts,g.cmax*(i+1)/parts,[&](double c,double w){
        ++cost.sky;
        result=result+g.orbit(c).smooth(g.center)*(w*c/(sqrt(1-c*c)*g.width));
    });
    return result;
}
V midpoint(const Strip& g,int n,Work& cost) {
    V total;
    for(int i=0;i<n;i++){
        double t=g.width*(i+.5)/n;
        auto o=g.orbit(sqrt(t*(2-t)));
        total=total+direct(g.center,o,o.cutoff(1e-10),cost);
    }
    return total/n;
}
int radial(bool broken) {
    // An arc above the minimum but below both endpoints. The two
    // illuminated intervals must not disappear in a single inverse.
    Strip witness(0,8);
    int k=17;
    double low=phase(k,stationary(k));
    auto v=witness.arcs();v.n=1;v.segments[0]={low+.004,low+.011};
    Integration test;
    double a=order(k,witness,v,4,test,broken),b=0;
    for(int i=0;i<262144;i++) {
        double t=witness.width*(i+.5)/262144,c=sqrt(t*(2-t));
        if(phase(k,c)>low+.004&&phase(k,c)<low+.011)
            b+=weight(c,k)*sqrt(1-c*c)/c/262144;
    }
    cout<<"two images "<<a<<" midpoint "<<b<<endl;
    if(abs(a-b)>2e-7){cerr<<"FAIL lost fold in exit order 17\n";return 1;}
    for(double width:{.25,1.,8.}) {
        array<Stats,7> stats;
        Integration fast,dense;
        Work c0,c1;
        int n=0;
        for(int f=0;f<frames;f++){
            Strip s(f,width);auto visible=s.arcs();
            n=32;
            while(tailBound(s,n)>.00025)n+=32;
            double base=0,higher=0,extended=0,shortSeries=0;
            for(int j=0;j<=2*n;j++){
                if(j<=n)base+=order(j,s,visible,1,fast,false);
                double step=order(j,s,visible,4,dense,false);
                extended+=step;
                if(j<=n)higher+=step;
                if(j<=64)shortSeries+=step;
            }
            V common=sky(s,8,dense);
            V approx=sky(s,2,fast)+s.center.bright*base;
            V reference=common+s.center.bright*extended;
            V fixed=common+s.center.bright*higher;
            V clipped=common+s.center.bright*shortSeries;
            V small=midpoint(s,512,c0),large=midpoint(s,4096,c1);
            stats[0].add(approx,fixed,f);
            stats[1].add(fixed,reference,f);
            stats[2].add(clipped,reference,f);
            stats[3].add(approx,reference,f);
            stats[4].add(small,reference,f);
            stats[5].add(large,reference,f);
            stats[6].add(small,large,f);
            assert(rms(reference-fixed)<tailBound(s,n)+1e-8);
        }
        cout<<"width "<<fixed<<width<<" n "<<n<<" lateBound "<<scientific<<tailBound(Strip(0,width),n)
            <<" outerBound "<<n*2500*1e-15<<" deepBound "<<tailBound(Strip(0,width),2*n)<<"\n";
        cout<<"method linearRMS maxLinear packedRMS peak adjRMS wrong\n";
        for(int j=0;j<7;j++)stats[j].print(array<string,7>{
            "quadrature","lateOrders","first64","interval","mid512","mid4096","midDelta"}[j]);
        cout<<"interval";fast.show();
        cout<<"reference";dense.show();
        cout<<"mid512 directions "<<c0.directions<<" mid4096 "<<c1.directions<<endl;
    }
    return 0;
}
