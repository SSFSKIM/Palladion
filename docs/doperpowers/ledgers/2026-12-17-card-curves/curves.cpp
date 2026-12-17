// Rational cubic area control. See README for the projection and clip model.
#define SUPPORT_STUDY
#include "../2026-12-17-card-joint/joint.cpp"

namespace exact {
struct Visits {
    I pairs=0,branches=0,inside=0,cutoffs=0,boxes=0;
    double uncertainty=0,gauss=0,peak=0;
} v;
struct H {
    P p;
    double w;
    P point()const{return p*(1/w);}
    H operator+(H b)const{return {p+b.p,w+b.w};}
    H operator-(H b)const{return {p-b.p,w-b.w};}
    H operator*(double t)const{return {p*t,w*t};}
};
using Cubic=array<H,4>;
struct Pose {
    Shape rings;
    vector<Cubic> curves;
    Pose(const Orbit& orbit,const Shape& chord,const vector<Curve4>& src,double center,double offset):
        rings(orbit.project(chord,center,offset)){
        for(auto& c:src){
            Cubic r{};
            for(int j=0;j<4;j++){
                double x=(c[j].x-center+offset)*.16/(34*.683),z=2.75+c[j].y*.16/(34*.683);
                double w=7.5*7.5-2*(z-3.2);
                assert(w>50 && w<60);
                r[j]={orbit.screen(x,z,0)*w,w};
            }
            curves.push_back(r);
        }
    }
};
// Integral (x dy - y dx)/2 about the start point. The return chord
// contributes zero. x,y are rational, their unnormalized numerators cubic.
double full(const Cubic& b){
    auto p=b[0].point();
    auto term=[&](double t){
        double u=1-t;
        H q=b[0]*(u*u*u)+b[1]*(3*t*u*u)+b[2]*(3*t*t*u)+b[3]*(t*t*t);
        H d=(b[1]-b[0])*(3*u*u)+(b[2]-b[1])*(6*u*t)+(b[3]-b[2])*(3*t*t);
        return cross(q.p-p*q.w,d.p-p*d.w)/(2*q.w*q.w);
    };
    auto pair=[&](double x){return .5*(term(.5-.5*x)+term(.5+.5*x));};
    double four=.3478548451374539*pair(.8611363115940526)+.6521451548625461*pair(.3399810435848563);
    double six=.1713244923791704*pair(.932469514203152)+.3607615730481386*pair(.6612093864662645)
               +.467913934572691*pair(.238619186083197);
    v.gauss+=abs(four-six);++v.inside;
    return six;
}
double cap(const Cubic& b,const Poly& window,int level){
    ++v.pairs;
    P p[4]={b[0].point(),b[1].point(),b[2].point(),b[3].point()};
    bool included=true;
    auto a=window.back();
    for(auto z:window){
        int in=0;
        for(auto q:p)in+=side(a,z,q)>=0;
        if(!in)return 0; // convex hull excluded
        included&=in==4;
        a=z;
    }
    if(included)return full(b);
    // The four triangles cover the control hull. Even a self-crossing
    // return loop has winding bounded by the cubic's three intersections
    // with a generic ray plus one chord. Charge the full omitted bound.
    double error=2*(abs(side(p[0],p[1],p[2]))+abs(side(p[0],p[2],p[3]))+
                    abs(side(p[0],p[1],p[3]))+abs(side(p[1],p[2],p[3])));
    if(error<1e-10 || level==24){
        v.uncertainty+=error;++v.cutoffs;return 0;
    }
    ++v.branches;
    auto i=(b[0]+b[1])*.5,j=(b[1]+b[2])*.5,k=(b[2]+b[3])*.5;
    auto l=(i+j)*.5,r=(j+k)*.5,m=(l+r)*.5;
    double triangle=signedArea(clip(Poly{p[0],m.point(),p[3]},window));
    return triangle+cap({b[0],i,l,m},window,level+1)+cap({m,r,k,b[3]},window,level+1);
}
double ink(const Pose& pose,const Poly& window){
    if(window.size()<3 || abs(signedArea(window))<1e-14)return 0;
    ++v.boxes;
    double w=v.uncertainty;
    double sum=0;
    for(auto& ring:pose.rings)sum+=signedArea(clip(ring,window));
    for(auto& curve:pose.curves)sum+=cap(curve,window,0);
    v.peak=max(v.peak,v.uncertainty-w);
    return abs(sum);
}
// A closed cubic Arch: x=3t, y=3t(1-t); total area 1.5.
// Cut by x=1.5, then by a line through the two roots y=.5625.
void control(){
    Cubic arch{{{{0,0},1},{{1,1},1},{{2,1},1},{{3,0},1}}};
    assert(abs(full(arch)+1.5)<1e-12);
    assert(abs(cap(arch,box(0,0,1.5,1),0)+.75)<1e-8);
    assert(abs(cap(arch,box(0,.5625,3,1),0)+.1875)<1e-8);
    cout<<"archOK"<<endl;
}
void run(int width){
    v={};
    vector<vector<Curve4>> data;
    auto chords=readGlyphs(1,&data),fine=readGlyphs(36);
    int radius=width==1920?10:4;
    int base=int(floor(Orbit(width,7).screen(0,2.75,0).y));
    int top=base-4*radius,h=6*radius,n=h*2*radius;
    Stat stats[4]{};
    double worst=0,linear=0,range=0;
    I occ=0,extra=0,hidden=0,allClear=0;
    for(int id=0;id<int(data.size());id++){
        double left=1e9,right=-1e9;
        // Match the 36-chord experiment's *placement* independent of
        // the integration method. Never recenter on a new polygon.
        for(auto& a:fine[id])for(auto p:a){left=min(left,p.x);right=max(right,p.x);}
        double center=.5*(left+right);
        vector<array<double,4>> prev(n);
        for(int tick=0;tick<5;tick++){
            vector<array<double,5>> accum(n);
            for(int k=0;k<8;k++){
                double t=tick+k/16.,offset=2*(t-2);
                Orbit o(width,7+t);
                auto blocker=o.foreground();
                Pose pose(o,chords[id],data[id],center,offset);
                auto glyph=o.project(fine[id],center,offset);
                auto covered=clip(glyph,blocker);
                for(int y=top;y<top+h;y++){
                    auto band=box(-radius,y,2*radius,1);
                    auto g=clip(glyph,band),b=clip(covered,band);
                    for(int x=-radius;x<radius;x++){
                        auto sq=box(x,y);
                        double gross=ink(pose,sq);
                        double poly=mass(clip(g,sq))-mass(clip(b,sq));
                        auto& dst=accum[(y-top)*2*radius+x+radius];
                        dst[3]+=poly;
                        if(gross<=1e-11)continue;
                        ++occ;
                        auto w=clip(sq,blocker);
                        double area=abs(signedArea(w));
                        double truth=gross;
                        if(area>1-1e-12)truth=0;
                        else if(area>1e-12){++extra;truth-=ink(pose,w);}
                        range=max({range,-truth,gross-1,truth-gross});
                        double open=0;
                        for(auto p:sample4)open+=!inside(blocker,p+P{double(x),double(y)})?.25:0;
                        hidden+=!open && truth>1e-6;
                        allClear+=open==1 && gross-truth>1e-6;
                        dst[0]+=gross*open;
                        dst[1]+=gross*(1-area);
                        dst[2]+=open>0 && open<1 ? truth : gross*open;
                        dst[4]+=truth;
                    }
                }
            }
            for(int i=0;i<n;i++){
                auto a=accum[i];
                for(int k=0;k<4;k++){
                    double err=code(a[k]/8)-code(a[4]/8);
                    stats[k].put(err,prev[i][k],tick==0);
                    prev[i][k]=err;
                }
                worst=max(worst,abs(code(a[3]/8)-code(a[4]/8)));
                linear=max(linear,abs(a[3]-a[4])/8);
            }
        }
    }
    cout<<"width "<<width<<" occupied "<<occ<<" jointClips "<<extra
        <<" visibleNoLane "<<hidden<<" clearMiss "<<allClear<<endl;
    for(int i=0;i<4;i++)stats[i].show(i);
    cout<<"boxes "<<v.boxes<<" caps "<<v.pairs<<" splits "<<v.branches<<" full "<<v.inside
        <<" cutoff "<<v.cutoffs<<" bound "<<v.peak<<" gaussSum "<<v.gauss
        <<" range "<<range<<" maxCodes36 "<<worst<<" maxLinear36 "<<linear<<endl;
    assert(range<1e-7 && v.peak<1e-7);
}
}
int main(){
    exact::control();exact::run(320);exact::run(1920);
    cout<<"OK"<<endl;
}
