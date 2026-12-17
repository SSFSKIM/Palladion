#pragma once
// Sign-aware interval extensions of the diagnostic colour transform.
// Both inverse matrices have negative entries. Evaluating two RGB corners
// through the whole chain is not an enclosure.
struct Range {V lo,hi;};
V scalar(double a){return {a,a,a};}
Range linear(const Matrix& m,Range x) {
    auto c=m.map((x.lo+x.hi)*.5);
    auto ab=[](V v){return each(v,[](double a){return abs(a);});};
    Matrix mag{ab(m.a),ab(m.b),ab(m.c)};
    auto r=mag.map((x.hi-x.lo)*.5)+scalar(1e-12);
    return {c-r,c+r};
}
Matrix invert(const Matrix& m){
    V x=m.inverse({1,0,0}),y=m.inverse({0,1,0}),z=m.inverse({0,0,1});
    return {{x.x,y.x,z.x},{x.y,y.y,z.y},{x.z,y.z,z.z}};
}
V encode(V x){
    return each(x,[](double a){
        a=clamp(a,0.,1.);
        return 255*(a<=.0031308?12.92*a:1.055*pow(a,1/2.4)-.055);
    });
}
uint32_t pack(V x){
    auto code=[](double a){return uint32_t(floor(a+.5));};
    return code(x.x)|(code(x.y)<<8)|(code(x.z)<<16);
}
bool inside(V x,Range box){
    auto nonnegative=[](V v){return min({v.x,v.y,v.z})>=0;};
    return nonnegative(x-box.lo)&&nonnegative(box.hi-x);
}
struct Display {
    View view;
    Matrix outset=invert(view.outset),back=invert(view.to2020);
    long knots=0;
    V direct(V s,double w,V o)const{return encode(o+view(s/w)*w);}
    void contrast(double& a,double& b) {
        auto at=[](double x){return clamp(4095*(log2(max(x,1e-10))+12.47393)/16.499999,0.,4095.);};
        auto lookup=[&](double t){
            int i=min(4094,int(t));
            return view.lut[i]+(view.lut[i+1]-view.lut[i])*(t-i);
        };
        double l=at(a),h=at(b),x=lookup(l),y=lookup(h);
        a=min(x,y);b=max(x,y);
        // The contrast table is NOT monotone near black.
        for(int i=int(l)+1;i<h;i++){
            a=min(a,view.lut[i]);b=max(b,view.lut[i]);++knots;
        }
        a-=1e-12;b+=1e-12;
    }
    Range bound(Range s,double w,V o){
        Range r=linear(view.inset,linear(view.to2020,{s.lo/w,s.hi/w}));
        contrast(r.lo.x,r.hi.x);contrast(r.lo.y,r.hi.y);contrast(r.lo.z,r.hi.z);
        r=linear(outset,r);
        auto expo=[](double x){return pow(max(0.,x),2.2);};
        r=linear(back,{each(r.lo,expo),each(r.hi,expo)});
        auto clip=[](double x){return clamp(x,0.,1.);};
        return {encode(o+each(r.lo,clip)*w)-scalar(1e-7),
                encode(o+each(r.hi,clip)*w)+scalar(1e-7)};
    }
};
