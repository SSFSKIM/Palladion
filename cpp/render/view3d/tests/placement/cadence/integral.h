#pragma once
// Unit strip over unit pixel = triangle in relative position, unit
// integral per period. Shift to a period starting at the leading foot.
double primitive(double u) {
    double k=floor((u+1)/4);
    u-=4*k;
    if(u<0) return k+.5*(1+u)*(1+u);
    if(u<1) return k+1-.5*(1-u)*(1-u);
    return k+1;
}
double exact(Path p,int x,Window w) {
    if(p.cut && w.start<hz && w.start+w.length>hz) {
        I a=hz-w.start,b=w.length-a;
        return (a*exact(p,x,{w.start,a})+b*exact(p,x,{hz,b}))/w.length;
    }
    double l=p.left(double(w.start)/hz)-x;
    double r=p.left(double(w.start+w.length)/hz)-x;
    double value=(primitive(r)-primitive(l))/(r-l);
    return p.cut && w.start>=hz?1-value:value;
}
struct RMS {
    double sum=0,peak=0;
    I n=0;
    void add(double a) {sum+=a*a;peak=max(peak,abs(a));++n;}
    double rms() const {return sqrt(sum/n);}
};
double dense(Path p,int x,Window w,int n) {
    double s=0;
    for(int i=0;i<n;i++) s+=p.spatial(x,(w.start+(i+.5)*w.length/n)/hz);
    return s/n;
}
