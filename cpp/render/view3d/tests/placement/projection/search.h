#pragma once
#include "plane.h"
struct Pattern {
    array<int,8> u{},v{}; // signed units of 1/64 pixel
    unsigned mirror=0;
    Point at(int j,int i) const {
        auto p=lanes[i].centre;
        if(mirror & (1u<<j)) p.x=1-p.x;
        return {p.x+u[j]/64.,p.y+v[j]/64.};
    }
    int moved() const {
        int n=0;
        for(int j=0;j<8;j++) for(int i=0;i<4;i++) {
            auto p=at(j,i);
            n+=floor(p.x)!=0 || floor(p.y)!=0;
        }
        return n;
    }
    vector<Piece> positions(int j) const {
        vector<Piece> points;
        for(int i=0;i<4;++i) {
            auto p=at(j,i);
            points.push_back({{p.x-floor(p.x),p.y-floor(p.y)},.25});
        }
        return points;
    }
    void print() const {
        cout<<"u=";for(auto x:u) cout<<x<<",";
        cout<<" v=";for(auto x:v) cout<<x<<",";
        cout<<" moved="<<moved()<<" mirror="<<mirror<<endl;
    }
};
const Pattern original{},prior{{-5,5,-1,1,7,-7,3,-3},{1,-5,7,-3,-7,3,-1,5}};
struct Bound {
    double edge=0,band=0,sum=0;
    I count=0;
    void add(double lo,double hi) {
        edge=max({edge,-lo,hi});
        band=max(band,hi-lo);
        sum+=sq(hi-lo);
        ++count;
    }
    double score()const{return edge+.5*band+sqrt(sum/count);}
    void print(const char* name)const {
        cout<<name<<" n="<<count<<" edge="<<edge<<" band="<<band<<" rmsWorstBand="<<sqrt(sum/count)<<endl;
    }
};
using Cloud=array<V,32>;
Cloud cloud(const Pattern& p,double phase) {
    Cloud c;
    int n=0;
    for(int j=0;j<8;j++) for(auto [q,w]:p.positions(j)) c[n++]={q.x,q.y,(j+phase)/8};
    return c;
}
Bound measure(const Cloud& c,const vector<Plane>& planes) {
    Bound b;
    for(auto& h:planes) {
        array<double,32> z;
        for(int i=0;i<32;i++) z[i]=dot(c[i],V{h.x,h.y,h.t});
        sort(z.begin(),z.end());
        double low=0,high=0;
        for(int i=0;i<32;++i) {
            double f=h.cdf(z[i]);
            low=min(low,i/32.-f);
            high=max(high,(i+1)/32.-f);
        }
        b.add(low,high);
    }
    return b;
}
vector<Plane> directions(bool test,bool stationary) {
    vector<Plane> out;
    int n=test?79:16;
    const vector<double> speeds=test?vector<double>{.031,.09,.19,.41,.73,1.24,2.09,4.37}
                                    :vector<double>{.125,.5,1.,2.};
    for(int i=0;i<n;++i) {
        double theta=kPi*(i+(test?.314:0))/n;
        if(stationary) out.emplace_back(cos(theta),sin(theta),0);
        else for(double v:speeds) for(double sign:{-1.,1.})
            out.emplace_back(cos(theta),sin(theta),v*sign);
    }
    return out;
}
Pattern optimize(bool wrap,bool reflect=false) {
    auto train=directions(false,false),stat=directions(false,true);
    train.insert(train.end(),stat.begin(),stat.end());
    mt19937 rng(194614);
    Pattern best=prior;
    double score=measure(cloud(best,.5),train).score();
    for(int trial=0;trial<2048;++trial) {
        Pattern p=prior;
        if(reflect) p.mirror=rng()&255;
        for(auto values:{&p.u,&p.v}) {
            for(int j=7;j>0;--j) swap((*values)[j],(*values)[rng()%(j+1)]);
            if(wrap) for(int& k:*values) k=(k+32+16*int(rng()%4))%64-32;
        }
        auto b=measure(cloud(p,.5),train);
        if(b.score()<score) {score=b.score();best=p;}
    }
    return best;
}
// Signed change in the sampling error for an 0.08-pixel sliver,
// moving by twice the exposure displacement between frames.
void strips(const Cloud& c) {
    double sum=0,adj=0,peak=0,delta=0;
    I shots=0;
    for(int k=0;k<97;++k) for(double v:{-.17,-.067,-.023,.023,.067,.17}) {
        double angle=kPi*(k+.318)/97;
        Plane h(cos(angle),sin(angle),v);
        ++shots;
        double prev=0;
        for(int f=-4;f<=4;++f) {
            double mid=(h.x+h.y+h.t)*.5-2*v*f;
            int hits=0;
            for(auto p:c) hits+=abs(dot(p,V{h.x,h.y,h.t})-mid)<.04;
            double e=hits/32.-(h.cdf(mid+.04)-h.cdf(mid-.04));
            peak=max(peak,abs(e));sum+=e*e;
            if(f!=-4){adj+=sq(e-prev);delta=max(delta,abs(e-prev));}
            prev=e;
        }
    }
    cout<<"strip shots="<<shots<<" rms="<<sqrt(sum/(shots*9))<<" peak="<<peak
        <<" adjacent="<<sqrt(adj/(shots*8))<<" deltaPeak="<<delta<<endl;
}
void search() {
    auto plain=optimize(false),wrap=optimize(true),mirror=optimize(false,true);
    auto test=directions(true,false),still=directions(true,true);
    for(auto p:{original,prior,plain,wrap,mirror}) {
        p.print();
        measure(cloud(p,.5),still).print("static");
        for(double phase:{0.,.5}) {
            auto c=cloud(p,phase);
            measure(c,test).print(phase?"mid":"left");
            strips(c);
        }
    }
}
