#pragma once
// Disjoint opaque ink rectangles before the common layer opacity.
// Glyph-like H, subscript 2 and O with subpixel counters and stems.
struct Rect {
    double l,t,r,b;
    double area()const{return (r-l)*(b-t);}
    bool inside(double x,double y)const{return x>=l && x<r && y>=t && y<b;}
};
constexpr int W=40,H=14,frames=96;
constexpr Rect unit{0,0,1,1};
struct Ink {
    vector<Rect> pieces;
    double area=0;
    bool inside(double x,double y)const {
        for(auto p:pieces) if(p.inside(x,y)) return true;
        return false;
    }
};

struct Shot {
    const char* name;
    double speed,slope,width,wall,opacity,move;
    bool bars=false;
    static constexpr double period=4.375,phase=.173,dark=.015625;
    static constexpr Rect label[]={
        {0,0,.86,9.8},{5.06,0,5.92,9.8},{.86,4.21,5.06,4.96},
        {7.1,5.7,11.32,6.36},{10.66,6.36,11.32,8.46},{7.1,8.46,11.32,9.12},
        {7.1,9.12,7.76,11.22},{7.1,11.22,11.32,11.88},
        {12.62,0,18.95,.87},{12.62,8.93,18.95,9.8},
        {12.62,.87,13.49,8.93},{18.08,.87,18.95,8.93}};
    Ink ink(int x,int y,double time)const {
        Ink out;
        if(bars) {
            double a=move*time+1./256;
            a-=floor(a);
            out.pieces.push_back({a,0,min(1.,a+.25),1});
            if(a>.75) out.pieces.push_back({0,0,a-.75,1});
            out.area=.25;
            return out;
        }
        double dx=3.245+move*time-x,dy=1.107-y;
        for(auto p:label) {
            Rect q{max(0.,p.l+dx),max(0.,p.t+dy),min(1.,p.r+dx),min(1.,p.b+dy)};
            if(q.l<q.r && q.t<q.b) {out.pieces.push_back(q);out.area+=q.area();}
        }
        assert(out.area<=1+1e-10);
        out.area=min(1.,out.area);
        return out;
    }
    // Dark slats crossing a radiating wall. The label stays in front.
    bool blocked(double x,double y,double t)const {
        double a=x+slope*y-speed*t-phase;
        return a-period*floor(a/period)<width;
    }
    double mass(Rect r,int x,int y,double a,double b)const {
        double origin=x+r.l+slope*(y+r.t)-speed*a-phase;
        Plane p(r.r-r.l,slope*(r.b-r.t),-speed*(b-a));
        int lo=int(floor((origin+p.start)/period)),hi=int(floor((origin+p.start+p.width)/period));
        double sum=0;
        for(int i=lo;i<=hi;++i) {
            double offset=period*i-origin;
            sum+=p.cdf(offset+width)-p.cdf(offset);
        }
        return clamp(sum,0.,1.)*r.area();
    }
};
double enc(double x) {
    x=clamp(x,0.,1.);
    return x<=.0031308?12.92*x:1.055*pow(x,1/2.4)-.055;
}
double dec(double x) {return x<=.04045?x/12.92:pow((x+.055)/1.055,2.4);}
double closeRun(double light,double alpha) {
    double view=clamp(light*(1+light/16)/(1+light),0.,1.);
    if(alpha<=0) return view;
    return dec(alpha+(1-alpha)*enc(view));
}
void witnesses() {
    Shot s{"edge",2,0,.5,8,1,0};
    double t=(1-Shot::phase)/2;
    // At this phase the left half of this pixel is covered.
    auto a=s.mass(unit,1,0,t,t);
    auto b=s.mass({0,0,.5,1},1,0,t,t);
    auto c=s.mass(unit,1,0,t,t+.5);
    cout<<"blocked half="<<a<<" coincident="<<b<<" swept="<<c<<endl;
    if(abs(a-.5)+abs(b-.5)+abs(c-.375)>1e-10) throw runtime_error("incorrect joint support");
    if(abs(255*enc(closeRun(0,.5))-127.5)>1e-8) throw runtime_error("encoded overlay");
}
