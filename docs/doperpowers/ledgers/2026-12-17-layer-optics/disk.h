// A quadratic fitted position has a quartic squared distance to a
// circular mask. Split on the same equation as the interval classifier.
// Restrict by the quadratic Bezier hull before isolating real roots.
struct Polynomial {
    array<double,5> c{};
    double value(double t,int n)const{
        double x=c[n];
        for(int j=n;j-->0;)x=x*t+c[j];
        return x;
    }
    int isolate(int n,double l,double h,array<double,5>& output,long& evals)const{
        while(n>0&&c[n]==0)--n;
        if(!n)return 0;
        if(n==1){
            double t=-c[0]/c[1];
            if(l<t&&t<h){output[0]=t;return 1;}
            return 0;
        }
        Polynomial derivative;
        for(int i=1;i<=n;i++)derivative.c[i-1]=i*c[i];
        array<double,5> cuts;
        int m=derivative.isolate(n-1,l,h,cuts,evals);
        cuts[m]=h;
        int count=0;
        double a=l,fa=value(a,n);++evals;
        for(int j=0;j<=m;j++){
            double b=cuts[j],fb=value(b,n);++evals;
            if(fa*fb<0){
                double left=a,right=b,f=fa;
                for(int k=0;k<37;k++){
                    double mid=(left+right)*.5,g=value(mid,n);++evals;
                    if(g==0){left=right=mid;break;}
                    if((g<0)==(f<0)){left=mid;f=g;}else right=mid;
                }
                output[count++]=(left+right)*.5;
            }else if(!fb&&j<m)output[count++]=b;
            a=b;fa=fb;
        }
        assert(count<=n);
        return count;
    }
};
struct DiskWork {long visits=0,solves=0,evals=0;};
void circles(Split& split,Poly x,Poly y,double a,double b,double r,DiskWork& w) {
    ++w.visits;
    x.c-=a;y.c-=b;
    double lo=split.times[0],hi=split.times[1];
    auto box=[&](Poly z){
        double p=z.at(lo),q=z.at(hi),t=2*z.at(.5*(lo+hi))-.5*(p+q);
        return pair{min({p,q,t}),max({p,q,t})};
    };
    auto [xmin,xmax]=box(x);auto [ymin,ymax]=box(y);
    if(sq(clamp(0.,xmin,xmax))+sq(clamp(0.,ymin,ymax))>sq(r))return;
    if(max(sq(xmin),sq(xmax))+max(sq(ymin),sq(ymax))<sq(r))return;
    ++w.solves;
    Polynomial p;
    p.c[0]=-sq(r);
    for(auto z:{x,y}) {
        p.c[0]+=sq(z.c);p.c[1]+=2*z.b*z.c;
        p.c[2]+=sq(z.b)+2*z.a*z.c;p.c[3]+=2*z.a*z.b;p.c[4]+=sq(z.a);
    }
    array<double,5> cuts;
    int n=p.isolate(4,lo,hi,cuts,w.evals);
    for(int j=0;j<n;j++)split.add(cuts[j]);
}
