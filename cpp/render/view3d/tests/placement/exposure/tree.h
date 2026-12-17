#pragma once
struct State {
    double pm,a;
    unsigned field,b;
    double radiance;
};
using Stream=array<State,8>;
double apply(const State& s,double scene) {
    return dec(s.pm+(1-s.a)*scene);
}
// A proposed numerical control generalizes an existing constant-state
// run: keep the overlay at each pose, share only the backdrop view.
double spanView(const Stream& s,int first,int last,I& calls) {
    double light=0;
    for(int k=first;k<last;++k) light+=s[k].radiance;
    ++calls;
    double scene=enc(closeRun(light/(last-first),0));
    double sum=0;
    for(int k=first;k<last;++k) sum+=apply(s[k],scene);
    return sum/8;
}
double active(const Stream& s,I& calls,bool full=false) {
    double sum=0;
    for(int i=0,j;i<8;i=j) {
        auto a=s[i];
        j=i+1;
        while(j<8 && s[j].pm==a.pm && s[j].a==a.a &&
              (full?s[j].field==a.field:s[j].b==a.b)) ++j;
        sum+=spanView(s,i,j,calls);
    }
    return 255*enc(sum);
}
double distanceOf(State a,State b) {
    // Binary location alphas. Jaccard distance between the exposed
    // sets, including the disjoint-visibility case.
    int n=popcount(~a.field|~b.field);
    double d=n?double(popcount(a.field^b.field))/n:0;
    return max({abs(a.pm-b.pm),abs(a.a-b.a),d});
}
double blend(const Stream& s,I& calls) {
    // Exact average over all common thresholds; no frame-dependent RNG.
    // For thresholds >= the largest remaining difference the entire
    // interval stays together. Otherwise recurse on the two children.
    auto part=[&](auto&& self,int i,int j,double limit)->double {
        int cut=i;
        double largest=0;
        for(int k=i+1;k<j;++k) {
            double d=distanceOf(s[k-1],s[k]);
            if(d>largest) {largest=d;cut=k;}
        }
        double light=limit>largest?(limit-largest)*spanView(s,i,j,calls):0.;
        if(largest) light+=self(self,i,cut,largest)+self(self,cut,j,largest);
        return light;
    };
    return 255*enc(part(part,0,8,1));
}
double sweepControl(const Stream& s) {
    // Direct interval sweep, independent of the recursive decomposition.
    vector<double> points{0,1};
    for(int i=1;i<8;i++) points.push_back(distanceOf(s[i-1],s[i]));
    sort(points.begin(),points.end());
    double total=0;
    for(size_t i=1;i<points.size();++i) {
        if(points[i]==points[i-1]) continue;
        double threshold=.5*(points[i]+points[i-1]),value=0;
        for(int lo=0,hi;lo<8;lo=hi) {
            hi=lo+1;
            while(hi<8 && distanceOf(s[hi-1],s[hi])<=threshold) ++hi;
            double l=0;
            for(int k=lo;k<hi;k++) l+=s[k].radiance;
            l/=hi-lo;
            double encoded=enc(l*(1+l/16)/(1+l));
            for(int k=lo;k<hi;k++) value+=dec(s[k].pm+(1-s[k].a)*encoded)/8;
        }
        total+=(points[i]-points[i-1])*value;
    }
    return 255*enc(total);
}
