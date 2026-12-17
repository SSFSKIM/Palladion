#pragma once
double quantile(double f) {
    double l=-1,r=1;
    for(int j=0;j<54;j++) {
        double m=(l+r)*.5;
        if((asin(m)+m*sqrt(1-m*m))/pi+.5<f) l=m;
        else r=m;
    }
    return (l+r)*.5;
}
struct Error {
    double ss=0,peak=0,delta=0,dp=0;
    int n=0,m=0;
    array<double,9> prev{};
    void add(double e,int x,int f) {
        ss+=e*e;peak=max(peak,abs(e));n++;
        if(f) {
            double d=e-prev[x+4];
            delta+=d*d;dp=max(dp,abs(d));m++;
        }
        prev[x+4]=e;
    }
    void print(string name) const {
        cout<<name<<" rms="<<sqrt(ss/n)<<" peak="<<peak
            <<" delta="<<sqrt(delta/m)<<" maxDelta="<<dp<<endl;
    }
};
double bounce(int f,int n,double d) {
    return d*(abs((f%(2*n))-n)-.5*n);
}
Strip moving(int f,int n,double step,double width,double lens,double centre) {
    double x=bounce(f,n,step);
    return {centre+x,width,bounce(f+1,n,step)-x,lens};
}
View shot(int k,int f) {
    if(!k) return {moving(f,1,-2,1,shift(1),0),{0,1,0,shift(2)}};
    if(k==1) return {moving(f,6,.875,.75,shift(1),.125),
                     moving(f+2,8,-.625,1.25,shift(4),-.375)};
    return {moving(f,4,-1.5,1.5,shift(1,.016),-.25),
            moving(f+1,6,1,.375,shift(4,.016),0)};
}
void run(int k,string label) {
    Bill bill,fixed;
    array<double,8> q;
    for(int i=0;i<8;i++) q[i]=quantile((i+.5)/8);
    array<int,8> perm{0,5,3,6,2,7,1,4};
    Error pin,exactLens,ordered,shuffled,product;
    double control=0,refine=0;
    int checks=0;
    for(int f=0;f<96;f++) for(int x=-4;x<=4;x++) {
        auto s=shot(k,f);
        double truth=joint(s,x,bill);
        require(truth>=-1e-9 && truth<=1+1e-9,"outside unit coverage");
        if((f==0 || f==1 || f==17 || f==51) && abs(x)<=1) {
            double a=dense(s,x,512),b=dense(s,x,1024);
            refine=max(refine,abs(a-b));control=max(control,abs(b-truth));
            ++checks;
        }
        double z=0,l=0,a=0,b=0,c=0;
        for(int i=0;i<8;i++) {
            // Full-frame left tick convention: 23,520,000 divisible by eight.
            double t=i/8.;
            z+=visible(s,x,t,0)/8;
            l+=joint(s.pose(t),x,fixed)/8;
            a+=visible(s,x,t,q[i])/8;
            b+=visible(s,x,t,q[perm[i]])/8;
            for(auto u:q) c+=visible(s,x,t,u)/64;
        }
        pin.add(z-truth,x,f);
        exactLens.add(l-truth,x,f);
        ordered.add(a-truth,x,f);
        shuffled.add(b-truth,x,f);
        product.add(c-truth,x,f);
        if(!k && f<2 && x==0)
            cout<<"lock f="<<f<<" truth="<<truth<<" exactLens="<<l<<" sorted="<<a
                <<" permuted="<<b<<" cartesian="<<c<<endl;
    }
    cout<<label<<" sites="<<pin.n<<" pairs="<<bill.pairs<<" roots="<<bill.roots<<" arcs="<<bill.arcs
        <<" slices="<<bill.slices<<" timeIntervals="<<bill.intervals<<" lensOnlyIntervals="<<fixed.intervals
        <<" controls="<<checks<<" direct="<<control<<" refine="<<refine<<endl;
    pin.print("pin8");
    exactLens.print("exactLens8");
    ordered.print("sorted8");
    shuffled.print("permuted8");
    product.print("cartesian64");
    require(control<2e-5 && refine<3e-5,"continuous control mismatch");
    if(!k) require(ordered.dp>.2 && product.dp<1e-8,"missing correlation change");
}
void suite() {
    run(0,"locked");
    run(1,"cross");
    run(2,"wide");
}
