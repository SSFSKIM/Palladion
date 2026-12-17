// Compile radial energy once in angular order. Linearizing the angle
// density on a uniform grid smears caustics. Instead subdivide where the
// cumulative mass departs from a line, in the smooth incidence parameter.
struct Knot {double angle,mass;};
struct Event {double angle,slope;};
struct Meter {
    long phase=0,weights=0,leaves=0,sort=0,bisect=0,queries=0,deep=0,cap=0;
};
struct Book {
    vector<Knot> curve;
    Z h1{},h2{};
    double total=0;
    double lookup(double t,Meter& cost) const {
        ++cost.queries;
        double cycles=floor(t/twopi);
        t-=cycles*twopi;
        auto after=upper_bound(curve.begin(),curve.end(),t,[&](double a,Knot k){
            ++cost.bisect;return a<k.angle;
        });
        if(after==curve.end())return (cycles+1)*total;
        assert(after!=curve.begin());
        auto [x,m]=*(after-1);
        return cycles*total+m+(after->mass-m)*((t-x)/(after->angle-x));
    }
    double transfer(const Visible& v,Meter& w) const {
        double sum=0;
        for(int i=0;i<v.n;i++){
            auto [a,b]=v.segments[i];
            sum+=lookup(b,w)-lookup(a,w);
        }
        return sum;
    }
    V smooth(const Strip& g)const{
        Z x{dot(g.side,g.center.axis),-dot(g.center.d,g.center.axis)};
        return V{.065,.12,.25}+V{.035,.044,.042}*real(x*h1)+V{.42,.19,.11}*(.5*(norm(x)+real(x*x*h2)));
    }
};
struct Compiler {
    const Strip& g;
    Meter cost;
    vector<Event> events;
    double tolerance;
    double mass(int k,double l,double h) {
        double value=0;
        quad(l,h,[&](double c,double w){++cost.weights;value+=w*weight(c,k);});
        return value/g.width;
    }
    double psi(int k,double x) {++cost.phase;return phase(k,x);}
    void segment(double a,double b,double amount) {
        if(a>b)swap(a,b);
        double width=b-a;
        ++cost.leaves;
        if(width<=1e-13){++cost.cap;return;}
        double slope=amount/width;
        a-=twopi*floor(a/twopi);
        b=a+width;
        while(b>twopi){
            events.push_back({a,slope});events.push_back({twopi,-slope});
            b-=twopi;a=0;
        }
        events.push_back({a,slope});events.push_back({b,-slope});
    }
    void fit(int k,double l,double h,double a,double b,double eps,int level=0) {
        cost.deep=max(cost.deep,long(level));
        double m=(l+h)*.5,x=psi(k,m);
        double u=mass(k,l,m),v=mass(k,m,h);
        double z=u+v;
        double err=abs(b-a)<1e-14?z:abs(u-z*((x-a)/(b-a)));
        // Also test two quarter knots: a symmetric S curve fools a
        // midpoint test. Use absolute errors of *partial* interval masses.
        if(err<eps&&z>eps&&abs(b-a)>=1e-14) {
            double p=(l+m)*.5,q=(m+h)*.5;
            err=max({err,abs(mass(k,l,p)-z*((psi(k,p)-a)/(b-a))),
                         abs(mass(k,q,h)-z*((b-psi(k,q))/(b-a)))});
        }
        if(level<28&&(err>eps||(h-l)*k>.40)) {
            fit(k,l,m,a,x,eps,level+1);fit(k,m,h,x,b,eps,level+1);
        } else segment(a,b,z);
    }
    Book compile(int orders) {
        Book book;
        for(int k=0;k<=orders;k++){
            double h=k<2?g.cmax:min(g.cmax,(-log(1e-15)*ratio*.25)/(k-1));
            double s=min(h,stationary(k));
            double eps=tolerance/pow(1.+k,1.2);
            fit(k,0,s,psi(k,0),psi(k,s),eps);
            if(s<h)fit(k,s,h,psi(k,s),psi(k,h),eps);
        }
        events.push_back({0,0});events.push_back({twopi,0});
        sort(events.begin(),events.end(),[&](Event x,Event y){
            ++cost.sort;return x.angle<y.angle;
        });
        long double integral=0,slope=0;
        double last=0;
        for(size_t i=0;i<events.size();){
            double a=events[i].angle;
            integral+=(a-last)*slope;
            book.curve.push_back({a,double(integral)});
            while(i<events.size()&&events[i].angle==a)slope+=events[i++].slope;
            last=a;
        }
        book.total=double(integral);
        // Smooth harmonic transport shares the same footprint.
        for(int i=0;i<8;i++)quad(i*g.cmax/8,(i+1)*g.cmax/8,[&](double c,double w){
            auto o=g.orbit(c);
            Z r=polar(1.,pi/2-2*asin(c));
            double v=w*c/(g.width*sqrt(1-c*c));
            book.h1+=v*r*o.harmonic(o.z);
            book.h2+=v*r*r*o.harmonic(o.z*o.z);
        });
        return book;
    }
};
struct Flat {
    vector<double> cdf;
    double total;
    explicit Flat(const Book& b):cdf(b.curve.size()),total(b.total){
        Meter unused;
        for(size_t j=0;j<cdf.size();j++)cdf[j]=b.lookup(twopi*j/(cdf.size()-1),unused);
    }
    double value(double x)const{
        double turn=floor(x/twopi);
        x=(x-turn*twopi)/twopi*(cdf.size()-1);
        auto i=min(cdf.size()-2,size_t(x));
        return turn*total+cdf[i]+(cdf[i+1]-cdf[i])*(x-i);
    }
    double transfer(const Visible& v)const{
        double p=0;
        for(int i=0;i<v.n;i++)p+=value(v.segments[i].h)-value(v.segments[i].l);
        return p;
    }
};
struct Test {
    Stats adaptive,uniform;
    Meter hot;
    Integration ref;
    double worst=0;
    void sample(const Book& table,const Flat& flat,const Strip& g,Visible v,int index,int n) {
        double sum=0;
        for(int k=0;k<=2*n;k++)sum+=order(k,g,v,4,ref,false);
        V truth=sky(g,8,ref)+g.center.bright*sum;
        auto a=table.smooth(g);
        double m=table.transfer(v,hot),u=flat.transfer(v);
        worst=max(worst,abs(sum-m));
        adaptive.add(a+g.center.bright*m,truth,index);
        uniform.add(a+g.center.bright*u,truth,index);
    }
    void show(string name)const{
        cout<<name<<" endpoints "<<hot.queries<<" comparisons "<<hot.bisect
            <<" maxMassErr "<<scientific<<worst<<"\n";
        adaptive.print("adaptive");uniform.print("uniform");ref.show();
    }
};
int table() {
    for(double width:{1.,8.}){
        Strip original(0,width);
        int n=32;while(tailBound(original,n)>.00025)n+=32;
        for(double eps:{1e-6,1e-8}) {
            Compiler c{original,{}, {},eps};
            auto profile=c.compile(n);
            Flat flat(profile);
            auto& m=c.cost;
            cout<<"width "<<width<<" tolerance "<<scientific<<eps<<" cutoff "<<n
                <<" massError "<<abs(1-profile.total)<<" knots "<<profile.curve.size()
                <<" bytes "<<profile.curve.size()*sizeof(Knot)+2*sizeof(Z)+sizeof(double)
                <<" coldEventsB "<<c.events.capacity()*sizeof(Event)<<" depth "<<m.deep<<" tiny "<<m.cap
                <<" phases "<<m.phase<<" weights "<<m.weights<<" sort "<<m.sort<<"\n";
            assert(abs(1-profile.total)<1e-5);
            Test motion,folded;
            for(int f=0;f<frames;f++){
                Strip scene(f,width);
                motion.sample(profile,flat,scene,scene.arcs(),f,n);
            }
            // Slide an arc endpoint across the fold with the other
            // endpoint below it. The narrow edge approaches from both
            // sides and never depends on the table spacing.
            int k=width==1?22:9;
            double fold=phase(k,stationary(k));
            for(int j=0;j<101;j++){
                auto v=original.arcs();
                double b=fold+(.0000031*(j-49.43));
                v.n=1;v.segments[0]={b-.0004,b};
                folded.sample(profile,flat,original,v,j,n);
            }
            motion.show("motion");folded.show("fold");cout<<flush;
        }
    }
    return 0;
}
