#pragma once
#include "cases.h"
#include "audit.h"
using Answers=array<Result,4>;
Answers all(const Film& s) {return {stock(s),stock(s,true),flow(s),compact(s)};}
void show(string name,const Film& s) {
    cout<<name;
    for(auto r:all(s)) cout<<" "<<code(r.out[1])<<"/"<<r.w.views<<"/"<<r.w.over;
    cout<<endl;
}
void motion(string name,Case kind) {
    // A changing signal has no agreed alternative target. Separate
    // departure from each policy, including first differences.
    struct Metric {
        double sum=0,delta=0,peak=0,prev=0;
        void add(double e,int f) {
            sum+=e*e;peak=max(peak,abs(e));
            if(f) delta+=(e-prev)*(e-prev);
            prev=e;
        }
        void print() const {cout<<sqrt(sum/96)<<","<<peak<<","<<sqrt(delta/95);}
    };
    array<array<Metric,2>,4> m{};
    array<Work,4> total{};
    for(int f=0;f<96;f++) {
        auto r=all(make(kind,f));
        for(int i=0;i<4;i++) {
            total[i].views+=r[i].w.views;
            total[i].over+=r[i].w.over;
            for(int k=0;k<2;k++) m[i][k].add(code(r[i].out[1])-code(r[k].out[1]),f);
        }
        if(kind==Case::Clear || kind==Case::Text)
            for(int i:{2,3}) require(diff(r[0].out,r[i].out)<1e-10,"static changed");
    }
    for(int i=0;i<4;i++) {
        cout<<name<<" "<<i<<" vsStock=";m[i][0].print();
        cout<<" vsStep=";m[i][1].print();
        cout<<" views="<<total[i].views<<" blends="<<total[i].over<<endl;
    }
}
void suite() {
    show("joined12",seam(0,12));
    show("edit12",seam(0x1p-15,12));
    show("joined3",seam(0,3));
    show("edit3",seam(0x1p-15,3));
    show("clear",make(Case::Clear));
    show("staticText",make(Case::Text));
    show("swapped",make(Case::Swapped));
    show("hard",make(Case::Hard));
    show("pulse",make(Case::Pulse));
    show("blackout",make(Case::Blackout));
    auto a=make(Case::Colour),b=make(Case::Colour,1);
    show("aligned",a);show("opposed",b);
    auto x=all(a),y=all(b);
    cout<<"phaseContrast";
    for(int i=0;i<4;i++) cout<<" "<<x[i].out[1]-y[i].out[1];
    cout<<endl;
    for(int i:{2,3}) require(x[i].out[1]>y[i].out[1],"lost phase");
    // A change of ink on the fully covered pose must not leak its
    // radiance, regardless of the total light behind it.
    auto h=make(Case::Hard),j=h;
    for(int k=4;k<8;k++) j[k].light=scene(30000);
    for(int i=0;i<4;i++) require(diff(all(h)[i].out,all(j)[i].out)==0,"hidden light");
    for(double d:{0.,0x1p-15,.001,.01,.1,.25,.5}) {
        auto s=seam(d,12);
        cout<<"delta="<<d;
        show(" green",s);
    }
    motion("none",Case::Clear);motion("text",Case::Text);
    motion("edge",Case::Edge);motion("fade",Case::Fade);
    audit();
}
