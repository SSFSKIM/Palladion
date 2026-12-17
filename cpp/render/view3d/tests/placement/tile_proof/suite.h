#pragma once
#include "envelope.h"
Tile fan(int n) {
    Tile t;
    for(int i=0;i<n;i++) {
        double x=(i+.5)*8/n;
        t.faces.push_back(sheet(2*x,0,100-x*x));
    }
    return t;
}
void ink(Tile& t,int n) {
    for(int j=0;j<n;j++) {
        auto e=contour(box((j+.25)*8/n,0,4./n,8));
        t.ink.insert(t.ink.end(),e.begin(),e.end());
    }
}
double distanceOf(const Picture& p,const Picture& q) {
    double m=0;
    for(size_t i=0;i<p.size();i++) for(int j=0;j<64;j++) m=max(m,norm(p[i][j]-q[i][j]));
    return m;
}
void test(Tile t,string name,bool expect,int strips=0) {
    ink(t,strips);
    Work a,b,s,retry,two;
    auto cheap=render(t,two,false,false,true);
    auto original=render(t,a,false,false);
    auto sorted=render(t,b,false,true);
    Picture output;
    try {
        output=render(t,s,true,true);
    } catch(const Stop& stop) {
        s.why=stop.reason;
        // Deliberately take the complete input again. No warm
        // candidates or partial cells can affect the replay.
        output=render(t,retry,false,true);
    }
    double delta=max(distanceOf(output,original),distanceOf(sorted,original));
    delta=max(delta,distanceOf(cheap,original));
    double atlas=0;
    Cost c;
    for(int y=0;y<8;y++) for(int x=0;x<8;x++) {
        M total;
        for(auto& plane:output) total=total+plane[y*8+x];
        auto truth=repair(box(x,y),t.ink,{double(x),double(y)},t.opacity,c).visible;
        atlas=max(atlas,norm(total-truth));
    }
    cout<<name<<" draws="<<t.faces.size()<<" edges="<<t.ink.size()
        <<" delta="<<delta<<" partition="<<atlas<<endl;
    s.print("bounded");b.print("fresh");two.print("two");a.print("original");
    if(s.why!="ok") retry.print("replay");
    require(delta<1e-8 && atlas<1e-8,"changed exposure");
    require((s.why=="ok")==expect,"unexpected admission");
    if(name=="tangent32") {
        for(int i=0;i<32;i++) {
            M m;
            for(auto v:output[i+1]) m=m+v;
            // Adjacent tangent heights meet halfway between centres.
            require(abs(m.a-2)<1e-9,"lost analytic owner");
        }
    }
    if(name=="tie") {
        M m;
        for(auto v:output.back()) m=m+v;
        require(abs(m.a-64)<1e-10,"lost later draw");
    }
}
void suite() {
    test(buried(64,false),"shield",true,2);
    test(buried(64,true),"pair",true,2);
    auto partial=buried(64,true);
    partial.faces.push_back(sheet(1.25,-.125,36));
    test(partial,"exchange",true,2);
    test(buried(64,true,1./64),"slit",false,2);
    test(fan(8),"tangent8",true,3);
    test(fan(32),"tangent32",false);
    Tile crown;
    crown.faces.push_back(sheet(0,0,100));
    for(int i=0;i<16;i++) {
        double a=round(128*cos(i*numbers::pi/8))/128;
        double b=round(128*sin(i*numbers::pi/8))/128;
        crown.faces.push_back(sheet(a,b,98-4*(a+b)));
    }
    test(crown,"crown",false);
    test(fan(2),"vector",false,32);
    test(buried(128,false),"input",false);
    Tile t;
    t.faces.assign(56,sheet(.25,-.25,12));
    test(t,"tie",true);
}
