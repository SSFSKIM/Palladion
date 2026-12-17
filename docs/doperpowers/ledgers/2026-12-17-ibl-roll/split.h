#pragma once
// Separate a sharp material from sharp illumination. A constant environment
// gives a pointwise change-of-variables check, independently of panorama.
namespace angular {
struct Visible {
    V x,y,z,eye;
    double c,alpha,g;
    explicit Visible(const Site& s):z(s.n),c(s.nv),alpha(sq(s.m.rough)){
        x=c<1?normalize(s.v-z*c):V{1,0,0};
        y=cross(z,x);
        g=hypot(alpha*sqrt(1-c*c),c);
        eye={alpha*sqrt(1-c*c)/g,0,c/g};
    }
    V sample(double u,double v)const{
        // GGX VNDF via a uniform spherical cap in stretched space.
        double h=(1+eye.z)*u-eye.z,r=sqrt(max(0.,1-h*h));
        V a=eye+V{r*cos(tau*v),r*sin(tau*v),h};
        V H=normalize((x*a.x+y*a.y)*alpha+z*a.z);
        return H*(2*dot(H,view()))-view();
    }
    V view()const{return x*sqrt(1-c*c)+z*c;}
    double pdf(V l)const{
        V h=normalize(l+view());
        double a=sq(alpha);
        return a/(kPi*sq(1+sq(dot(h,z))*(a-1))*2*(c+g));
    }
};
void white(){
    for(double c:{1.,.22,.03}){
        Site s(c);Visible v(s);
        // Compare direct spherical integration with the pushforward,
        // counting zero for below-horizon reflected samples.
        double ref=0,sample=0,visible=0;
        int m=1024,n=2048;
        for(int i=0;i<m;i++)for(int j=0;j<n;j++){
            double u=(i+.5)/m,p=(j+.5)/n;
            V l=v.sample(u,p);
            assert(abs(dot2(l)-1)<1e-10);
            if(dot(l,s.n)>0){
                sample+=s.response(l)/v.pdf(l);++visible;
            }
            // Linear polar angle about R concentrates near the highlight.
            double theta=kPi*u;
            ref+=s.scalar(sin(theta)*cos(tau*p),cos(theta))*sin(theta)*kPi*tau;
        }
        ref/=m*n;sample/=m*n;
        cout<<"white "<<c<<" direct "<<ref<<" vndf "<<sample<<" visible "<<visible/(m*n)<<endl;
        assert(abs(ref-sample)<.0003);
    }
}
double light(const Patch* map,V l){
    double t=acos(clamp(l.z,-1.,1.)),p=atan2(l.y,l.x);
    double sum=0;
    for(int j=0;j<3;j++)sum+=radial(map[j],t)*ring(map[j],p);
    return sum;
}
struct Hybrid {
    const Patch *map;
    double flux,cap;
    Sky quantiles,centres,bright;
    int n;
    Hybrid(const Patch* m,const Tree& all,const Tree& hot,double limit,int count):
        map(m),flux(all.nodes[0].rep.flux),cap(limit),quantiles(all.quantile(count/2)),
        centres(all.fixed(count/2)),bright(hot.fixed(count/2)),n(count){}
    struct Estimates {double vndf,mis,cluster,split;};
    Estimates estimate(Site s,int shift)const{
        Visible v(s);
        assert(peak(v.view()-s.v)<1e-10);
        auto power=[](double x,double y){return sq(x)/(sq(x)+sq(y));};
        // Half-budget Hammersley for both hybrids, full for pure VNDF.
        auto at=[&](int j,int count){
            double t=0;
            for(int k=count/2;k>0;k/=2)t=.5*(t+bool(j&k));
            if(j==1)assert(t==.5);
            return t+.5/count+shift*.25;
        };
        auto fromEye=[&](int count,bool capped){
            double sum=0;
            for(int j=0;j<count;j++){
                V l=v.sample((j+.5)/count,at(j,count));
                if(dot(l,s.n)<=0)continue;
                double e=light(map,l),p=v.pdf(l);
                if(capped)e=min(e,cap);
                else if(count!=n)e*=power(p,e/flux);
                sum+=s.response(l)*e/p;
            }
            return sum/count;
        };
        auto fromMap=[&](const Sky& sky){
            double sum=0;
            for(Atom a:sky)if(dot(a.l,s.n)>0)
                sum+=a.flux*s.response(a.l)*power(light(map,a.l)/flux,v.pdf(a.l));
            return sum;
        };
        double eye=fromEye(n/2,false);
        return {fromEye(n,false),eye+fromMap(quantiles),eye+fromMap(centres),
                fromEye(n/2,true)+brute(bright,s)};
    }
};
void splitMap(const char* name,const Patch* map){
    auto base=bake(map,256,1024),fine=bake(map,512,2048);
    Tree all(base);
    double limit=8*all.nodes[0].rep.flux/(2*tau);
    Sky excess;
    double reconstruction=0;
    for(auto a:base){
        double e=light(map,a.l);
        if(e>limit)excess.push_back({a.l,a.flux*((e-limit)/e)});
        reconstruction+=a.flux*(e>limit?limit/e:1.);
    }
    Tree hot(std::move(excess));
    assert(abs(hot.nodes[0].rep.flux+reconstruction-all.nodes[0].rep.flux)<1e-9);
    cout<<"map "<<name<<" threshold "<<limit<<" excessTexels "<<hot.sky.size()
        <<" excessShare "<<hot.nodes[0].rep.flux/all.nodes[0].rep.flux
        <<" visits "<<hot.visits<<" partitions "<<hot.compares<<"\n";
    for(bool graze:{false,true}){
        array<double,96> target{};
        double delta=0;
        for(int j=0;j<96;j++){
            Site s=moving(j,graze);
            target[j]=brute(base,s);
            if(j%8==0)delta=max(delta,peak(s.code(target[j])-s.code(brute(fine,s))));
        }
        cout<<"grazing "<<graze<<" denseDelta12 "<<delta<<"\n";
        for(int n:{32,128,512}){
            auto centre=all.fixed(n),q=all.quantile(n);
            Hybrid mixed(map,all,hot,limit,n);
            Error fixed,flux;
            array<array<Error,4>,4> trials{};
            double tail=0;
            for(int j=0;j<96;j++){
                Site s=moving(j,graze);
                double goal=target[j];
                fixed.add(s,goal,brute(centre,s));flux.add(s,goal,brute(q,s));
                for(int k=0;k<4;k++){
                    auto t=mixed.estimate(s,k);
                    trials[0][k].add(s,goal,t.vndf);trials[1][k].add(s,goal,t.mis);
                    trials[2][k].add(s,goal,t.cluster);trials[3][k].add(s,goal,t.split);
                }
                // Remove all error in the capped part to expose the remaining
                // error of the baked excess. Diagnostic only, not a policy.
                if(n==512){
                    auto biased=goal-brute(hot.sky,s)+brute(mixed.bright,s);
                    tail=max(tail,peak(s.code(goal)-s.code(biased)));
                }
            }
            cout<<"budget "<<n;
            if(n==512)cout<<" exactCappedPeak "<<tail;
            cout<<"\n";
            fixed.print("centres");flux.print("equalFlux");
            const char* names[]={"visible","mis","clusterMIS","split"};
            for(int i=0;i<4;i++){
                auto& e=trials[i];e[0].print(names[i]);
                double lo=e[0].top,hi=lo,adj=0;
                for(auto& r:e){
                    lo=min(lo,r.top);hi=max(hi,r.top);adj=max(adj,sqrt(r.delta/(3*(r.n-1))));
                }
                cout<<"  shifts peakRange "<<lo<<" "<<hi<<" adjacentWorst "<<adj<<"\n";
            }
        }
    }
}
} // namespace angular
void split(){
    angular::white();
    angular::splitMap("room",room);
    angular::splitMap("strip",strip);
}
