#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>
using namespace std;
using RGB=array<double,3>;
using Light=array<double,7>;  // O.rgb W S.rgb, after q conditioning
struct Ink {
    RGB o;
    double a;
    array<double,4> b;
    bool operator==(const Ink&) const=default;
};
struct Pose { Ink ink; Light light; };
using Film=array<Pose,8>;
struct Work {long long views=0,over=0,links=0;};
struct Result {RGB out{};Work w{};};
void require(bool ok,const char* reason) {if(!ok) throw runtime_error(reason);}
template<size_t n> void plusEq(array<double,n>& a,const array<double,n>& b,double scale=1) {
    for(size_t i=0;i<n;i++) a[i]+=b[i]*scale;
}
template<size_t n> double diff(const array<double,n>& a,const array<double,n>& b) {
    double d=0;
    for(size_t i=0;i<n;i++) d=max(d,abs(a[i]-b[i]));
    return d;
}
double enc(double v) {return v<=.0031308?12.92*v:1.055*pow(v,1/2.4)-.055;}
double dec(double v) {return v<=.04045?v/12.92:pow((v+.055)/1.055,2.4);}
double code(double v) {return 255*enc(clamp(v,0.,1.));}
RGB codes(RGB v) {for(double& x:v) x=code(x);return v;}
Light scene(double l,double weight=1,double plate=0) {
    double o=(1-weight)*plate;
    return {o,o,o,weight,l*weight,l*weight,l*weight};
}
Light condition(Ink h,const array<Light,4>& a) {
    double v=0;
    for(double x:h.b) v+=1-x;
    Light out{};
    for(int j=0;j<4;j++) plusEq(out,a[j],v?(1-h.b[j])/v:.25);
    return out;
}
RGB view(Light z,double mass,Work& w) {
    RGB b{};
    if(!mass) return b;
    w.views+=z[3]>0;
    for(int c=0;c<3;c++) {
        double l=z[3]>0?z[4+c]/z[3]:0;
        b[c]=(z[c]+z[3]*clamp(l*(1+l/16)/(1+l),0.,1.))/mass;
    }
    return b;
}
RGB over(Ink h,RGB b,Work& w) {
    ++w.over;
    if(!h.a) return b;
    for(int c=0;c<3;c++) b[c]=dec(h.o[c]+(1-h.a)*enc(b[c]));
    return b;
}
Result stock(const Film& s,bool every=false) {
    Result r;
    for(int l=0,h;l<8;l=h) {
        h=l+1;
        if(!every) while(h<8 && s[h].ink==s[l].ink) h++;
        Light z{};
        for(int j=l;j<h;j++) plusEq(z,s[j].light);
        auto ink=s[l].ink;
        RGB b=ink.a==1?RGB{}:view(z,h-l,r.w);
        plusEq(r.out,over(ink,b,r.w),(h-l)/8.);
    }
    return r;
}
Ink uniformInk(double a,double v) {
    return {{v*a,v*a,v*a},a,{a,a,a,a}};
}
