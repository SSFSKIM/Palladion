#pragma once
#include "field.h"

struct Path {
    vector<pair<double,double>> keys;
    explicit Path(bool held) {
        double phase=held?.351:0;
        keys={{0,10.2},{7.18,10.2},{15.5,12.2},{28.15,29.1},{36,29.1},
              {36.25,35.6},{36.5,29.1},{38.1328125,29.1},{38.140625,36.475},
              {38.1484375,29.1},{40.03125,29.1},{40.125,35.85},{40.21875,29.1},{42,29.1}};
        double p=29.1;
        for(int i=42;i<58;++i) {
            p-=i%2?.52:.48;
            keys.emplace_back(i+1,p);
        }
        for(auto k:vector<pair<double,double>>{{62.07,p},{70.32,10.21},{76,10.21},
            {76,40.1},{79.13,40.1},{86.35,34.51},{96,34.51}}) keys.push_back(k);
        for(auto& [t,x]:keys) {
            if(held && t>7 && t<36) t+=.19;
            x+=phase;
        }
    }
    Exposure shutter(int frame) const {
        Exposure path;
        for(size_t i=1;i<keys.size();++i) {
            auto [a,x]=keys[i-1];auto [b,y]=keys[i];
            double l=max(double(frame),a),r=min(frame+.5,b);
            if(l>=r) continue;
            auto at=[&](double t){return t==b?y:x+(y-x)*((t-a)/(b-a));};
            path.push_back({at(l),at(r),2*(r-l)});
        }
        double sum=0;
        for(auto s:path) sum+=s.weight;
        assert(abs(sum-1)<1e-12);
        return path;
    }
};
double atTime(const Exposure& path,double t) {
    for(auto s:path) {
        if(t<s.weight) return s.start+(s.end-s.start)*(t/s.weight);
        t-=s.weight;
    }
    return path.back().end;
}
double diameter(const Exposure& path) {
    double lo=1e9,hi=-1e9;
    for(auto s:path) {lo=min({lo,s.start,s.end});hi=max({hi,s.start,s.end});}
    return hi-lo;
}
struct Batch {
    array<double,8> x;
    double weight;
    int count;
    bool shifted;
};
using PoseSchedule=vector<Batch>;
Batch frozen(double q,bool shifted=true,double weight=1) {
    Batch b{{},weight,shifted?8:1,shifted};
    b.x.fill(q);
    return b;
}
Batch samples(const Exposure& path,bool shifted=true) {
    auto b=frozen(0,shifted);
    b.count=8;
    for(int j=0;j<8;++j) b.x[j]=atTime(path,(j+(shifted?.5:0))/8);
    return b;
}
// Merge pose nodes continuously without changing which spatial
// locations receive weight. Input is a chronologically ordered or
// position-ordered sequence of equal-mass stratum centres.
Batch coalesce(array<double,8> v,double size,double weight) {
    auto b=frozen(0,true,weight);
    for(int j=0;j<8;++j) {
        auto mean=[&](int n) {
            double s=0;
            for(int i=0;i<n;i++) s+=v[(j/n)*n+i];
            return s/n;
        };
        double x=mean(8);
        for(int k=0;k<3;k++) {
            double left=k==0?.04:k==1?.20:.50;
            double right=k==0?.20:k==1?.50:1.;
            double t=clamp((size-left)/(right-left),0.,1.);
            double next=mean(4>>k);
            x=t==1?next:x+(next-x)*t*t*(3-2*t);
        }
        b.x[j]=x;
    }
    return b;
}
// Preserve true dwell mass, not an integer number of uniform samples.
// Only valid if projected translation is the complete varying state.
PoseSchedule factor(const Exposure& path) {
    PoseSchedule out;
    vector<double> events;
    double moving=0;
    for(auto s:path) {
        if(s.start==s.end) {
            auto it=find_if(out.begin(),out.end(),[&](auto& b){return b.x[0]==s.start;});
            if(it==out.end()) out.push_back(frozen(s.start,true,s.weight));
            else it->weight+=s.weight;
        } else {
            events.push_back(s.start);events.push_back(s.end);
            moving+=s.weight;
        }
    }
    if(!moving) return out;
    sort(events.begin(),events.end());
    array<double,8> centres{};
    double total=0,origin=events.front();
    for(size_t i=1;i<events.size();i++) {
        double a=events[i-1],b=events[i];
        if(b<=a) continue;
        double density=0;
        for(auto s:path) if(min(s.start,s.end)<=a && max(s.start,s.end)>=b)
            density+=s.weight/abs(s.start-s.end)/moving;
        if(!density) continue;
        double end=total+(b-a)*density;
        for(int j=0;j<8;j++) {
            double l=max(j/8.,total),r=min((j+1)/8.,end);
            if(r>l) centres[j]+=8*(r-l)*(a-origin+((r+l)*.5-total)/density);
        }
        total=end;
    }
    if(abs(total-1)>1e-9) throw runtime_error("lost moving mass");
    for(auto& x:centres) x+=origin;
    out.push_back(coalesce(centres,events.back()-origin,moving));
    return out;
}
enum Mode {Left,Always,Gate4,Gate32,Support,Local,Smooth,Factor,History,Dwell,Count};
const char* names[]={"U8","always","gate4","gate32","support","local","smooth","factor","carry","dwell"};
PoseSchedule plan(Mode mode,const Exposure& p,int frame) {
    auto all=samples(p);
    double span=diameter(p);
    bool moving=abs(p.back().end-p.front().start)>=.25;
    if(mode==Left) return {samples(p,false)};
    if(mode==Factor) return factor(p);
    if(mode==Smooth) return {coalesce(all.x,span,1)};
    if(mode==Support) moving=span>=.25;
    if(mode==Local && frame>=76) moving=false;
    if(mode==Gate4 || mode==Gate32 || mode==Support || mode==Local)
        if(!moving) return {frozen(atTime(p,.5),mode!=Gate4)};
    return {all};
}