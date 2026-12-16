#pragma once
#include <queue>
namespace ribbon {
struct PackCost { I scanned=0,fit=0; double worst=0; };

// The query only observes integrals over intervals, so preserve mass
// exactly in each group, not light at the old group endpoints.
Atlas pack(const Atlas& full,int limit,PackCost& cost) {
    require(!full.knots.empty() && !full.discontinuous && limit>0,"no source table");
    auto& k=full.knots;
    struct Part {
        int l,r,split;
        double first,last,error;
        bool operator<(const Part& p) const {
            return error==p.error ? l>p.l : error<p.error;
        }
    };
    auto fit=[&](int l,int r) {
        ++cost.fit;
        Part p{l,r,-1,k[l].L,k[r].L,0};
        if (l+1==r) return p;
        double x=k[l].u,h=k[r].u-x;
        double mass=k[r].m0-k[l].m0;
        double mean=mass/h;
        double tilt=6*(k[r].m1-k[l].m1-(x+.5*h)*mass)/(h*h);
        tilt=std::clamp(tilt,-mean,mean);
        p.first=mean-tilt;
        p.last=mean+tilt;
        double worst=x;
        for (int i=l;i<r;i++) {
            ++cost.scanned;
            auto a=k[i],b=k[i+1];
            double da=a.L-std::lerp(p.first,p.last,(a.u-x)/h);
            double db=b.L-std::lerp(p.first,p.last,(b.u-x)/h);
            auto test=[&](double t) {
                double z=(b.u-a.u)*t,dist=a.u-x+z;
                double light=a.m0-k[l].m0+z*(a.L+.5*t*(b.L-a.L));
                double e=std::abs(light-dist*(p.first+tilt*dist/h));
                if (e>p.error) {p.error=e;worst=a.u+z;}
            };
            test(1);
            // Within a chord the difference of prefixes is quadratic.
            if ((da<0 && db>0) || (da>0 && db<0)) test(da/(da-db));
        }
        auto j=std::lower_bound(k.begin()+l+1,k.begin()+r,worst,
                                [](const Knot& q,double u){return q.u<u;});
        p.split=int(j-k.begin());
        if (p.split==r || (p.split>l+1 && worst-j[-1].u<j->u-worst)) --p.split;
        return p;
    };
    std::priority_queue<Part> heap;
    heap.push(fit(0,int(k.size()-1)));
    while (int(heap.size())<limit && heap.top().error>1e-14) {
        auto p=heap.top();
        heap.pop();
        heap.push(fit(p.l,p.split));
        heap.push(fit(p.split,p.r));
    }
    cost.worst=heap.top().error;
    vector<Part> pending;
    while (!heap.empty()) { pending.push_back(heap.top()); heap.pop(); }
    std::sort(pending.begin(),pending.end(),[](auto a,auto b){return a.l<b.l;});
    Atlas out(limit,full.alpha2);
    out.knots.push_back({0,pending[0].first});
    for (auto p:pending) {
        auto a=out.knots.back();
        double h=k[p.r].u-a.u;
        double e0=k[p.r].m0-a.m0,e1=h*h*(p.first+2*p.last)/6,e2=h*h*h*(p.first+3*p.last)/12;
        out.knots.push_back({k[p.r].u,p.last,k[p.r].m0,a.m1+a.u*e0+e1,
                             a.m2+a.u*a.u*e0+2*a.u*e1+e2});
    }
    return out;
}
} // namespace ribbon
