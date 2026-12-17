// A tilted plate destroys the parallel stack's future-state identity.
// For fixed plane normals, another structure survives: on any particular
// interface sequence, direction is independent of camera translation,
// and point of intersection is affine in shutter time. Split only where
// that sequence changes. Accumulate the integral, not a chosen time grid.
struct Beam {
    const Stack& scene;
    double slope;
    array<double,N> z{};
    double cut;
    long nodes=0,cuts=0,intervals=0,shaded=0,reflected=0,blocked=0,dropped=0;
    double omitted=0;
    int peak=0;
    vector<V> difference;
    void observe(double a,double b,V value) {
        if(difference.empty())return;
        int n=int(difference.size())-1;
        auto start=[&](double x){return clamp(int(ceil(n*(x+.5)-.5)),0,n);};
        int i=start(a),j=start(b);
        if(i!=j){difference[i]=difference[i]+value;difference[j]=difference[j]-value;}
    }
    Beam(const Stack& s,double k,double threshold):scene(s),slope(k),cut(threshold) {
        for(int i=1;i<N;i++)z[i]=z[i-1]+s.mm[i-1]*unitLength;
    }
    // p(t)=p+t*velocity. Only t in [l,h] is still active.
    V integrate(int i,V p,V velocity,V d,double l,double h,double weight,int depth=0) {
        ++nodes;
        peak=max(peak,depth);
        if(weight<cut){omitted+=(h-l)*weight;++dropped;return {};}
        assert(depth<90&&d.x>0&&l<h);
        double k=i==2||i==3?slope:0;
        double base=i<0?-ds:i>=N?z.back()+ds:z[i];
        double inv=1/(d.z-k*d.x);
        V q=p+d*((base+k*(p.x-.34)-p.z)*inv);
        V v=velocity+d*((k*velocity.x-velocity.z)*inv);
        // The outgoing ray has positive x. Once the trajectory hits
        // the absorbing wall it cannot see a later interface.
        assert(v.x>0);
        h=min(h,(wall-q.x)/v.x);
        if(l>=h){++blocked;return {};}
        array<double,8> t{l,h};
        int n=2;
        auto root=[&](double x){++cuts;if(l<x&&x<h)t[n++]=x;};
        auto stripe=[&](double x,double dx,double width){
            if(dx!=0){root((-width-x)/dx);root((width-x)/dx);}
        };
        auto disk=[&](double x,double y,double radius){
            double a=sq(v.x)+sq(v.y),b=x*v.x+y*v.y,c=x*x+y*y-radius*radius;
            double det=b*b-a*c;
            if(det>0&&a>0){root((-b-sqrt(det))/a);root((-b+sqrt(det))/a);}
        };
        if(i<0)stripe(q.x-.495-.107*sin(.36*scene.time)-q.y*.34,v.x-v.y*.34+.055,
                      scene.thin?.0008:.019);
        else if(i>=N){
            stripe(q.x-.43-.14*cos(.34*scene.time),v.x,.029);
            disk(q.x-.60,q.y-.027,.038);
        }else if(i==2){
            stripe(q.x-.263-.113*sin(.34*scene.time)-(scene.edit==2?.053:0)+.27*q.y,
                   v.x-.041+.27*v.y,.014);
            stripe(q.y,v.y,.060);
        }else if(i==4)disk(q.x-.46+.062*cos(.48*scene.time),q.y-.005,.041);
        assert(n<=int(t.size()));
        // Tiny fixed array, stable insertion sort.
        for(int j=1;j<n;j++)for(int b=j;b>0&&t[b]<t[b-1];b--)swap(t[b],t[b-1]);
        double R=0;
        V transmit{},bounce{};
        int sign=d.z>0?1:-1;
        if(i>=0&&i<N){
            V normal=unit({k*sign,0,-double(sign)});
            V tangent=d-normal*dot(d,normal);
            bool inside=sign>0?(i%2!=0):(i%2==0);
            double eta=inside?indexOfGlass:1/indexOfGlass;
            double c=-dot(d,normal),g=1-length2(tangent)*eta*eta;
            bounce=unit(d+normal*(2*c));
            R=1;
            if(g>0){
                double b=sqrt(g);
                transmit=unit(tangent*eta-normal*b);
                R=.5*(sq((eta*c-b)/(eta*c+b))+sq((c-eta*b)/(c+eta*b)));
                assert(transmit.z*sign>0);
            }
            assert(bounce.z*sign<0);
        }
        V sum;
        for(int j=1;j<n;j++) {
            double a=t[j-1],b=t[j];
            if(a>=b)continue;
            ++intervals;
            Stack s=scene;s.shutter=(a+b)*.5;
            V x=q+v*s.shutter;
            if(i<0||i>=N){
                ++shaded;
                V color=s.exitLight(i>=N,x);
                observe(a,b,color*weight);
                sum=sum+color*((b-a)*weight);
            }else if(s.decal(i,x)){
                ++shaded;
                observe(a,b,s.surface(i)*weight);
                sum=sum+s.surface(i)*((b-a)*weight);
            }else {
                if(R<1)sum=sum+integrate(i+sign,q,v,transmit,a,b,weight*(1-R),depth+1);
                ++reflected;
                sum=sum+integrate(i-sign,q,v,bounce,a,b,weight*R,depth+1);
            }
        }
        return sum;
    }
};
int beams(bool broken){
    // Subset spanning high and low angles and both thickness extrema.
    const array<int,5> times{0,1,5,11,16};
    const array<int,4> sites{0,6,10,15};
    for(bool thin:{false,true}){
        array<Stats,5> stats;
        long nodes=0,roots=0,spans=0,ends=0,peak=0,skips=0;
        double omitted=0,unresolved=0,worst=0;
        long compared=0;
        for(int f:times)for(int i:sites){
            Stack s(f,2,2);s.thin=thin;
            Ray r(s.time,i);double k=.006+.004*sin(.33*f);
            Beam beam(s,k,0),cut(s,k,1e-7);
            beam.difference.resize(510);
            V area=beam.integrate(0,r.start,{broken?travel*.01:travel,0,0},r.d,-.5,.5,1.);
            V approx=cut.integrate(0,r.start,{travel,0,0},r.d,-.5,.5,1.);
            if(!broken)assert(sqrt(length2(approx-area)/3)<=540*cut.omitted+1e-10);
            nodes+=beam.nodes;roots+=beam.cuts;spans+=beam.intervals;ends+=beam.shaded;
            peak=max(peak,long(beam.peak));skips+=cut.dropped;omitted=max(omitted,cut.omitted);
            auto sample=[&](int n){
                V sum,step;Counters w;
                for(int j=0;j<n;j++){
                    Stack st=s;st.shutter=(j+.5)/n-.5;
                    Tilt g(st,k);
                    if(n!=509)g.cut=1e-7;
                    V value=g.run(0,r.start+V{travel*st.shutter,0,0},r.d);
                    if(n==509) {
                        step=step+beam.difference[j];++compared;
                        worst=max(worst,sqrt(length2(step-value)/3));
                    }
                    sum=sum+value;
                    w.nodes+=g.total;
                }
                return pair{sum/n,w};
            };
            auto [check,discard]=sample(509);
            if(worst>1e-8){cerr<<"FAIL beam vs point f="<<f<<" site="<<i<<" delta="<<worst<<"\n";return 1;}
            auto [truth,work]=sample(8191);
            auto [q8,a]=sample(8);
            auto [q64,b]=sample(64);
            Counters full,partial;
            full.nodes=beam.nodes;partial.nodes=cut.nodes;
            stats[0].add(check,truth,discard,f,i);
            stats[1].add(area,truth,full,f,i);
            stats[2].add(approx,area,partial,f,i);
            stats[3].add(q8,area,a,f,i);
            stats[4].add(q64,area,b,f,i);
            unresolved+=work.nodes;
        }
        cout<<"thin "<<thin<<" samples "<<times.size()*sites.size()<<" beamNodes "<<nodes
            <<" boundaryTests "<<roots<<" intervals "<<spans<<" terminal "<<ends<<" peakDepth "<<peak
            <<" drops "<<skips<<" maxMissingWeight "<<scientific<<omitted<<" compared "<<compared<<" maxPointDelta "<<worst<<" denseNodes "<<fixed<<unresolved<<"\n";
        cout<<"method linearRMS codeRMS peak selectedStepDelta wrong visits maxVisits\n";
        for(int i=0;i<5;i++)stats[i].print(array<string,5>{"509vs8191","beamVs8191","cutVsBeam","8vsBeam","64vsBeam"}[i]);
        cout<<flush;
    }
    return 0;
}
